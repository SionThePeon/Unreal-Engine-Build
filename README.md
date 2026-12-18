# GopherGIS for Unreal Engine 5.8

Pick a spot on the map and GopherGIS builds an editable Unreal Landscape from real elevation data. It lays satellite imagery over the ground and can add buildings from OpenStreetMap.

If you've already built the project, skip to [your first map](#your-first-map).

## Setup

On Windows you'll need Unreal Engine 5.8, Visual Studio with C++ tools, CMake, Git and vcpkg. The commands below assume vcpkg is in `C:\vcpkg`. Use a Developer PowerShell window for Visual Studio so it can find CMake.

### 1. Get both repos

[UnrealIntegration](https://github.com/csci-3081-20-f26/UnrealIntegration) contains the bridge, a DLL that lets Unreal request imagery and buildings. It's a separate repo now. If you already have both folders, skip the clone.

From the folder **containing** `Unreal-Engine-Build`, run

```powershell
git clone https://github.com/csci-3081-20-f26/UnrealIntegration.git
```

Your folders should look like this.

```text
Projects/
  UnrealIntegration/
  Unreal-Engine-Build/
    GopherGIS/
      GopherGIS.uproject
```

### 2. Build the bridge

From that same parent folder, run

```powershell
Set-Location .\UnrealIntegration
C:\vcpkg\vcpkg.exe install curl:x64-windows pkgconf:x64-windows glfw3:x64-windows
cmake -S . -B build "-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake" "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" "-DPKG_CONFIG_EXECUTABLE=C:/vcpkg/installed/x64-windows/tools/pkgconf/pkgconf.exe"
cmake --build build --config Release --target fetch_test
```

Building `fetch_test` also builds the bridge and both data plugins. Run `.\build\unreal\bin\fetch_test.exe` to try a Minneapolis download before opening Unreal. Look for a count of tiles with images and a building triangle count.

After pulling bridge changes, close Unreal and rerun the last build command from `UnrealIntegration`.

### 3. Open the project

In `Unreal-Engine-Build\GopherGIS`, open `GopherGIS.uproject` and let Unreal build the modules if prompted. To build in Visual Studio, right-click the project file, generate Visual Studio project files, then open the solution and build **Development Editor** for **Win64**.

## Your first map

Watch how to [open GopherGIS from the toolbar or Window menu](docs/demos/open-gophergis.mp4) (11 seconds), then [preview a map and generate a landscape with buildings](docs/demos/generate-landscape.mp4) (41 seconds).

1. Open a level and choose **Window > GopherGIS**.
2. Try `44.972490, -93.235428` in Minneapolis. Set width and height to `0.5` miles each. The panel limits each side to 2 miles.
3. Check **Include buildings (OpenStreetMap)** if you want buildings. Click **Preview**. Yellow lines show where buildings will go. They won't appear on the ground texture.
4. Optionally check **Sun and Shadows** for directional sunlight or **Start First Person on Generate** to explore on foot. Both default to off. Ambient sky lighting stays on.
5. Click **Generate**. The editor centers the view on `GopherGIS_Terrain`. Buildings appear as one actor called `GopherGIS_Buildings`. **Building collision is automatic** and uses the walls and roofs.
6. Stop play if needed, then save the level and the new assets in **Content > GopherGIS**.

Changed the location, size or building selection? Click **Preview** again before generating.

### Exploring on foot

Use a perspective viewport. Generate waits for the Landscape and satellite texture before starting a temporary Play In Editor session. The player starts near the center on walkable ground, with a fallback above the center when a roof blocks the way.

| Input | Action |
|---|---|
| WASD and mouse | Walk and look around |
| Hold Left Shift | Sprint |
| Space | Jump |
| Escape | Release the mouse |
| Click the viewport | Resume movement |

Uncheck **Start First Person on Generate** to cancel a pending start or end the current walk. The editor restores the viewport when play ends. The character is temporary.

### Generating again

Generate updates the existing Landscape's base elevation. Use a separate Landscape edit layer for any sculpting you want to keep. Older projects with a GopherGIS plane get a Landscape in its place.

When building data is available, Generate updates the existing `GopherGIS_Buildings` mesh in the current level. Unchecking buildings leaves the existing mesh in place. Older duplicate actors are left untouched.

Generate requests higher-resolution imagery for the ground, up to 4096 pixels per side. If coverage is incomplete, it uses the clean preview image. The panel reports which texture was used.

## Troubleshooting

- **Missing `gophergis_bridge.dll`**. Check for `UnrealIntegration\build\unreal\bin\gophergis_bridge.dll`. If it's missing, repeat step 2. An old DLL under `Plugins\gophergis_bridge` won't be picked up.
- **Different folder layout**. Set `GOPHERGIS_DIR` to the UnrealIntegration repo before compiling. For a custom build, set `GOPHERGIS_BUILD_DIR` to the folder containing both `bin` and `plugins` before opening Unreal.
- **No buildings in the preview**. Check the box before previewing. Try a smaller area in a city. Large requests can fail, and some areas have little OpenStreetMap coverage.
- **Terrain looks too smooth**. Every heightmap has 505 x 505 samples. A smaller area puts those samples closer together. Detail also depends on the available elevation data.

## Terrain examples

These AWS heightmaps show how the ground changes within each area. Lighter pixels mean higher ground. Each image has its own height range.

| Minneapolis, Minnesota | Mount Everest |
| --- | --- |
| ![Minneapolis heightmap](terrain-sample.png) | ![Mount Everest heightmap](docs/images/everest-heightmap.png) |
| `44.972490, -93.235428` | `27.988100, 86.925000` |
| 1.43 x 0.88 miles | 1.70 x 1.70 miles |

## Manual Landscape import

You can skip this if you use **Generate**. To get a heightmap without opening Unreal, run these commands from `Unreal-Engine-Build` in Windows PowerShell.

```powershell
New-Item -ItemType Directory -Path build -Force | Out-Null
.\tools\Export-TerrariumLandscape.ps1 -Latitude 44.972490 -Longitude -93.235428 -WidthMiles 1.43 -HeightMiles 0.88 -Output build\terrain-sample.png
```

Keep the PNG and JSON together. The PNG holds the shape of the ground. The JSON tells Unreal how big and how high it should be.

1. In **Landscape > Manage > New Landscape > Import from File**, select the 16-bit PNG. Use 505 x 505 pixels, 63 quads per section, one section per component and 8 x 8 components.
2. Open the JSON. Under `landscape`, use `eastWestScale`, `northSouthScale` and `zScale` for X, Y and Z scale. Set the actor's Z location to `actorZCm`.
3. Start with zero rotation. The top left of the image is northwest. Check a landmark if you're lining up your own imagery.

See the [plugin README](GopherGIS/Plugins/GopherGIS_Plugin/README.md) for how the imagery, terrain and buildings fit together.
