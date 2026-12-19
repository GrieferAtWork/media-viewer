# `dec_jbig.c` — JBIG (libjbig)

`src/app/decoder/dec_jbig.c`, `src/app/decoder/dec_jbig.h`

libjbig (JBIG-KIT 1.6, `src\external\libjbig`, statically linked by
`src\external\libjbig\build.bat`) does the whole decode; the decoder only feeds it
bytes and copies the planes it returns. `_LIB` is defined before `jbig.h` in every
file that includes it, keeping the prototypes plain.

| part | contents |
|---|---|
| BIH | 20 bytes: DL, D (resolution layers), planes, reserved, xd, yd, L0, MX, MY, SDE order, options |
| SDE | marker segments (`FF` + `SDNORM`/`SDRST`/`ATMOVE`/`NEWLEN`/`ABORT`/`COMMENT`) carrying the arithmetic-coded scan data |
| planes | bit plane 0 is the most significant bit; `line_bytes = (width + 7) / 8`, packed most significant bit first |

- `open` reads the file in `JBIG_READ_BLOCK` (4096) byte chunks into
  `jbg_dec_in` until it returns `JBG_EOK` or `JBG_EOK_INTR`, then reports
  `width`/`height` from `jbg_dec_getwidth`/`getheight`, `frames = 1`, `loops = 1`,
  `can_seek` from the handle.
- The bit planes are stacked into one gray level: plane 0 is the most significant
  bit. A bi-level picture's set bit is ink, so `1` becomes black and `0` white; a
  multi-plane one carries the pixel value, scaled to 0..255 by
  `v * 255 / ((1 << planes) - 1)`. The frame is recorded `ALPHA_NO`. More than
  `JBIG_MAX_PLANES` (8) planes is a failure.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before each read block and before every raster row.
- Failures: `the JBIG file is empty`, `libjbig could not decode the JBIG image:
  <jbg_strerror(JBG_EN)>`, `libjbig read the JBIG image with N bit planes; up to 8
  are decoded`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` frees the decoder state, the handle, the frame and the context.

JBIG also arrives inside a TIFF through libtiff's JBIG codec (`doc/decoders/tiff.md`).

## Fixtures (`src/app/tests/fixtures_jbig.c`)

`fixture_write_jbig(name, spec)` encodes with libjbig's encoder; the pixel value of
a fixture is `fixture_jbig_value(seed, x, y, planes) = (x*7 + y*11 + seed) &
((1 << planes) - 1)`, spread most significant bit first over `planes` bit planes.
The decoder reads that value back as the gray level
`fixture_jbig_luma(seed, x, y, planes)`: with one plane a set bit is ink, so the
level is 0 or 255; with several planes it is `value * 255 / ((1 << planes) - 1)`.

| name | shape | used by |
|---|---|---|
| `jbg_mono.jbg` | 24x18 bi-level, seed 30 | T23.1, T23.2, T23.3, T23.11, T23.12, T23.13 |
| `jbg_wide.jbg` | 13x9 bi-level (plane rows padded to a byte), seed 31 | T23.2, T23.4 |
| `jbg_gray.jbg` | 16x12, 4 bit planes, seed 32 | T23.2, T23.5 |
| `jbg_gray8.jbg` | 8x8, 8 bit planes, seed 33 | T23.2, T23.5 |
| `jbg_layers.jbg` | 32x24 bi-level over 2 resolution layers, seed 34 | T23.2, T23.6 |
| `jbg_stripes.jbg` | 20x16 bi-level, 2 layer-0 lines per stripe, seed 35 | T23.2, T23.7 |
| `jbg_plain.jbg` | 12x10 bi-level, no ordering bits, no prediction, seed 36 | T23.2, T23.7 |
| `jbg_as_txt.txt` | the bytes of `jbg_mono.jbg` under a `.txt` name | T23.10 |
| `jbg_cut.jbg` | `jbg_mono.jbg` minus its last 40 bytes | T23.8 |
| `not_jbig.jbg` | 16 bytes matching no BIH rule | T23.9 |

## Tests

T23.1–T23.13 (routing and the BIH rule, geometry, bi-level and multi-plane pixels,
padded plane widths, resolution layers, stripes, cancellation, a cut file, a
non-JBIG file, on-screen still media). Full catalogue: `doc/selftest.md`.
