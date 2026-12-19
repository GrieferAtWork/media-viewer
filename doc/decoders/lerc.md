# `dec_lerc.c` — Lerc (liblerc)

`src/app/decoder/dec_lerc.c`, `src/app/decoder/dec_lerc.h`

liblerc (Lerc 4.3.1, `src\external\liblerc`, statically linked by
`src\external\liblerc\build.bat`) does the whole decode; `LERC_STATIC` is defined
before `Lerc_c_api.h` in every file that includes it, keeping the prototypes plain.

| part | contents |
|---|---|
| key | `Lerc2 ` for a Lerc 2.x blob, `CntZImage ` for a Lerc 1.0 blob, at offset 0 |
| header | version, data type, values per pixel, columns, rows, bands, valid pixels, blob size, mask count |
| data | the pixel values, band by band, row by row, compressed per micro block |

- `open` reads the whole file in `LERC_READ_BLOCK` (4096) byte chunks, then
  `lerc_getBlobInfo` gives the dimensions and mask count and `lerc_decode` fills
  the value array; it reports `width`/`height`, `frames = 1`, `loops = 1`,
  `can_seek` from the handle.
- 1, 3 or 4 values per pixel are decoded; any other count is a failure. Band 0
  comes first, and inside a pixel the depth values are adjacent.
- A signed/unsigned 8-bit sample becomes its byte as-is; every wider data type is
  scaled from the decoded values' own minimum/maximum per component to 0..255.
- One value is gray, three are r/g/b with alpha 255, four make the fourth the alpha.
- A pixel its mask marks invalid is `0,0,0,0`; the frame is `ALPHA_YES` when any
  alpha is below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before each read block and before every raster row.
- Failures: `the Lerc file is empty`, `the Lerc file is too large to decode`,
  `the Lerc file is too large to hold in memory`, `liblerc could not read the Lerc
  blob header: <lerc_status>`, `liblerc could not decode the Lerc blob:
  <lerc_status>`, `liblerc read the Lerc image as WxH`, `liblerc read the Lerc
  image with N values per pixel; 1, 3 and 4 are decoded`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

Lerc also arrives inside a TIFF through libtiff's LERC codec, built by
`src\external\liblerc\build.bat` (`doc/decoders/tiff.md`).

## Fixtures (`src/app/tests/fixtures_lerc.c`)

`fixture_write_lerc(name, spec)` encodes with liblerc's encoder at `maxZErr = 0`,
optionally with an older codec version. An 8-bit blob holds `fixture_expected_pixel`'s
channels (the luminance for one-value blobs) plus `fixture_alpha_at` as the fourth
value; a float blob is a ramp `min + span * i / n` along `axis` (1 = x, 2 = y). Values
are laid out band by band, row by row.

| name | shape | used by |
|---|---|---|
| `lerc_rgb.lerc2` | 24x18 interleaved RGB, seed 40 | T24.1, T24.2, T24.3, T24.14, T24.16 |
| `lerc_gray.lerc2` | 16x12 8-bit gray, seed 41 | T24.2, T24.4, T24.13 |
| `lerc_planar.lerc2` | 20x16 RGB in 3 bands, seed 42 | T24.2, T24.5 |
| `lerc_rgba.lerc2` | 14x10 RGBA, seed 43 | T24.2, T24.6 |
| `lerc_masked.lerc2` | 18x14 gray, `(x + y) % 3 == 0` marked invalid, seed 44 | T24.2, T24.7 |
| `lerc_float.lerc2` | 12x10 float ramp 0..255 along x | T24.2, T24.8 |
| `lerc_old.lerc2` | 10x11 gray written by codec version 4 (v2.4), seed 46 | T24.2, T24.9 |
| `lerc1_world.lerc1` | 257x257 float Lerc 1.0 blob, byte copy of `src\external\liblerc\src\testData\world.lerc1` | T24.2, T24.10 |
| `lerc1_cut.lerc1` | the first 26 bytes of `world.lerc1`, header only | T24.11 |
| `lerc_as_txt.txt` | the bytes of `lerc_gray.lerc2` under a `.txt` name | T24.13 |
| `lerc_cut.lerc2` | the first 20 bytes of `lerc_gray.lerc2` | T24.11 |
| `not_lerc.lerc2` | 16 bytes starting `4C 65 72 63 33 20`, no blob key | T24.12 |

## Tests

T24.1–T24.16 (routing and the blob keys, geometry, interleaved and planar bands,
alpha, masks, value-range scaling, older codec versions, the Lerc 1.0 blob, cut
files, a non-Lerc file, cancellation, on-screen still media). Full catalogue:
`doc/selftest.md`.
