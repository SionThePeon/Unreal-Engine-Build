[CmdletBinding()]
param(
    [Parameter(Mandatory)][double]$Latitude,
    [Parameter(Mandatory)][double]$Longitude,
    [Parameter(Mandatory)][double]$WidthMiles,
    [Parameter(Mandatory)][double]$HeightMiles,
    [Parameter(Mandatory)][string]$Output
)

# Use the same exporter as the editor panel for manual imports.
$exporter = "$PSScriptRoot/../GopherGIS/Plugins/GopherGIS_Plugin/Resources/Export-TerrariumLandscape.ps1"
& $exporter @PSBoundParameters
