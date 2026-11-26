#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;

class SGopherGISPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SGopherGISPanel)
	{
	}
	SLATE_END_ARGS()

	/** Builds the panel's layout */
	void Construct(const FArguments& InArgs);
private:
	FReply OnPreviewClicked();
	
	TSharedPtr<SEditableTextBox> CoordinateTextBox;
	TSharedPtr<SEditableTextBox> WidthTextBox;
	TSharedPtr<SEditableTextBox> HeightTextBox;
};
