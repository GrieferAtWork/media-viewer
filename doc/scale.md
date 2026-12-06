# Scaling and media background (`src/app/scale.c`)

Turns the media's pixels into screen pixels, and fills the transparent parts of
the media with the media background.

## Kernels

A destination pixel `d` of an axis of length `D` built from a source axis of
length `S` covers the source span `[d*S/D, (d+1)*S/D)`. Weights are whole
numbers - `D` in total for a growing axis, `S` for a shrinking one - so the
result is an exact integer average: no floating point in the sampling path. Per
axis the weights add up to the larger of `D` and `S`, so a cell can be summed
exactly only while that product stays under `SAMPLING_AREA_LIMIT` (1<<54, since
`255 * (1<<54)` is the widest sum a signed 64-bit value holds); above it
`scale_method_for` answers `KERNEL_NEAREST`, whose weights are all 1.

| kernel | axis growing | axis shrinking or unchanged |
|---|---|---|
| `KERNEL_NEAREST` | copies the source pixel containing the span's centre | same |
| `KERNEL_LINEAR` | interpolates between the two source pixels either side of `d*S/D` | area average |
| `KERNEL_AREA` | area average | area average |

Nearest takes the source pixel that contains `(d + 0.5) * S / D` - the point the
area average of the span is weighted around - so a nearest paint and the exact
average of the same cell describe the same source pixel.

The config selects the kernel per media kind and direction:

```c
scale_method_for(config, source, sw, sh, dw, dh)
```

`source` is `SCALE_IMAGE`, `SCALE_ANIMATION` or `SCALE_VIDEO`, and picks the
`upscale-…`/`downscale-…` pair of that kind. An axis that does not change is
copied pixel for pixel, so a pair with
one growing axis selects the upscale kernel and one shrinking axis the downscale
one; when nothing changes, the pixels are copied (`KERNEL_NEAREST`).
The .ini spells the kernels `nearest` and `linear`; `linear` means area-average
whenever the axis shrinks.

## Composite

`scale_composite(src, dw, dh, kernel, dst, dst_w, origin_x, origin_y,
x0, y0, x1, y1, bg)` samples the media for every screen pixel of the visible
rect (the rect, not the whole displayed size, is walked), and writes BGRA into
the composite buffer: `dst` points at the viewport's first pixel, `dst_w` is the
world row stride. `scale_composite_row` does exactly one screen row of it.
Media and background meet in that single write - nothing is painted first.

- Nearest sampling walks **runs**: consecutive screen pixels that map to the same
  source pixel. The mapping is stepped with a remainder accumulator over half
  cells (`sx = (2d+1)*S / (2D)`, no division per column), so a run is found by
  comparing adjacent source indices. Four consecutive columns that take four
  different source pixels are copied as one SSE2 vector; a run of one or two
  pixels is written with a broadcast store (`write_pixels_bgra`).
- A linear or area row is sampled **separately on each axis**. The contributing
  source rows are folded once into a scratch row of 64-bit column sums
  (`cell[c][k]`), so each destination pixel weights its source columns only once.
  A growing axis under `KERNEL_LINEAR` walks its column pair and interpolation
  fraction with an accumulator; the scratch row carries one extra slot that
  repeats its last column, so the next column is always in reach. An averaging
  axis walks the overlap window `[lo,hi)` of the destination span and advances its
  first/last contributing column as the window slides. Neither needs a division.
- Every destination pixel of a row divides by the same total weight - the two
  axis sums multiplied. `div_fixed(n, d, m)` gets that quotient from the fixed
  reciprocal `m = 2^54/d` as `(n * m) >> 54`, corrected by one step; `m == 0`
  (a divisor above 1<<46) falls back to plain division. `n` carries half the
  divisor, so the quotient is the rounded average.
- Opaque media is a copy. Pixels with alpha are blended against the media
  background: `(c * a + back * (255 - a) + 127) / 255`. A row whose vectors are all
  opaque skips the blend entirely.
