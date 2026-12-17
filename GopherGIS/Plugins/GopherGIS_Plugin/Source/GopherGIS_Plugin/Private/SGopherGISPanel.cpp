#include "SGopherGISPanel.h"

#include "GopherGISLibrary.h"
#include "GopherGISBuildingBuilder.h"
#include "GopherGISTerrainBuilder.h"

#include "Editor.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"
#include "Async/Async.h"
#include "Async/InheritedContext.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SGopherGISPanel"

namespace
{
	constexpr double MaxAreaSideMiles = 2.0;

	FString DescribeTiles(const TArray<FGopherGISTile>& Tiles, const FVector4d& Bounds, double Elapsed)
	{
		int32 Downloaded = 0;
		FString Lines;
		for (const FGopherGISTile& Tile : Tiles)
		{
			const int32 PixelCount = Tile.Pixels.Num() / 4;
			if (PixelCount == 0)
			{
				Lines += FString::Printf(TEXT("Tile %d, %d  zoom %d  (no image)\n"), Tile.X, Tile.Y, Tile.Zoom);
				continue;
			}

			uint64 Red = 0, Green = 0, Blue = 0;
			for (int32 Pixel = 0; Pixel < PixelCount; ++Pixel)
			{
				Red += Tile.Pixels[Pixel * 4];
				Green += Tile.Pixels[Pixel * 4 + 1];
				Blue += Tile.Pixels[Pixel * 4 + 2];
			}
			++Downloaded;
			Lines += FString::Printf(TEXT("Tile %d, %d  zoom %d  %dx%d  avg color (%d, %d, %d)\n"),
				Tile.X, Tile.Y, Tile.Zoom, Tile.Width, Tile.Height,
				int32(Red / PixelCount), int32(Green / PixelCount), int32(Blue / PixelCount));
		}
		return FString::Printf(TEXT("Area: %.6f, %.6f  to  %.6f, %.6f\nFetched %d tile(s), %d with images, in %.1f s\n\n%s"),
			Bounds.X, Bounds.Y, Bounds.Z, Bounds.W, Tiles.Num(), Downloaded, Elapsed, *Lines);
	}

	FVector2D ProjectToWorldPixels(double Lat, double Lon, const FVector2D& WorldSize)
	{
		const double Radians = FMath::DegreesToRadians(Lat);
		return FVector2D(
			(Lon + 180.0) / 360.0 * WorldSize.X,
			(0.5 - FMath::Loge(FMath::Tan(UE_DOUBLE_PI / 4.0 + Radians / 2.0)) / (2.0 * UE_DOUBLE_PI))
				* WorldSize.Y);
	}

	bool StitchTiles(const TArray<FGopherGISTile>& Tiles, double North, double West, double South, double East,
		FIntPoint& OutSize,
		TArray<uint8>& OutPixels, FBox2D& OutUVs, FVector2D& OutCropOrigin, FVector2D& OutWorldSize, FText& OutError)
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
		constexpr int32 MaxPreviewDimension = 4096;
		const int32 TileWidth = ImageTile->Width;
		const int32 TileHeight = ImageTile->Height;
		if (TileWidth <= 0 || TileHeight <= 0 ||
			TileWidth > MaxPreviewDimension || TileHeight > MaxPreviewDimension)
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
		const FVector2D TopLeft = ProjectToWorldPixels(North, West, WorldSize);
		const FVector2D BottomRight = ProjectToWorldPixels(South, East, WorldSize);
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
		if (Width > MaxPreviewDimension || Height > MaxPreviewDimension)
		{
			OutError = LOCTEXT("PreviewTooLarge", "The tile image exceeds the 4096-pixel preview limit. Try a smaller area.");
			return false;
		}

