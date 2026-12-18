#pragma once

#include "CoreMinimal.h"

class UWorld;
class AActor;

struct FGopherGISTerrainRequest
{
	FString HeightmapPath;
	bool bIncludeSun = false;
	FVector4d BoundsDegrees = FVector4d(0, 0, 0, 0); // North, west, south, east
	FBox2D ImageryUVs = FBox2D(FVector2D::ZeroVector, FVector2D(1, 1));
	FIntPoint ImagerySize = FIntPoint::ZeroValue;
	TConstArrayView<uint8> ImageryRGBA; // Borrowed for the duration of Build().
	FVector Origin = FVector::ZeroVector;
};

struct FGopherGISTerrainResult
{
	FBox Bounds{ForceInit};
	bool bSuccess = false;
	FText Message;
	TArray<AActor*> SpawnedActors;
	class UTexture2D* Satellite = nullptr;
};
class FGopherGISTerrainBuilder
{
public:
	/** Creates or updates a textured Landscape on the game thread. */
	static FGopherGISTerrainResult Build(UWorld* World, const FGopherGISTerrainRequest& Request);
};
