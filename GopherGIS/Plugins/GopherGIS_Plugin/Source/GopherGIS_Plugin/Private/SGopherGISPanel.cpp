#include "SGopherGISPanel.h"

#include "GopherGISLibrary.h"
#include "GopherGISTerrainBuilder.h"

#include "Editor.h"
#include "ScopedTransaction.h"
#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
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
		TArray<uint8>& OutPixels, FText& OutError)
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
						MakeField(LOCTEXT("WidthLabel", "Width"),
							LOCTEXT("WidthHint", "Enter area width"), WidthTextBox)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeField(LOCTEXT("HeightLabel", "Height"),
							LOCTEXT("HeightHint", "Enter area height"), HeightTextBox)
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
							return bIsFetching ? LOCTEXT("FetchingButton", "Fetching...") : LOCTEXT("PreviewButton", "Preview");
						})
						.IsEnabled_Lambda([this]() { return !bIsFetching && !bIsGenerating; }) //Blocks if currently generating.
						// Fetches the area's GopherGIS data through the shared gophergis_bridge library.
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
						return bIsGenerating ? LOCTEXT("GeneratingButton","Generating...") : LOCTEXT("GenerateButton","Generate");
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
							.Text(LOCTEXT("StatusHint", "Enter the center coordinate (latitude, longitude) and the width and height in miles, then click Preview.\nLatitude must be within -85 to 85 degrees and longitude within -180 to 180 degrees. Width and height must each be greater than 0 miles and keep the area within those bounds."))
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
	return LexTryParseString(OutMiles, *Text.TrimStartAndEnd()) && OutMiles > 0.0;
}

void SGopherGISPanel::SetStatus(const FText& Text)
{
	if (StatusText.IsValid())
	{
		StatusText->SetText(Text);
	}
}

bool SGopherGISPanel::UpdatePreviewImage(FIntPoint Size, const TArray<uint8>& Pixels)
{
	UTexture2D* Texture = nullptr;
	if (!Pixels.IsEmpty())
	{
		Texture = UTexture2D::CreateTransient(Size.X, Size.Y, PF_R8G8B8A8, NAME_None,
			TConstArrayView64<uint8>(Pixels.GetData(), Pixels.Num()));
	}

	PreviewBrush.SetResourceObject(Texture);
	PreviewBrush.SetImageSize(Texture ? FVector2D(Size.X, Size.Y) : FVector2D::ZeroVector);
	PreviewTexture.Reset(Texture);
	PreviewImage->SetDesiredSizeOverride(TOptional<FVector2D>(PreviewBrush.GetImageSize()));
	PreviewImage->SetVisibility(Texture ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	PreviewImage->Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
	return Pixels.IsEmpty() || Texture != nullptr;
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

	PreviewWidthMiles = WidthMiles;
	PreviewHeightMiles = HeightMiles;

	UpdatePreviewImage(FIntPoint::ZeroValue, {});
	SetStatus(LOCTEXT("Fetching", "Fetching GopherGIS data..."));

	// Downloading blocks, so run it on a background thread and report back on the game thread.
	TWeakPtr<SGopherGISPanel> WeakPanel = StaticCastSharedRef<SGopherGISPanel>(AsShared());
	TSharedPtr<FGopherGISLibrary> Lib = Library;
	Async(EAsyncExecution::Thread, [WeakPanel, Lib, TopLeftLat, TopLeftLon, BotRightLat, BotRightLon]()
	{
		const double StartSeconds = FPlatformTime::Seconds();
		TArray<FGopherGISTile> Tiles;
		FString Error;
		const bool bOk = Lib->FetchTiles(TopLeftLat, TopLeftLon, BotRightLat, BotRightLon, Tiles, Error);
		const double Elapsed = FPlatformTime::Seconds() - StartSeconds;

		FString Message;
		FIntPoint PreviewSize = FIntPoint::ZeroValue;
		TArray<uint8> PreviewPixels;
		if (bOk)
		{
			FText PreviewError;
			const bool bHasPreview = StitchTiles(Tiles, TopLeftLat, TopLeftLon, BotRightLat, BotRightLon,
				PreviewSize, PreviewPixels, PreviewError);
			int32 Downloaded = 0;
			FString Lines;
			for (const FGopherGISTile& Tile : Tiles)
			{
				// Average color proves real pixel data came back.
				uint64 R = 0, G = 0, B = 0;
				const int32 PixelCount = Tile.Pixels.Num() / 4;
				for (int32 i = 0; i < PixelCount; i++)
				{
					R += Tile.Pixels[i * 4 + 0];
					G += Tile.Pixels[i * 4 + 1];
					B += Tile.Pixels[i * 4 + 2];
				}
				if (PixelCount > 0)
				{
					Downloaded++;
					Lines += FString::Printf(TEXT("Tile %d, %d  zoom %d  %dx%d  avg color (%d, %d, %d)\n"),
						Tile.X, Tile.Y, Tile.Zoom, Tile.Width, Tile.Height,
						int32(R / PixelCount), int32(G / PixelCount), int32(B / PixelCount));
				}
				else
				{
					Lines += FString::Printf(TEXT("Tile %d, %d  zoom %d  (no image)\n"), Tile.X, Tile.Y, Tile.Zoom);
				}
			}
			Message = FString::Printf(TEXT("Area: %.6f, %.6f  to  %.6f, %.6f\nFetched %d tile(s), %d with images, in %.1f s\n\n%s"),
				TopLeftLat, TopLeftLon, BotRightLat, BotRightLon, Tiles.Num(), Downloaded, Elapsed, *Lines);
			if (!bHasPreview)
			{
				Message = PreviewError.ToString() + TEXT("\n") + Message;
			}
		}
		else
		{
			Message = FString::Printf(TEXT("Error: %s"), *Error);
		}

		AsyncTask(ENamedThreads::GameThread,
			[WeakPanel, Message = MoveTemp(Message), PreviewSize, PreviewPixels = MoveTemp(PreviewPixels)]() mutable
		{
			if (TSharedPtr<SGopherGISPanel> Panel = WeakPanel.Pin())
			{
				Panel->bIsFetching = false;
				if (!Panel->UpdatePreviewImage(PreviewSize, PreviewPixels))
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
	if (bIsGenerating || bIsFetching){
		return FReply::Handled();
	}

	if (!PreviewTexture.IsValid()){
		SetStatus(LOCTEXT("GenerateNeedsPreview", "Click Preview first, then Generate."));
		return FReply::Handled();
	}

	FGopherGISTerrainRequest Request;
	Request.WidthMiles = PreviewWidthMiles; //Copy in the east-west size that was saved in the preview so the plane matches the image.
	Request.HeightMiles = PreviewHeightMiles; //Same thing, but for the north-south size
	Request.Texture = PreviewTexture.Get(); //Give builder the satellite image texture.

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr; //Get current open world, if no world, use nullptr.

	const FScopedTransaction Transaction(LOCTEXT("GenerateTransaction", "Generate GopherGIS Terrain")); /* Starts an "undo group", 
																										everything changed until this variable is out of scope will be undone with one Ctrl+Z */
	const FGopherGISTerrainResult Result = FGopherGISTerrainBuilder::Build(World, Request); //ASk builder to create actors, returns a struct describing the outcome.

	SetStatus(Result.Message);
	return FReply::Handled();
}


#undef LOCTEXT_NAMESPACE
