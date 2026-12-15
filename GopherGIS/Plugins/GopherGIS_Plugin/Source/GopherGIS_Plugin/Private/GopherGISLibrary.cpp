#include "GopherGISLibrary.h"

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

DEFINE_LOG_CATEGORY_STATIC(LogGopherGIS, Log, All);

namespace
{
#if PLATFORM_WINDOWS
	const TCHAR* GGISLibraryFileName = TEXT("gophergis_bridge.dll");
#elif PLATFORM_MAC
	const TCHAR* GGISLibraryFileName = TEXT("libgophergis_bridge.dylib");
#else
	const TCHAR* GGISLibraryFileName = TEXT("libgophergis_bridge.so");
#endif
	// The bridge's build puts the library in bin/ on every platform.
	const TCHAR* GGISLibrarySubdir = TEXT("bin");

	// Layer names, as the GopherGIS plugins register them.
	const char* ImageryLayer = "ArcGIS Satellite";
	const char* BuildingsLayer = "Open Street Map - Buildings";
	const char* RoutesLayer = "Open Street Map - Routes";
	const char* BuildingsMeshName = "Buildings";
}

FGopherGISLibrary::~FGopherGISLibrary()
{
	Unload();
}

FString FGopherGISLibrary::GetBuildDir()
{
	const FString FromEnvironment = FPlatformMisc::GetEnvironmentVariable(TEXT("GOPHERGIS_BUILD_DIR"));
	if (!FromEnvironment.IsEmpty())
	{
		return FPaths::ConvertRelativePathToFull(FromEnvironment);
	}

	// GOPHERGIS_SOURCE_DIR is the UnrealIntegration checkout that GopherGIS_Plugin.Build.cs found.
	// Its build puts the bridge and the plugins it loads in build/unreal.
	FString BuildDir = FPaths::Combine(FString(UTF8_TO_TCHAR(GOPHERGIS_SOURCE_DIR)), TEXT("build"), TEXT("unreal"));
	FPaths::NormalizeDirectoryName(BuildDir);
	return BuildDir;
}

bool FGopherGISLibrary::Load(FString& OutError)
{
	FScopeLock Lock(&Mutex);
	return LoadLocked(OutError);
}

void FGopherGISLibrary::Unload()
{
	FScopeLock Lock(&Mutex);
	UnloadLocked();
}

template <typename T>
bool FGopherGISLibrary::BindFunction(T& OutFunction, const TCHAR* Name, FString& OutError)
{
	OutFunction = reinterpret_cast<T>(FPlatformProcess::GetDllExport(DllHandle, Name));
	if (!OutFunction)
	{
		OutError = FString::Printf(TEXT("%s doesn't export %s. Rebuild GopherGIS."), GGISLibraryFileName, Name);
		return false;
	}
	return true;
}

template <typename T>
void FGopherGISLibrary::BindOptionalFunction(T& OutFunction, const TCHAR* Name)
{
	OutFunction = reinterpret_cast<T>(FPlatformProcess::GetDllExport(DllHandle, Name));
	if (!OutFunction)
	{
		UE_LOG(LogGopherGIS, Warning, TEXT("%s doesn't export %s. Buildings need a newer bridge: rebuild UnrealIntegration."),
			GGISLibraryFileName, Name);
	}
}

