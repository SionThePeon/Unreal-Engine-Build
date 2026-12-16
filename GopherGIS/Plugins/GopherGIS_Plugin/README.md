# GopherGIS editor plugin

Use **Window > GopherGIS** to turn a set of coordinates into a real-world landscape. For installation and a sample map, start with the [project README](../../../README.md#setup).

The two buttons split the work. **Preview** downloads the satellite image and optional buildings. **Generate** gets the elevation and places everything in your level.

## Preview

[SGopherGISPanel.cpp](Source/GopherGIS_Plugin/Private/SGopherGISPanel.cpp) takes the center point and the width and height in miles. It works out the northwest and southeast corners of the area.

[GopherGISLibrary.cpp](Source/GopherGIS_Plugin/Private/GopherGISLibrary.cpp) sends those corners to the bridge in UnrealIntegration. The bridge returns small square images called tiles. The plugin copies the pixels into Unreal, joins the tiles and crops the image to your selection.

If you check **Include buildings (OpenStreetMap)** before clicking **Preview**, the bridge also returns a 3D mesh. The yellow outlines are drawn on a separate copy of the image so they don't end up on the Landscape.

## Generate

### Ground elevation

[Export-TerrariumLandscape.ps1](Resources/Export-TerrariumLandscape.ps1) tries USGS 3DEP first. If that doesn't return usable elevation data, it tries AWS Terrain Tiles. The panel reports which source worked.

The script produces two files.

- A **16-bit PNG** stores a 505 x 505 grid of heights. Dark pixels are low spots and light pixels are high spots.
- A **JSON file** stores the map boundaries, elevation range and Unreal scale values. Without it, you wouldn't know if a change from black to white meant a small hill or a mountain.

[GopherGISTerrainBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISTerrainBuilder.cpp) imports the heights into an Unreal Landscape and applies the satellite image. The preview crop rounds out to whole pixels, so the plugin keeps track of where the exact map edges fall inside the texture.

### Buildings and collision

OpenStreetMap supplies building outlines and, when available, height information. UnrealIntegration turns the outlines into walls and roofs. It uses the listed height first, then estimates 3 meters per floor if a floor count is available. Otherwise it uses 8 meters.

[GopherGISBuildingBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISBuildingBuilder.cpp) places the buildings on the Landscape. Each vertex comes in as latitude, longitude and height above ground. The builder converts that position to Unreal centimeters, looks up the ground height there and adds the vertex height. For example, a roof 8 meters above ground sits 800 Unreal units above the terrain at that point.

All buildings from one run share a single procedural mesh called `GopherGIS_Buildings`. Unreal uses the same triangles for rendering and collision, so a player can collide with the walls and roofs. There's no extra setting to turn on.

**Generating again adds another building actor.** If you're replacing an earlier set, remove the old actor in the Outliner. The Landscape updates in place.

## Where to look when something goes wrong

| Problem | Start here |
| --- | --- |
| Preview can't find the bridge | Check the [bridge build and folder paths](../../../README.md#troubleshooting). |
| The image loads but buildings are missing | Try a smaller area and preview again with buildings checked. Look for a triangle count in the panel. |
| Preview works but the terrain fails | Check the elevation export step. Preview only tests the imagery and any requested buildings. |
| A player walks through older buildings | Remove the old building actor and generate it again with the updated plugin. |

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