		OutSize = FIntPoint(int32(Width), int32(Height));
		const FVector2D CropOrigin(Left, Top);
		const FVector2D CropSize(Width, Height);
		OutUVs = FBox2D((TopLeft - CropOrigin) / CropSize, (BottomRight - CropOrigin) / CropSize);
		OutCropOrigin = CropOrigin;
		OutWorldSize = WorldSize;
		const int32 ImageRowBytes = OutSize.X * BytesPerPixel;
		OutPixels.SetNumZeroed(ImageRowBytes * OutSize.Y);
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
				FMemory::Memcpy(OutPixels.GetData() + DestinationOffset,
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
	int32 DrawBuildingFootprints(const FGopherGISBuildingMesh& Buildings, const FVector2D& WorldSize,
		const FVector2D& CropOrigin, const FIntPoint& Size, TArray<uint8>& Pixels)
	{
		const FColor Outline(255, 210, 0);
		int32 Edges = 0;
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
				++Edges;
			}
		}
		return Edges;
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

void SGopherGISPanel::Construct(const FArguments& InArgs)
{
	Library = InArgs._Library;
	PreviewBrush.DrawAs = ESlateBrushDrawType::Image;

	// Keep the three text inputs consistent and leave their values available for future previews.
	auto MakeField = [](const FText& Label, const FText& Hint, TSharedPtr<SEditableTextBox>& TextBox)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock).Text(Label)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(TextBox, SEditableTextBox).HintText(Hint)
			];
	};

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.Padding(FMargin(20.0f, 16.0f))
			[
				SNew(STextBlock)
				.Text(LOCTEXT("PanelHeading", "GopherGIS"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(20.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 24.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(220.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 24.0f)
					[
						MakeField(LOCTEXT("CoordinateLabel", "Coordinate"),
							LOCTEXT("CoordinateHint", "Latitude, longitude"), CoordinateTextBox)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 24.0f)
					[
						MakeField(LOCTEXT("WidthLabel", "Width (miles)"),
							LOCTEXT("WidthHint", "Maximum 2 miles"), WidthTextBox)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeField(LOCTEXT("HeightLabel", "Height (miles)"),
							LOCTEXT("HeightHint", "Maximum 2 miles"), HeightTextBox)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 16.0f, 0.0f, 0.0f)
					[
						// Preview also fetches OpenStreetMap buildings and outlines them on the image.
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bIncludeBuildings ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bIncludeBuildings = State == ECheckBoxState::Checked; })
						.IsEnabled_Lambda([this]() { return !bIsFetching && !bIsGenerating; })
						.ToolTipText(LOCTEXT("BuildingsTooltip",
							"Also fetch building footprints and heights from OpenStreetMap through GopherGIS. Works best for areas under about 1 square mile."))
						[
							SNew(STextBlock).Text(LOCTEXT("BuildingsLabel", "Include buildings (OpenStreetMap)"))
						]
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(0.0f, 24.0f, 0.0f, 0.0f)
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Bottom)
					[
						SNew(SButton)
						.ContentPadding(FMargin(24.0f, 8.0f))
						.Text_Lambda([this]()
						{
							if (bIsFetching)
							{
								return LOCTEXT("FetchingButton", "Fetching...");
							}
							return LOCTEXT("PreviewButton", "Preview");
						})
						.IsEnabled_Lambda([this]() { return !bIsFetching && !bIsGenerating; }) //Blocks if currently generating.
						// Fetches the area's GopherGIS data through the GopherGIS bridge library.
						.OnClicked(this, &SGopherGISPanel::OnPreviewClicked)
					]
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(0.0f,12.0f,0.0f,0.0f)
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Bottom)
					[
						SNew(SButton)
						.ContentPadding(FMargin(24.0f,8.0f))
						.Text_Lambda([this]()
						{
							if (bIsGenerating)
							{
								return LOCTEXT("GeneratingButton", "Generating...");
							}
							return LOCTEXT("GenerateButton", "Generate");
						})
					.IsEnabled_Lambda([this]() {return !bIsGenerating && !bIsFetching && PreviewTexture.IsValid(); }) //Blocks if currently fetching.
					.OnClicked(this, &SGopherGISPanel::OnGenerateClicked)
					]

				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("PreviewImageLabel", "Preview Image"))
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SNew(SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
					.Padding(0.0f)
					[
						SNew(SScaleBox)
						.Stretch(EStretch::ScaleToFit)
						.StretchDirection(EStretchDirection::Both)
						[
							SAssignNew(PreviewImage, SImage)
							.Image(&PreviewBrush)
							.Visibility(EVisibility::Collapsed)
						]
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 8.0f, 0.0f, 0.0f)
				[
					SNew(SBox)
					.MaxDesiredHeight(120.0f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						.Padding(8.0f)
						[
							SAssignNew(StatusText, STextBlock)
							.Text(LOCTEXT("StatusHint",
								"Enter the center coordinate (latitude, longitude) and the width and height in miles, then click Preview.\n"
								"Each side is capped at 2 miles to retain elevation detail. Latitude must be within -85 to 85 degrees and longitude within -180 to 180 degrees.\n"
								"Generate tries USGS 3DEP for elevation and uses AWS Terrain Tiles when 3DEP data is unavailable.\n"
								"Check Include buildings to also fetch OpenStreetMap buildings; Preview outlines them in yellow."))
							.AutoWrapText(true)
							.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
						]
					]
				]
			]
		]
	];
}

