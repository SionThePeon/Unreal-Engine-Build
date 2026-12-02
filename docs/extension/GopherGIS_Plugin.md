# GopherGIS_Plugin

The GopherGIS Unreal Editor plugin previews ArcGIS imagery for a rectangular area. Enter a center coordinate and dimensions in miles, and the plugin fetches the tiles through GopherGIS and combines them into a preview image.

## Build on Windows

You need Unreal Engine 5.8, Visual Studio with the C++ build tools for Unreal, Git, CMake, and vcpkg with `curl:x64-windows`.

1. From the root of this repository, initialize the shared bridge submodule.

   ```powershell
   git submodule update --init --recursive
   ```

2. Get a separate checkout of [UnrealIntegration](https://github.com/csci-3081-20-f26/UnrealIntegration), which provides the native GopherGIS source. Follow the [bridge README's Windows build instructions](https://github.com/MikeThorUMN/Shared-Plugins/blob/da5da33c086ce4674e284987765a7e4fd84f0dd2/gophergis_bridge/README.md#build-windows) to build that checkout first, then build the bridge from `Plugins/gophergis_bridge`. Use **Release** for both native builds. Set CMake's `GOPHERGIS_DIR` to the UnrealIntegration checkout. The `GopherGIS/` folder in this repository contains the Unreal project.
3. From `Plugins/gophergis_bridge`, run `.\build\bin\fetch_test.exe` to verify that the bridge can retrieve tiles before opening Unreal.
4. From the root of this repository, build the Unreal editor target. Adjust the engine path to match your installation.

   ```powershell
   $UnrealEngineDir = 'C:\Program Files\Epic Games\UE_5.8'
   $GopherGISProject = (Resolve-Path '.\GopherGIS\GopherGIS.uproject').Path
   & "$UnrealEngineDir\Engine\Build\BatchFiles\Build.bat" GopherGISEditor Win64 Development "-Project=$GopherGISProject"
   ```

5. Open `GopherGIS/GopherGIS.uproject`. If **GopherGIS_Plugin** is disabled, enable it under **Edit → Plugins** and restart the editor.

## Preview imagery

1. In the level editor, select **Window → GopherGIS_Plugin** or click **GopherGIS_Plugin** in the level editor toolbar.
2. Enter the center coordinate as latitude, longitude. For a sample area, use `44.972490, -93.235428` with a width of `1.43` miles and a height of `0.88` miles.
3. Click **Preview**. The preview requires network access to fetch ArcGIS imagery. Width and height must be positive, and the entire area must stay within latitude −85° to 85° and longitude −180° to 180°.

## How the bridge is loaded

Unreal compiles against `Plugins/gophergis_bridge/gophergis_bridge.h` and loads the bridge DLL when you first request a preview. By default the editor looks in `Plugins/gophergis_bridge/build` for these files.

| Path relative to the bridge build folder | Purpose |
| --- | --- |
| `bin/gophergis_bridge.dll` | C API used by the Unreal plugin to request tiles and read their pixels |
| `bin/` | Also holds libcurl and its dependency DLLs |
| `plugins/bin/ggis_arcgis.dll` | GopherGIS plugin that retrieves ArcGIS imagery |

If you built the bridge in a different directory, set the `GOPHERGIS_BUILD_DIR` environment variable to that bridge build folder before launching the editor. Close the editor before rebuilding the bridge so Windows releases the loaded DLLs.
