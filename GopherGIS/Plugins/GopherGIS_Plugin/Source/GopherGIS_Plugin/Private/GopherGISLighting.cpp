#include "GopherGISLighting.h"

#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Components/SkyLightComponent.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	// Directional light covers the entire map. Its position only places the editor gizmo.
	void ConfigureSunlight(UWorld& World, const FBox& Bounds, bool bEnabled)
	{
		const FName SunTag(TEXT("GopherGIS.GeneratedSun"));
		ADirectionalLight* Generated = nullptr;
		bool bOtherSun = false;
		for (TActorIterator<ADirectionalLight> It(&World); It; ++It)
		{
			if (It->GetLevel() == World.GetCurrentLevel() && (It->ActorHasTag(SunTag) ||
				(It->GetActorLabel() == TEXT("GopherGIS_Sun") && It->GetFolderPath() == FName(TEXT("GopherGIS")))))
			{
				Generated = *It;
				continue;
			}
			const ULightComponent* Light = It->GetLightComponent();
			if (Light && Light->IsVisible() && Light->bAffectsWorld && Light->Intensity > 0 && !It->IsHidden())
				bOtherSun = true;
		}
		if (Generated)
		{
			ULightComponent* Light = Generated->GetLightComponent();
			Light->Modify();
			Light->SetVisibility(bEnabled && !bOtherSun);
			return;
		}
		if (!bEnabled || bOtherSun)
			return;

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		const FVector Location(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z + 10000);
		if (ADirectionalLight* Sun = World.SpawnActor<ADirectionalLight>(Location, FRotator::ZeroRotator, Params))
		{
			ULightComponent* Light = Sun->GetLightComponent();
			Light->SetMobility(EComponentMobility::Movable);
			Sun->SetActorRotation(FRotator(-45, 35, 0));
			Light->SetIntensity(10.f);
			Light->SetCastShadows(true);
			Sun->SetActorLabel(TEXT("GopherGIS_Sun"));
			Sun->Tags.AddUnique(SunTag);
			Sun->SetFolderPath(TEXT("GopherGIS"));
			Sun->MarkPackageDirty();
		}
	}

	void EnsureSkyLight(UWorld& World, const FBox& Bounds)
	{
		// Preserve existing sky lighting and any adjustments made after generation.
		for (TActorIterator<ASkyLight> It(&World); It; ++It)
			return;

		// EmptyLevel has a black sky, so capturing the scene gives almost no fill light.
		UTextureCube* Daylight = LoadObject<UTextureCube>(nullptr,
			TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap"));
		if (!Daylight)
			return;

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		const FVector Location(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z + 9000);
		if (ASkyLight* Sky = World.SpawnActor<ASkyLight>(Location, FRotator::ZeroRotator, Params))
		{
			USkyLightComponent* Light = Sky->GetLightComponent();
			Light->SetMobility(EComponentMobility::Movable);
			Light->SourceType = SLS_SpecifiedCubemap;
			Light->SetCubemap(Daylight);
			Light->SetIntensity(1.0f);
			Light->SetCastShadows(false);
			Sky->SetActorLabel(TEXT("GopherGIS_SkyLight"));
			Sky->SetFolderPath(TEXT("GopherGIS"));
			Sky->MarkPackageDirty();
		}
	}
}

void FGopherGISLighting::Setup(UWorld& World, const FBox& Bounds, bool bIncludeSun)
{
	ConfigureSunlight(World, Bounds, bIncludeSun);
	EnsureSkyLight(World, Bounds);
}
