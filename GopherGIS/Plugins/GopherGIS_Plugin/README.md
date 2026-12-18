# GopherGIS editor plugin

Use **Window > GopherGIS** to turn a set of coordinates into a real-world landscape. For installation and a sample map, start with the [project README](../../../README.md#setup).

The two buttons split the work. **Preview** downloads the satellite image and optional buildings. **Generate** gets the elevation and places everything in your level.

## Preview

[SGopherGISPanel.cpp](Source/GopherGIS_Plugin/Private/SGopherGISPanel.cpp) takes the center point and the width and height in miles. It works out the northwest and southeast corners of the area.

[GopherGISLibrary.cpp](Source/GopherGIS_Plugin/Private/GopherGISLibrary.cpp) sends those corners to the bridge in UnrealIntegration. The bridge returns small square images called tiles. [GopherGISImagery.cpp](Source/GopherGIS_Plugin/Private/GopherGISImagery.cpp) joins the tiles and crops the image to your selection on a worker thread.

If you check **Include buildings (OpenStreetMap)** before clicking **Preview**, the bridge also returns a 3D mesh. The yellow outlines are drawn on a separate copy of the image so they don't end up on the Landscape.

## Generate

### Ground texture

Generate requests four smaller areas at the next zoom level. The imagery code checks the complete tile grid before replacing the preview texture for the Landscape. Missing tiles or a crop over 4096 pixels per side cause a fallback to the clean preview. The panel preview itself stays at the original zoom.

### Ground elevation

[Export-TerrariumLandscape.ps1](Resources/Export-TerrariumLandscape.ps1) tries USGS 3DEP first. If that doesn't return usable elevation data, it tries AWS Terrain Tiles. The panel reports which source worked.

The script produces two files.

- A **16-bit PNG** stores a 505 x 505 grid of heights. Dark pixels are low spots and light pixels are high spots.
- A **JSON file** stores the map boundaries, elevation range and Unreal scale values. Without it, you wouldn't know if a change from black to white meant a small hill or a mountain.

[GopherGISTerrainBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISTerrainBuilder.cpp) imports the heights into an Unreal Landscape and applies the satellite image. The preview crop rounds out to whole pixels, so the plugin keeps track of where the exact map edges fall inside the texture.

### Buildings and collision

OpenStreetMap supplies building outlines and, when available, height information. UnrealIntegration turns the outlines into walls and roofs. It uses the listed height first, then estimates 3 meters per floor if a floor count is available. Otherwise it uses 8 meters.

[GopherGISBuildingBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISBuildingBuilder.cpp) places the buildings on the Landscape. The builder samples the ground once per unique footprint coordinate, orients the walls outward and keeps the roof level using the highest corner as its base.

All buildings from one run share a single procedural mesh called `GopherGIS_Buildings`. Unreal uses the same triangles for rendering and collision, so a player can collide with the walls and roofs. There's no extra setting to turn on.

Regeneration updates the generated mesh in the current level. If building generation is off or no footprints are returned, existing geometry is preserved.

### Lighting and first person

[GopherGISLighting.cpp](Source/GopherGIS_Plugin/Private/GopherGISLighting.cpp) supplies ambient daylight when no Sky Light exists. **Sun and Shadows** controls a movable directional light angled down 45°. The option defaults to off. A separate active directional light takes precedence. The plugin leaves user lights alone.

[GopherGISWalk.cpp](Source/GopherGIS_Plugin/Private/GopherGISWalk.cpp) handles the optional Play In Editor session. It waits up to two minutes for the Landscape and satellite texture, checks spawn clearance with a capsule sweep and restores the viewport after play ends. The controller uses a 100° field of view, 6 m/s walking speed and 12 m/s sprint speed. See [controls](../../../README.md#exploring-on-foot).

### Running tests

In a separate editor session with a disposable map, run `Automation RunTests GopherGIS.` in the Unreal console. The [tests](Source/GopherGIS_Plugin/Private/Tests) cover tile stitching and outlines, building faces, lighting, spawn selection and collision. They use synthetic tiles and the repository's sample heightmap, so no network download is required. Check the results in the Automation window or the project log.

## Where to look when something goes wrong

| Problem | Start here |
| --- | --- |
| Preview can't find the bridge | Check the [bridge build and folder paths](../../../README.md#troubleshooting). |
| The image loads but buildings are missing | Try a smaller area and preview again with buildings checked. Look for a triangle count in the panel. |
| Preview works but the terrain fails | Check the elevation export step. Preview only tests the imagery and any requested buildings. |
| A player walks through older buildings | Regenerate with buildings enabled and check for duplicate actors from earlier versions. |

## Bridge data for developers

If you're changing the C++ code, these are the calls to follow in `GopherGISLibrary.cpp`.

| Task | Bridge calls |
| --- | --- |
| Choose layers and request an area | `ggis_set_layer_enabled`, `ggis_create_scene_corners` |
| Read image tiles | `ggis_tile_count`, `ggis_tile_info`, `ggis_tile_copy_pixels` |
| Copy building geometry | `ggis_mesh_info`, `ggis_mesh_copy_vertices`, `ggis_mesh_copy_indices` |
| Release the scene after copying | `ggis_destroy_scene` |

In `FGopherGISBuildingMesh`, each `LatLonHeight` entry holds latitude and longitude in degrees and height in meters. Every group of three entries in `Indices` points to the vertices of one triangle.

For AWS tiles, the exporter decodes each pixel with `elevation in meters = red * 256 + green + blue / 256 - 32768`. It samples the result in Web Mercator, the same map projection used by the imagery. See the [sample heightmaps](../../../README.md#terrain-examples) to compare two areas.
