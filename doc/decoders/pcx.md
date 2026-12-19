# `dec_pcx.c` — PCX and DCX

`src/app/decoder/dec_pcx.c`, `src/app/decoder/dec_pcx.h`

The file is read whole into memory in `PCX_READ_BLOCK` (4096) byte chunks, so every
page is reachable by offset: `can_seek` is true, `width`/`height` are the largest page
in the file, `frames` is the page count and `loops` is 1.

| part | contents |
|---|---|
| header | 128 bytes: `0A`, version 0..5, compression (must be 1), bits per plane (1, 2, 4, 8), min x/y then max x/y, dpi, 16 RGB triples, plane count 1..4, bytes per plane of a scanline, palette mode |
| scanlines | top-down rows; within a row the planes sit one after the other, each `stride` bytes wide; sub-8-bit pixels are packed most significant bit first and the row is padded to a whole byte |
| palette | for an 8-bit indexed page, `0C` followed by 768 RGB triples after the scanline data |
| RLE | a byte with its top two bits set is a run of `b & 0x3F` copies of the byte that follows; every other byte is literal. A run is clamped to the bytes the row still needs |

A plain file holds its pages back to back: the next page begins where the previous
page's data (or palette) ends, and a page whose header does not parse ends the walk.
A file whose first four bytes are `B1 68 DE 3A` is a **DCX**: one little-endian 4-byte
offset per page, ended by `00 00 00 00`, each offset pointing at a complete page header.
The extension never decides how many pages there are.

- `planes * bits <= 8` is an indexed page: the planes of one pixel stack into a single
  index (plane 0 in the low bits), and the index selects the page's own 256-colour
  table when it has one, otherwise the 16 triples in its header. An index past the
  table clamps to the last entry.
- `planes * bits > 8` is true colour: planes 0, 1, 2 are R, G, B; a fourth plane is
  alpha, recorded `ALPHA_YES` when any pixel carries alpha < 255.
- Every frame reports `FRAME_DELAY_FOREVER`, so playback never advances on its own.
  `next` past the last page is `LOAD_END` and leaves the frame info untouched; an
  out-of-range `seek` is `LOAD_ERROR` (`page N is out of range: the PCX has M pages`).
- Cancellation is checked before the file is read, before each read block, before
  `first`/`next`/`seek` and before every scanline of a page.
- Failures: `page N of the PCX starts with %02x; the header byte is 0A`, `... is
  version V; 0 to 5 are read`, `... encodes its pixels with method M; only
  run-length encoding (1) is read`, `... has B bits per plane; 1, 2, 4 and 8 are read`,
  `... has P color planes; 1 to 4 are read`, `... ends at (x,y) before starting at
  (x,y)`, `... declares S bytes per plane of a scanline; N pixels at B bits need K`,
  `page N of the PCX ends after P of its Q scanline bytes`, `the DCX index points at
  offset O, past the end of the file`, `the DCX index lists no page`, `the PCX holds
  no page: its header is shorter than 128 bytes`, `the PCX file is empty`,
  `the PCX file is too large to hold in memory`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` frees the pages, the buffered file and the handle.

## Fixtures (`src/app/tests/fixtures_pcx.c`)

`fixture_write_pcx(name, pages, count)` writes pages back to back;
`fixture_write_dcx(name, pages, count)` puts the `B1 68 DE 3A` magic and one
little-endian offset per page (ended by `00 00 00 00`) in front of the same pages.
A page is a 128-byte header, run-length encoded scanlines and — for an 8-bit
indexed page — the `0C` marker plus 768 palette bytes. Pixels of an indexed page
carry `fixture_expected_pixel(seed, fixture_pcx_index(x,y,planes,bits), 0)`; a
true colour page carries `fixture_expected_pixel(seed, x, y)` and, with four
planes, `fixture_alpha_at(seed, x, y)` as alpha. `fixture_pcx_pixel(seed, x, y,
planes, bits, flat, ...)` is what the assertions read back.
`fixture_write_pcx_header(name, page, planes, compression, stride)` writes a header
only, with the given fields overridden; `fixture_write_dcx_bad_index(name, page)`
writes an index whose single offset points past the end of the file.

| name | shape | used by |
|---|---|---|
| `pcx_256.pcx` | 40x30, one 8-bit indexed page, header origin (3,2), seed 12, file palette | T21.1, T21.2, T21.3, T21.16 |
| `pcx_ega.pcx` | 16x12, one 4-bit indexed page, seed 13, header palette only | T21.2, T21.4 |
| `pcx_mono.pcx` | 22x6, one 1-bit page, seed 14, stride 4 | T21.2, T21.4 |
| `pcx_rgb.pcx` | 24x18, three 8-bit planes, seed 15 | T21.2, T21.5, T21.13 |
| `pcx_rgba.pcx` | 12x10, four 8-bit planes, seed 16 | T21.5 |
| `pcx_rgi.pcx` | 10x8, four 1-bit planes indexing the 16 header colours, seed 17 | T21.6 |
| `pcx_runs.pcx` | 200x4, one flat 8-bit page, seed 18: every row is four 63/63/63/11 runs | T21.2, T21.10 |
| `pcx_two.pcx` | two 10x10 indexed pages (seeds 111, 112) under a plain `.pcx` name | T21.2, T21.9 |
| `pcx_pages.dcx` | three pages: 20x16 indexed (seed 101), 12x12 4-bit (seed 102), 8x8 RGB (seed 103) | T21.2, T21.7, T21.8, T21.13, T21.17 |
| `pcx_as_txt.txt` | the bytes of `pcx_256.pcx` under a `.txt` name | T21.15 |
| `pcx_planes.pcx` | header only, 5 planes | T21.11 |
| `pcx_no_rle.pcx` | header only, compression 0 | T21.11 |
| `pcx_stride.pcx` | header only, stride 10 for a 24-pixel 8-bit row | T21.11 |
| `pcx_index.dcx` | DCX magic, one offset of `0xFFFFFFF0`, terminator, then a page | T21.9 |
| `pcx_cut.pcx` | a full 24x18 header plus 7 of its scanline bytes | T21.12 |
| `not_pcx.pcx` | 16 bytes matching no PCX rule | T21.15 |

## Tests

T21.1–T21.17 (routing and the PCX/DCX signatures, geometry, indexed and true-colour
pages, palettes, run-length, page walking, refused headers, a cut page,
cancellation, on-screen stepping). Full catalogue: `doc/selftest.md`.