bool FGopherGISLibrary::LoadLocked(FString& OutError)
{
	if (Context)
	{
		return true;
	}

	const FString BuildDir = GetBuildDir();
	const FString DllDir = FPaths::Combine(BuildDir, GGISLibrarySubdir);
	const FString DllPath = FPaths::Combine(DllDir, GGISLibraryFileName);
	const FString PluginDir = FPaths::Combine(BuildDir, TEXT("plugins"));
	const FString PluginBinDir = FPaths::Combine(PluginDir, TEXT("bin"));

	if (!FPaths::FileExists(DllPath))
	{
		OutError = FString::Printf(
			TEXT("Couldn't find %s.\nBuild the UnrealIntegration repo (see its README; the bridge is in external/unreal), or set GOPHERGIS_BUILD_DIR to a folder with bin/ and plugins/ from that build."),
			*DllPath);
		UE_LOG(LogGopherGIS, Error, TEXT("%s"), *OutError);
		return false;
	}

	// Lets Windows find what the GopherGIS DLLs depend on (libcurl etc., next to the bridge DLL).
	// Windows only searches the most recently pushed folder, so the libcurl folder (DllDir) goes last.
	FPlatformProcess::PushDllDirectory(*PluginBinDir);
	FPlatformProcess::PushDllDirectory(*DllDir);

	DllHandle = FPlatformProcess::GetDllHandle(*DllPath);
	bool bOk = DllHandle != nullptr;
	if (!bOk)
	{
		OutError = FString::Printf(TEXT("Couldn't load %s. A DLL it depends on may be missing."), *DllPath);
	}

	bOk = bOk
		&& BindFunction(CreateFn, TEXT("ggis_create"), OutError)
		&& BindFunction(DestroyFn, TEXT("ggis_destroy"), OutError)
		&& BindFunction(CreateSceneCornersFn, TEXT("ggis_create_scene_corners"), OutError)
		&& BindFunction(DestroySceneFn, TEXT("ggis_destroy_scene"), OutError)
		&& BindFunction(TileCountFn, TEXT("ggis_tile_count"), OutError)
		&& BindFunction(TileInfoFn, TEXT("ggis_tile_info"), OutError)
		&& BindFunction(TileCopyPixelsFn, TEXT("ggis_tile_copy_pixels"), OutError);

	if (bOk)
	{
		BindOptionalFunction(SetLayerEnabledFn, TEXT("ggis_set_layer_enabled"));
		BindOptionalFunction(MeshCountFn, TEXT("ggis_mesh_count"));
		BindOptionalFunction(MeshNameFn, TEXT("ggis_mesh_name"));
		BindOptionalFunction(MeshInfoFn, TEXT("ggis_mesh_info"));
		BindOptionalFunction(MeshCopyVerticesFn, TEXT("ggis_mesh_copy_vertices"));
		BindOptionalFunction(MeshCopyIndicesFn, TEXT("ggis_mesh_copy_indices"));
	}

	if (bOk)
	{
		// ggis_create loads the GopherGIS plugins (ggis_arcgis.dll, ggis_osm.dll) from <PluginDir>/bin.
		auto AnsiPluginDir = StringCast<ANSICHAR>(*PluginDir);
		Context = CreateFn(AnsiPluginDir.Get());
		if (!Context)
		{
			OutError = FString::Printf(TEXT("ggis_create couldn't load the GopherGIS plugins from %s."), *PluginBinDir);
			bOk = false;
		}
	}

	FPlatformProcess::PopDllDirectory(*DllDir);
	FPlatformProcess::PopDllDirectory(*PluginBinDir);

	if (!bOk)
	{
		UE_LOG(LogGopherGIS, Error, TEXT("%s"), *OutError);
		UnloadLocked();
		return false;
	}

	UE_LOG(LogGopherGIS, Log, TEXT("Loaded GopherGIS from %s"), *DllPath);
	return true;
}

void FGopherGISLibrary::UnloadLocked()
{
	if (Context && DestroyFn)
	{
		DestroyFn(Context);
	}
	Context = nullptr;

	if (DllHandle)
	{
		FPlatformProcess::FreeDllHandle(DllHandle);
		DllHandle = nullptr;
	}

	CreateFn = nullptr;
	DestroyFn = nullptr;
	CreateSceneCornersFn = nullptr;
	DestroySceneFn = nullptr;
	TileCountFn = nullptr;
	TileInfoFn = nullptr;
	TileCopyPixelsFn = nullptr;
	SetLayerEnabledFn = nullptr;
	MeshCountFn = nullptr;
	MeshNameFn = nullptr;
	MeshInfoFn = nullptr;
	MeshCopyVerticesFn = nullptr;
	MeshCopyIndicesFn = nullptr;
}

bool FGopherGISLibrary::SetLayerEnabledLocked(const char* Name, bool bEnabled, FString& OutError)
{
	if (!SetLayerEnabledFn)
	{
		OutError = TEXT("This GopherGIS bridge can't turn layers on or off, so it can't fetch buildings. Rebuild the UnrealIntegration repo.");
		return false;
	}
	if (SetLayerEnabledFn(Context, Name, bEnabled ? 1 : 0) <= 0)
	{
		OutError = FString::Printf(
			TEXT("GopherGIS has no \"%s\" layer. Rebuild UnrealIntegration so build/unreal/plugins has the plugin for it."),
			UTF8_TO_TCHAR(Name));
		return false;
	}
	return true;
}

