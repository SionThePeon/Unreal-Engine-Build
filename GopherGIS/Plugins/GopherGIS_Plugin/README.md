# GopherGIS terrain plugin

**Preview** gets satellite imagery for the selected area. **Generate** gets elevation for the same area, builds an Unreal Landscape, and applies the satellite image as its material.

## Satellite imagery

[GopherGISLibrary.cpp](Source/GopherGIS_Plugin/Private/GopherGISLibrary.cpp) calls the GopherGIS bridge to fetch tiles. The bridge is built in the UnrealIntegration repo (`external/unreal`); see the [setup steps](../../../README.md#setup).

1. `ggis_create_scene_corners` requests imagery for the northwest and southeast corners of the selection.
2. `ggis_tile_count` gives the number of tiles. `ggis_tile_info` gives each tile's position, zoom, and size. `ggis_tile_copy_pixels` copies its RGBA pixels into Unreal.
3. `ggis_destroy_scene` releases the bridge data after the pixels are copied.

The panel stitches the tiles into one image. It also records where the exact selection falls inside the image, since the crop can include partial pixels at the edges.

## Buildings

When **Include buildings (OpenStreetMap)** is checked, [GopherGISLibrary.cpp](Source/GopherGIS_Plugin/Private/GopherGISLibrary.cpp) turns on GopherGIS's `Open Street Map - Buildings` layer (`ggis_set_layer_enabled`) for the same scene as the imagery. GopherGIS downloads the OpenStreetMap data, extrudes each building to its `height` tag (or 3 m per `building:levels`, 8 m by default) and adds walls and a flat roof to one mesh. The plugin copies it with `ggis_mesh_info`, `ggis_mesh_copy_vertices` and `ggis_mesh_copy_indices` into an `FGopherGISBuildingMesh`:

- `LatLonHeight`: one `FVector3f` per vertex, X = latitude, Y = longitude (degrees), Z = height above the ground (meters).
- `Indices`: three per triangle.

The preview outlines each footprint in yellow on a copy of the imagery, so the terrain texture stays clean. **Generate** passes the buildings, the previewed area and the new Landscape to `FGopherGISBuildingBuilder::Build` ([GopherGISBuildingBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISBuildingBuilder.cpp)), which is where the meshes get made. `FGopherGISBuildingBuilder::ToLocalCm` converts a vertex into the Landscape's layout: centimeters from its center, +X east, +Y south, using the same Web Mercator spacing as the terrain. `ToWorld` adds the Landscape's position and rotation. Heights are above the ground, so place each building's base on the terrain surface, for example with a line trace.

## Elevation from USGS 3DEP and Amazon S3

[Export-TerrariumLandscape.ps1](Resources/Export-TerrariumLandscape.ps1) first requests a floating-point elevation raster from the USGS 3DEP service. It requests the selected area in Web Mercator so the samples line up with the satellite preview. Where finer 3DEP data is available, such as 1-meter data in parts of the U.S., the Landscape can capture more local terrain detail. The exported grid stays at 505 × 505, so a smaller selection can preserve more of that detail. [USGS elevation products and coverage](https://www.usgs.gov/3d-elevation-program/about-3dep-products-services) · [USGS elevation service](https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer)

If the request fails or 3DEP has missing samples, the exporter switches the entire selection to AWS Terrain Tiles. It requests `https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{zoom}/{x}/{y}.png` for each tile needed to cover the area.

The tiles use the Terrarium format. Each RGB pixel encodes one elevation in meters.

```text
elevation = red * 256 + green + blue / 256 - 32768
```

For AWS, the exporter joins the tiles, repairs narrow strips of bad elevation data, and samples the selected area onto a 505 × 505 grid. Both sources use the same Landscape import path, and the panel reports which source supplied the elevation.

## From grayscale to Landscape

The exporter saves the grid as a **16-bit grayscale PNG**. For an area with varying elevation, black (`0`) represents the lowest sample, white (`65535`) represents the highest, and the shades in between represent intermediate heights.

The PNG stores the relative heights. A companion JSON file stores the geographic bounds, elevation range, and Unreal scales needed to restore the real-world height and size. [GopherGISTerrainBuilder.cpp](Source/GopherGIS_Plugin/Private/GopherGISTerrainBuilder.cpp) imports the PNG as a Landscape, applies those scales, and maps the satellite image onto the matching area.

See the [Minneapolis and Mount Everest examples](../../../README.md#terrain-examples) for two exported heightmaps.
