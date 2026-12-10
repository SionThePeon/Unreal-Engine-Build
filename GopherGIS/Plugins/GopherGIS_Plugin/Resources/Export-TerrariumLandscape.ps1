# Run with Windows PowerShell (powershell.exe).
[CmdletBinding()]
param(
    [Parameter(Mandatory)][double]$Latitude,
    [Parameter(Mandatory)][double]$Longitude,
    [Parameter(Mandatory)][double]$WidthMiles,
    [Parameter(Mandatory)][double]$HeightMiles,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore

# Some source tiles have one or two corrupted rows or columns. Repair only
# sustained strips with a sharp excursion bracketed by similar elevations.
if (-not ('GopherGISElevationStripRepair' -as [type])) {
    Add-Type -TypeDefinition @'
public static class GopherGISElevationStripRepair
{
    private const float MinimumExcursionMeters = 600;
    private const int MinimumStripLength = 8;

    public static int Repair(float[] elevations, int width)
    {
        // Compare both directions against the original pixels so repairs do not spread.
        float[] source = (float[])elevations.Clone();
        int height = elevations.Length / width;
        int repairedRows = RepairDirection(source, elevations, height, width, width, 1);
        int repairedColumns = RepairDirection(source, elevations, width, height, 1, width);
        return repairedRows + repairedColumns;
    }

    private static int RepairDirection(
        float[] source, float[] elevations, int lineCount, int lineLength, int across, int along)
    {
        int repaired = 0;
        for (int thickness = 2; thickness >= 1; thickness--)
        {
            for (int line = 1; line < lineCount - thickness; line++)
            {
                int runStart = 0;
                int runDirection = 0;
                int rowStart = line * across;
                for (int offset = 0; offset <= lineLength; offset++)
                {
                    int index = rowStart + offset * along;
                    // The final pass closes a run that reaches the end of the row or column.
                    int direction = 0;
                    if (offset < lineLength)
                    {
                        direction = GetDirection(source, index, across, thickness);
                    }
                    if (direction == runDirection)
                    {
                        continue;
                    }

                    if (runDirection != 0 && offset - runStart >= MinimumStripLength)
                    {
                        for (int sample = runStart; sample < offset; sample++)
                        {
                            int first = rowStart + sample * along;
                            float before = source[first - across];
                            float after = source[first + thickness * across];
                            for (int step = 0; step < thickness; step++)
                            {
                                int pixel = first + step * across;
                                if (elevations[pixel] == source[pixel])
                                {
                                    elevations[pixel] = before + (after - before) * (step + 1) / (thickness + 1);
                                    repaired++;
                                }
                            }
                        }
                    }

                    runStart = offset;
                    runDirection = direction;
                }
            }
        }
        return repaired;
    }

    private static int GetDirection(float[] source, int first, int across, int thickness)
    {
        float before = source[first - across];
        float after = source[first + thickness * across];
        float lower = System.Math.Min(before, after);
        float upper = System.Math.Max(before, after);
        float threshold = System.Math.Max(MinimumExcursionMeters, 3 * (upper - lower));
        float start = source[first];
        float end = source[first + (thickness - 1) * across];
        if (System.Math.Max(start, end) < lower - threshold)
        {
            return -1;
        }
        if (System.Math.Min(start, end) > upper + threshold)
        {
            return 1;
        }
        return 0;
    }
}
'@
}

if ($WidthMiles -le 0 -or $HeightMiles -le 0 -or [Math]::Abs($Latitude) -ge 85 -or
    [Math]::Abs($Longitude) -gt 180) {
    throw 'Enter a valid center and positive dimensions in miles.'
}

# Match SGopherGISPanel::OnPreviewClicked.
$halfHeight = $HeightMiles * 1.609344 / (2 * 110.574)
$halfWidth = $WidthMiles * 1.609344 / (2 * 111.320 * [Math]::Cos($Latitude * [Math]::PI / 180))
$north = $Latitude + $halfHeight
$south = $Latitude - $halfHeight
$west = $Longitude - $halfWidth
$east = $Longitude + $halfWidth
if (!($north -le 85 -and $south -ge -85 -and $west -ge -180 -and $east -le 180 -and
    $north -gt $south -and $east -gt $west)) {
    throw 'The selected bounds are empty or extend beyond the GopherGIS preview limits.'
}

function Get-MercatorY([double]$Lat) {
    $radians = $Lat * [Math]::PI / 180
    return 0.5 - [Math]::Log([Math]::Tan([Math]::PI / 4 + $radians / 2)) / (2 * [Math]::PI)
}

function Read-TilePixels([string]$Url, [byte[]]$Pixels) {
    $response = Invoke-WebRequest -Uri $Url -UseBasicParsing -TimeoutSec 30
    $response.RawContentStream.Position = 0
    $decoder = [Windows.Media.Imaging.PngBitmapDecoder]::new(
        $response.RawContentStream, 'PreservePixelFormat', 'OnLoad')
    $frame = $decoder.Frames[0]
    if ($frame.PixelWidth -ne 256 -or $frame.PixelHeight -ne 256) {
        throw "Unexpected tile dimensions from $Url"
    }

    $bitmap = [Windows.Media.Imaging.FormatConvertedBitmap]::new(
        $frame, [Windows.Media.PixelFormats]::Bgr24, $null, 0)
    $bitmap.CopyPixels($Pixels, 256 * 3, 0)
}

function Read-3DEPElevation([double]$Left, [double]$Top, [double]$Right, [double]$Bottom, [int]$Size) {
    # Expand by half a pixel so the first and last pixel centers match the Landscape edges.
    $worldMeters = 2 * [Math]::PI * 6378137
    $halfPixelX = ($Right - $Left) / (2 * ($Size - 1))
    $halfPixelY = ($Bottom - $Top) / (2 * ($Size - 1))
    $bbox = [string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0:R},{1:R},{2:R},{3:R}', @(
        ($Left - $halfPixelX - 0.5) * $worldMeters
        (0.5 - $Bottom - $halfPixelY) * $worldMeters
        ($Right + $halfPixelX - 0.5) * $worldMeters
        (0.5 - $Top + $halfPixelY) * $worldMeters
    ))

    $service = 'https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer/exportImage'
    $url = "${service}?bbox=$bbox&bboxSR=3857&imageSR=3857&size=$Size,$Size&adjustAspectRatio=false" +
        '&pixelType=F32&format=tiff&compression=None&noData=-99999&interpolation=RSP_BilinearInterpolation&f=image'
    $response = Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 20
    $response.RawContentStream.Position = 0
    $decoder = [Windows.Media.Imaging.TiffBitmapDecoder]::new(
        $response.RawContentStream, 'PreservePixelFormat', 'OnLoad')
    $frame = $decoder.Frames[0]
    if ($frame.PixelWidth -ne $Size -or $frame.PixelHeight -ne $Size -or
        $frame.Format -ne [Windows.Media.PixelFormats]::Gray32Float) {
        throw 'Expected a floating-point elevation raster at the requested size.'
    }

    $samples = [single[]]::new($Size * $Size)
    $frame.CopyPixels($samples, $Size * 4, 0)
    foreach ($height in $samples) {
        # Reject missing values and out-of-range sentinels, including the requested -99999.
        if (!($height -ge -12000 -and $height -le 10000)) {
            throw 'USGS 3DEP has missing elevation samples in the selection.'
        }
    }

    return @{
        source = 'USGS 3DEP'
        samples = $samples
        terrariumZoom = $null
        repairedSourcePixels = 0
    }
}

