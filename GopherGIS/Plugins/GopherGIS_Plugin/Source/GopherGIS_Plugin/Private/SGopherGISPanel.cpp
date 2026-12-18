#include "SGopherGISPanel.h"

#include "GopherGISLibrary.h"
#include "GopherGISBuildingBuilder.h"
#include "GopherGISTerrainBuilder.h"

#include "Editor.h"
#include "GopherGISWalk.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"
#include "Async/Async.h"
#include "Async/InheritedContext.h"
#include "HAL/FileManager.h"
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
						.IsEnabled_Lambda([this]() { return IsIdle(); })
						.ToolTipText(LOCTEXT("BuildingsTooltip",
							"Also fetch building footprints and heights from OpenStreetMap through GopherGIS. Works best for areas under about 1 square mile."))
						[
							SNew(STextBlock).Text(LOCTEXT("BuildingsLabel", "Include buildings (OpenStreetMap)"))
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0, 8, 0, 0)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bIncludeSun ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bIncludeSun = State == ECheckBoxState::Checked; })
						.IsEnabled_Lambda([this]() { return IsIdle(); })
						.ToolTipText(LOCTEXT("SunHelp", "Enable the GopherGIS sun and directional shadows on Generate. Ambient sky lighting stays on."))
						[
							SNew(STextBlock).Text(LOCTEXT("SunLabel", "Sun and Shadows"))
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0, 8, 0, 0)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bIncludeFirstPerson ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged(this, &SGopherGISPanel::ToggleWalk)
						.IsEnabled_Lambda([this]() { return PendingWalk.IsValid() || Phase == EPhase::Walking || (IsIdle() && GEditor && !GEditor->IsPlaySessionInProgress()); })
						.ToolTipText(LOCTEXT("WalkHelp", "Generate will start First Person after terrain and buildings are ready. Esc releases the mouse. Uncheck to stop."))
						[
							SNew(STextBlock).Text(LOCTEXT("WalkLabel", "Start First Person on Generate"))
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
							if (Phase == EPhase::Fetching)
							{
								return LOCTEXT("FetchingButton", "Fetching...");
							}
							return LOCTEXT("PreviewButton", "Preview");
						})
						.IsEnabled_Lambda([this]() { return IsIdle(); })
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
							if (Phase == EPhase::Generating)
							{
								return LOCTEXT("GeneratingButton", "Generating...");
							}
							return LOCTEXT("GenerateButton", "Generate");
						})
					.IsEnabled_Lambda([this]() { return IsIdle() && PreviewTexture.IsValid(); })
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

