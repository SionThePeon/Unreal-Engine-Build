#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Input/Reply.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class SImage;
class STextBlock;
class FGopherGISLibrary;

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
private:
<<<<<<< Updated upstream
	/** Turns the coordinate, width and height into a box and asks GopherGIS for it on a background thread. */
	FReply OnPreviewClicked();
=======
	/** Size of the area the current preview shows in miles */
	double PreviewWidthMiles = 0.0;
	double PreviewHeightMiles = 0.0;
	
	/** Checks the inputs and fetches tiles in the background. */
	FReply OnPreviewClicked();

	/**Creates a new gameobject with a texture that displays the preview image. */
	FReply OnGenerateClicked();


	/** Shows a progress message, error, or tile summary below the preview. */
>>>>>>> Stashed changes
	void SetStatus(const FText& Text);
	bool UpdatePreviewImage(FIntPoint Size, const TArray<uint8>& Pixels);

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

	TSharedPtr<FGopherGISLibrary> Library;
	bool bIsFetching = false;
	bool bIsGenerating = false;
};
