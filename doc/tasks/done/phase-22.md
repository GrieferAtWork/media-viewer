## Phase 22 — TIFF files (`.tif`, `.tiff`)

**Goal:** A TIFF file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.tif` and `.tiff` are accepted.
- The pixels come from libtiff (`src\external\libtiff\lib\libtiff.lib`, built by
  `src\external\libtiff\build.bat`, public headers in `src\external\libtiff\include`),
  which is linked into the executable.
- libtiff (4.7.2) is listed in `src/app/about_licenses.txt`, with the notice in
  `src\external\libtiff\src\LICENSE.md`.

**Tests**

- `T22.1` — the `libtiff` row has `open`/`first`/`next`/`seek`/`close`, no
  `load`/`raster`/`text`, kind image; `.tif`, `.tiff` and `.TIF` map to
  `FMT_TIFF`, and probing `tiff_rgb.tif` gives format tiff, kind image, identified
  by the header.
- `T22.2` — `open` reports the size of the largest directory, one frame per
  directory, `loops` 1 and `can_seek` true: `tiff_rgb.tif` 24x18/1,
  `tiff_gray.tif` 16x12/1, `tiff_mono.tif` 12x10/1, `tiff_cmap.tif` 20x16/1,
  `tiff_rgba.tif` 12x10/1, `tiff_packbits.tif` 200x4/1, `tiff_lzw.tif` 32x24/1,
  `tiff_tiles.tif` 64x64/1, `tiff_big.tiff` 24x18/1, `tiff_be.tif` 24x18/1,
  `tiff_two.tif` 20x16/2.
- `T22.3` — every pixel of `tiff_rgb.tif` (24x18) equals the seeded colour at that
  coordinate, and the page reports no alpha.
- `T22.4` — `tiff_gray.tif` (8-bit) and `tiff_mono.tif` (1-bit) decode to the
  luminance/parity their directories declare, without alpha.
- `T22.5` — `tiff_cmap.tif` resolves each pixel index through its own Colormap.
- `T22.6` — `tiff_rgba.tif` reports alpha, and each pixel keeps the associated
  (pre-multiplied) samples the page stores.
- `T22.7` — `tiff_packbits.tif` (PackBits) and `tiff_lzw.tif` (LZW) decode whole,
  pixel by pixel.
- `T22.8` — `tiff_tiles.tif`, whose pixels live in 32x32 tiles, decodes 64x64 with
  the expected pixels.
- `T22.9` — `tiff_two.tif` yields its pages in directory order, each held
  `FRAME_DELAY_FOREVER`; `next` past the last page is `LOAD_END` and leaves the
  frame info untouched; `seek(2)` and `seek(-1)` are `LOAD_ERROR` naming the
  page and the page count.
- `T22.10` — seeking to page 1 of `tiff_two.tif` gives a 12x8 page of its own, with
  its own pixels, while page 0 is 20x16.
- `T22.11` — `tiff_big.tiff` (version 43) and `tiff_be.tif` (big-endian) are
  identified by their headers and decode pixel by pixel.
- `T22.12` — `tiff_cut.tif`, missing its tail directory, fails to open with a
  libtiff message and leaves no context behind.
- `T22.13` — `tiff_no_dir.tif`, a valid header over an unreadable directory, fails
  to open and says so through libtiff.
- `T22.14` — a cancel predicate stops `open` before any read, stops `first`
  partway through the strip data of `tiff_strips.tif` and stops `next`; no pixels
  are produced and no context is left behind.
- `T22.15` — non-streaming: the first page's buffer is handed to the caller and held
  by the context until `close`; exactly one live pixel buffer exists between the last
  `first` call and `close`.
- `T22.16` — `tiff_as_txt.txt` is identified as tiff by its header despite the
  extension, while `not_tiff.tif` is identified only by its extension and then fails
  to decode.
- `T22.17` — `tiff_rgb.tif` on screen is kind image, not animated, reports a
  natural size of 24x18 and shows no Play/Pause control.
- `T22.18` — `tiff_two.tif` on screen counts 2 frames, is not playing, holds its
  page `FRAME_DELAY_FOREVER`, spans seek positions 0..1, and steps 1, 0, 1, 0 on
  Next frame without starting playback.

**Commit.**
