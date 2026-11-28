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
	/** Reads both corners and asks GopherGIS for that box on a background thread. */
	FReply OnFetchClicked();
	void SetStatus(const FText& Text);

	/** Parses "latitude, longitude". */
	static bool ParseLatLon(const FString& Text, double& OutLat, double& OutLon);

	TSharedPtr<SEditableTextBox> TopLCoordTBox;
	TSharedPtr<SEditableTextBox> BotRCoordTBox;
	TSharedPtr<STextBlock> StatusText;

	TSharedPtr<FGopherGISLibrary> Library;
	bool bIsFetching = false;
};
