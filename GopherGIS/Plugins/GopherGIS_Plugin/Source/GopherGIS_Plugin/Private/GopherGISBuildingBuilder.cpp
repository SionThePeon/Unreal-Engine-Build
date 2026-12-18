#include "GopherGISBuildingBuilder.h"

#include "Engine/World.h"
#include "Engine/Level.h"
#include "GameFramework/Actor.h"

#include "ProceduralMeshComponent.h"
#include "LandscapeProxy.h"
#include "Materials/MaterialInterface.h"

#define LOCTEXT_NAMESPACE "GopherGISBuildingBuilder"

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

// BuildingLayer emits consecutive wall quads (A, B, topA / topA, B, topB)
// followed by independent roof triangles for each OSM way.
void FGopherGISBuildingBuilder::OrientBuildingFaces(const FGopherGISBuildingMesh& Mesh, TArray<FVector>& Points, TArray<int32>& Tris)
{
	const auto IsRoof = [&](int32 I)
	{
		return Mesh.LatLonHeight[Tris[I]].Z > 0 && Mesh.LatLonHeight[Tris[I+1]].Z > 0
			&& Mesh.LatLonHeight[Tris[I+2]].Z > 0;
	};
	int32 I = 0;
	while (I + 2 < Tris.Num())
	{
		const int32 Begin = I;
		double Area = 0;
		double Base = -DBL_MAX;
		const FVector Origin = Points[Tris[I]];
		while (I + 5 < Tris.Num() && !IsRoof(I) && Tris[I+2] == Tris[I+3] && Tris[I+1] == Tris[I+4])
		{
			const FVector A = Points[Tris[I]];
			const FVector B = Points[Tris[I+1]];
			Area += FVector::CrossProduct(A - Origin, B - Origin).Z;
			Base = FMath::Max3(Base, A.Z, B.Z);
			I += 6;
			if (B.Equals(Origin, 0.01))
				break;
		}
		const int32 Roof = I;
		while (I + 2 < Tris.Num() && IsRoof(I))
			I += 3;
		if (I == Begin)
		{
			// Unrecognized triangle layout. Preserve the bridge's original conversion.
			Swap(Tris[I+1], Tris[I+2]);
			I += 3;
			continue;
		}
		for (int32 T = Begin; T < I; T += 3)
		{
			// Keep the feet on the terrain, but give the eaves and roof one elevation.
			if (Roof > Begin)
			{
				for (int32 K = T; K < T + 3; ++K)
				{
					const int32 V = Tris[K];
					if (Mesh.LatLonHeight[V].Z > 0)
						Points[V].Z = Base + Mesh.LatLonHeight[V].Z * 100.0;
				}
			}
			const FVector& A = Points[Tris[T]];
			const bool Flip = T < Roof ? Area >= 0 :
				FVector::CrossProduct(Points[Tris[T+1]] - A, Points[Tris[T+2]] - A).Z > 0;
			if (Flip)
				Swap(Tris[T+1], Tris[T+2]);
		}
	}
}

namespace
{
	double GroundHeight(ALandscapeProxy* Landscape, const FVector& Point, double Fallback)
	{
		if (!Landscape)
			return Fallback;
		auto Height = Landscape->GetHeightAtLocation(Point, EHeightfieldSource::Complex);
		if (!Height)
			Height = Landscape->GetHeightAtLocation(Point, EHeightfieldSource::Editor);
		return Height ? double(*Height) : Fallback;
	}

	FVector CreateBuildingVertices(const FGopherGISBuildingRequest& Request, TArray<FVector>& Positions)
	{
		auto* Landscape = Cast<ALandscapeProxy>(Request.Terrain);
		// Wall and roof triangles repeat the same footprint coordinates.
		TMap<FVector2f, FVector> Ground;
		FBox Bounds(ForceInit);
		Positions.Reserve(Request.Buildings->LatLonHeight.Num());
		for (const FVector3f& Vertex : Request.Buildings->LatLonHeight)
		{
			const FVector2f Key(Vertex.X, Vertex.Y);
			FVector* Base = Ground.Find(Key);
			if (!Base)
			{
				FVector Point = FGopherGISBuildingBuilder::ToWorld(Request, FVector3f(Vertex.X, Vertex.Y, 0));
				Point.Z = GroundHeight(Landscape, Point, Request.TerrainCenter.Z);
				Base = &Ground.Add(Key, Point);
				Bounds += Point;
			}
			Positions.Add(*Base + FVector(0, 0, Vertex.Z * 100.0));
		}

		const FVector Pivot(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Min.Z);
		for (FVector& Point : Positions)
			Point -= Pivot;
		return Pivot;
	}

