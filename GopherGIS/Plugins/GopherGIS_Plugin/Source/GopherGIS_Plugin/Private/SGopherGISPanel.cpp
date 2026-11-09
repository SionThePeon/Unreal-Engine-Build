#include "SGopherGISPanel.h"

#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "SGopherGISPanel"

void SGopherGISPanel::Construct(const FArguments& InArgs){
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
            //First editable text box
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 0.0f, 0.0f, 16.0f)[
                SAssignNew(TopLCoordTBox, SEditableTextBox)
                .HintText(LOCTEXT("TopLCoordHint", "Enter coord value (Max dist of X between coords)"))
            ]

            //Second label for input
            	+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("BottomRightLabel", "Bot Right Cord"))
			]

            //Second editable text box
            + SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(BotRCoordTBox, SEditableTextBox)
				.HintText(LOCTEXT(
					"BottomRightHint",
					"Enter bottom right coordinates"
				))
			]
        ]
    ];
}
#undef LOCTEXT_NAMESPACE
