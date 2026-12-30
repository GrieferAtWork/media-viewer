# `dec_webp.c` — WebP (libwebp)

`src/app/decoder/dec_webp.c`, `src/app/decoder/dec_webp.h`

libwebp is linked into the exe and is the only route to `webp`. `build.bat` links
`src\external\libwebp\lib\libwebp-d.lib` or `libwebp-r.lib`, building it with
`src\external\libwebp\build.bat` (plus `--release` for the release build) when it
is missing; that static library holds the
decoder, the demuxer and the x86-64 dsp units. `open` adopts the
`ByteSource` and reads the file whole into one buffer in `WEBP_READ_BLOCK` (4096)
byte chunks; `WebPGetFeatures` and `WebPAnimDecoderNew` (`MODE_BGRA`,
`use_threads = 0`) give the canvas size, the frame count and the loop count.
`can_seek` is true: the frames are addressed from the held bitstream, not from the
file.

- Every delivered frame is the whole canvas. libwebp's animation decoder composites
  the ANMF frames onto it itself: blend "over" composites, blend "no-blend" writes the
  frame pixels straight, disposal 0 leaves the frame on the canvas and 1 clears its
  rectangle. A frame that does not fit the canvas is a bitstream error.
- `delay_ms` is the difference between two consecutive decoder timestamps, which is
  the frame's own ANMF duration.
- Frame 0 is kept whole for a streaming loop and handed over with
  `loader_hand_over_frame`; `next` past the last frame is `LOAD_END`. The walk only
  moves forward, so `seek` to an index at or behind the cursor resets the decoder
  (`WebPAnimDecoderReset`) and runs up to the index. An index outside `0..frames-1`
  fails with `frame N is outside the M frames`.
- A still whose bitstream carries no alpha is recorded `ALPHA_NO`; anything else is
  `ALPHA_UNKNOWN`, settled by the first read.
- Cancellation is checked before the file is read, before each read block, before
  `first`, before `next` and before every frame of a `seek` walk: `LOAD_CANCELLED`
  with no error text.
- Failures: `libwebp could not read the WebP header: the bitstream is truncated /
  malformed / ...`, `libwebp could not decode the WebP bitstream`, `libwebp read the
  WebP image as WxH with N frames`, `the WebP file is empty`, `the WebP file is too
  large to hold in memory`.

## Fixtures (`src/app/tests/fixtures_webp.c`)

A still picture is encoded by FFmpeg as lossless WebP from a seeded RGBA raw file, so
its pixels are `fixture_expected_pixel(seed,x,y)` and its alpha is
`fixture_webp_alpha_at(seed,x,y)` (128..255). An animation is assembled by hand: a
`VP8X` canvas, one `ANIM` chunk (background colour, play count) and one `ANMF` per
frame — the picture FFmpeg encoded for that frame (its pixels are
`fixture_expected_pixel(seed,x,y)` in frame-local coordinates), placed at its
rectangle with its duration, dispose and blend flags; the ANMF offsets are stored in
units of two pixels, so a frame's rectangle starts at an even coordinate. Fully transparent fixture pixels decode to
`0,0,0,0`; only their alpha is asserted.

| name | shape | used by |
|---|---|---|
| `webp_still.webp` | 40x30, seed 11, no alpha channel | T19.2, T19.13 |
| `webp_alpha.webp` | 36x24, seed 7, varied alpha | T19.2, T19.3 |
| `webp_clear.webp` | 20x16, seed 5, alpha 0 everywhere | T19.2, T19.4 |
| `webp_spin.webp` | 32x24, four full-canvas frames, 100/200/50/300 ms, plays 0, seeds 101..104 | T19.5, T19.7, T19.10, T19.11, T19.12, T19.13 |
| `webp_canvas.webp` | 48x32, plays 2: full frame (seed 201), 24x16 at (12,8) blend "no-blend" dispose 1 (seed 202, 150 ms), 16x16 at (4,4) blend "over" dispose 0 (seed 203, 180 ms) | T19.6 |
| `webp_outside.webp` | 20x20 canvas, a 10x10 frame at (14,14) — off the canvas | T19.9 |
| `webp_cut.webp` | the first 20 bytes of `webp_still.webp` | T19.8 |

## Tests

T19.1–T19.13 (routing, geometry, alpha, canvas compositing, disposal/blend, seeking,
playback, a truncated bitstream, an out-of-canvas frame). Full catalogue:
`doc/selftest.md`.
