#include "GopherGISImagery.h"

#define LOCTEXT_NAMESPACE "GopherGISImagery"

namespace
{
	constexpr int32 MaxDimension = 4096;
	constexpr int32 TileSize = 256;

	FVector2D ProjectToWorldPixels(double Lat, double Lon, const FVector2D& WorldSize)
	{
		const double Radians = FMath::DegreesToRadians(Lat);
		return FVector2D(
			(Lon + 180.0) / 360.0 * WorldSize.X,
			(0.5 - FMath::Loge(FMath::Tan(UE_DOUBLE_PI / 4.0 + Radians / 2.0)) / (2.0 * UE_DOUBLE_PI))
				* WorldSize.Y);
	}

	// The bridge chooses zoom from the size of the requested box. Half-sized boxes
	// request one more zoom level without refetching buildings or changing their scale.
	bool FetchSharperImagery(FGopherGISLibrary& Library, const FVector4d& Bounds, int32 Zoom, TArray<FGopherGISTile>& Tiles)
	{
		if (Zoom <= 0 || Zoom > 23)
			return false;
		const double Axis = double(TileSize) * (1 << Zoom);
		const FVector2D Size(Axis, Axis);
		const FVector2D NW = ProjectToWorldPixels(Bounds.X, Bounds.Y, Size);
		const FVector2D SE = ProjectToWorldPixels(Bounds.Z, Bounds.W, Size);
		if (SE.X <= NW.X || SE.Y <= NW.Y || FMath::CeilToDouble(SE.X) - FMath::FloorToDouble(NW.X) > MaxDimension
			|| FMath::CeilToDouble(SE.Y) - FMath::FloorToDouble(NW.Y) > MaxDimension)
			return false;

		const double Lat[] = {Bounds.X, (Bounds.X + Bounds.Z) * 0.5, Bounds.Z};
		const double Lon[] = {Bounds.Y, (Bounds.Y + Bounds.W) * 0.5, Bounds.W};
		TMap<FIntPoint, FGopherGISTile> Grid;
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 Col = 0; Col < 2; ++Col)
			{
				TArray<FGopherGISTile> Part;
				FString Error;
				if (!Library.FetchTiles(Lat[Row], Lon[Col], Lat[Row + 1], Lon[Col + 1], Part, Error))
					return false;
				for (FGopherGISTile& Tile : Part)
				{
					if (Tile.Zoom == Zoom && Tile.Width == TileSize && Tile.Height == TileSize && Tile.Pixels.Num() == TileSize * TileSize * 4)
						Grid.Add(FIntPoint(Tile.X, Tile.Y), MoveTemp(Tile));
				}
			}
		}

		// The caller discards the entire result on a missing tile.
		for (int32 Y = FMath::FloorToInt(NW.Y / TileSize); Y < FMath::CeilToInt(SE.Y / TileSize); ++Y)
		{
			for (int32 X = FMath::FloorToInt(NW.X / TileSize); X < FMath::CeilToInt(SE.X / TileSize); ++X)
			{
				FGopherGISTile* Tile = Grid.Find(FIntPoint(X, Y));
				if (!Tile)
					return false;
				Tiles.Add(MoveTemp(*Tile));
			}
		}
		return true;
	}

	bool StitchTiles(const TArray<FGopherGISTile>& Tiles, const FVector4d& Bounds,
		FGopherTerrainImage& Image, FVector2D& OutCropOrigin, FVector2D& OutWorldSize, FText& OutError)
	{
		const FGopherGISTile* ImageTile = Tiles.FindByPredicate([](const FGopherGISTile& Tile)
		{
			return !Tile.Pixels.IsEmpty();
		});
		if (!ImageTile)
		{
			OutError = LOCTEXT("NoPreviewPixels", "No tile images were available for the preview.");
			return false;
		}

		constexpr int32 BytesPerPixel = 4;
		const int32 TileWidth = ImageTile->Width;
		const int32 TileHeight = ImageTile->Height;
		if (TileWidth <= 0 || TileHeight <= 0 ||
			TileWidth > MaxDimension || TileHeight > MaxDimension)
		{
			OutError = LOCTEXT("InvalidPreviewTileSize", "The preview received an unsupported tile size.");
			return false;
		}

		const int32 TileRowBytes = TileWidth * BytesPerPixel;
		FIntPoint MinTile(ImageTile->X, ImageTile->Y);
		FIntPoint MaxTile = MinTile;
		for (const FGopherGISTile& Tile : Tiles)
		{
			if (Tile.Zoom != ImageTile->Zoom || (!Tile.Pixels.IsEmpty() &&
				(Tile.Width != TileWidth || Tile.Height != TileHeight || Tile.Pixels.Num() != TileRowBytes * TileHeight)))
			{
				OutError = LOCTEXT("IncompatiblePreviewTiles", "The preview requires tiles of the same size and zoom.");
				return false;
			}
			MinTile.X = FMath::Min(MinTile.X, Tile.X);
			MinTile.Y = FMath::Min(MinTile.Y, Tile.Y);
			MaxTile.X = FMath::Max(MaxTile.X, Tile.X);
			MaxTile.Y = FMath::Max(MaxTile.Y, Tile.Y);
		}

		const double TilesPerAxis = FMath::Pow(2.0, ImageTile->Zoom);
		const FVector2D WorldSize(TilesPerAxis * TileWidth, TilesPerAxis * TileHeight);
		const FVector2D TopLeft = ProjectToWorldPixels(Bounds.X, Bounds.Y, WorldSize);
		const FVector2D BottomRight = ProjectToWorldPixels(Bounds.Z, Bounds.W, WorldSize);
		const int64 Left = FMath::Max(FMath::FloorToInt64(TopLeft.X), int64(MinTile.X) * TileWidth);
		const int64 Top = FMath::Max(FMath::FloorToInt64(TopLeft.Y), int64(MinTile.Y) * TileHeight);
		const int64 Right = FMath::Min(FMath::CeilToInt64(BottomRight.X), (int64(MaxTile.X) + 1) * TileWidth);
		const int64 Bottom = FMath::Min(FMath::CeilToInt64(BottomRight.Y), (int64(MaxTile.Y) + 1) * TileHeight);
		const int64 Width = Right - Left;
		const int64 Height = Bottom - Top;
		if (Width <= 0 || Height <= 0)
		{
			OutError = LOCTEXT("PreviewOutsideTiles", "The selected area does not overlap any returned tiles.");
			return false;
		}
		if (Width > MaxDimension || Height > MaxDimension)
		{
			OutError = LOCTEXT("PreviewTooLarge", "The tile image exceeds the 4096-pixel preview limit. Try a smaller area.");
			return false;
		}

		Image.Size = FIntPoint(int32(Width), int32(Height));
		const FVector2D CropOrigin(Left, Top);
		const FVector2D CropSize(Width, Height);
		Image.UVs = FBox2D((TopLeft - CropOrigin) / CropSize, (BottomRight - CropOrigin) / CropSize);
		OutCropOrigin = CropOrigin;
		OutWorldSize = WorldSize;
		const int32 ImageRowBytes = Image.Size.X * BytesPerPixel;
		Image.Pixels.SetNumZeroed(ImageRowBytes * Image.Size.Y);
		for (const FGopherGISTile& Tile : Tiles)
		{
			if (Tile.Pixels.IsEmpty())
			{
				continue;
			}

			const int64 TileLeft = int64(Tile.X) * TileWidth;
			const int64 TileTop = int64(Tile.Y) * TileHeight;
			const int64 CopyLeft = FMath::Max(Left, TileLeft);
			const int64 CopyRight = FMath::Min(Right, TileLeft + TileWidth);
			if (CopyLeft >= CopyRight)
			{
				continue;
			}

			const int32 RowBytes = int32(CopyRight - CopyLeft) * BytesPerPixel;
			const int64 CopyBottom = FMath::Min(Bottom, TileTop + TileHeight);
			for (int64 Row = FMath::Max(Top, TileTop); Row < CopyBottom; ++Row)
			{
				const int64 DestinationOffset = (Row - Top) * ImageRowBytes + (CopyLeft - Left) * BytesPerPixel;
				const int64 SourceOffset = (Row - TileTop) * TileRowBytes + (CopyLeft - TileLeft) * BytesPerPixel;
				FMemory::Memcpy(Image.Pixels.GetData() + DestinationOffset,
					Tile.Pixels.GetData() + SourceOffset, RowBytes);
			}
		}
		return true;
	}

	// Draws a 2-pixel-wide line into an RGBA image, clipped to its edges.
	void DrawLine(TArray<uint8>& Pixels, const FIntPoint& Size, const FVector2D& From, const FVector2D& To, const FColor& Color)
	{
		const FVector2D Delta = To - From;
		const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FMath::Max(FMath::Abs(Delta.X), FMath::Abs(Delta.Y))), 1, 8192);
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const FVector2D Point = From + Delta * (double(Step) / Steps);
			const int32 X0 = FMath::FloorToInt32(Point.X);
			const int32 Y0 = FMath::FloorToInt32(Point.Y);
			for (int32 Y = Y0; Y <= Y0 + 1; ++Y)
			{
				for (int32 X = X0; X <= X0 + 1; ++X)
				{
					if (X < 0 || Y < 0 || X >= Size.X || Y >= Size.Y)
					{
						continue;
					}
					uint8* Pixel = Pixels.GetData() + (int64(Y) * Size.X + X) * 4;
					Pixel[0] = Color.R;
					Pixel[1] = Color.G;
					Pixel[2] = Color.B;
					Pixel[3] = 255;
				}
			}
		}
	}

	// Outlines every building on the stitched preview. The OpenStreetMap mesh builds each wall
	// from two triangles; the one with two vertices at ground level gives the footprint edge.
	void DrawBuildingFootprints(const FGopherGISBuildingMesh& Buildings, const FVector2D& WorldSize,
		const FVector2D& CropOrigin, const FIntPoint& Size, TArray<uint8>& Pixels)
	{
		const FColor Outline(255, 210, 0);
		for (int32 Index = 0; Index + 2 < Buildings.Indices.Num(); Index += 3)
		{
			FVector2D Ground[3];
			int32 GroundCount = 0;
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector3f& Vertex = Buildings.LatLonHeight[Buildings.Indices[Index + Corner]];
				if (FMath::Abs(Vertex.Z) <= KINDA_SMALL_NUMBER)
				{
					Ground[GroundCount++] = ProjectToWorldPixels(Vertex.X, Vertex.Y, WorldSize) - CropOrigin;
				}
			}
			if (GroundCount == 2)
			{
				DrawLine(Pixels, Size, Ground[0], Ground[1], Outline);
			}
		}
	}

	FString DescribeBuildings(const FGopherGISBuildingMesh& Buildings)
	{
		if (Buildings.IsEmpty())
		{
			return LOCTEXT("NoBuildings",
				"Buildings: none returned. OpenStreetMap refuses very large or dense areas, so try a smaller area.").ToString();
		}
		return FString::Printf(TEXT("Buildings: %d triangles, %d vertices, tallest %.1f m (OpenStreetMap, outlined in yellow)"),
			Buildings.NumTriangles(), Buildings.LatLonHeight.Num(), Buildings.MaxHeightMeters);
	}
}