bool SGopherGISPanel::ParseLatLon(const FString& Text, double& OutLat, double& OutLon)
{
	FString LatText;
	FString LonText;
	if (!Text.Split(TEXT(","), &LatText, &LonText))
	{
		return false;
	}
	LatText.TrimStartAndEndInline();
	LonText.TrimStartAndEndInline();
	return LexTryParseString(OutLat, *LatText) && LexTryParseString(OutLon, *LonText)
		&& OutLat >= -85.0 && OutLat <= 85.0      // map tiles stop at about 85 degrees
		&& OutLon >= -180.0 && OutLon <= 180.0;
}

bool SGopherGISPanel::ParseMiles(const FString& Text, double& OutMiles)
{
	return LexTryParseString(OutMiles, *Text.TrimStartAndEnd()) && FMath::IsFinite(OutMiles) && OutMiles > 0.0;
}

void SGopherGISPanel::SetStatus(const FText& Text)
{
	if (StatusText.IsValid())
	{
		StatusText->SetText(Text);
	}
}

bool SGopherGISPanel::UpdatePreviewImage(FIntPoint Size, TArray<uint8> Pixels, TArray<uint8> DisplayPixels)
{
	// The panel shows DisplayPixels (the imagery with overlays) when given. Pixels stays clean:
	// Generate uses it as the terrain texture.
	const TArray<uint8>& Shown = DisplayPixels.Num() == Pixels.Num() && !DisplayPixels.IsEmpty() ? DisplayPixels : Pixels;
	UTexture2D* Texture = nullptr;
	if (!Shown.IsEmpty())
	{
		Texture = UTexture2D::CreateTransient(Size.X, Size.Y, PF_R8G8B8A8, NAME_None,
			TConstArrayView64<uint8>(Shown.GetData(), Shown.Num()));
	}

	PreviewBrush.SetResourceObject(Texture);
	PreviewTexture.Reset(Texture);
	const bool bSuccess = Pixels.IsEmpty() || Texture != nullptr;
	if (Texture)
	{
		PreviewSize = Size;
		PreviewPixels = MoveTemp(Pixels);
		PreviewBrush.SetImageSize(FVector2D(Size.X, Size.Y));
		PreviewImage->SetVisibility(EVisibility::HitTestInvisible);
	}
	else
	{
		PreviewSize = FIntPoint::ZeroValue;
		PreviewPixels.Empty();
		PreviewBrush.SetImageSize(FVector2D::ZeroVector);
		PreviewImage->SetVisibility(EVisibility::Collapsed);
	}
	PreviewImage->SetDesiredSizeOverride(TOptional<FVector2D>(PreviewBrush.GetImageSize()));
	PreviewImage->Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
	return bSuccess;
}

