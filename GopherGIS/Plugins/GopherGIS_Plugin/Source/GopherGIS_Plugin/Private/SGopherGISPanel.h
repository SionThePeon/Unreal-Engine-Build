#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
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
	/** Turns the coordinate, width and height into a box and asks GopherGIS for it on a background thread. */
	FReply OnPreviewClicked();
	void SetStatus(const FText& Text);

	/** Parses "latitude, longitude". */
	static bool ParseLatLon(const FString& Text, double& OutLat, double& OutLon);
	/** Parses a positive number of miles. */
	static bool ParseMiles(const FString& Text, double& OutMiles);

	TSharedPtr<SEditableTextBox> CoordinateTextBox;
	TSharedPtr<SEditableTextBox> WidthTextBox;
	TSharedPtr<SEditableTextBox> HeightTextBox;
	TSharedPtr<STextBlock> StatusText;

	TSharedPtr<FGopherGISLibrary> Library;
	bool bIsFetching = false;
};
