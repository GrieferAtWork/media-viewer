# `dec_avif.c` — AVIF

`src/app/decoder/dec_avif.c`, `src/app/decoder/dec_avif.h`

libavif (`src\external\libavif`, built by `src\external\libavif\build.bat`, which
also builds the AV1 decoder libdav1d in `src\external\libdav1d`) reads the ISOBMFF
container and the AV1 payload of its items. The file is read whole into memory in
4096-byte blocks, so any frame of a sequence can be addressed by index; the frames
are decoded one at a time on demand. `avifImageYUVToRGB` converts every frame to
8-bit BGRA, including the alpha plane, so 10- and 12-bit samples are scaled down.

| part | contents |
|---|---|
| container | the boxes libavif parses: `ftyp` brand, `meta`/`ihdr` with the item list, the `aviC`/`aopc` colour configuration |
| items | one AV1 colour stream, plus a second single-plane AV1 stream when the picture carries alpha |
| frames | `imageCount` items of the sequence, each with its own timing on the container's timescale |

- `open` parses the container and reports `width`, `height`, `frames`, `loops`,
  `can_seek = true`. `imageDimensionLimit` and `imageCountLimit` are set to 0 (no
  limit); libavif's own pixel-count cap stays. `maxThreads = 1`.
- `repetitionCount` counts the repeats after the first pass, so `loops` is
  `repetitionCount + 1`; `AVIF_REPETITION_COUNT_INFINITE` becomes 0 (forever),
  `AVIF_REPETITION_COUNT_UNKNOWN` becomes 1. A still has `frames = 1` and `loops = 1`.
- `first` decodes frame 0, keeps it in the context and hands it over with
  `loader_hand_over_frame`; `next` returns `LOAD_END` for a still and after the last
  frame of a sequence. `seek` decodes any index; an index outside the sequence is a
  `LOAD_ERROR`.
- `delay_ms` comes from `avifDecoderNthImageTiming`: the frame duration rounded to
  the nearest millisecond, never zero; a still reports `FRAME_DELAY_FOREVER`.
- Alpha is reported by scanning the raster of the delivered frame for a sample below
  255 (`image_set_alpha`), so an alpha plane that is entirely opaque is `ALPHA_NO`.
- Cancellation is checked before the container read, on every read block and before
  each frame decode; a cancelled decode returns `LOAD_CANCELLED`.
- Failures name the libavif call and its result: `libavif could not read the AVIF
  container: <libavif message> (<reason>, code N)`, `libavif could not decode AVIF
  frame N: ...`, `libavif could not convert AVIF frame N to BGRA: ...`,
  `libavif decoded AVIF frame N with no pixels`, `the AVIF file is empty`,
  `the AVIF file is too large to hold in memory`, `AVIF frame N is outside the M
  frames of the sequence`.
- `close` destroys the decoder, closes the handle, releases the held frame 0, the
  container bytes and the context.

## Fixtures (`src/app/tests/fixtures_avif.c`)

Encoded by FFmpeg with `libaom-av1` at `crf 0` (libavif here is decode-only). A
fixture is a flat colour, or a grid of flat 8x8 blocks; the colour of frame N adds
53 per frame to the seed. `fixture_avif_pixel(spec, frame, x, y, ...)` is what the
decoder reads back, and a decoded sample never differs from it by more than
`AVIF_TOLERANCE` (2). Pictures with 4:2:0 chroma are one flat colour: chroma
interpolation between two neighbouring block colours shifts samples by tens.
`repetitionCount` of the container is the number of extra passes, so a sequence
written with `-loop 2` reports 2 passes.

| name | shape | used by |
|---|---|---|
| `avif_rgb.avif` | 32x24 flat 4:2:0 colour, seed 110 | T29.2, T29.3, T29.4 |
| `avif_alpha.avif` | 24x16 flat colour plus a second AV1 stream as the alpha plane, 8x8 blocks, seed 111 | T29.3, T29.5, T29.18 |
| `avif_gray.avif` | 24x24 monochrome, 8x8 blocks, seed 112 | T29.3, T29.6 |
| `avif_444.avif` | 32x16 4:4:4, 8x8 blocks, seed 113 | T29.3, T29.7 |
| `avif_10bit.avif` | 24x16 flat colour with 10-bit samples, seed 114 | T29.3, T29.8 |
| `avif_anim.avif` | 16x12, 4 frames at 2 fps, no `loop` box, seed 115 | T29.3, T29.9, T29.10, T29.19 |
| `avif_anim_loop.avif` | the same with `-loop 2`, seed 116 | T29.3 |
| `avif_head_only.avif` | the first 12 bytes of `avif_rgb.avif` | T29.11 |
| `avif_cut.avif` | `avif_rgb.avif` cut in the middle of its payload | T29.12 |
| `avif_avis_head.avif` | 12 bytes: `ftyp` with the `avis` brand, no picture | T29.2 |
| `not_avif.avif` | 16 bytes matching no container rule | T29.13 |
| `avif_as_txt.txt` | the bytes of `avif_rgb.avif` under a `.txt` name | T29.14 |
| `avif_as_avifs.avifs` | the bytes of `avif_rgb.avif` under the `.avifs` name | T29.15 |

## Tests

T29.1–T29.19 (routing and the `.avif`/`.avifs` names, the `ftyp` brand rule,
geometry and loop counts, alpha-plane/monochrome/4:4:4/10-bit pictures, a sequence
with frame delays and seeking, a container without a picture, a cut AV1 payload,
non-AVIF files, cancellation, frame handover, on-screen still and animated media).
Full catalogue: `doc/selftest.md`.
