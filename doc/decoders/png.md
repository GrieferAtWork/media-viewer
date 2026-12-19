# `dec_png.c` — PNG and APNG (libpng)

`src/app/decoder/dec_png.c`, `src/app/decoder/dec_png.h`

libpng (`src\external\libpng`, built by `src\external\libpng\build.bat`, which
builds zlib in `src\external\zlib` when `src\external\zlib\lib\zlib-<d|r>.lib` is
missing) is linked into the exe and is the only route to PNG variants. The release
variant also compiles libpng's SSE2 filter kernels (`src\src\intel\`, enabled by
`PNG_INTEL_SSE`). `open` adopts
the `ByteSource`, reads the header (`png_read_info`), and reports geometry plus
`frames`/`loops` from `acTL` and `can_seek`. The read structure restarts from the
same handle per frame.

Transforms, in order:

| source | transform | result |
|---|---|---|
| palette | `png_set_palette_to_rgb` | RGB |
| gray < 8 bit | `png_set_expand_gray_1_2_4_to_8` | 8-bit gray |
| `tRNS` | `png_set_tRNS_to_alpha` | real alpha |
| 16-bit | `png_set_scale_16` | 8-bit, **rounded** (`(V*255+32895)>>16`) |
| any gray | `png_set_gray_to_rgb` | R=G=B |
| no alpha | `png_set_add_alpha(0xFF, PNG_FILLER_AFTER)` | opaque RGB+alpha |
| interlaced | `png_set_interlace_handling` | top-down rows, pass by pass |
| any | `png_set_bgr` | BGRA |

Afterwards a row is exactly 4 bytes per pixel, so libpng writes straight into the
destination buffer (canvas for a full-canvas frame, the scratch image otherwise)
with no temporary copy.

## APNG frames

- A still (no `acTL`, or an `acTL` with one frame) has no canvas: frame 0 decodes
  into `frame0`, `next` answers `LOAD_END`, `seek(0)` re-decodes the same pixels.
- A hidden first frame (`acTL` whose leading IDAT has no fcTL) is painted as
  background and never delivered: `frames` counts visible frames only.
- An animated file composites onto a full-size canvas. `png_paint` walks to the
  frame with `png_read_frame_head`, reads its fcTL rectangle, delay, dispose and
  blend op, and decodes its rows — directly into the canvas when the frame covers
  it wholly with blend `source`, otherwise into a scratch buffer painted into the
  canvas. A frame owns its rectangle only once its rows are complete.
- `blend source` writes pixels over the canvas, alpha included. `blend over`
  composites: `out_a = a + b*(255-a)/255`, per channel
  `(src*a + dst*b*(255-a)/255 + out_a/2) / out_a`, all zero when `out_a` is 0.
- Dispose applies before the next frame is painted: `none` leaves the pixels,
  `background` clears the frame's rectangle, `previous` restores the canvas
  snapshot taken under that rectangle beforehand. A delivered frame shows exactly
  what it drew.
- `delay_ms` is the fcTL delay rounded to whole ms
  (`(delay_num*1000 + delay_den/2) / delay_den`, 0 when `delay_den` is 0).
- The stream is sequential: `next` continues from the last frame read; `seek`
  continues forward while the read structure is open and the canvas holds a frame,
  otherwise rewinds (fresh structure, stream at 0, canvas zeroed) and replays up to
  the index. `first` rewinds and replays frame 0. A non-windable handle has no
  `first` rewind and no `seek`: `the frames of a PNG without a re-windable handle
  cannot be addressed by index`. An index outside `0..frames-1` fails with
  `frame N is outside the M frames`.
- An invalid fcTL (zero size, rectangle outside the image, unknown dispose/blend)
  fails while that frame is read: `open` succeeds, `next`/`seek` fail with libpng's
  message. Interlaced files are read in seven passes per frame.
- Frame 0 is kept whole for a streaming loop and handed over with
  `loader_hand_over_frame`. A frame that covers the whole canvas with source
  blending and comes from a color type without alpha is recorded `ALPHA_NO`;
  otherwise the state is `ALPHA_UNKNOWN`, settled by the first read.

libpng errors come through `longjmp`: `png_set_error_fn` captures the message into
a heap string and every guarded block enters with `setjmp(png_jmpbuf(png))`. The
message becomes the error text (`libpng could not read the header: ...`,
`libpng could not decode frame N: ...`). `png_release` is the single cleanup path
(structure, info, handle, frame 0, canvas, scratch frame, row table, disposal
snapshot, context). Zero dimensions from the header is a failure: `libpng read the
image as WxH`.

The read function is the unit of work: each chunk and each 32-row block consults the
cancel predicate. A cancelled read raises `the PNG load was cancelled`, which is
swallowed — the context records the cancellation and no error text reaches the
caller. A short read is reported as libpng's `Read Error`.

