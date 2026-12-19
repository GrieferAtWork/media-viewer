# `dec_jxl.c` — JPEG XL (libjxl)

`src/app/decoder/dec_jxl.c`, `src/app/decoder/dec_jxl.h`

libjxl (JPEG XL 0.13.0, `src\external\libjxl`, statically linked by
`src\external\libjxl\build.bat`) does the whole decode. The codestream is fed to
the decoder in `JXL_READ_BLOCK` (4096) byte chunks from the `ByteSource`, so the
file never sits in memory whole; `JxlDecoderReleaseInput` keeps the unconsumed
tail of the block for the next turn.

| part | contents |
|---|---|
| codestream | starts with `FF 0A`; `JXL_DEC_BASIC_INFO` gives `xsize`/`ysize`, `alpha_bits`, `have_animation` and the animation's `tps_numerator`/`tps_denominator`/`num_loops` |
| container | the signature box `00 00 00 0C 'J' 'X' 'L' ' ' 0D 0A 87 0A`, then an `ftyp` box and the `jxlc`/`jxlp` boxes whose bodies are the codestream |
| frames | `JXL_DEC_FRAME` reports the frame header (`duration`), `JXL_DEC_FULL_IMAGE` the composited frame |

- `open` subscribes to basic info, frames, full images and the preview, reads the
  basic info and reports `width`/`height`, `frames = 1` for a still and `0` while
  an animation is being walked, `loops` from the animation header (0 = forever),
  and `can_seek` from the handle.
- Each frame is delivered as 8-bit RGBA, converted to BGRA by `pixels_to_bgra`.
  A codestream with `alpha_bits == 0` is recorded `ALPHA_NO`; anything else is
  `ALPHA_UNKNOWN`, settled by the first read.
- `delay_ms` is `duration * 1000 * tps_denominator / tps_numerator`; a frame with
  duration 0 is held `FRAME_DELAY_FOREVER`. A still is one frame and is held
  forever; `next` on it is `LOAD_END`.
- Frame 0 is kept in the context for looping and handed over with
  `loader_hand_over_frame`. `streaming` is off for a one-pass (non-seekable)
  handle and off when `opts.stream_frames` is off. `seek` to an index at or
  behind the cursor restarts the walk (`JxlDecoderDestroy` + `source_seek(0)`) and
  runs up to that index; an index outside the frame count fails with
  `frame N is outside the M frames`, and a one-pass handle fails with
  `the frames of a JPEG XL animation read from a one-pass stream cannot be
  addressed by index`.
- The preview frame a codestream carries (`have_preview`, `preview.xsize/ysize`)
  is decoded by `load` into a local `Image` handed to the thumbnail sink, which
  owns it afterwards; the context keeps no copy of it. A codestream with no
  preview hands over nothing.
- Cancellation is checked before every decoder turn and before every frame of a
  `seek` walk: `LOAD_CANCELLED` with no error text.
- Failures: `libjxl could not read the JPEG XL codestream: <libjxl message>`,
  `libjxl could not read the JPEG XL basic info`,
  `libjxl read the JPEG XL image as WxH`, `the JPEG XL codestream is truncated`,
  `libjxl produced no JPEG XL frame`, `libjxl ran out of frames before frame N`.
  Every libjxl call that can fail is preceded by `JxlClearDebugMessage()`; the
  message libjxl kept in its per-thread message slot (`JxlLastDebugMessage()`) is
  appended to the text when there is one. Its `<file>:<line>: ` prefix is kept,
  reduced to the basename of the libjxl unit.

## Fixtures (`src/app/tests/fixtures_jxl.c`)

`fixture_write_jxl(spec)` encodes a seeded raw picture with the vendored libjxl
encoder (`libjxlenc-d.lib` / `libjxlenc-r.lib`, built by
`src\external\libjxl\build.bat`) in lossless
mode, so a fixture reproduces the seeded pixels bit for bit. A bare codestream
is written; `spec->thumb_w/thumb_h/thumb_seed` add an embedded preview frame and
`spec->frames/frame_delay_ms` make it an animation. `write_container` wraps an
existing codestream in a JXL container.

| name | shape | used by |
|---|---|---|
| `jxl_rgb.jxl` | 40x30 RGB, seed 70 | T26.1, T26.2, T26.3, T26.4, T26.12, T26.13, T26.14 |
| `jxl_gray.jxl` | 24x18 gray, seed 71 | T26.2, T26.3, T26.5 |
| `jxl_rgba.jxl` | 20x16 RGBA, seed 72 | T26.3, T26.6 |
| `jxl_thumb.jxl` | 40x30 RGB (seed 70) with a 10x8 preview (seed 73) | T26.15 |
| `jxl_anim.jxl` | 20x16 RGB, 3 frames seeded 74, 75, 76, 100 ms each, loops forever | T26.16 |
| `jxl_anim_thumb.jxl` | that animation plus a 5x4 preview (seed 75) | T26.17, T26.18 |
| `jxl_container.jxl` | `jxl_rgb.jxl`'s codestream in a container: signature box, `ftyp` box, `jxlc` box | T26.3, T26.7 |
| `jxl_head_only.jxl` | the first 2 bytes of `jxl_rgb.jxl`, the codestream marker only | T26.8 |
| `jxl_cut.jxl` | the first 40 bytes of `jxl_rgb.jxl` | T26.8 |
| `not_jxl.jxl` | 16 bytes matching no JPEG XL rule | T26.9 |
| `jxl_as_txt.txt` | the bytes of `jxl_gray.jxl` under a `.txt` name | T26.10 |

## Tests

T26.1–T26.18 (routing, codestream and container signatures, geometry, RGB/gray/alpha
frames, a codestream in a container, cut and non-JXL files, cancellation, embedded
previews, animations and frame seeking, on-screen still and animated media). Full
catalogue: `doc/selftest.md`.
