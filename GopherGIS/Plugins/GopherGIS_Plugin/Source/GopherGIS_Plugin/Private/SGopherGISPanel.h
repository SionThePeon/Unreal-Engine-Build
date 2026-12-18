#pragma once

#include "CoreMinimal.h"
#include "GopherGISImagery.h"
#include "Engine/Texture2D.h"
#include "Input/Reply.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class SImage;
class STextBlock;
class UWorld;
struct FGopherGISTerrainResult;

class SGopherGISPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SGopherGISPanel)
	{
	}
		/** The GopherGIS shared library (owned by the plugin module). */
		SLATE_ARGUMENT(TSharedPtr<FGopherGISLibrary>, Library)
	SLATE_END_ARGS()

	/** Builds the panel's layout */
	void Construct(const FArguments& InArgs);
	virtual ~SGopherGISPanel() override;
private:
	void ToggleWalk(ECheckBoxState State);
	void OnWalkEnded();
	enum class EPhase { Idle, Fetching, Generating, Walking };
	EPhase Phase = EPhase::Idle;
	bool IsIdle() const { return Phase == EPhase::Idle; }
	FTSTicker::FDelegateHandle PendingWalk;
	/** Turns the coordinate, width and height into a box and asks GopherGIS for it on a background thread. */
	FReply OnPreviewClicked();

	/** Exports elevation for the preview and applies it to the terrain actor. */
	FReply OnGenerateClicked();

#if PLATFORM_WINDOWS
	void StartTerrainExport(UWorld& World);
	void FinishTerrainExport(UWorld* World, const FString& Heightmap, bool bExported, const FString& Error, const FGopherTerrainImage& Image);
	FGopherGISTerrainResult ApplyHeightmap(UWorld& World, const FString& Heightmap, const FGopherTerrainImage& Image);
#endif

	/** Shows a progress message, error, or tile summary below the preview. */
	void SetStatus(const FText& Text);
	void ShowPreview(FGopherGISPreview Result);

	/** Parses "latitude, longitude". */
	static bool ParseLatLon(const FString& Text, double& OutLat, double& OutLon);
	/** Parses a positive number of miles. */
	static bool ParseMiles(const FString& Text, double& OutMiles);

	TSharedPtr<SEditableTextBox> CoordinateTextBox;
	TSharedPtr<SEditableTextBox> WidthTextBox;
	TSharedPtr<SEditableTextBox> HeightTextBox;
	TSharedPtr<STextBlock> StatusText;
	TStrongObjectPtr<UTexture2D> PreviewTexture;
	FSlateBrush PreviewBrush;
	TSharedPtr<SImage> PreviewImage;
	FVector4d PreviewBoundsDegrees = FVector4d(0, 0, 0, 0);
	FVector4d PreviewExportArea = FVector4d(0, 0, 0, 0); // Center lat/lon, then width/height in miles
	FGopherGISPreview Preview;
	TSharedPtr<FGopherGISLibrary> Library;
	bool bIncludeBuildings = false;
	bool bIncludeFirstPerson = false;
	bool bIncludeSun = false;
};