function Read-TerrariumElevation([double]$Left, [double]$Top, [double]$Right, [double]$Bottom, [int]$Size) {
    $quads = $Size - 1
    $span = [Math]::Max($right - $left, $bottom - $top)
    $zoom = [int][Math]::Min(15, [Math]::Max(0, [Math]::Ceiling([Math]::Log($quads / (256 * $span), 2))))
    $world = 256 -shl $zoom

    # Tile pixels are sampled at their centers. Clamp at the outer edge of the world.
    $xStart = [Math]::Min($world - 1, [Math]::Max(0, $left * $world - 0.5))
    $xEnd = [Math]::Min($world - 1, [Math]::Max(0, $right * $world - 0.5))
    $yStart = $top * $world - 0.5
    $yEnd = $bottom * $world - 0.5
    # Keep enough neighboring source pixels to detect strips crossing tile edges.
    $repairPadding = 8
    $firstX = [int][Math]::Floor([Math]::Max(0, $xStart - $repairPadding) / 256)
    $lastX = [int][Math]::Floor([Math]::Min($world - 1, [Math]::Ceiling($xEnd) + $repairPadding) / 256)
    $firstY = [int][Math]::Floor([Math]::Max(0, $yStart - $repairPadding) / 256)
    $lastY = [int][Math]::Floor([Math]::Min($world - 1, [Math]::Ceiling($yEnd) + $repairPadding) / 256)
    $stride = 256 * ($lastX - $firstX + 1)
    $mosaic = [single[]]::new($stride * 256 * ($lastY - $firstY + 1))
    $tilePixels = [byte[]]::new(256 * 256 * 3)

    for ($ty = $firstY; $ty -le $lastY; $ty++) {
        for ($tx = $firstX; $tx -le $lastX; $tx++) {
            $url = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/$zoom/$tx/$ty.png"
            Read-TilePixels $url $tilePixels
            $tileOffset = ($ty - $firstY) * 256 * $stride + ($tx - $firstX) * 256
            for ($row = 0; $row -lt 256; $row++) {
                $dest = $tileOffset + $row * $stride
                for ($col = 0; $col -lt 256; $col++) {
                    $src = ($row * 256 + $col) * 3
                    $blue = $tilePixels[$src]
                    $green = $tilePixels[$src + 1]
                    $red = $tilePixels[$src + 2]
                    $mosaic[$dest + $col] = 256.0 * $red + $green + $blue / 256.0 - 32768
                }
            }
        }
    }

    $repairedSourcePixels = [GopherGISElevationStripRepair]::Repair($mosaic, $stride)
    # Sample the selected rectangle. Blend the four neighboring pixels for each Landscape vertex.
    $samples = [double[]]::new($size * $size)
    for ($row = 0; $row -lt $size; $row++) {
        $y = ($yStart - $firstY * 256) + ($yEnd - $yStart) * $row / $quads
        $y0 = [int][Math]::Floor($y)
        $y1 = [int][Math]::Ceiling($y)
        $fy = $y - $y0
        for ($col = 0; $col -lt $size; $col++) {
            $x = [Math]::Min($xEnd, [Math]::Max($xStart,
                $left * $world - 0.5 + ($right - $left) * $world * $col / $quads)) - $firstX * 256
            $x0 = [int][Math]::Floor($x)
            $x1 = [int][Math]::Ceiling($x)
            $fx = $x - $x0
            $nw = $mosaic[$y0 * $stride + $x0]
            $sw = $mosaic[$y1 * $stride + $x0]
            $upper = $nw + ($mosaic[$y0 * $stride + $x1] - $nw) * $fx
            $lower = $sw + ($mosaic[$y1 * $stride + $x1] - $sw) * $fx
            $samples[$row * $size + $col] = $upper + ($lower - $upper) * $fy
        }
    }

    return @{
        source = 'AWS Terrain Tiles'
        samples = $samples
        terrariumZoom = $zoom
        repairedSourcePixels = $repairedSourcePixels
    }
}

