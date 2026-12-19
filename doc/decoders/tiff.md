# `dec_tiff.c` — TIFF and BigTIFF (libtiff)

`src/app/decoder/dec_tiff.c`, `src/app/decoder/dec_tiff.h`

libtiff (`src/external/libtiff`, statically linked) does the parsing; the decoder
only feeds it the probe's handle and converts the raster it returns.

`TIFFClientOpen` is given read/seek/size callbacks over the `ByteSource`: reads go
to `source_read`, seeks to `source_seek` (`SEEK_END` resolved through `_fstat`),
writes are refused, and mapping is NULL (no mmap). The cancel predicate is checked
before `open`, inside every libtiff read and seek, and before each raster row; a
cancelled read returns 0 bytes, so libtiff fails and the call reports
`LOAD_CANCELLED`.

- `open` counts the directories with `TIFFNumberOfDirectories` and takes each one's
  declared `ImageWidth`/`ImageLength`: `frames` is the directory count, `width`/
  `height` the largest of them, `loops` 1, `can_seek` the source's seekability.
- A page is decoded with `TIFFReadRGBAImageOriented(..., ORIENTATION_TOPLEFT, 1)`
  into a 32-bit raster, then converted in place to BGRA. Strips, tiles, both byte
  orders, classic and BigTIFF, palette, gray, bilevel, RGB and extra-sample alpha
  are libtiff's job; whatever it can read becomes 8-bit BGRA. The compiled codecs
  are CCITT G3/G4, JPEG, old JPEG, LZW, PackBits, ThunderScan, NeXT RLE, LogLuv,
  Zip, PixarLog, WebP, JBIG, LZMA, Zstd and LERC (libtiff's WebP unit decodes
  through libwebp; its encoder entry points are stubs, since the libwebp library is
  decode-only, the JBIG unit decodes through libjbig, the LZMA unit through liblzma,
  the Zstd unit through libzstd (built with `ZSTD_LEGACY_SUPPORT`=1, so pre-1.0 Zstd
  frames decode too) and the LERC unit through liblerc, built by
  src\external\liblerc\build.bat.)
- Alpha: libtiff turns unassociated alpha into associated (pre-multiplied) samples
  while reading, so the stored pixels are already premultiplied. The frame is
  `ALPHA_YES` when any pixel's alpha is below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; `next` past the last directory is
  `LOAD_END` and leaves the frame info untouched; an out-of-range `seek` is
  `LOAD_ERROR` (`TIFF page N is out of range: the file has M`).
- libtiff's error handler is replaced per context and its last message kept, giving
  `libtiff could not read the TIFF header: ...`, `libtiff could not read page N of
  the TIFF: ...`, `libtiff could not decode the TIFF page: ...`. Warnings are
  swallowed.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the TIFF handle, the source and the frame.
- Sub-decoder: any `TIFF*` call in `open` that fails, and a failing page decode in
  `first` of a single-directory file, rewind the `ByteSource` and open
  `dec_raw_open` on it. When that succeeds, `tif` is closed and every later
  `first`/`next`/`seek` goes through the libraw context: `frames`/`width`/`height`
  come from libraw, `next` is `LOAD_END`, `seek` of page 0 is a libraw `first`.
  The stream is owned by libraw from that point on.
- When libraw cannot read the file either, the error slot is restored to the
  libtiff message that triggered the attempt, and the attempt is not repeated:
  further calls report that message again (`open` then returns `LOAD_ERROR`).

## Fixtures (`src/app/tests/fixtures_tiff.c`)

`fixture_write_tiff(name, pages, count)` writes one directory per page through
libtiff; `fixture_write_tiff_big(name, page)` uses mode `"w8"` (BigTIFF) and
`fixture_write_tiff_be(name, page)` mode `"wb"` (big-endian). A page is written
scanline by scanline, or tile by tile when it has a tile size. Stored samples come
from `fixture_expected_pixel` (gray pages from `fixture_gray_at`, bilevel from the
parity of `x+y`, palette pages from index `fixture_tiff_index(x,y) = (x*7 + y*11)
% 256` against a 256-entry Colormap); an RGBA page carries
`fixture_alpha_at(seed,x,y)` as an **associated** sample, so its RGB channels are
pre-multiplied by that alpha. `fixture_tiff_pixel(seed, x, y, samples, bits,
palette, alpha, ...)` is what the assertions read back.

| name | shape | used by |
|---|---|---|
| `tiff_rgb.tif` | 24x18 RGB, seed 21 | T22.1, T22.2, T22.3, T22.14, T22.15 |
| `tiff_gray.tif` | 16x12 8-bit gray, seed 22 | T22.2, T22.4 |
| `tiff_mono.tif` | 12x10 bilevel, seed 23 | T22.2, T22.4 |
| `tiff_cmap.tif` | 20x16 8-bit palette, seed 24 | T22.2, T22.5 |
| `tiff_rgba.tif` | 12x10 RGB with associated alpha, seed 25 | T22.2, T22.6 |
| `tiff_packbits.tif` | 200x4 RGB, PackBits, seed 26 | T22.2, T22.7 |
| `tiff_lzw.tif` | 32x24 RGB, LZW, seed 27 | T22.2, T22.7 |
| `tiff_jbig.tif` | 12x10 bilevel, JBIG, seed 30 | T22.7 |
| `tiff_lzma.tif` | 40x32 RGB, LZMA2, seed 31 | T22.7 |
| `tiff_zstd.tif` | 40x32 RGB, Zstd, seed 32 | T22.7 |
| `tiff_lerc.tif` | 40x32 RGB, LERC, seed 33 | T22.7 |
| `tiff_strips.tif` | 16x12 RGB in strips of 2 rows, seed 28 | T22.2, T22.14 |
| `tiff_tiles.tif` | 64x64 RGB in 32x32 tiles, seed 29 | T22.2, T22.8 |
| `tiff_two.tif` | two pages: 20x16 RGB (seed 101), 12x8 gray (seed 102) | T22.2, T22.9, T22.10, T22.18 |
| `tiff_big.tiff` | BigTIFF, 24x18 RGB, seed 21 | T22.2, T22.11 |
| `tiff_be.tif` | big-endian classic TIFF, 24x18 RGB, seed 21 | T22.2, T22.11 |
| `tiff_as_txt.txt` | the bytes of `tiff_rgb.tif` under a `.txt` name | T22.16 |
| `tiff_cut.tif` | `tiff_rgb.tif` minus its last 300 bytes (the tail directory) | T22.12 |
| `tiff_no_dir.tif` | a valid `II`/42 header whose directory claims 65535 entries | T22.13 |
| `tiff_12bit.tif` | `tiff_gray.tif` with every BitsPerSample value rewritten to 12 | T22.19 |
| `tiff_dng.tif` | the bytes of `raw_plain.dng` (32x24, 2 bands) under a `.tif` name | T22.21 |
| `not_tiff.tif` | 16 bytes matching no TIFF rule | T22.16 |

## Tests

T22.1–T22.21 (signatures and extensions, geometry, page counts, gray/bilevel/palette/
alpha pages, PackBits, LZW, JBIG, LZMA, Zstd, LERC, strips, tiles, page walking and
seeking, BigTIFF and big-endian files, refused headers, a cut tail, the libraw
sub-decoder, cancellation, on-screen stepping). Full catalogue: `doc/selftest.md`.
