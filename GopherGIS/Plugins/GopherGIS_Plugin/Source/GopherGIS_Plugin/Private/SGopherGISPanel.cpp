#include "SGopherGISPanel.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"

#define LOCTEXT_NAMESPACE "SGopherGISPanel"

void SGopherGISPanel::Construct(const FArguments& InArgs)
{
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
						.Text(LOCTEXT("PreviewButton", "Preview"))
						// Placeholder until image preview generation is implemented.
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
				]
			]
		]
	];
}

FReply SGopherGISPanel::OnPreviewClicked()
{
	if (!GEditor)
	{
		return FReply::Handled();
	}

	UWorld* World = GEditor->GetEditorWorldContext().World();
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !CubeMesh)
	{
		return FReply::Handled();
	}

	// Width/Height are treated as meters. The engine cube is 100 uu (1 m) per side.
	const float WidthM  = WidthTextBox.IsValid()  ? FCString::Atof(*WidthTextBox->GetText().ToString())  : 1.0f;
	const float HeightM = HeightTextBox.IsValid() ? FCString::Atof(*HeightTextBox->GetText().ToString()) : 1.0f;
	const FVector Scale(WidthM > 0.0f ? WidthM : 1.0f, HeightM > 0.0f ? HeightM : 1.0f, 1.0f);

	const FScopedTransaction Transaction(LOCTEXT("SpawnCubeTransaction", "GopherGIS: Spawn Preview Cube"));

	AStaticMeshActor* CubeActor = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (CubeActor)
	{
		CubeActor->SetMobility(EComponentMobility::Movable); // must come before SetStaticMesh
		CubeActor->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
		CubeActor->SetActorScale3D(Scale);
		CubeActor->SetActorLabel(TEXT("GopherGIS_PreviewCube"));
	}

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