FReply SGopherGISPanel::OnPreviewClicked()
{
	if (bIsFetching || bIsGenerating)
	{
		return FReply::Handled();
	}

	double CenterLat = 0.0, CenterLon = 0.0, WidthMiles = 0.0, HeightMiles = 0.0;
	if (!ParseLatLon(CoordinateTextBox->GetText().ToString(), CenterLat, CenterLon))
	{
		SetStatus(LOCTEXT("BadCoordinate", "Couldn't read the coordinate. Use \"latitude, longitude\", e.g. 44.972490, -93.235428"));
		return FReply::Handled();
	}
	if (!ParseMiles(WidthTextBox->GetText().ToString(), WidthMiles) ||
		!ParseMiles(HeightTextBox->GetText().ToString(), HeightMiles))
	{
		SetStatus(LOCTEXT("BadSize", "Width and height must be positive numbers of miles, e.g. 1.43 and 0.88"));
		return FReply::Handled();
	}

	const bool bWidthClamped = WidthMiles > MaxAreaSideMiles;
	const bool bHeightClamped = HeightMiles > MaxAreaSideMiles;
	const FText ClampedSideText = FText::FromString(FString::Printf(TEXT("%.1f"), MaxAreaSideMiles));
	if (bWidthClamped)
	{
		WidthMiles = MaxAreaSideMiles;
		WidthTextBox->SetText(ClampedSideText);
	}
	if (bHeightClamped)
	{
		HeightMiles = MaxAreaSideMiles;
		HeightTextBox->SetText(ClampedSideText);
	}

	// Coordinate is the center of the area. Turn the width and height (miles) into degrees:
	// about 110.574 km per degree of latitude, and 111.320 km x cos(latitude) per degree of longitude.
	const double KmPerMile = 1.609344;
	const double HalfHeightDeg = (HeightMiles * KmPerMile / 2.0) / 110.574;
	const double HalfWidthDeg = (WidthMiles * KmPerMile / 2.0) / (111.320 * FMath::Cos(FMath::DegreesToRadians(CenterLat)));
	const double TopLeftLat = CenterLat + HalfHeightDeg;   // north
	const double TopLeftLon = CenterLon - HalfWidthDeg;    // west
	const double BotRightLat = CenterLat - HalfHeightDeg;  // south
	const double BotRightLon = CenterLon + HalfWidthDeg;   // east

	if (TopLeftLat > 85.0 || BotRightLat < -85.0 || TopLeftLon < -180.0 || BotRightLon > 180.0)
	{
		SetStatus(LOCTEXT("TooLarge", "That area goes past the edge of the map. Use a smaller width or height."));
		return FReply::Handled();
	}
	if (!Library.IsValid())
	{
		SetStatus(LOCTEXT("NoLibrary", "The GopherGIS library isn't available."));
		return FReply::Handled();
	}

	bIsFetching = true;

	UpdatePreviewImage(FIntPoint::ZeroValue, {});
	PreviewBuildings = FGopherGISBuildingMesh();
	SetStatus(bIncludeBuildings
		? LOCTEXT("FetchingWithBuildings", "Fetching GopherGIS imagery and buildings...")
		: LOCTEXT("Fetching", "Fetching GopherGIS data..."));

	// Downloading blocks, so run it on a background thread and report back on the game thread.
	TWeakPtr<SGopherGISPanel> WeakPanel = StaticCastSharedRef<SGopherGISPanel>(AsShared());
	TSharedPtr<FGopherGISLibrary> Lib = Library;
	const FVector4d ExportArea(CenterLat, CenterLon, WidthMiles, HeightMiles);
	const FVector4d Bounds(TopLeftLat, TopLeftLon, BotRightLat, BotRightLon);
	FGopherGISFetchRequest Request;
	Request.TopLeftLat = TopLeftLat;
	Request.TopLeftLon = TopLeftLon;
	Request.BotRightLat = BotRightLat;
	Request.BotRightLon = BotRightLon;
	Request.bImagery = true;
	Request.bBuildings = bIncludeBuildings;
	UE::FInheritedContextBase Context;
	Context.CaptureInheritedContext();
	Async(EAsyncExecution::Thread, [WeakPanel, Lib, Bounds, Request,
		ExportArea, bAreaClamped = bWidthClamped || bHeightClamped, Context = MoveTemp(Context)]() mutable
	{
		const double StartSeconds = FPlatformTime::Seconds();
		FGopherGISFetchResult Fetched;
		FString Error;
		const bool bOk = Lib->Fetch(Request, Fetched, Error);
		const double Elapsed = FPlatformTime::Seconds() - StartSeconds;

		FString Message;
		FIntPoint PreviewSize = FIntPoint::ZeroValue;
		TArray<uint8> PreviewPixels;
		TArray<uint8> DisplayPixels;
		FBox2D UVs(ForceInit);
		if (bOk)
		{
			FText PreviewError;
			FVector2D CropOrigin = FVector2D::ZeroVector;
			FVector2D WorldSize = FVector2D::ZeroVector;
			const bool bHasPreview = StitchTiles(Fetched.Tiles, Bounds.X, Bounds.Y, Bounds.Z, Bounds.W,
				PreviewSize, PreviewPixels, UVs, CropOrigin, WorldSize, PreviewError);
			Message = DescribeTiles(Fetched.Tiles, Bounds, Elapsed);
			if (!bHasPreview)
			{
				Message = PreviewError.ToString() + TEXT("\n") + Message;
			}
			if (Request.bBuildings)
			{
				// Outline the buildings on a copy, so Generate still drapes the clean imagery.
				if (bHasPreview && !Fetched.Buildings.IsEmpty())
				{
					DisplayPixels = PreviewPixels;
					DrawBuildingFootprints(Fetched.Buildings, WorldSize, CropOrigin, PreviewSize, DisplayPixels);
				}
				Message = DescribeBuildings(Fetched.Buildings) + TEXT("\n") + Message;
			}
		}
		else
		{
			Message = FString::Printf(TEXT("Error: %s"), *Error);
		}
		if (bAreaClamped)
		{
			Message = LOCTEXT("AreaClamped", "Width and height are limited to 2 miles each.").ToString()
				+ TEXT("\n") + Message;
		}

		AsyncTask(ENamedThreads::GameThread,
			[WeakPanel, Message = MoveTemp(Message), PreviewSize, PreviewPixels = MoveTemp(PreviewPixels),
				DisplayPixels = MoveTemp(DisplayPixels), Buildings = MoveTemp(Fetched.Buildings),
				UVs, Bounds, ExportArea,
				Context = MoveTemp(Context)]() mutable
		{
			// Resource creation queues render work that needs the game thread's inherited context.
			const UE::FInheritedContextScope Scope = Context.RestoreInheritedContext();
			if (TSharedPtr<SGopherGISPanel> Panel = WeakPanel.Pin())
			{
				Panel->bIsFetching = false;
				Panel->PreviewBoundsDegrees = Bounds;
				Panel->PreviewExportArea = ExportArea;
				Panel->PreviewUVs = UVs;
				Panel->PreviewBuildings = MoveTemp(Buildings);
				if (!Panel->UpdatePreviewImage(PreviewSize, MoveTemp(PreviewPixels), MoveTemp(DisplayPixels)))
				{
					Message = LOCTEXT("PreviewTextureFailed", "Could not create the preview texture.").ToString()
						+ TEXT("\n") + Message;
				}
				Panel->SetStatus(FText::FromString(Message));
			}
		});
	});

	return FReply::Handled();
}

