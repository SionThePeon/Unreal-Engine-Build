#include "GopherGISWalk.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "GopherGISBuildingBuilder.h"
#include "GopherGISTerrainBuilder.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Components/SkyLightComponent.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGopherGISWalkCollisionTest, "GopherGIS.Walk.Collision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGopherGISWalkCollisionTest::RunTest(const FString&)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	FText Error;
	TestFalse(TEXT("Empty map has no start"), FGopherGISWalkSession::FindWalkStart(*World, FBox(ForceInit), Error).IsSet());

	FGopherGISTerrainRequest Terrain;
	TestFalse(TEXT("Sun defaults to off"), Terrain.bIncludeSun);
	Terrain.bIncludeSun = true;
	TArray<uint8> Pixels;
	Pixels.Init(255, 16);
	Terrain.ImagerySize = FIntPoint(2, 2);
	Terrain.ImageryRGBA = Pixels;
	Terrain.BoundsDegrees = FVector4d(44.9788939589777, -93.250039281404113, 44.9660860410223, -93.220816718595884);
	Terrain.HeightmapPath = FPaths::ProjectDir() / TEXT("../terrain-sample.png");
	auto Result = FGopherGISTerrainBuilder::Build(World, Terrain);
	if (!TestTrue(Result.Message.ToString(), Result.bSuccess))
		return false;

	ALandscape* Land = CastChecked<ALandscape>(Result.SpawnedActors[0]);
	TestTrue(TEXT("Landscape casts dynamic shadows"), Land->CastShadow && Land->bCastDynamicShadow);
	TestTrue(TEXT("Satellite material receives light"), Land->LandscapeMaterial->GetShadingModels().HasShadingModel(MSM_DefaultLit));
	int32 Suns = 0;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		++Suns;
		const ULightComponent* Light = It->GetLightComponent();
		TestTrue(TEXT("Movable shadow light"), Light->CastShadows && Light->Mobility == EComponentMobility::Movable);
		TestTrue(TEXT("Light points down 45 degrees"), FMath::IsNearlyEqual(It->GetActorRotation().Pitch, -45., 0.01));
	}
	TestEqual(TEXT("One directional light"), Suns, 1);
	int32 SkyLights = 0;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		++SkyLights;
		const USkyLightComponent* Sky = It->GetLightComponent();
		TestTrue(TEXT("Ambient daylight fills shadows without a sky mesh"),
			Sky->SourceType == SLS_SpecifiedCubemap && Sky->Cubemap != nullptr &&
			Sky->Intensity > 0 && !Sky->CastShadows && Sky->Mobility == EComponentMobility::Movable);
	}
	TestEqual(TEXT("One sky light"), SkyLights, 1);
	auto Start = FGopherGISWalkSession::FindWalkStart(*World, Result.Bounds, Error);
	if (!TestTrue(TEXT("Generated Landscape supports a player: ") + Error.ToString(), Start.IsSet()))
		return false;

	// Place a roof and a vertical wall over the original spawn.
	FGopherGISBuildingMesh Mesh;
	Mesh.LatLonHeight = {{1,-1,4},{1,1,4},{-1,1,4},{-1,-1,4},{1,-1,0},{1,1,0}};
	Mesh.Indices = {0,1,2,0,2,3,4,5,1,4,1,0};
	FGopherGISBuildingRequest Request;
	Request.Buildings = &Mesh;
	Request.BoundsDegrees = FVector4d(1,-1,-1,1);
	Request.WidthMiles = Request.HeightMiles = 600.0 / 160934.4;
	Request.TerrainCenter = *Start - FVector(0,0,95);
	auto Buildings = FGopherGISBuildingBuilder::Build(World, Request);
	if (!TestTrue(TEXT("Build fixture"), Buildings.bSuccess))
		return false;
	auto Updated = FGopherGISBuildingBuilder::Build(World, Request);
	const auto* BuildingMesh = CastChecked<UPrimitiveComponent>(Buildings.SpawnedActors[0]->GetRootComponent());
	TestTrue(TEXT("Buildings cast dynamic shadows"), BuildingMesh->CastShadow && BuildingMesh->bCastDynamicShadow);
	TestTrue(TEXT("Regeneration reuses the building actor"), Updated.bSuccess && Updated.SpawnedActors[0] == Buildings.SpawnedActors[0]);
	auto Blocks = [&](FVector From, FVector To)
	{
		FHitResult Hit;
		return World->SweepSingleByChannel(Hit, *Start + From, *Start + To, FQuat::Identity,
			ECC_Pawn, FCollisionShape::MakeCapsule(34,90)) && Hit.GetActor() == Buildings.SpawnedActors[0];
	};
	TestTrue(TEXT("Roof blocks player"), Blocks({0,0,600},{0,0,0}));
	TestTrue(TEXT("Wall blocks player"), Blocks({0,-600,100},{0,0,100}));
	Result.Bounds.Max.Z = FMath::Max(Result.Bounds.Max.Z, BuildingMesh->Bounds.GetBox().Max.Z);
	auto Alternate = FGopherGISWalkSession::FindWalkStart(*World, Result.Bounds, Error);
	TestTrue(TEXT("Spawn avoids roof"), Alternate && FVector::Dist2D(*Start,*Alternate) > 300);
	return true;
}
#endif