$left = ($west + 180) / 360
$right = ($east + 180) / 360
$top = Get-MercatorY $north
$bottom = Get-MercatorY $south
$size = 505
$quads = $size - 1
try {
    $elevation = Read-3DEPElevation $left $top $right $bottom $size
} catch {
    Write-Verbose "USGS 3DEP unavailable. Using AWS Terrain Tiles. $($_.Exception.Message)"
    $elevation = Read-TerrariumElevation $left $top $right $bottom $size
}

$samples = $elevation.samples
$min = [double]::PositiveInfinity
$max = [double]::NegativeInfinity
foreach ($height in $samples) {
    $min = [Math]::Min($min, [double]$height)
    $max = [Math]::Max($max, [double]$height)
}

# Unreal treats 32768 as zero height, with 128 codes per unit of Z scale.
$zScale = 100.0
$zOffsetCm = $min * 100
$pixels = [uint16[]]::new($samples.Length)
if ($max -gt $min) {
    $metersPerCode = ($max - $min) / 65535
    $zScale = 128 * 100 * $metersPerCode
    $zOffsetCm = ($min + 32768 * $metersPerCode) * 100
    for ($i = 0; $i -lt $samples.Length; $i++) {
        $pixels[$i] = [Math]::Round(([double]$samples[$i] - $min) / $metersPerCode)
    }
} else {
    for ($i = 0; $i -lt $pixels.Length; $i++) {
        $pixels[$i] = 32768
    }
}

$png = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output))
if ([IO.Path]::GetExtension($png) -ine '.png') {
    throw 'Output must end in .png.'
}
$json = [IO.Path]::ChangeExtension($png, '.json')
$metadata = [ordered]@{
    boundsDegrees = [ordered]@{ north = $north; west = $west; south = $south; east = $east }
    projection = 'EPSG:3857'
    normalizedMercator = [ordered]@{ left = $left; top = $top; right = $right; bottom = $bottom }
    elevationSource = $elevation.source
    terrariumZoom = $elevation.terrariumZoom
    repairedSourcePixels = $elevation.repairedSourcePixels
    samplesPerAxis = $size
    minElevationMeters = $min
    maxElevationMeters = $max
    landscape = [ordered]@{
        eastWestScale = $WidthMiles * 160934.4 / $quads
        northSouthScale = $HeightMiles * 160934.4 / $quads
        zScale = $zScale
        actorZCm = $zOffsetCm
    }
}

$image = [Windows.Media.Imaging.BitmapSource]::Create(
    $size, $size, 96, 96, [Windows.Media.PixelFormats]::Gray16, $null, $pixels, $size * 2)
$encoder = [Windows.Media.Imaging.PngBitmapEncoder]::new()
$encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($image))
$stream = [IO.File]::Create($png)
try {
    $encoder.Save($stream)
} finally {
    $stream.Dispose()
}
$metadata | ConvertTo-Json | Set-Content -LiteralPath $json -Encoding UTF8
Write-Output $png, $json
