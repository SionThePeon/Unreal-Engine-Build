#include "GopherGISLighting.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGopherSunToggleTest, "GopherGIS.Lighting.SunToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGopherSunToggleTest::RunTest(const FString&)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	const FBox Bounds(FVector(-100), FVector(100));
	FGopherGISLighting::Setup(*World, Bounds, false);
	TActorIterator<ADirectionalLight> Initial(World);
	TestFalse(TEXT("No sun created when unchecked"), !!Initial);
	FGopherGISLighting::Setup(*World, Bounds, true);
	TActorIterator<ADirectionalLight> Sun(World);
	if (!TestTrue(TEXT("Sun created when checked"), !!Sun))
		return false;
	ULightComponent* Light = Sun->GetLightComponent();
	Light->SetIntensity(7.f);
	FGopherGISLighting::Setup(*World, Bounds, false);
	TestFalse(TEXT("Existing sun switches off"), Light->IsVisible());
	FGopherGISLighting::Setup(*World, Bounds, true);
	TestTrue(TEXT("Same sun switches back on"), Light->IsVisible());
	TestEqual(TEXT("Custom intensity preserved"), Light->Intensity, 7.f);
	return true;
}
#endif