## Fixtures

Stills and stills-with-variants (`src/app/tests/fixtures_basic.c`, PNG shapes through
libpng):

| name | shape | writer | used by |
|---|---|---|---|
| `seed8.png` | 8x8, seed 1 | stb writer (`stb_image_write.h`) | T3.x, T4.1, T4.16-T4.18 |
| `seed64.png` | 64x64, seed 7 | libpng | T4.3, source of `truncated.png` |
| `gray8.png` | 8x8, 8-bit gray, seed 1 | libpng | T4.7 |
| `alpha8.png` | 8x8 RGBA, per-pixel alpha, seed 4 | libpng | T4.8 |
| `sample16.png` | 8x8, 16-bit RGB, seed 5 | libpng | T4.9 |
| `dot.png` | 1x1, seed 3 | libpng | T4.12 |
| `seed16.png` | 16x16, seed 11 | libpng | T5.3 |
| `clear8.png` | 8x8 RGBA, seed-1 colour, alpha 0 everywhere | libpng | T6.12, T6.18 |
| `truncated.png` | first 40 bytes of `seed64.png` | raw copy | T4.11, T4.13 |
| `empty.png` | 0 bytes | raw bytes | T3.x |
| `png_interlaced.png` | 8x8 Adam7 RGB still, no `acTL` | libpng | T8.42, T8.43 |

`fixture_png16_sample(seed,x,y,ch) = ((v & 0xFF) % 127 << 8) | 0xFF` — the low byte is
0xFF, so rounding and truncating always differ (T4.9).

APNG fixtures (`src/app/tests/fixtures_apng.c`) go through libpng's own writer: IHDR,
`acTL` (frame count, plays), then per frame `fcTL` + rows + `fcTL` tail. Every frame is
a flat RGBA fill of one palette colour; `fixture_apng_color(index, &r, &g, &b)` is the
same 64-colour cycle of 0/85/170/255 used by the GIF fixtures. Delays are written as
`delay_num = ms`, `delay_den = 1000`. `fixture_write_apng(name, w, h, plays, frames,
count, hidden_first)` takes `ApngFrameSpec { x, y, w, h, index, alpha, delay_ms,
dispose, blend, interlaced }`.

| name | shape | used by |
|---|---|---|
| `apng4.png` | 8x8, four full-canvas frames (indices 1/17/33/51), 100/200/300/400 ms, plays 0 | T8.40, T8.41, T8.52, T8.57 |
| `apng_once.png` | 6x6, two frames, plays 1 | T8.40 |
| `apng_loop3.png` | 6x6, three frames, plays 3 | T8.40 |
| `apng_one.png` | 6x6, `acTL` counting a single frame | T8.42 |
| `apng_partial.png` | 16x12: full frame, 8x8 at (4,2), 4x4 at (10,6) | T8.40, T8.44, T8.51, T8.56 |
| `apng_dispose1.png` | 16x12 partial frames, the middle one dispose 1 | T8.45 |
| `apng_dispose2.png` | 16x12 partial frames, the middle one dispose 2 | T8.46 |
| `apng_blend.png` | 8x8: alpha-200 base, alpha-128 4x4 blend-over patch at (2,2) | T8.47 |
| `apng_hole.png` | 8x8: solid base, alpha-0 4x4 blend-source patch at (2,2) | T8.48 |
| `apng_interlaced.png` | 8x8, two Adam7 frames, 120 ms each | T8.49 |
| `apng_hidden.png` | 8x8, three frames with the first hidden (no fcTL on the leading IDAT): background index 1, then 17 full-canvas 200 ms and 41 4x4 at (2,2) 100 ms | T8.40, T8.50 |
| `apng_still_dispose.png` | 6x6, `acTL` counting one frame whose fcTL carries dispose 2 | T8.58 |
| `apng_cut.png` | `apng4.png` with its last 40 bytes removed | T8.54 |
| `apng_bad_size.png`, `apng_bad_offset.png`, `apng_bad_dispose.png` | frame 1 with a 0-wide rectangle, one shifted off the canvas, one with dispose op 5 | T8.53 |
| `apng_big.png` | 256x256, two frames | T8.55 |

PNG bytes under another name: `png_as_rast.ras` (T31.16), `png_as_sgi.sgi` (T32.2),
`png_as_dds.dds` (T33.2), `wbmp_as_ico.ico`/`icon_as_wbmp.wbmp` (T30.11).

## Tests

T4.3, T4.7–T4.9, T4.11–T4.13 (stills, gray, alpha, 16-bit rounding, truncated and
empty files), T8.40–T8.58 (APNG frames, disposal, blending, interlacing, seeking),
T5.3 (async loading of a PNG). Full catalogue: `doc/selftest.md`.
