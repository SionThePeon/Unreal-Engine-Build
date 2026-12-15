#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"

// The bridge's C functions, from the UnrealIntegration repo (external/unreal/gophergis_bridge.h).
#include "gophergis_bridge.h"

/** One map tile returned by GopherGIS. Pixels are RGBA, 8 bits per channel. */
struct FGopherGISTile
{
	int32 X = 0;
	int32 Y = 0;
	int32 Zoom = 0;
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Pixels;
};

/**
 * Buildings returned by GopherGIS's OpenStreetMap plugin, as one triangle mesh:
 * walls plus flat roofs for every building in the area.
 * Use FGopherGISBuildingBuilder::ToLocalCm to place a vertex next to the generated terrain.
 */
struct FGopherGISBuildingMesh
{
	/** One entry per vertex: X = latitude, Y = longitude (degrees), Z = height above the ground (meters). */
	TArray<FVector3f> LatLonHeight;
	/** Three indices per triangle, into LatLonHeight. */
	TArray<int32> Indices;
	/** The tallest building, in meters. */
	float MaxHeightMeters = 0.0f;

	int32 NumTriangles() const { return Indices.Num() / 3; }
	bool IsEmpty() const { return Indices.IsEmpty(); }
};

/** What to ask GopherGIS for. The box is given by its north-west and south-east corners (degrees). */
struct FGopherGISFetchRequest
{
	double TopLeftLat = 0.0;
	double TopLeftLon = 0.0;
	double BotRightLat = 0.0;
	double BotRightLon = 0.0;
	/** Satellite imagery tiles (ArcGIS). */
	bool bImagery = true;
	/** Building meshes (OpenStreetMap). */
	bool bBuildings = false;
};

/** What GopherGIS returned for an FGopherGISFetchRequest. */
struct FGopherGISFetchResult
{
	TArray<FGopherGISTile> Tiles;
	FGopherGISBuildingMesh Buildings;
};

/**
 * Loads the GopherGIS bridge (gophergis_bridge.dll, built from the UnrealIntegration
 * repo's external/unreal/main.cpp) at runtime and calls its C functions.
 *
 * By default it uses that repo's build folder:
 *   UnrealIntegration/build/unreal/bin/gophergis_bridge.dll
 *   UnrealIntegration/build/unreal/plugins/bin/ggis_arcgis.dll   (imagery)
 *   UnrealIntegration/build/unreal/plugins/bin/ggis_osm.dll      (buildings)
 * Set the GOPHERGIS_BUILD_DIR environment variable to use another build folder.
 *
 * Thread-safe. Fetch and FetchTiles download data, so call them off the game thread.
 */
class FGopherGISLibrary
{
public:
	~FGopherGISLibrary();

	/** Loads the DLL and the GopherGIS plugins. FetchTiles calls this for you the first time. */
	bool Load(FString& OutError);
	void Unload();

	/** Asks GopherGIS for imagery and/or buildings in one box. Blocks until the data downloads. */
	bool Fetch(const FGopherGISFetchRequest& Request, FGopherGISFetchResult& OutResult, FString& OutError);

	/** Imagery only. Same as Fetch with bImagery = true and bBuildings = false. */
	bool FetchTiles(double TopLeftLat, double TopLeftLon, double BotRightLat, double BotRightLon,
		TArray<FGopherGISTile>& OutTiles, FString& OutError);

	/** The GopherGIS build folder, as an absolute path. */
	static FString GetBuildDir();

private:
	bool LoadLocked(FString& OutError);
	void UnloadLocked();

	template <typename T>
	bool BindFunction(T& OutFunction, const TCHAR* Name, FString& OutError);
	template <typename T>
	void BindOptionalFunction(T& OutFunction, const TCHAR* Name);

	/** Turns a layer on or off. False (with OutError set) if the bridge or plugin doesn't have it. */
	bool SetLayerEnabledLocked(const char* Name, bool bEnabled, FString& OutError);
	void CopyBuildingsLocked(void* Scene, FGopherGISBuildingMesh& OutBuildings);

	FCriticalSection Mutex;
	void* DllHandle = nullptr;
	void* Context = nullptr;

	// Function types come from gophergis_bridge.h, so both sides use one definition.
	ggis_create_fn CreateFn = nullptr;
	ggis_destroy_fn DestroyFn = nullptr;
	ggis_create_scene_corners_fn CreateSceneCornersFn = nullptr;
	ggis_destroy_scene_fn DestroySceneFn = nullptr;
	ggis_tile_count_fn TileCountFn = nullptr;
	ggis_tile_info_fn TileInfoFn = nullptr;
	ggis_tile_copy_pixels_fn TileCopyPixelsFn = nullptr;

	// Layer and mesh functions. Optional, so an older bridge still gives imagery.
	ggis_set_layer_enabled_fn SetLayerEnabledFn = nullptr;
	ggis_mesh_count_fn MeshCountFn = nullptr;
	ggis_mesh_name_fn MeshNameFn = nullptr;
	ggis_mesh_info_fn MeshInfoFn = nullptr;
	ggis_mesh_copy_vertices_fn MeshCopyVerticesFn = nullptr;
	ggis_mesh_copy_indices_fn MeshCopyIndicesFn = nullptr;
};
