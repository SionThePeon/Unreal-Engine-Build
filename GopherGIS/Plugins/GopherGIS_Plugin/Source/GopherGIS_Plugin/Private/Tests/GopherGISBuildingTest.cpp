#include "GopherGISBuildingBuilder.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGopherBuildingFacesTest, "GopherGIS.Buildings.Faces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGopherBuildingFacesTest::RunTest(const FString&)
{
	FGopherGISBuildingMesh Mesh;
	TArray<FVector> Points;
	auto Add = [&](FVector P, float Height)
	{
		Mesh.LatLonHeight.Add(FVector3f(0, 0, Height));
		return Points.Add(P + FVector(0, 0, Height * 100));
	};
	for (int32 Direction : {1, -1})
	{
		const double Z = Direction * 50.0;
		FVector Ring[] = {{0,0,Z},{300,0,Z+20},{0,300,Z+40}};
		if (Direction < 0)
			Swap(Ring[1], Ring[2]);
		for (int32 I = 0; I < 3; ++I)
		{
			const FVector A = Ring[I], B = Ring[(I+1)%3];
			const int32 V = Add(A, 0);
			Add(B, 0);
			Add(A, 4);
			Add(B, 4);
			Mesh.Indices.Append({V,V+1,V+2,V+2,V+1,V+3});
		}
		for (FVector P : Ring)
			Mesh.Indices.Add(Add(P, 4));
	}

	TArray<int32> Faces = Mesh.Indices;
	FGopherGISBuildingBuilder::OrientBuildingFaces(Mesh, Points, Faces);
	for (int32 I = 0; I < Faces.Num(); I += 3)
	{
		const FVector A = Points[Faces[I]], B = Points[Faces[I+1]], C = Points[Faces[I+2]];
		const FVector N = FVector::CrossProduct(C-A, B-A).GetSafeNormal();
		if (I % 21 == 18)
			TestTrue(TEXT("Roof faces up"), N.Z > 0.999);
		else
			TestTrue(TEXT("Wall faces away from interior"), FVector::DotProduct(N, A - FVector(100,100,0)) > 0);
		for (int32 K = I; K < I+3; ++K)
			if (Mesh.LatLonHeight[Faces[K]].Z > 0)
				TestEqual(TEXT("Eaves and roof share highest ground reference"), Points[Faces[K]].Z, I < 21 ? 490.0 : 390.0);
	}
	return true;
}
#endif
