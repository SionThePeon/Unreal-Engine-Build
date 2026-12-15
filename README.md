# Unreal-Engine-Build
Unreal Editor project for the GopherGIS plugin.

## Setup

The plugin gets its data through the GopherGIS bridge, which is built in the UnrealIntegration repo
(`external/unreal`). Clone that repo **next to this one** and build it first:

```
D:\Projects\UnrealIntegration          (or UnrealIntegration-main)
D:\Projects\Unreal-Engine-Build
```

1. Build UnrealIntegration as its README describes. On Windows, install the libraries with
   `C:\vcpkg\vcpkg install curl:x64-windows pkgconf:x64-windows glfw3:x64-windows`, then from that repo's root:
   ```powershell
   mkdir build; cd build
   cmake .. "-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake" "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" "-DPKG_CONFIG_EXECUTABLE=C:/vcpkg/installed/x64-windows/tools/pkgconf/pkgconf.exe"
   cmake --build . --config Release --target fetch_test
   ```
   This puts the bridge and the plugins it loads in `UnrealIntegration/build/unreal`.
2. Build and open this project (`GopherGIS/GopherGIS.uproject`). When it compiles, the plugin finds
   UnrealIntegration next to this repo, takes the bridge header from it, and loads the bridge from its
   `build/unreal` folder.

If UnrealIntegration is somewhere else, set the `GOPHERGIS_DIR` environment variable to its folder
before building. To load a bridge from a different build folder at runtime, set `GOPHERGIS_BUILD_DIR`
to a folder containing `bin/gophergis_bridge.dll` and `plugins/`.

## Generate textured terrain in GopherGIS

Enter the center as latitude and longitude, then enter width and height in miles. **Preview** caps each side at 2.0 miles. Once the satellite imagery appears, click **Generate**. On Windows, the plugin tries USGS 3DEP first and falls back to AWS Terrain Tiles when 3DEP data is unavailable. Try center `44.972490, -93.235428`, width `1.43`, and height `0.88`.

USGS 3DEP can produce more detailed terrain in U.S. areas with high-resolution coverage. The improvement depends on the local source data and the size of your selection. Both providers use a 505 × 505 heightmap, so smaller selections can preserve finer details. [USGS elevation products and coverage](https://www.usgs.gov/3d-elevation-program/about-3dep-products-services)

Generate creates a native Unreal Landscape called `GopherGIS_Terrain` and applies the satellite imagery. If the level has a previously generated GopherGIS plane, Generate replaces it with a Landscape centered at the same horizontal location. After generation, the editor selects the Landscape and frames it in the viewport. Running Generate again updates the Landscape's base elevation layer. Use a separate edit layer for sculpting you want to keep through regeneration. Open **Landscape → Sculpt** to edit it. Save the level and generated material and texture under **Content → GopherGIS** to keep it.

## Buildings

Check **Include buildings (OpenStreetMap)** before clicking **Preview**. GopherGIS's OpenStreetMap plugin downloads the buildings in the area, and the preview outlines their footprints in yellow. The status text shows how many triangles came back and the tallest building. OpenStreetMap refuses very large or dense areas, so keep the area under about a square mile, for example center `44.972490, -93.235428`, width `0.5`, height `0.5`.

The buildings arrive in Unreal as one triangle mesh (`FGopherGISBuildingMesh`: latitude, longitude and height in meters per vertex). **Generate** passes them, with the new Landscape, to `FGopherGISBuildingBuilder::Build` in [GopherGISBuildingBuilder.cpp](GopherGIS/Plugins/GopherGIS_Plugin/Source/GopherGIS_Plugin/Private/GopherGISBuildingBuilder.cpp). That is where the building meshes get made. `ToWorld` places each vertex next to the terrain.

## Terrain examples

These are 505 × 505 heightmaps exported from AWS Terrain Tiles. Lighter pixels represent higher ground within each selection.

| Minneapolis, Minnesota | Mount Everest |
| --- | --- |
| ![Minneapolis elevation heightmap](terrain-sample.png) | ![Mount Everest elevation heightmap](docs/images/everest-heightmap.png) |
| Center `44.972490, -93.235428` · 1.43 × 0.88 mi | Center `27.988100, 86.925000` · 1.70 × 1.70 mi |

## Manual Landscape import

Use the same center, width and height as the GopherGIS imagery preview. From the repository root, run this in Windows PowerShell. The script uses the same 3DEP and AWS fallback as the panel.

```powershell
New-Item -ItemType Directory -Path build -Force | Out-Null
.\tools\Export-TerrariumLandscape.ps1 -Latitude 44.972490 -Longitude -93.235428 -WidthMiles 1.43 -HeightMiles 0.88 -Output build\terrain-sample.png
```

1. In Unreal Editor, open **Landscape → Manage → New Landscape → Import from File** and choose the 16-bit grayscale PNG. Use the full 505 × 505 resolution. One valid layout uses 63 quads per section, one section per component and 8 × 8 components.
2. With zero rotation, set X scale to `landscape.eastWestScale` and Y scale to `landscape.northSouthScale` from the JSON. Set Z scale to `landscape.zScale` and the Landscape actor's Z location to `landscape.actorZCm` for elevations relative to the source zero.
3. Place or rotate the Landscape to match your scene. The PNG runs west to east across columns and north to south down rows. Confirm the northwest corner using a recognizable feature before overlaying the imagery.

The JSON records the exact selection bounds and the elevation range of the exported samples. The Landscape uses the panel's width and height in miles, with samples evenly spaced in Web Mercator across that footprint. Use the same projected bounds for the imagery material. The existing preview rounds its crop outward to full imagery pixels. For precise alignment, map the Landscape bounds into the preview texture using its actual crop edges. In imagery world pixels, use `u = (x - cropLeft) / (cropRight - cropLeft)` and `v = (y - cropTop) / (cropBottom - cropTop)`.
