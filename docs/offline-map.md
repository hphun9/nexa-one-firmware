# Vietnam offline map

Open **Map** in the middle of the second launcher row. It works with the radio off, the SD slot empty and the Radxa disconnected. The firmware contains a Vietnam overview with a generalized outline, selected islands and 75 place markers. It has no road network, address search, route planner or live location. Never use it for safety-critical navigation.

![Map in landscape](screenshots/map.png)
![Map in portrait](screenshots/map_portrait.png)

| Control | Result |
| --- | --- |
| Drag | Move the map under the center crosshair. Read approximate center coordinates in decimal degrees. |
| Tap a visible label or dot | Center on that place and zoom to at least 4×. Amber highlights the selection. |
| Places | Browse eight alphabetical pages. Previous and next wrap at the ends. Select a place even if its label is hidden to avoid an overlap. |
| + and − | Zoom around the center through 1×, 2×, 4×, 8× and 16×. |
| Fit | Restore the overview and clear the selection. |
| Circular arrow | Turn the display a quarter turn and resize the map. North stays at the top of the logical view. |
| Home | Leave the map and return to the saved landscape direction. |

![Places](screenshots/map_places.png)
![Selected place](screenshots/map_detail.png)

## Screen orientation

**Settings → Rotate 180 deg** reverses the entire landscape interface, including touch and boot. Tap **Rotate to 0 deg** to undo. The setting applies to the shared UI in both operating modes. Existing screens have fixed 480×320 layouts. Only Map supports both portrait directions. Its quarter turns are temporary and leave the saved setting untouched.

The ES3C35P starts at LVGL rotation 270 and the desktop window starts at 0. The UI records this baseline once, adds two quarter turns for the saved flip and applies the map offset modulo four. The driver still reports raw portrait points. LVGL transforms them once. The QSPI dirty rectangle follows the active logical resolution and stays aligned to four pixels. See [LVGL 9.3 rotation](https://docs.lvgl.io/9.3/details/main-modules/display/rotation.html).

The NVS key `flip_screen` uses 0 or 1. Older configurations default to normal. If saving fails the active orientation still works until restart. Map movement, selection and zoom never write to flash.

## Data and memory

- [Natural Earth Admin 0 Countries at 1:50m](https://github.com/nvkelso/natural-earth-vector/blob/master/geojson/ne_50m_admin_0_countries.geojson) supplies the eight VNM exterior rings under its [public domain terms](https://www.naturalearthdata.com/about/terms-of-use/). The data table removes duplicate closing vertices and stores 605 points as signed 16-bit latitude and longitude offsets in millidegrees. Longitude is relative to 100° E. The background outside the outline is unclassified. Adjacent countries and maritime boundaries are omitted.
- The [SimpleMaps Vietnam Cities Database](https://simplemaps.com/data/vn-cities) supplies 72 selected [place coordinates](https://simplemaps.com/static/data/country-cities/vn/vn.json). See the [MIT license](map-license.txt). Labels use ASCII transliteration and short names for the bundled font. Include this notice with distributions.
- Three additional approximate label anchors represent [Con Dao](https://cdt.gov.vn/data/dao-con-son), [Hoang Sa](https://en.wikipedia.org/wiki/Paracel_Islands) and [Truong Sa](https://en.wikipedia.org/wiki/Spratly_Islands). These markers do not delineate territory or individual reefs.
- `core/src/vietnam_data.inc` is the build input. The place table is alphabetized, with absolute millidegree coordinates and minimum label zoom. There is no network fetch during map build or use. Precision of the displayed digits does not imply survey accuracy.
- `core/src/vietnam_map.c` uses a local equirectangular projection with standard parallel 16° N. The scale bar is approximate. The two-pass rasterizer uses the output buffer for scanline parity and avoids a second fill buffer. The largest RGB565 canvas is 320 × 432 × 2 = 276,480 bytes, plus the UI context and LVGL objects. The large allocation uses the normal ESP-IDF heap with PSRAM enabled. If it fails, Home remains available.
- A future GPS adapter could supply validated coordinates through `nexa_geo_t` and `nexa_map_focus`. No UART, sensor, permission or GPS fix is assumed in this build.

## Checks

Run the commands in [bring-up](bring-up.md). The headless test uses the native 320×480 geometry, simulated raw touch and a disposable settings file. It checks the launcher, a map label, paging, selection, drag, zoom, fit, all four orientations, landscape restoration and a settings reload. Screenshots show the logical view. Physical alignment, sustained drag speed, PSRAM headroom and NVS retention after power loss still need an ES3C35P test.