void SGopherGISPanel::ShowPreview(FGopherGISPreview Result)
{
	const auto& Shown = Result.Overlay.IsEmpty() ? Result.Image.Pixels : Result.Overlay;
	const FIntPoint Size = Result.Image.Size;
	UTexture2D* Texture = nullptr;
	if (!Shown.IsEmpty())
	{
		Texture = UTexture2D::CreateTransient(Size.X, Size.Y, PF_R8G8B8A8, NAME_None,
			TConstArrayView64<uint8>(Shown.GetData(), Shown.Num()));
	}

	PreviewBrush.SetResourceObject(Texture);
	PreviewTexture.Reset(Texture);
	if (!Texture && !Shown.IsEmpty())
		Result.Message = LOCTEXT("PreviewTextureFailed", "Could not create the preview texture.").ToString();
	PreviewBrush.SetImageSize(Texture ? FVector2D(Size.X, Size.Y) : FVector2D::ZeroVector);
	PreviewImage->SetVisibility(Texture ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	PreviewImage->SetDesiredSizeOverride(TOptional<FVector2D>(PreviewBrush.GetImageSize()));
	PreviewImage->Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
	Result.Overlay.Empty();
	Preview = MoveTemp(Result);
	SetStatus(FText::FromString(Preview.Message));
}

FReply SGopherGISPanel::OnPreviewClicked()
{
	if (!IsIdle())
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

	constexpr double MaxAreaSideMiles = 2.0;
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

	Phase = EPhase::Fetching;

	ShowPreview({});
	SetStatus(bIncludeBuildings
		? LOCTEXT("FetchingWithBuildings", "Fetching GopherGIS imagery and buildings...")
		: LOCTEXT("Fetching", "Fetching GopherGIS data..."));

	// Downloading blocks, so run it on a background thread and report back on the game thread.
	TWeakPtr<SGopherGISPanel> WeakPanel = StaticCastSharedRef<SGopherGISPanel>(AsShared());
	TSharedPtr<FGopherGISLibrary> Lib = Library;
	const FVector4d ExportArea(CenterLat, CenterLon, WidthMiles, HeightMiles);
	const FVector4d Bounds(TopLeftLat, TopLeftLon, BotRightLat, BotRightLon);
	UE::FInheritedContextBase Context;
	Context.CaptureInheritedContext();
	Async(EAsyncExecution::Thread, [WeakPanel, Lib, Bounds, ExportArea, bBuildings = bIncludeBuildings,
		bClamped = bWidthClamped || bHeightClamped, Context = MoveTemp(Context)]() mutable
	{
		auto Result = FGopherGISImagery::FetchPreview(*Lib, Bounds, bBuildings);
		if (bClamped)
			Result.Message = LOCTEXT("AreaClamped", "Width and height are limited to 2 miles each.").ToString()
				+ TEXT("\n") + Result.Message;

		AsyncTask(ENamedThreads::GameThread, [WeakPanel, Bounds, ExportArea,
			Result = MoveTemp(Result), Context = MoveTemp(Context)]() mutable
		{
			const UE::FInheritedContextScope Scope = Context.RestoreInheritedContext();
			if (auto Panel = WeakPanel.Pin())
			{
				Panel->Phase = EPhase::Idle;
				Panel->PreviewBoundsDegrees = Bounds;
				Panel->PreviewExportArea = ExportArea;
				Panel->ShowPreview(MoveTemp(Result));
			}
		});
	});

	return FReply::Handled();
}

FReply SGopherGISPanel::OnGenerateClicked()
{
	if (!IsIdle())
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

	Phase = EPhase::Generating;
	SetStatus(LOCTEXT("FetchingElevation", "Downloading elevation and generating terrain..."));
	// The worker waits on PowerShell. Landscape creation returns to the game thread with its render context.
	UE::FInheritedContextBase Context;
	Context.CaptureInheritedContext();
	Async(EAsyncExecution::ThreadPool, [WeakPanel, WeakWorld, PowerShell, Arguments, Heightmap,
		Lib = Library, Bounds = PreviewBoundsDegrees, Zoom = Preview.Zoom + 1,
		Context = MoveTemp(Context)]() mutable
	{
		int32 ExitCode = INDEX_NONE;
		FString Error;
		const bool bExported = FPlatformProcess::ExecProcess(*PowerShell, *Arguments, &ExitCode,
			nullptr, &Error, nullptr, true) && ExitCode == 0;
		FGopherTerrainImage Image;
		if (bExported && Lib)
			Image = FGopherGISImagery::FetchDetail(*Lib, Bounds, Zoom);
		AsyncTask(ENamedThreads::GameThread, [WeakPanel, WeakWorld, Heightmap, bExported, Image = MoveTemp(Image),
			Error = MoveTemp(Error), Context = MoveTemp(Context)]() mutable
		{
			const UE::FInheritedContextScope Scope = Context.RestoreInheritedContext();
			if (const TSharedPtr<SGopherGISPanel> Panel = WeakPanel.Pin())
			{
				Panel->FinishTerrainExport(WeakWorld.Get(), Heightmap, bExported, Error, Image);
			}
			// The panel can close while the export runs. Clean up even if it has closed.
			IFileManager::Get().Delete(*Heightmap, false, false, true);
			IFileManager::Get().Delete(*FPaths::ChangeExtension(Heightmap, TEXT("json")), false, false, true);
		});
	});
}

void SGopherGISPanel::FinishTerrainExport(UWorld* World, const FString& Heightmap, bool bExported, const FString& Error, const FGopherTerrainImage& Image)
{
	Phase = EPhase::Idle;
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
	const auto Result = ApplyHeightmap(*World, Heightmap, Image);
	if (!Result.bSuccess || !bIncludeFirstPerson)
	{
		SetStatus(Result.Message);
		return;
	}

	Phase = EPhase::Generating;
	SetStatus(LOCTEXT("WaitingForWalk", "Loading Landscape and satellite imagery before First Person..."));
	PendingWalk = FGopherGISWalkSession::StartWhenReady(Result,
		[Weak = TWeakPtr<SGopherGISPanel>(SharedThis(this)), Message = Result.Message](bool bStarted, FText Status)
		{
			if (auto Panel = Weak.Pin())
			{
				Panel->PendingWalk.Reset();
				Panel->Phase = bStarted ? EPhase::Walking : EPhase::Idle;
				Panel->SetStatus(FText::Format(LOCTEXT("GenerationAndWalk", "{0}\n{1}"), Message, Status));
			}
		}, FSimpleDelegate::CreateSP(this, &SGopherGISPanel::OnWalkEnded));
}

FGopherGISTerrainResult SGopherGISPanel::ApplyHeightmap(UWorld& World, const FString& Heightmap, const FGopherTerrainImage& Image)
{
	FGopherGISTerrainRequest Request;
	Request.HeightmapPath = Heightmap;
	Request.bIncludeSun = bIncludeSun;
	Request.BoundsDegrees = PreviewBoundsDegrees;
	const bool bDetailed = !Image.Pixels.IsEmpty();
	const auto& Ground = bDetailed ? Image : Preview.Image;
	Request.ImageryUVs = Ground.UVs;
	Request.ImagerySize = Ground.Size;
	Request.ImageryRGBA = Ground.Pixels;

	// A single editor transaction groups generation into one Undo action.
	FScopedTransaction Transaction(LOCTEXT("GenerateTransaction", "Generate GopherGIS Terrain"));
	FGopherGISTerrainResult Result = FGopherGISTerrainBuilder::Build(&World, Request);
	FText& Message = Result.Message;
	if (!Result.bSuccess || Result.SpawnedActors.IsEmpty() || !Result.SpawnedActors[0])
	{
		Transaction.Cancel();
		Result.bSuccess = false;
		return Result;
	}
	AActor* Terrain = Result.SpawnedActors[0];
	GEditor->SelectNone(false, true, false);
	GEditor->SelectActor(Terrain, true, true);
	GEditor->MoveViewportCamerasToActor(Result.SpawnedActors, GCurrentLevelEditingViewportClient != nullptr);

	AActor* Buildings = nullptr;
	if (bIncludeBuildings && !Preview.Buildings.IsEmpty())
	{
		FGopherGISBuildingRequest BuildingRequest;
		BuildingRequest.Buildings = &Preview.Buildings;
		BuildingRequest.BoundsDegrees = PreviewBoundsDegrees;
		BuildingRequest.WidthMiles = PreviewExportArea.Z;
		BuildingRequest.HeightMiles = PreviewExportArea.W;
		BuildingRequest.Terrain = Terrain;
		BuildingRequest.TerrainCenter = Result.Bounds.GetCenter();
		BuildingRequest.TerrainRotation = Terrain->GetActorRotation();
		const FGopherGISBuildingResult BuildingResult = FGopherGISBuildingBuilder::Build(&World, BuildingRequest);
		if (BuildingResult.bSuccess)
			Buildings = BuildingResult.SpawnedActors[0];
		Message = FText::Format(LOCTEXT("TerrainAndBuildings", "{0}\n{1}"), Result.Message, BuildingResult.Message);
	}
	if (bIncludeFirstPerson)
	{
		// Unchecking buildings leaves a previous mesh in place. Keep the sweep above its roof.
		if (!Buildings)
			Buildings = FGopherGISBuildingBuilder::FindGenerated(World);
		if (Buildings)
			Result.Bounds.Max.Z = FMath::Max(Result.Bounds.Max.Z, Buildings->GetComponentsBoundingBox(true).Max.Z);
	}
	Message = FText::Format(LOCTEXT("GroundResolution", "Ground texture: {0} x {1} ({2})\n{3}"),
		Request.ImagerySize.X, Request.ImagerySize.Y,
		bDetailed ? LOCTEXT("Detailed", "higher zoom") : LOCTEXT("Standard", "standard coverage fallback"), Message);
	return Result;
}
#endif

SGopherGISPanel::~SGopherGISPanel()
{
	FTSTicker::RemoveTicker(PendingWalk);
	if (Phase == EPhase::Walking)
		FGopherGISWalkSession::Stop();
}

void SGopherGISPanel::ToggleWalk(ECheckBoxState State)
{
	bIncludeFirstPerson = State == ECheckBoxState::Checked;
	if (!bIncludeFirstPerson && PendingWalk.IsValid())
	{
		FTSTicker::RemoveTicker(PendingWalk);
		PendingWalk.Reset();
		Phase = EPhase::Idle;
		SetStatus(LOCTEXT("CancelledWalk", "Terrain generated. First Person cancelled."));
	}
	if (!bIncludeFirstPerson && Phase == EPhase::Walking)
		FGopherGISWalkSession::Stop();
}

void SGopherGISPanel::OnWalkEnded()
{
	Phase = EPhase::Idle;
	SetStatus(LOCTEXT("WalkEnded", "First Person ended."));
}

#undef LOCTEXT_NAMESPACE
