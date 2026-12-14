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
		// ggis_create loads the GopherGIS plugins (ggis_arcgis.dll) from <PluginDir>/bin.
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
}

bool FGopherGISLibrary::FetchTiles(double TopLeftLat, double TopLeftLon, double BotRightLat, double BotRightLon,
	TArray<FGopherGISTile>& OutTiles, FString& OutError)
{
	FScopeLock Lock(&Mutex);
	OutTiles.Reset();

	if (!LoadLocked(OutError))
	{
		return false;
	}

	// GopherGIS builds the scene here and the ArcGIS plugin downloads its tiles.
	void* Scene = CreateSceneCornersFn(Context,
		static_cast<float>(TopLeftLat), static_cast<float>(TopLeftLon),
		static_cast<float>(BotRightLat), static_cast<float>(BotRightLon));
	if (!Scene)
	{
		OutError = TEXT("GopherGIS couldn't build a scene for that box. Top Left must be north-west of Bot Right.");
		UE_LOG(LogGopherGIS, Error, TEXT("%s"), *OutError);
		return false;
	}

	const int32 TileCount = TileCountFn(Scene);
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
		OutTiles.Add(MoveTemp(Tile));
	}

	// Destroy the scene before the context (the context lives until Unload).
	DestroySceneFn(Scene);

	UE_LOG(LogGopherGIS, Log, TEXT("Fetched %d GopherGIS tile(s)."), OutTiles.Num());
	return true;
}
