# `dec_ff.c` — farbfeld

`src/app/decoder/dec_ff.c`, `src/app/decoder/dec_ff.h`

A farbfeld picture is raw pixels: 8 bytes of magic `farbfeld`, the width and the
height as big-endian 32-bit unsigned integers, then `w*h` big-endian 16-bit RGBA
samples, row-major.

| part | contents |
|---|---|
| header | `farbfeld` + two big-endian 32-bit dimensions; 16 bytes |
| pixels | 8 bytes per pixel: R, G, B, A, each big-endian 16-bit |

- `open` reads the header and reports `width`, `height`, `frames = 1`,
  `loops = 1`, `can_seek` from the handle, then decodes the whole picture.
- A sample becomes `sample / 257`, so `65535` is `255`. The rows are read one at
  a time into a row buffer, so the file never sits in memory whole; the alpha
  state is `ALPHA_YES` as soon as a row carries a sample below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the header read and before every row.
- Failures: `the farbfeld header is shorter than 16 bytes`,
  `the farbfeld magic "farbfeld" is missing`,
  `farbfeld read the image as WxH` (a zero or oversized dimension),
  `the farbfeld file ends after N of its M rows`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## Fixtures (`src/app/tests/fixtures_ff.c`)

`fixture_write_ff(spec)` writes the header and the samples by hand. A seeded
sample is the 8-bit channel value times 257; `spec->alpha` puts
`fixture_alpha_at` in the fourth channel; `spec->raw16` writes
`mod(x*1000 + y*333 + channel*111 + seed*7, 65536)`, values 257 does not divide.
`fixture_ff_sample(spec, x, y, channel)` is the sample in the file and
`fixture_ff_pixel(spec, x, y, ...)` the byte the decoder reads back from it.

| name | shape | used by |
|---|---|---|
| `ff_rgb.ff` | 40x30 RGBA, seed 80, alpha 255 | T27.2, T27.3, T27.4, T27.12, T27.13 |
| `ff_alpha.ff` | 20x16 RGBA, seed 81, per-pixel alpha | T27.2, T27.3, T27.5, T27.14 |
| `ff_16bit.ff` | 8x8, samples 257 does not divide, seed 82 | T27.2, T27.3, T27.6 |
| `ff_header_only.ff` | a 4x4 header and no pixel data | T27.7 |
| `ff_zero_size.ff` | a header declaring a width of 0, 16 pixel bytes | T27.9 |
| `ff_cut.ff` | `ff_rgb.ff` cut 20 bytes into its last row | T27.8 |
| `not_ff.ff` | 16 bytes matching no farbfeld rule | T27.10 |
| `ff_as_txt.txt` | the bytes of `ff_rgb.ff` under a `.txt` name | T27.11 |

## Tests

T27.1–T27.14 (routing and the `farbfeld` magic, geometry, RGBA and alpha pixels,
16-bit sample scaling, a header without pixels, a cut last row, a zero-sized
header, a non-farbfeld file, cancellation, frame handover, on-screen still media).
Full catalogue: `doc/selftest.md`.
