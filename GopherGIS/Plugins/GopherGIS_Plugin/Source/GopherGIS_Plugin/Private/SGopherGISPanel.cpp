#include "SGopherGISPanel.h"

#include "GopherGISLibrary.h"

#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SGopherGISPanel"

void SGopherGISPanel::Construct(const FArguments& InArgs)
{
	Library = InArgs._Library;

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
						.IsEnabled_Lambda([this]() { return !bIsFetching; })
						// Fetches the area's GopherGIS data through the shared gophergis_bridge library.
						.OnClicked(this, &SGopherGISPanel::OnPreviewClicked)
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
					.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor(FLinearColor(0.22f, 0.22f, 0.22f, 1.0f))
					.Padding(0.0f)
					[
						// Until the preview image is built, this lists the fetched tiles.
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						.Padding(8.0f)
						[
							SAssignNew(StatusText, STextBlock)
							.Text(LOCTEXT("StatusHint", "Enter the center coordinate (latitude, longitude) and the width and height in miles, then click Preview."))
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

FReply SGopherGISPanel::OnPreviewClicked()
{
	if (bIsFetching)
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
		if (bOk)
		{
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
		}
		else
		{
			Message = FString::Printf(TEXT("Error: %s"), *Error);
		}

		AsyncTask(ENamedThreads::GameThread, [WeakPanel, Message = MoveTemp(Message)]()
		{
			if (TSharedPtr<SGopherGISPanel> Panel = WeakPanel.Pin())
			{
				Panel->bIsFetching = false;
				Panel->SetStatus(FText::FromString(Message));
			}
		});
	});

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
