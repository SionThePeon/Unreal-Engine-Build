#include "GopherGISBuildingBuilder.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"

#define LOCTEXT_NAMESPACE "GopherGISBuildingBuilder"

DEFINE_LOG_CATEGORY_STATIC(LogGopherGISBuildings, Log, All);

namespace
{
	constexpr double CentimetersPerMile = 160934.4;

	// Web Mercator, normalized to 0..1 across the world (same as the preview and the exporter).
	double MercatorX(double Lon)
	{
		return (Lon + 180.0) / 360.0;
	}

	double MercatorY(double Lat)
	{
		const double Radians = FMath::DegreesToRadians(Lat);
		return 0.5 - FMath::Loge(FMath::Tan(UE_DOUBLE_PI / 4.0 + Radians / 2.0)) / (2.0 * UE_DOUBLE_PI);
	}
}

FVector FGopherGISBuildingBuilder::ToLocalCm(const FVector3f& LatLonHeight, const FVector4d& BoundsDegrees,
	double WidthMiles, double HeightMiles)
{
	// BoundsDegrees is north, west, south, east.
	const double Left = MercatorX(BoundsDegrees.Y);
	const double Right = MercatorX(BoundsDegrees.W);
	const double Top = MercatorY(BoundsDegrees.X);
	const double Bottom = MercatorY(BoundsDegrees.Z);
	if (FMath::IsNearlyZero(Right - Left) || FMath::IsNearlyZero(Bottom - Top))
	{
		return FVector::ZeroVector;
	}

	// 0..1 across the area: U west to east, V north to south (the Landscape's +X and +Y).
	const double U = (MercatorX(LatLonHeight.Y) - Left) / (Right - Left);
	const double V = (MercatorY(LatLonHeight.X) - Top) / (Bottom - Top);
	return FVector(
		(U - 0.5) * WidthMiles * CentimetersPerMile,
		(V - 0.5) * HeightMiles * CentimetersPerMile,
		double(LatLonHeight.Z) * 100.0);
}

FVector FGopherGISBuildingBuilder::ToWorld(const FGopherGISBuildingRequest& Request, const FVector3f& LatLonHeight)
{
	const FVector Local = ToLocalCm(LatLonHeight, Request.BoundsDegrees, Request.WidthMiles, Request.HeightMiles);
	return Request.TerrainCenter + Request.TerrainRotation.RotateVector(Local);
}

FGopherGISBuildingResult FGopherGISBuildingBuilder::Build(UWorld* World, const FGopherGISBuildingRequest& Request)
{
	FGopherGISBuildingResult Result;
	if (!World || !Request.Buildings || Request.Buildings->IsEmpty())
	{
		Result.Message = LOCTEXT("NoBuildings", "No buildings to build. Check Include buildings, then Preview again.");
		return Result;
	}

	const FGopherGISBuildingMesh& Buildings = *Request.Buildings;

	// Where the buildings land in the level, as a quick check that they line up with the terrain.
	FBox WorldBounds(ForceInit);
	for (const FVector3f& Vertex : Buildings.LatLonHeight)
	{
		WorldBounds += ToWorld(Request, Vertex);
	}
	UE_LOG(LogGopherGISBuildings, Log, TEXT("%d building triangles, %d vertices. World bounds %s."),
		Buildings.NumTriangles(), Buildings.LatLonHeight.Num(), *WorldBounds.ToString());

	// TODO (frontend): create the building geometry here, for example:
	//  1. Spawn an actor with a UProceduralMeshComponent or UDynamicMeshComponent.
	//  2. Add one vertex per Buildings.LatLonHeight entry, placed with ToWorld(Request, Vertex),
	//     raised to the terrain surface (line trace down at the vertex's X/Y).
	//  3. Add the triangles from Buildings.Indices (3 per triangle).
	//  4. Add the actor to Result.SpawnedActors and set Result.bSuccess.
	// The mesh holds every building in the area. Walls come first for each building, two
	// triangles per wall, then its roof triangles. OpenStreetMap gives no colors or textures.

	Result.bSuccess = true;
	Result.Message = FText::Format(
		LOCTEXT("BuildingsReady", "Buildings: {0} triangles ready. Mesh creation isn't built yet (FGopherGISBuildingBuilder::Build)."),
		FText::AsNumber(Buildings.NumTriangles()));
	return Result;
}

#undef LOCTEXT_NAMESPACE