FReply SGopherGISPanel::OnGenerateClicked()
{
	if (bIsGenerating || bIsFetching)
	{
		return FReply::Handled();
	}

	if (!PreviewTexture.IsValid())
	{
		SetStatus(LOCTEXT("GenerateNeedsPreview", "Click Preview first, then Generate."));
		return FReply::Handled();
	}

	UWorld* World = nullptr;
	if (GEditor)
	{
		World = GEditor->GetEditorWorldContext().World();
	}
	if (!World)
	{
		SetStatus(LOCTEXT("NoWorldForTerrain", "Open a level before generating terrain."));
		return FReply::Handled();
	}

#if PLATFORM_WINDOWS
	StartTerrainExport(*World);
#else
	SetStatus(LOCTEXT("TerrainWindowsOnly", "Automatic terrain generation is available on Windows."));
#endif
	return FReply::Handled();
}

// The exporter uses Windows PowerShell and Windows image APIs.
#if PLATFORM_WINDOWS
void SGopherGISPanel::StartTerrainExport(UWorld& World)
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("GopherGIS_Plugin"));
	FString Script;
	if (Plugin.IsValid())
	{
		Script = FPaths::ConvertRelativePathToFull(
			Plugin->GetBaseDir() / TEXT("Resources/Export-TerrariumLandscape.ps1"));
	}
	const FString PowerShell = FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot"))
		/ TEXT("System32/WindowsPowerShell/v1.0/powershell.exe");
	if (!FPaths::FileExists(Script) || !FPaths::FileExists(PowerShell))
	{
		SetStatus(LOCTEXT("MissingExporter", "Automatic terrain generation requires Windows PowerShell and the GopherGIS elevation exporter."));
		return;
	}

	const FString OutputDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("GopherGIS"));
	if (!IFileManager::Get().MakeDirectory(*OutputDir, true))
	{
		SetStatus(LOCTEXT("NoExportDirectory", "Could not create the GopherGIS heightmap folder."));
		return;
	}
	const FString Heightmap = OutputDir / (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".png"));
	const FString Arguments = FString::Printf(TEXT("-NoProfile -NonInteractive -File \"%s\" ")
		TEXT("-Latitude %.17g -Longitude %.17g -WidthMiles %.17g -HeightMiles %.17g -Output \"%s\""),
		*Script, PreviewExportArea.X, PreviewExportArea.Y, PreviewExportArea.Z, PreviewExportArea.W, *Heightmap);
	const TWeakPtr<SGopherGISPanel> WeakPanel = StaticCastSharedRef<SGopherGISPanel>(AsShared());
	const TWeakObjectPtr<UWorld> WeakWorld(&World);

	bIsGenerating = true;
	SetStatus(LOCTEXT("FetchingElevation", "Downloading elevation and generating terrain…"));
	// The worker waits on PowerShell. Landscape creation returns to the game thread with its render context.
	UE::FInheritedContextBase Context;
	Context.CaptureInheritedContext();
	Async(EAsyncExecution::ThreadPool, [WeakPanel, WeakWorld, PowerShell, Arguments, Heightmap,
		Context = MoveTemp(Context)]() mutable
	{
		int32 ExitCode = INDEX_NONE;
		FString Error;
		const bool bExported = FPlatformProcess::ExecProcess(*PowerShell, *Arguments, &ExitCode,
			nullptr, &Error, nullptr, true) && ExitCode == 0;
		AsyncTask(ENamedThreads::GameThread, [WeakPanel, WeakWorld, Heightmap, bExported,
			Error = MoveTemp(Error), Context = MoveTemp(Context)]() mutable
		{
			const UE::FInheritedContextScope Scope = Context.RestoreInheritedContext();
			if (const TSharedPtr<SGopherGISPanel> Panel = WeakPanel.Pin())
			{
				Panel->FinishTerrainExport(WeakWorld.Get(), Heightmap, bExported, Error);
			}
			// The panel can close while the export runs. Clean up even if it has closed.
			IFileManager::Get().Delete(*Heightmap, false, false, true);
			IFileManager::Get().Delete(*FPaths::ChangeExtension(Heightmap, TEXT("json")), false, false, true);
		});
	});
}

