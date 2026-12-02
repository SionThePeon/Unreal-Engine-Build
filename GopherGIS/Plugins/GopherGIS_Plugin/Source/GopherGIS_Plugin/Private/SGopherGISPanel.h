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

/** Unreal Editor panel for previewing map imagery around a coordinate. */
class SGopherGISPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SGopherGISPanel)
	{
	}
		/** The GopherGIS shared library (owned by the plugin module). */
		SLATE_ARGUMENT(TSharedPtr<FGopherGISLibrary>, Library)
	SLATE_END_ARGS()

	/** Builds the inputs, preview image, and status area. */
	void Construct(const FArguments& InArgs);
private:
	/** Checks the inputs and fetches tiles in the background. */
	FReply OnPreviewClicked();

	/** Shows a progress message, error, or tile summary below the preview. */
	void SetStatus(const FText& Text);

	/**
	 * Displays the RGBA pixels as a texture. An empty pixel array clears the preview.
	 * @param Size Image width and height in pixels.
	 * @param Pixels RGBA image data, with four bytes per pixel.
	 * @return False if the texture could not be created.
	 */
	bool UpdatePreviewImage(FIntPoint Size, const TArray<uint8>& Pixels);

	/** Reads a comma-separated coordinate and checks that it is within map bounds. */
	static bool ParseLatLon(const FString& Text, double& OutLat, double& OutLon);

	/** Reads a distance in miles and returns false if it is zero, negative, or invalid. */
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
};