- Blending goes eight pixels at a time with SSE2 (16-bit BGRA lanes, each pixel's
  alpha spread over its four channels, `/255` as `mulhi_epu16(n, 32897) >> 7`); a
  span is cut at checkerboard tile edges so every pixel of a piece shares one
  background colour.
  `fill_bgra(dst, count, r, g, b, a)` writes one BGRA colour over a run.

## Destination cells

For a linear downsample the cells of the part of the view that is on screen are
cached, so every cell is averaged once. The cache and the pass that fills it live
in `src/app/media_refine.c`, in a `MediaRefine` object - one per media item. A
`CellGrid` is `grid_w x grid_h` BGRA
values plus one "exact" byte per cell, covering the destination rect
`[x0, x0+grid_w) x [y0, y0+grid_h)` - the visible rect, so the cache is bounded by
the window, not by the media. A grid is built only when the kernel is
`KERNEL_LINEAR`, at least one axis shrinks and the destination is not larger than
the media; it is keyed on the media's pixels, the zoom and that rect. When the
rect moves, the cells both rects share are carried over, the rest are dropped.

| helper | what it does |
|---|---|
| `scale_grid_nearest(src, dw, dh, grid, dy, x0, x1)` | nearest source samples for destination row `dy`, columns `[x0,x1)` - columns that share a source pixel are walked as one run - skipping cells already exact |
| `scale_grid_exact(src, dw, dh, grid, dy, x0, x1)` | exact area averages for the same cells; returns how many were sampled |
| `scale_blend_cells(cells, count, dst, dst_w, screen_x, screen_y, bg)` | blends a run of cells into the composite buffer |

`media_refine_row()` reports the cells it sampled and `test_render_refine_cells()`
accumulates them (`doc/rendering.md`).

## Media background

`media_bg_colour(bg, screen_x, screen_y, out)` answers "what colour is behind the
media here":

- `MEDIA_BG_SOLID`, or a tile size of 0: the configured media background.
- `MEDIA_BG_CHECKERBOARD`: tiles of `dpi_scale(checker-tile, window_dpi(win))` device
  pixels, anchored at the **origin of the media area**, not at the media. The
  tile at `(x/tile + y/tile)` is odd → the partner colour, even → the configured
  colour. Zooming does not move or scale the tiles.
- The partner colour is the configured colour shifted by 64 - `c + 64` when that
  still fits, `c - 64` otherwise - so the pattern is visible even when the media
  background equals the display background.

The background is only drawn where the media is: outside the media rect the
composite buffer holds the display background, painted by `media_composite()`
(`doc/media.md`), so the media background never reaches those pixels.

## Tests

T6.8 nearest duplicates pixels · T6.9 linear interpolates (10,20 → 10,15,20,20)
and weights corners on a 2x2 → 4x4 · T6.10 area averaging on both axes · T6.11 all
four config keys select the right kernel, mixed axes included · T6.12 the
checkerboard is client-anchored and unchanged by zoom, and stops at the media
edge · T6.15 a 100x50 media shrunk to one pixel is its area average · T6.18 a
solid media background fills the media rect and nothing beyond it · T6.20-T6.22
the nearest-first paint and the row-by-row refinement of a linear downsample ·
T6.24 a pan resamples only the destination cells that came into view · T6.25 the
cache covers the visible rect and forgets the cells that scrolled off it · T6.32 a
client area with no media drops the refinement queued by the previous view · T6.33
a shrink clips the outstanding refinement rows to the buffer they are drawn into ·
T6.35 a composited row equals the blend formula applied pixel by pixel, opaque and
alpha, nearest and area, over a checkerboard · T6.36 a small pan paints only the
strips the previous view never covered and produces the same picture as a full
recomposite · T6.37 a pan past the world margin recomposites · T6.38 a panned
alpha media over a checkerboard still tiles from the client origin · T6.39 a
composited row over growing, shrinking and unchanged axes matches the linear and
area kernels pixel for pixel · T6.43 nearest samples the source pixel at the cell
centre, so a step edge crosses in the same column and row as the area average.
At the zoom rail a destination cell has the largest weights the model allows, and
`T6.16` checks its exact average is still computed there.