void SGopherGISPanel::FinishTerrainExport(UWorld* World, const FString& Heightmap, bool bExported, const FString& Error)
{
	bIsGenerating = false;
	if (!bExported)
	{
		SetStatus(FText::Format(LOCTEXT("ExportFailed", "Could not generate the heightmap. {0}"),
			FText::FromString(Error.TrimStartAndEnd().Left(500))));
		return;
	}
	if (!World || !GEditor || GEditor->GetEditorWorldContext().World() != World)
	{
		SetStatus(LOCTEXT("WorldChanged", "The level changed during generation. Click Generate again."));
		return;
	}
	ApplyHeightmap(*World, Heightmap);
}

void SGopherGISPanel::ApplyHeightmap(UWorld& World, const FString& Heightmap)
{
	FGopherGISTerrainRequest Request;
	Request.HeightmapPath = Heightmap;
	Request.BoundsDegrees = PreviewBoundsDegrees;
	Request.ImageryUVs = PreviewUVs;
	Request.ImagerySize = PreviewSize;
	Request.ImageryRGBA = PreviewPixels;

	// A single editor transaction groups generation into one Undo action.
	FScopedTransaction Transaction(LOCTEXT("GenerateTransaction", "Generate GopherGIS Terrain"));
	const FGopherGISTerrainResult Result = FGopherGISTerrainBuilder::Build(&World, Request);
	if (!Result.bSuccess)
	{
		Transaction.Cancel();
	}
	else if (!Result.SpawnedActors.IsEmpty())
	{
		GEditor->SelectNone(false, true, false);
		GEditor->SelectActor(Result.SpawnedActors[0], true, true);
		GEditor->MoveViewportCamerasToActor(Result.SpawnedActors, GCurrentLevelEditingViewportClient != nullptr);
	}

	// Hand the previewed buildings to the building builder, placed relative to the new Landscape.
	FText Message = Result.Message;
	if (Result.bSuccess && bIncludeBuildings && !PreviewBuildings.IsEmpty() && !Result.SpawnedActors.IsEmpty() && Result.SpawnedActors[0])
	{
		AActor* Terrain = Result.SpawnedActors[0];
		FGopherGISBuildingRequest BuildingRequest;
		BuildingRequest.Buildings = &PreviewBuildings;
		BuildingRequest.BoundsDegrees = PreviewBoundsDegrees;
		BuildingRequest.WidthMiles = PreviewExportArea.Z;
		BuildingRequest.HeightMiles = PreviewExportArea.W;
		BuildingRequest.Terrain = Terrain;
		BuildingRequest.TerrainCenter = Terrain->GetComponentsBoundingBox(true).GetCenter();
		BuildingRequest.TerrainRotation = Terrain->GetActorRotation();
		const FGopherGISBuildingResult BuildingResult = FGopherGISBuildingBuilder::Build(&World, BuildingRequest);
		Message = FText::Format(LOCTEXT("TerrainAndBuildings", "{0}\n{1}"), Result.Message, BuildingResult.Message);
	}
	SetStatus(Message);
}
#endif

#undef LOCTEXT_NAMESPACE
