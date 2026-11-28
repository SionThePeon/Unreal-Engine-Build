#include "SGopherGISPanel.h"

#include "GopherGISLibrary.h"

#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "SGopherGISPanel"

void SGopherGISPanel::Construct(const FArguments& InArgs){
    Library = InArgs._Library;

    ChildSlot[
        SNew(SBorder)

        .Padding(16.0f)[
            //Heading code
            SNew(SVerticalBox)
            + SVerticalBox::Slot()
            .AutoHeight()
            
            // Padding for the left, top, right, and bottom
            .Padding(0.0f, 0.0f, 0.0f, 20.0f)[
                SNew(STextBlock)
                .Text(LOCTEXT("PanelHeading", "GopherGIS"))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
            ]

            //First input label
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 0.0f, 0.0f, 6.0f)[
                SNew(STextBlock)
                .Text(LOCTEXT("TopLeftLabel", "Top Left Coord"))
            ]
            //First editable text box (north-west corner: latitude, longitude)
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 0.0f, 0.0f, 16.0f)[
                SAssignNew(TopLCoordTBox, SEditableTextBox)
                .Text(FText::FromString(TEXT("44.978866, -93.250050")))
                .HintText(LOCTEXT("TopLCoordHint", "latitude, longitude of the north-west corner"))
            ]

            //Second label for input
            	+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("BottomRightLabel", "Bot Right Cord"))
			]

            //Second editable text box (south-east corner: latitude, longitude)
            + SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 16.0f)
			[
				SAssignNew(BotRCoordTBox, SEditableTextBox)
				.Text(FText::FromString(TEXT("44.966115, -93.220805")))
				.HintText(LOCTEXT(
					"BottomRightHint",
					"latitude, longitude of the south-east corner"
				))
			]

            //Fetch button: calls the GopherGIS shared library
            + SVerticalBox::Slot()
            .AutoHeight()
            .HAlign(HAlign_Left)
            .Padding(0.0f, 0.0f, 0.0f, 12.0f)
            [
                SNew(SButton)
                .Text_Lambda([this]()
                {
                    return bIsFetching ? LOCTEXT("FetchingButton", "Fetching...") : LOCTEXT("FetchButton", "Fetch GopherGIS data");
                })
                .IsEnabled_Lambda([this]() { return !bIsFetching; })
                .OnClicked(this, &SGopherGISPanel::OnFetchClicked)
            ]

            //Result of the call
            + SVerticalBox::Slot()
            .FillHeight(1.0f)
            [
                SNew(SBorder)
                .Padding(8.0f)
                [
                    SNew(SScrollBox)
                    + SScrollBox::Slot()
                    [
                        SAssignNew(StatusText, STextBlock)
                        .Text(LOCTEXT("StatusHint", "Enter both corners as \"latitude, longitude\" and click Fetch."))
                        .AutoWrapText(true)
                        .Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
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

void SGopherGISPanel::SetStatus(const FText& Text)
{
    if (StatusText.IsValid())
    {
        StatusText->SetText(Text);
    }
}

FReply SGopherGISPanel::OnFetchClicked()
{
    if (bIsFetching)
    {
        return FReply::Handled();
    }

    double TopLeftLat = 0.0, TopLeftLon = 0.0, BotRightLat = 0.0, BotRightLon = 0.0;
    if (!ParseLatLon(TopLCoordTBox->GetText().ToString(), TopLeftLat, TopLeftLon) ||
        !ParseLatLon(BotRCoordTBox->GetText().ToString(), BotRightLat, BotRightLon))
    {
        SetStatus(LOCTEXT("BadFormat", "Couldn't read the coordinates. Use \"latitude, longitude\", e.g. 44.978866, -93.250050"));
        return FReply::Handled();
    }
    if (TopLeftLat <= BotRightLat || TopLeftLon >= BotRightLon)
    {
        SetStatus(LOCTEXT("BadBox", "Top Left must be north-west of Bot Right (larger latitude, smaller longitude)."));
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
            Message = FString::Printf(TEXT("Fetched %d tile(s), %d with images, in %.1f s\n\n%s"),
                Tiles.Num(), Downloaded, Elapsed, *Lines);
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
