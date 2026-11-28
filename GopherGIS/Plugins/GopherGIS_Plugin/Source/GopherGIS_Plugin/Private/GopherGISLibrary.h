#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"

// The bridge's C functions, from the shared submodule (Unreal-Engine-Build/Plugins/gophergis_bridge).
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
 * Loads the GopherGIS bridge (gophergis_bridge.dll, built from the shared
 * submodule's main.cpp) at runtime and calls its C functions.
 *
 * By default it uses the submodule's build folder:
 *   Unreal-Engine-Build/Plugins/gophergis_bridge/build/bin/gophergis_bridge.dll
 *   Unreal-Engine-Build/Plugins/gophergis_bridge/build/plugins/bin/ggis_arcgis.dll
 * Set the GOPHERGIS_BUILD_DIR environment variable to use another build folder.
 *
 * Thread-safe. FetchTiles downloads data, so call it off the game thread.
 */
class FGopherGISLibrary
{
public:
	~FGopherGISLibrary();

	/** Loads the DLL and the GopherGIS plugins. FetchTiles calls this for you the first time. */
	bool Load(FString& OutError);
	void Unload();

	/** Asks GopherGIS for the box between two corners (degrees). Blocks until the tiles download. */
	bool FetchTiles(double TopLeftLat, double TopLeftLon, double BotRightLat, double BotRightLon,
		TArray<FGopherGISTile>& OutTiles, FString& OutError);

	/** The GopherGIS build folder, as an absolute path. */
	static FString GetBuildDir();

private:
	bool LoadLocked(FString& OutError);
	void UnloadLocked();

	template <typename T>
	bool BindFunction(T& OutFunction, const TCHAR* Name, FString& OutError);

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
};
