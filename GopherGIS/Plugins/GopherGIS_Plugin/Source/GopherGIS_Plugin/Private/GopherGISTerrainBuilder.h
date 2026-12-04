#pragma once

#include "CoreMinimal.h"

class UWorld;
class AActor;
class UTexture2D;

struct FGopherGISTerrainRequest{
    double WidthMiles = 0.0;
    double HeightMiles = 0.0;
    FVector Origin = FVector::ZeroVector;
    UTexture2D* Texture = nullptr; //Satellite image to put on the plane.
};

struct FGopherGISTerrainResult
{
    bool bSuccess = false;
    FText Message;
    TArray<AActor*> SpawnedActors;
};


class FGopherGISTerrainBuilder
{
    public:
        //** Spawns everything for the request. Must be called on the game thread. */
        static FGopherGISTerrainResult Build(UWorld* World, const FGopherGISTerrainRequest& Request);

    private:
        static AActor * SpawnTerrainPlane(UWorld* World, const FGopherGISTerrainRequest& Request); //Creates one flat terrain plane, returns a pointer to it.
        static class UMaterialInterface* MakeTextureMaterial(UTexture2D* Texture);
};