void FGopherGISLibrary::CopyBuildingsLocked(void* Scene, FGopherGISBuildingMesh& OutBuildings)
{
	OutBuildings = FGopherGISBuildingMesh();
	if (!MeshCountFn || !MeshNameFn || !MeshInfoFn || !MeshCopyVerticesFn || !MeshCopyIndicesFn)
	{
		return;
	}

	const int32 MeshCount = MeshCountFn(Scene);
	for (int32 MeshIndex = 0; MeshIndex < MeshCount; MeshIndex++)
	{
		char Name[128] = {};
		int32 VertexCount = 0;
		int32 IndexCount = 0;
		if (MeshNameFn(Scene, MeshIndex, Name, UE_ARRAY_COUNT(Name)) < 0
			|| FCStringAnsi::Strcmp(Name, BuildingsMeshName) != 0
			|| MeshInfoFn(Scene, MeshIndex, &VertexCount, &IndexCount) != 0
			|| VertexCount <= 0 || IndexCount <= 0)
		{
			continue;
		}

		TArray<float> Vertices;
		Vertices.SetNumUninitialized(VertexCount * 3);
		TArray<int32> Indices;
		Indices.SetNumUninitialized(IndexCount);
		if (MeshCopyVerticesFn(Scene, MeshIndex, Vertices.GetData(), Vertices.Num()) < 0
			|| MeshCopyIndicesFn(Scene, MeshIndex, Indices.GetData(), Indices.Num()) < 0)
		{
			continue;
		}

		// Append, offsetting the indices, in case a layer ever adds more than one building mesh.
		const int32 FirstVertex = OutBuildings.LatLonHeight.Num();
		OutBuildings.LatLonHeight.Reserve(FirstVertex + VertexCount);
		for (int32 Vertex = 0; Vertex < VertexCount; Vertex++)
		{
			const FVector3f Point(Vertices[Vertex * 3], Vertices[Vertex * 3 + 1], Vertices[Vertex * 3 + 2]);
			OutBuildings.LatLonHeight.Add(Point);
			OutBuildings.MaxHeightMeters = FMath::Max(OutBuildings.MaxHeightMeters, Point.Z);
		}
		OutBuildings.Indices.Reserve(OutBuildings.Indices.Num() + IndexCount);
		for (const int32 Index : Indices)
		{
			if (Index >= 0 && Index < VertexCount)
			{
				OutBuildings.Indices.Add(FirstVertex + Index);
			}
		}
		// Drop a partial triangle if any index was out of range.
		OutBuildings.Indices.SetNum(OutBuildings.Indices.Num() / 3 * 3);
	}
}

bool FGopherGISLibrary::Fetch(const FGopherGISFetchRequest& Request, FGopherGISFetchResult& OutResult, FString& OutError)
{
	FScopeLock Lock(&Mutex);
	OutResult = FGopherGISFetchResult();

	if (!LoadLocked(OutError))
	{
		return false;
	}

	// Choose the layers for this scene. The OpenStreetMap plugin turns its layers on by
	// default, so switch them off unless buildings were asked for. Routes aren't used.
	if (SetLayerEnabledFn)
	{
		SetLayerEnabledFn(Context, ImageryLayer, Request.bImagery ? 1 : 0);
		SetLayerEnabledFn(Context, RoutesLayer, 0);
		SetLayerEnabledFn(Context, BuildingsLayer, 0);
	}
	if (Request.bBuildings && !SetLayerEnabledLocked(BuildingsLayer, true, OutError))
	{
		UE_LOG(LogGopherGIS, Error, TEXT("%s"), *OutError);
		return false;
	}

	// GopherGIS builds the scene here: the ArcGIS plugin downloads imagery tiles and the
	// OpenStreetMap plugin downloads and triangulates the buildings.
	void* Scene = CreateSceneCornersFn(Context,
		static_cast<float>(Request.TopLeftLat), static_cast<float>(Request.TopLeftLon),
		static_cast<float>(Request.BotRightLat), static_cast<float>(Request.BotRightLon));
	if (!Scene)
	{
		OutError = TEXT("GopherGIS couldn't build a scene for that box. Top Left must be north-west of Bot Right.");
		UE_LOG(LogGopherGIS, Error, TEXT("%s"), *OutError);
		return false;
	}

	const int32 TileCount = Request.bImagery ? TileCountFn(Scene) : 0;
	for (int32 Index = 0; Index < TileCount; Index++)
	{
		FGopherGISTile Tile;
		if (TileInfoFn(Scene, Index, &Tile.X, &Tile.Y, &Tile.Zoom, &Tile.Width, &Tile.Height) != 0)
		{
			continue;
		}
		if (Tile.Width > 0 && Tile.Height > 0)
		{
			Tile.Pixels.SetNumUninitialized(Tile.Width * Tile.Height * 4);
			if (TileCopyPixelsFn(Scene, Index, Tile.Pixels.GetData(), Tile.Pixels.Num()) < 0)
			{
				Tile.Pixels.Reset();
			}
		}
		OutResult.Tiles.Add(MoveTemp(Tile));
	}

	if (Request.bBuildings)
	{
		CopyBuildingsLocked(Scene, OutResult.Buildings);
	}

	// Destroy the scene before the context (the context lives until Unload).
	DestroySceneFn(Scene);

	UE_LOG(LogGopherGIS, Log, TEXT("Fetched %d GopherGIS tile(s) and %d building triangle(s)."),
		OutResult.Tiles.Num(), OutResult.Buildings.NumTriangles());
	return true;
}

bool FGopherGISLibrary::FetchTiles(double TopLeftLat, double TopLeftLon, double BotRightLat, double BotRightLon,
	TArray<FGopherGISTile>& OutTiles, FString& OutError)
{
	FGopherGISFetchRequest Request;
	Request.TopLeftLat = TopLeftLat;
	Request.TopLeftLon = TopLeftLon;
	Request.BotRightLat = BotRightLat;
	Request.BotRightLon = BotRightLon;
	FGopherGISFetchResult Result;
	const bool bOk = Fetch(Request, Result, OutError);
	OutTiles = MoveTemp(Result.Tiles);
	return bOk;
}
