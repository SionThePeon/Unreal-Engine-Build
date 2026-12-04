#include "GopherGISTerrainBuilder.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "GopherGISTerrainBuilder"

FGopherGISTerrainResult FGopherGISTerrainBuilder::Build(UWorld* World, const FGopherGISTerrainRequest& Request)
{
    FGopherGISTerrainResult Result;
    if (!World){ //If no current world open.
        Result.Message = LOCTEXT("NoWorld","No level is open to generate terrain in.");
        return Result; //Return early, bSuccess=false at this point, so its value won't be changed.
    }

    if (AActor* Plane = SpawnTerrainPlane(World, Request)) //Create the plane object.
    {
        Result.SpawnedActors.Add(Plane); //Record this plane into list of spawned actors.
    }

    Result.bSuccess = Result.SpawnedActors.Num() > 0; //Success means at least one actors was actually created.
    Result.Message = Result.bSuccess
        ? FText::Format(LOCTEXT("Built", "Created {0} actor(s)."), Result.SpawnedActors.Num())
        : LOCTEXT("BuildFailed", "Couldn't create any terrain actors.");
    return Result;

}

UMaterialInterface* FGopherGISTerrainBuilder::MakeTextureMaterial(UTexture2D* Texture)
{
    UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
    Material->SetShadingModel(MSM_Unlit); //Light does not affect this material

    //Material node that reads colors from a texture
    UMaterialExpressionTextureSample* Sampler = NewObject<UMaterialExpressionTextureSample>(Material);
    Sampler->Texture = Texture;
    Sampler->SamplerType = SAMPLERTYPE_Color;

    // Register the node with the material, then wire its color output to the material's Emissive Color pin.
    Material->GetExpressionCollection().AddExpression(Sampler);
    Material->GetEditorOnlyData()->EmissiveColor.Connect(0,Sampler);

    //Tell Unreal the material changed so it can compile the shader.
    Material->PreEditChange(nullptr);
    Material->PostEditChange();
    return Material;

}

AActor* FGopherGISTerrainBuilder::SpawnTerrainPlane(UWorld* World, const FGopherGISTerrainRequest& Request)
{
    UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")); //Loads Unreal's built-in flat square model.
    if (!PlaneMesh){ //If plane does not exist, return a null ptr.
        return nullptr;
    }

    AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Request.Origin,FRotator::ZeroRotator); //Creates a new actor at request's coordinates w/ zero rotation
    if (!Actor)
    {
        return nullptr;
    }

    const double CmPerMile = 160934.4; //Unreal measures distance in cm. One mile = 160934.4cm

    Actor->SetActorLabel(TEXT("GopherGIS_Terrain")); //Set name of the object being created
    Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable); //Allow object to be movable in the editor.
    Actor->GetStaticMeshComponent()->SetStaticMesh(PlaneMesh); //Tell actor's mesh component which 3D model to display (now, a plane)
    Actor->SetActorScale3D(FVector(
        Request.HeightMiles * CmPerMile / 100.0, //X scale, convert miles to cm, then divide by 100.
        Request.WidthMiles * CmPerMile / 100.0,  //Y scale, same thing.
        1.0));

    //Place satellite image on the plane, if one was given.
    if (Request.Texture)
    {
        Actor->GetStaticMeshComponent()->SetMaterial(0,MakeTextureMaterial(Request.Texture));
    }

    return Actor;
}

#undef LOCTEXT_NAMESPACE