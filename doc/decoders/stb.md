# `dec_stb.c` — bmp, tga, psd, ppm, pgm

`src/app/decoder/dec_stb.c`, `src/app/decoder/dec_stb.h`

One `open`/`load`/`first`/`close` set serves all five handlers; stb picks the
format from the bytes, not the name.

- `open` adopts the probe's `ByteSource` (no path, no second `fopen`), reads only
  the header via `stbi_info2_from_callbacks`, and reports `width`, `height`,
  `frames = 1`, `loops = 1`, `can_seek`. For a PSD it also records where the
  flattened preview plane begins (0 when there is none — not an error).
- `load` decodes frame 0: a re-windable handle is positioned with `stb_goto`, a
  non-windable one is already at byte 0 and read straight through. Decoding runs
  through `stbi_load_from_callbacks` on the same handle, so peak memory is the
  decoded image. Only PSD carries an embedded preview, handed to the sink before
  the main planes are read. stb converts everything to 8 bits per channel; its
  channel out-parameter reports the file's channel count, not the requested one.
- `first` delivers frame 0 via `loader_hand_over_frame` (buffer moved on the last
  call, copied while the caller streams), `index = 0`, `delay_ms = 0`.
- Cancellation: the read callback fetches at most `STB_READ_BLOCK` (4096) bytes and
  consults the predicate before each block. The decoder checks its own cancellation
  flag before stb's error, so a cancelled decode yields `LOAD_CANCELLED` with no
  pixels and no error text.
- Failure: `stb could not decode the image: <reason>`, `stb could not read the
  header: <reason>`, or `stb decoded the image as WxH`.
- `close` frees frame 0 (already empty if transferred), closes the handle and frees
  the context; it is also the cleanup path when `open` fails.

## PSD preview

Photoshop's flattened preview plane, found at `open` (`preview_at`, `preview_planes`):
channel blocks read as raw bytes and assembled into BGRA, alpha only when a fourth
plane exists.

## Fixtures (`src/app/tests/fixtures_basic.c`)

| name | shape | writer | used by |
|---|---|---|---|
| `seed8.bmp`, `seed8.tga`, `seed8.ppm`, `seed8.pgm` | 8x8, seed 1 | stb writers (`stb_image_write.h`) | T3.x, T4.1, T4.4, T4.5, T4.6, T4.16-T4.18, T4.20, T13.16 |
| `sample.psd` | 12x9, three uncompressed 8-bit planes (R,G,B), seed 6 | hand-written header + planes | T4.10 |
| `preview.psd` | 1200x900, three uncompressed planes seed 7, followed by Photoshop's flattened preview plane (seed 12) | hand-written header + planes | T5.8, T5.9 |
| `media100x50.ppm` | 100x50, seed 13 | hand-written P6 | T6.1, T6.2, T6.5, T6.13, T6.14, T6.15, T6.20, T6.21 |
| `media1200x600.ppm` | 1200x600, seed 9 | hand-written P6 | T4.12, T4.20, T5.2, T5.4, T5.5, T5.7, T5.8, T5.10, T5.11, T5.12, T5.14, T6.22, T11.28, T11.33, T11.34, T11.35 |
| `header_only.ppm` | `P6\n8 8\n255\n` — a full header, no pixels | raw bytes | T4.16 |
| `one_byte.ppm` | 1 byte | raw bytes | T3.x, T4.11 |

## Tests

T4.1–T4.6, T4.10 (stills, channel counts, PSD preview), T4.16–T4.18, T4.20
(lifecycle, frame-0 hand-over, cancellation), T3.x (routing). Full catalogue:
`doc/selftest.md`.
