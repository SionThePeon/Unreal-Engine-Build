#pragma once

#include "GopherGISLibrary.h"

struct FGopherTerrainImage
{
	FIntPoint Size = FIntPoint::ZeroValue;
	FBox2D UVs{ForceInit};
	TArray<uint8> Pixels;
};

struct FGopherGISPreview
{
	FGopherTerrainImage Image;
	TArray<uint8> Overlay;
	FGopherGISBuildingMesh Buildings;
	FString Message;
	int32 Zoom = INDEX_NONE;
};

namespace FGopherGISImagery
{
	// Both calls run on a worker thread. Only the panel creates Slate resources.
	FGopherGISPreview ComposePreview(FGopherGISFetchResult&& Data, const FVector4d& Bounds, bool bBuildings);
	FGopherGISPreview FetchPreview(FGopherGISLibrary& Library, const FVector4d& Bounds, bool bBuildings);
	FGopherTerrainImage FetchDetail(FGopherGISLibrary& Library, const FVector4d& Bounds, int32 Zoom);
}
