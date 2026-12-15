#pragma once

#include "CoreMinimal.h"
#include "GopherGISLibrary.h"

class AActor;
class UWorld;

/**
 * Everything needed to turn the previewed buildings into Unreal geometry next to the
 * generated terrain. SGopherGISPanel fills this in after Generate builds the Landscape.
 */
struct FGopherGISBuildingRequest
{
	/** The buildings from the last Preview: lat/lon/height vertices and triangle indices. */
	const FGopherGISBuildingMesh* Buildings = nullptr;
	/** The previewed area: north, west, south, east (degrees). Same box as the terrain. */
	FVector4d BoundsDegrees = FVector4d(0, 0, 0, 0);
	/** The previewed width and height, in miles. Same as the terrain. */
	double WidthMiles = 0.0;
	double HeightMiles = 0.0;
	/** The generated Landscape (GopherGIS_Terrain). */
	AActor* Terrain = nullptr;
	/** The terrain's center in the level. Z is the middle of its height range. */
	FVector TerrainCenter = FVector::ZeroVector;
	/** The terrain's rotation in the level (zero unless someone rotated it). */
	FRotator TerrainRotation = FRotator::ZeroRotator;
};

struct FGopherGISBuildingResult
{
	bool bSuccess = false;
	FText Message;
	TArray<AActor*> SpawnedActors;
};

/**
 * Turns GopherGIS buildings into Unreal geometry.
 *
 * The data side is done: GopherGIS downloads the OpenStreetMap buildings, the bridge hands
 * them to Unreal as one triangle mesh (FGopherGISBuildingMesh), and Preview outlines them.
 * Build() is where the meshes get made. Use ToLocalCm or ToWorld to place each vertex.
 */
class FGopherGISBuildingBuilder
{
public:
	/**
	 * Converts a building vertex (X = latitude, Y = longitude, Z = meters above the ground) to
	 * centimeters from the terrain's center, in the terrain's own axes: +X east, +Y south, +Z up.
	 * This matches how GopherGISTerrainBuilder lays out the Landscape (Web Mercator spacing
	 * across WidthMiles x HeightMiles). Z is only the height above the ground, so a building's
	 * base still has to be placed on the terrain surface (for example with a line trace).
	 */
	static FVector ToLocalCm(const FVector3f& LatLonHeight, const FVector4d& BoundsDegrees,
		double WidthMiles, double HeightMiles);

	/** ToLocalCm, then moved into the level next to the terrain (Request.TerrainCenter and rotation). */
	static FVector ToWorld(const FGopherGISBuildingRequest& Request, const FVector3f& LatLonHeight);

	/** Creates the building geometry in World. Runs on the game thread inside Generate's Undo transaction. */
	static FGopherGISBuildingResult Build(UWorld* World, const FGopherGISBuildingRequest& Request);
};
