## Phase 9 — SVG: rasterize at the current zoom, O(1) memory

**Goal:** arbitrary zoom without caching rasters.

1. `dec_svg.c`: parse once (`nsvg_parse`), rasterize per render with `nsvg_raster` at the *current* zoom; discard the raster after blitting.
2. SVG never participates in "keep original resolution in memory".

**Tests**
- `T9.1 raster_golden` — seeded SVG (filled rect + circle) rasterized at zoom 1 matches the hand-computed expected pixels.
- `T9.2 zoom_geometry` — at zoom 4 the rect boundary moves exactly 4× in screen space.
- `T9.3 memory_o1` — after 50 zoom changes, peak raster allocation is one buffer (assert `svg_raster_alloc_count` and live-buffer count == 1).
- `T9.4 viewbox_scaling` — a `viewBox`-only SVG fits the window.
- `T9.5 malformed_svg` — parsing failure ⇒ error view with nanosvg's message.

**Commit.**
