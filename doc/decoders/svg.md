# `dec_svg.c` — SVG (nanosvg)

`src/app/decoder/dec_svg.c`, `src/app/decoder/dec_svg.h`

`open` reads the file in 4096-byte chunks (cancel predicate before each; a file
that won't fit in memory is an error), releases the handle — the parse consumes the
whole file — and hands the text to `nsvgParse`. The shape tree is the only thing the
context keeps; an svg never has a bitmap. `width`/`height` are the `<svg>` element's
size, or the viewBox's when it carries neither; `frames = 1`, `loops = 1`,
`can_seek` from the handle. Parse failures come from `nsvgParseError()`: an XML
ending inside a tag gives `unterminated tag "<rect ..."`, a root without width,
height or viewBox gives `the svg element has no width, height or viewBox`; an empty
file gives `the svg file is empty`, an oversized one `the svg file is too large to
hold in memory`.

`raster` is the pixel path: given a destination size `dst_w, dst_h` and the vector
region it shows, raster pixel `(x, y)` carries vector point `(sub_x + x/zoom,
sub_y + y/zoom)`, so the region is translated to the rasterizer's origin first.
nanosvg's fixed point counts 1024ths of a device pixel in an `int`, so the scale is
bounded by `SVG_RASTERIZER_RANGE (1<<20) / extent` — the same bound the view model
caps a vector's zoom at, keeping raster and media rect in step. The destination
`Image` is refilled with `image_reuse`, rasterized as RGBA (the rasterizer clears the
buffer itself) and swapped to BGRA, so a paint at the same size keeps the buffer it
had. The rasterizer is created and destroyed per call, so nothing resident grows with
the zoom.

## Fixtures (`src/app/tests/fixtures_svg.c`)

The raster tests read the fixture's geometry from `fixture_svg_shape()`: a
100x100 drawing with a `#ff0000` rect at (10,10) 60x40 and a `#0000ff` circle at
(80,80) radius 15; `pixel_coverage()` in `test_phase9_svg.c` derives from those
constants which shape covers a raster pixel, so an assertion never carries a
hand-copied pixel value. `fixture_write_svg_viewbox(name, vbw, vbh)` writes an
`<svg>` with only a `viewBox` and a full-size green rect;
`fixture_write_svg_open_tag(name)` writes a file whose `<rect>` element is never
closed.

| name | shape | used by |
|---|---|---|
| `shapes100.svg` | 100x100: red rect (10,10) 60x40, blue circle (80,80) r 15 | T9.1, T9.2, T9.3, T9.6, T9.8 |
| `viewbox64x32.svg` | `viewBox="0 0 64 32"`, one green rect covering it | T9.4, T9.9 |
| `broken.svg` | an `<svg>` whose `<rect ...` tag never closes | T9.5 |
| `square.svg` | 12x9 drawing | T3.x |

## Tests

T9.1–T9.9 (geometry, viewBox, raster coverage at several zooms, a broken tag,
raster-per-paint), T3.x (the `<svg`/`<?xml` signature). Full catalogue:
`doc/selftest.md`.
