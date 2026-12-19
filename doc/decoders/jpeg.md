# `dec_jpeg.c` — JPEG (libjpeg)

`src/app/decoder/dec_jpeg.c`, `src/app/decoder/dec_jpeg.h`

libjpeg (libjpeg-turbo static build) is the only route to `jpg`. Its error manager
has no jump buffer of its own, so the context embeds a `jpeg_error_mgr` as the first
member of a larger struct whose `error_exit` formats the message into a heap string
and `longjmp`s into that struct's `jmp_buf`; `emit_message` returns 1, so warnings
never reach stderr. Every guarded block enters with `setjmp`; the same jump path
destroys the decompressor, frees scratch rows and empties frame 0.

- `open` adopts the `ByteSource`, installs the cancel predicate, reads the header
  with `jpeg_read_header`, and reports `width`/`height` from the SOF marker,
  `frames = 1`, `loops = 1`, `can_seek`. Zero dimensions fail; a predicate turning
  true during the header yields `LOAD_CANCELLED` with no error text.
- The library reads through a source manager with a 4096-byte window over the
  handle, so a decode never holds the whole file; the skip callback moves the file
  position when a marker exceeds the window.
- `jpeg_start_decompress` keeps the library's output color space: 1 channel for
  grayscale, 3 for RGB/YCbCr, 4 for CMYK. `widen_row` makes four bytes per pixel —
  grayscale repeats its sample, CMYK multiplies each primary by the key sample
  (Adobe CMYK stores ink inverted: 0 is full ink). Rows arrive in blocks of 32 and
  are written straight into frame 0.
- Cancellation: `fill_input_buffer` returns FALSE and the row loop breaks. The
  context records it and returns `LOAD_CANCELLED` with no pixels or error text.
- Failure: `libjpeg could not decode the image: <message>`, `libjpeg could not read
  the header: ...` (`the JPEG header is not readable`). A scan ending early gives
  libjpeg's own reason (`Application transferred too few scanlines` for a file cut
  inside the scan data), or `libjpeg stopped at row R of H` when the library says
  nothing.
- After frame 0 is transferred, a further `first` destroys the decompressor,
  rewinds (re-windable handle only) and re-reads the header, so the same file
  decodes identically every time. Every failure path closes the decompressor, so a
  retry starts from the top of the file rather than tripping the library's state
  check.

## Embedded preview (`load`)

The APP1 `Exif` marker, saved with `jpeg_save_markers(JPEG_APP0 + 1, 65535)` before
the header; the TIFF inside is walked (little/big-endian, magic 42) through IFD0, its
`ExifIFD` (tag `0x8769`) and next-IFD pointers, looking for a sub-IFD with
`Compression` 6 and `StripOffsets`/`StripByteCounts` — that strip is a complete JPEG,
decoded from memory. EXIF with no JPEG strip is not an error.

## Fixtures

| name | shape | writer | used by |
|---|---|---|---|
| `seed8.jpg` | 8x8, seed 1 | stb writer | T3.x, T4.1 |
| `blocks32.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | stb JPEG writer | T4.2, T4.16, T4.17, source of `truncated.jpg` and `header_only.jpg` |
| `gray_blocks32.jpg` | 32x32 of flat 8x8 blocks, one gray sample per pixel, seed 2, quality 100 | libjpeg writer (`JCS_GRAYSCALE`) | T4.25 |
| `cmyk_blocks32.jpg` | 32x32 of flat 8x8 blocks, four CMYK samples per pixel, seed 2, quality 100, Adobe marker | libjpeg writer (`JCS_CMYK`) | T4.26 |
| `handover.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | libjpeg writer | T4.17 (its own bytes are cut 20 past the start-of-scan marker partway through that test) |
| `seed256.jpg` | 256x256, seed 9, quality 80 | stb JPEG writer | T4.20 |
| `exif_preview_4x.jpg` | 800x800 of flat 8x8 blocks, seed 3, quality 100, carrying a 200x200 seed-6 JPEG strip in its APP1 `Exif` IFD | libjpeg writer, then the strip spliced into a hand-built TIFF | T5.19 |
| `exif_preview.jpg` | 1200x900 of flat 8x8 blocks, seed 4, quality 100, carrying a 32x32 seed-9 JPEG strip in its APP1 `Exif` IFD | libjpeg writer, then the strip spliced into a hand-built TIFF | T5.1, T5.6, T5.8, T5.20, T16.21, T16.23, T16.35 |
| `truncated.jpg` | `blocks32.jpg` cut 20 bytes past its start-of-scan marker | raw copy | T4.11 |
| `header_only.jpg` | first 60 bytes of `blocks32.jpg`: no start-of-frame marker | raw copy | T4.11 |

The JPEG fixtures are the only lossy ones: flat blocks at quality 100 use unit
quantization tables and no chroma subsampling, so the DCT round trip leaves at most
one unit per channel (two for CMYK, whose ink samples are multiplied by the key).
T4.2 checks that tolerance and that every decoded block is uniform. Gray fixtures
store `fixture_gray_at(seed,x,y)`, the luminance `(r*299 + g*587 + b*114)/1000` of the
seeded pixel. `seed256.jpg` has no pixel assertions — its size is what makes a decode
long enough for the cancel predicate to stop it mid-file.

## Tests

T4.1–T4.2, T4.11, T4.16–T4.17, T4.20, T4.25–T4.26 (stills, lossy tolerance, truncated
headers, gray and CMYK components, lifecycle, cancellation), T5.1/T5.6/T5.8/T5.19/T5.20
(Exif previews), T16.21/T16.23/T16.35 (previews through the preload cache). Full
catalogue: `doc/selftest.md`.
