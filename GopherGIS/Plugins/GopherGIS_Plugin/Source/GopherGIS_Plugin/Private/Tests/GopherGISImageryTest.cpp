#include "GopherGISImagery.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGopherImageryTest, "GopherGIS.Imagery.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGopherImageryTest::RunTest(const FString&)
{
	// Four 4x4 tiles meet at (0,0). The crop cuts two columns from each side.
	FGopherGISFetchResult Data;
	for (int32 I = 0; I < 4; ++I)
	{
		auto& Tile = Data.Tiles.AddDefaulted_GetRef();
		Tile.X = I % 2;
		Tile.Y = I / 2;
		Tile.Zoom = 1;
		Tile.Width = Tile.Height = 4;
		Tile.Pixels.Init(I + 1, 4 * 4 * 4);
	}
	Data.Buildings.LatLonHeight = {{0,-45,0}, {0,45,0}, {0,-45,4}};
	Data.Buildings.Indices = {0,1,2};
	const FVector4d Bounds(45,-90,-45,90);
	auto Preview = FGopherGISImagery::ComposePreview(MoveTemp(Data), Bounds, true);
	if (!TestEqual(TEXT("Cropped image dimensions"), Preview.Image.Size, FIntPoint(4,4)))
		return false;
	const auto& Ground = Preview.Image.Pixels;
	if (!TestEqual(TEXT("RGBA buffer size"), Ground.Num(), 64))
		return false;
	for (int32 Y = 0; Y < 4; ++Y)
		for (int32 X = 0; X < 4; ++X)
			TestEqual(TEXT("Clean ground pixels across both seams"), int32(Ground[4 * (4 * Y + X)]), 1 + X / 2 + 2 * (Y / 2));
	TestTrue(TEXT("Outline appears only on the panel"), Preview.Overlay.Num() == Ground.Num() && Preview.Overlay != Ground);
	auto Empty = FGopherGISImagery::ComposePreview({}, Bounds, false);
	TestTrue(TEXT("Empty input reports an error"), Empty.Image.Pixels.IsEmpty() && !Empty.Message.IsEmpty());
	return true;
}
#endif