	TArray<FVector> CalculateNormals(const TArray<FVector>& Points, const TArray<int32>& Tris)
	{
		TArray<FVector> Normals;
		Normals.Init(FVector::ZeroVector, Points.Num());
		for (int32 I = 0; I + 2 < Tris.Num(); I += 3)
		{
			const int32 A = Tris[I], B = Tris[I + 1], C = Tris[I + 2];
			const FVector Face = FVector::CrossProduct(Points[C] - Points[A], Points[B] - Points[A]).GetSafeNormal();
			Normals[A] += Face;
			Normals[B] += Face;
			Normals[C] += Face;
		}
		for (FVector& Normal : Normals)
			Normal.Normalize();
		return Normals;
	}

	const FName BuildingTag(TEXT("GopherGIS.GeneratedBuildings"));

	UProceduralMeshComponent* FindOrCreateBuildingMesh(UWorld& World, const FVector& Pivot)
	{
		if (AActor* Actor = FGopherGISBuildingBuilder::FindGenerated(World))
		{
			Actor->Modify();
			Actor->Tags.AddUnique(BuildingTag);
			auto* Mesh = CastChecked<UProceduralMeshComponent>(Actor->GetRootComponent());
			Mesh->Modify();
			return Mesh;
		}

		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transactional;
		AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform(Pivot), Params);
		if (!Actor)
			return nullptr;
		Actor->Tags.Add(BuildingTag);
		auto* Component = NewObject<UProceduralMeshComponent>(Actor, TEXT("BuildingsMesh"), RF_Transactional);
		Actor->SetRootComponent(Component);
		Actor->AddInstanceComponent(Component);
		return Component;
	}
}

AActor* FGopherGISBuildingBuilder::FindGenerated(UWorld& World)
{
	for (AActor* Actor : World.GetCurrentLevel()->Actors)
	{
		if (!IsValid(Actor) || Actor->GetClass() != AActor::StaticClass())
			continue;
		// Levels saved before the generation tag used this folder and label.
		if (!Actor->ActorHasTag(BuildingTag) &&
			!(Actor->GetFolderPath() == FName(TEXT("GopherGIS")) && Actor->GetActorLabel() == TEXT("GopherGIS_Buildings")))
			continue;
		auto* Mesh = Cast<UProceduralMeshComponent>(Actor->GetRootComponent());
		if (Mesh && Mesh->GetFName() == FName(TEXT("BuildingsMesh")))
			return Actor;
	}
	return nullptr;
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
	TArray<FVector> Positions;
	const FVector Pivot = CreateBuildingVertices(Request, Positions);
	TArray<int32> Tris = Mesh.Indices;
	OrientBuildingFaces(Mesh, Positions, Tris);
	const TArray<FVector> Normals = CalculateNormals(Positions, Tris);

	auto* Component = FindOrCreateBuildingMesh(*World, Pivot);
	if (!Component)
	{
		Result.Message = LOCTEXT("BuildingSpawnFailed", "Unreal could not place the building in the level.");
		return Result;
	}

	// Use the existing walls and roofs for simple queries such as character movement.
	Component->bUseComplexAsSimpleCollision = true;
	Component->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Component->SetCastShadow(true);
	Component->SetWorldTransform(FTransform(Pivot));
	Component->CreateMeshSection(0, Positions, Tris, Normals, TArray<FVector2D>(), TArray<FColor>(),
		TArray<FProcMeshTangent>(), true);

	if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		Component->SetMaterial(0, Material);
	}

	// Register only once the mesh has valid bounds for navigation and collision.
	if (!Component->IsRegistered())
		Component->RegisterComponent();

	AActor* Actor = Component->GetOwner();
	Actor->SetActorLabel(TEXT("GopherGIS_Buildings"));
	Actor->SetFolderPath(TEXT("GopherGIS"));
	Actor->MarkPackageDirty();
	Result.SpawnedActors.Add(Actor);

	Result.bSuccess = true;
	Result.Message = FText::Format(
		LOCTEXT("BuildingsMeshBuilt", "Created one buildings mesh with {0} triangles."),
		FText::AsNumber(Mesh.NumTriangles()));
	return Result;
}

#undef LOCTEXT_NAMESPACE