FGopherGISPreview FGopherGISImagery::FetchPreview(FGopherGISLibrary& Library, const FVector4d& Bounds, bool bBuildings)
{
	FGopherGISFetchRequest Request;
	Request.TopLeftLat = Bounds.X;
	Request.TopLeftLon = Bounds.Y;
	Request.BotRightLat = Bounds.Z;
	Request.BotRightLon = Bounds.W;
	Request.bBuildings = bBuildings;

	FGopherGISFetchResult Data;
	FString Error;
	if (!Library.Fetch(Request, Data, Error))
	{
		FGopherGISPreview Preview;
		Preview.Message = TEXT("Error: ") + Error;
		return Preview;
	}

	return ComposePreview(MoveTemp(Data), Bounds, bBuildings);
}

FGopherGISPreview FGopherGISImagery::ComposePreview(FGopherGISFetchResult&& Data, const FVector4d& Bounds, bool bBuildings)
{
	FGopherGISPreview Preview;
	FVector2D Origin, WorldSize;
	FText StitchError;
	auto& Image = Preview.Image;
	if (!StitchTiles(Data.Tiles, Bounds, Image, Origin, WorldSize, StitchError))
	{
		Preview.Message = StitchError.ToString();
		return Preview;
	}
	Preview.Zoom = Data.Tiles[0].Zoom;
	Preview.Message = FString::Printf(TEXT("%d tiles at zoom %d, %d x %d pixels"),
		Data.Tiles.Num(), Preview.Zoom, Image.Size.X, Image.Size.Y);
	if (bBuildings)
	{
		Preview.Buildings = MoveTemp(Data.Buildings);
		Preview.Message = DescribeBuildings(Preview.Buildings) + TEXT("\n") + Preview.Message;
		if (!Preview.Buildings.IsEmpty())
		{
			Preview.Overlay = Image.Pixels;
			DrawBuildingFootprints(Preview.Buildings, WorldSize, Origin, Image.Size, Preview.Overlay);
		}
	}
	return Preview;
}

FGopherTerrainImage FGopherGISImagery::FetchDetail(FGopherGISLibrary& Library, const FVector4d& Bounds, int32 Zoom)
{
	TArray<FGopherGISTile> Tiles;
	FGopherTerrainImage Image;
	FVector2D Origin, WorldSize;
	FText Error;
	if (FetchSharperImagery(Library, Bounds, Zoom, Tiles) &&
		StitchTiles(Tiles, Bounds, Image, Origin, WorldSize, Error))
		return Image;
	return {};
}

#undef LOCTEXT_NAMESPACE
