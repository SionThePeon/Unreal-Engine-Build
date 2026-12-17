#include "GopherGISBuildingBuilder.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"

#include "ProceduralMeshComponent.h"
#include "LandscapeProxy.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"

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

	const FGopherGISBuildingMesh& Mesh = *Request.Buildings;
	const int32 NumVerts = Mesh.LatLonHeight.Num(); //Total vertex count across all buildings

	// Where the buildings land in the level, as a quick check that they line up with the terrain.
	FBox WorldBounds(ForceInit);
	for (const FVector3f& Vertex : Mesh.LatLonHeight)
	{
		WorldBounds += ToWorld(Request, Vertex);
	}
	UE_LOG(LogGopherGISBuildings, Log, TEXT("%d building triangles, %d vertices. World bounds %s."),
		Mesh.NumTriangles(), Mesh.LatLonHeight.Num(), *WorldBounds.ToString());


	ALandscapeProxy* Landscape = Cast<ALandscapeProxy>(Request.Terrain); //The current generated Landscape, or null if cast fails

	//Given a world position, return terrain surface Z (in cm) under it.
	auto TerrainZ = [&](const FVector& World3) -> double
	{
		//Make sure Landscape exists
		if (Landscape)
		{
			//First try the Complex height source, which matches the rendered surface.
			TOptional<float> Z = Landscape->GetHeightAtLocation(World3,EHeightfieldSource::Complex);
			if (!Z.IsSet()) //No data from Complex source yet.
			{
				//Use editor source instead.
				Z = Landscape->GetHeightAtLocation(World3,EHeightfieldSource::Editor);
			}
			if (Z.IsSet())
			{
				return Z.GetValue();
			}
		}
		return Request.TerrainCenter.Z; //No Landscape or no data, use the terrain's center height
	};


	//Convert every vertex into a world position that sits on the right elevation.
	TArray<FVector> Positions; //World-space vertex positions.
	Positions.Reserve(NumVerts); //Allocate, since we know the final count
	FBox Bounds(ForceInit); //Grow to fit all vertices
	for (const FVector3f& P : Mesh.LatLonHeight)
	{
		FVector W = ToWorld(Request,P); //Gives world x/y from Lat/Lon
		W.Z = TerrainZ(W) + double(P.Z) * 100.0; //Elevation level at this X/Y + building height
		Positions.Add(W);
		Bounds += W; //Expand bounds to include finished position.
	}

	//Store the Actor Pivot.
	const FVector Pivot(Bounds.GetCenter().X, Bounds.GetCenter().Y,Bounds.Min.Z);
	for (FVector& Position : Positions)
	{
		Position -= Pivot; //Make every position relative to the pivot.
	}


	constexpr bool bFlipWinding = true;
	TArray<int32> Tris = Mesh.Indices; //Copies triangle list.
	if (bFlipWinding) //Only reverse winding order when requested.
	{
		//Swap 2nd and 3rd index of every triangle. Flips the front and back sides to make buildings visible.
		for (int32 t = 0; t + 2 < Tris.Num(); t+=3)
		{
			Swap(Tris[t+1],Tris[t+2]);
		}
	}

	TArray<FVector> Normals;
	Normals.Init(FVector::ZeroVector,NumVerts); //Initialize all normal vectors
	for (int32 t = 0; t + 2 < Tris.Num(); t+=3)
	{
		//Face normals
		const FVector Face = FVector::CrossProduct(
			Positions[Tris[t+2]] - Positions[Tris[t]],
			Positions[Tris[t+1]] - Positions[Tris[t]]).GetSafeNormal();
		Normals[Tris[t]] += Face;
		Normals[Tris[t+1]] += Face;
		Normals[Tris[t+2]] += Face;
	}
	for (FVector& N : Normals) 
	{
		N = N.GetSafeNormal(); //Normalize each accumulated sum into a unit normal.
	}


	//Create the actor
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transactional; //Makes the spawn part of the editor's Undo History

	//Spawn empty actor at pivot position
	AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),FTransform(Pivot),Params);
	if (!Actor) //Check for failure
	{
		Result.Message = LOCTEXT("BuildingSpawnFailed","Unreal could not place the building in the level.");
		return Result; //bSuccess doesn't have to be changed, as it begins false.
	}

	
	//Procedural mesh component that holds all the building geometry.
	UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(Actor,TEXT("BuildingsMesh"),RF_Transactional);
	Component->CreationMethod = EComponentCreationMethod::Instance; //Mark component as added in the editor so it saves w/ the level
	Actor->SetRootComponent(Component); //Make the mesh the actor's root so it must transform
	Actor->AddInstanceComponent(Component); //Register as an instance component so it shows in the details panel.
	// Use the existing walls and roofs for simple queries such as character movement.
	Component->bUseComplexAsSimpleCollision = true;
	Component->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Component->RegisterComponent(); //Register with the world so it renders/exists physically
	Actor->SetActorLocation(Pivot); //Re-apply the position now that a root component exists.


	//Create mesh section 0 from our arrays.
	Component->CreateMeshSection(0, Positions, Tris, Normals, TArray<FVector2D>(), TArray<FColor>(),
		TArray<FProcMeshTangent>(), true);

	//Load a simple material and apply it if loaded.
	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		Component->SetMaterial(0,Material); //Assign to mesh section 0
	}

	Actor->SetActorLabel(TEXT("GopherGIS_Buildings")); //Name shown in Outliner
	Actor->SetFolderPath(TEXT("GopherGIS")); //Outliner folder 
	Actor->MarkPackageDirty(); //Flag the level as modified
	Result.SpawnedActors.Add(Actor); //Record the actor in the result

	Result.bSuccess = true;
	Result.Message = FText::Format(
		LOCTEXT("BuildingsMeshBuilt", "Created one buildings mesh with {0} triangles."),
		FText::AsNumber(Mesh.NumTriangles()));
	return Result;
}

#undef LOCTEXT_NAMESPACE
