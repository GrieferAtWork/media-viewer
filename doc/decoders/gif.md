# `dec_gif.c` — GIF

`src/app/decoder/dec_gif.c`, `src/app/decoder/dec_gif.h`

Frames are decoded from the adopted handle on demand onto a `width x height`
canvas, so an animated file never holds more than the canvas plus the frame being
delivered.

- `open` reads no pixels: magic (`GIF87a`/`GIF89a`), logical screen, and the global
  colour table when the packed flag says one exists (`2 << (packed & 7)` entries).
  A re-windable handle gets a header-only walk of the block chain, recording one
  entry per image descriptor: offset, x/y/w/h, delay, dispose, transparent index,
  local palette size, interlace flag — `frames` is the descriptor count, `can_seek`
  is true. A non-windable handle stops at the first descriptor: `frames` is 0,
  `can_seek` false, and that descriptor's data is held in the context. A Graphic
  Control Extension applies to the descriptor that follows it; a graphic control delay under 2 centiseconds, or no graphic control at all,
  holds the frame 100 ms. `NETSCAPE2.0` sets
  `loops` (0 = forever), otherwise 1. Errors: missing trailer, zero-sized frame,
  frame with no colour table, LZW min code size above 12, a block byte that is
  neither extension nor image.
- Frames are composited by `first` (rewind, paint frame 0), `next` (continue) or
  `seek`. `seek` walks forward when the index is at or after the cursor; when it is
  behind and the frame covers the whole screen opaquely with dispose not "restore",
  it is read alone (nothing painted earlier survives); otherwise the stream rewinds
  and paints up to the index. For a non-windable handle `first` decodes the frame at
  the cursor and `next` the following descriptor; `seek` answers `LOAD_ERROR` with
  `the frames of a GIF without a re-windable handle cannot be addressed by index`.
  The disposal of the delivered frame is applied before the next is painted: 2
  clears its rect, 3 restores the canvas snapshot taken before it.
- LZW runs at `min code size + 1` bits with a 4096-entry dictionary, reading
  sub-blocks until the terminator. Clear code resets the dictionary;
  end-of-information ends the frame; a code equal to the next free entry expands to
  the previous chain plus its own first byte. Code 0 is an ordinary palette index —
  the stream ends at the sub-block terminator, not at a code. Pixels use the frame's
  own palette if it has one, else the global; an index beyond the table clamps to the
  last entry. Interlaced frames walk rows in pass order 0,4,2,6,1,3,5,7. A
  transparent index writes nothing. Once a frame's pixels are complete its remaining
  sub-blocks are consumed, so a sequential cursor lands on the next block marker.
- `gif_deliver` copies the canvas to the caller; frame 0 is handed over with
  `loader_hand_over_frame`. The canvas is recorded `ALPHA_YES` when it is cleared
  or rewound, `ALPHA_NO` when a whole frame of opaque pixels covers it, and
  `ALPHA_UNKNOWN` after a partial blend or a snapshot restore.
- Cancellation is checked at every byte and sub-block read: `open`, `first`, `next`
  and `seek` return `LOAD_CANCELLED` with no error text.
- Failures name the part that broke: `the screen descriptor is truncated`, `the GIF
  declares a 0x5 screen`, `the GIF frame has no color table`, `frame N has no image
  descriptor`, `the frame data ends after P of Q pixels (LZW code size N)`, `the
  media stream is closed`.

A streamed GIF run holds four BGRA buffers: the display buffer, the pump's decode
slot, the decoder canvas and the retained frame 0 (`doc/anim.md`).

## Fixtures (`src/app/tests/fixtures_gif.c`)

`jo_gif.c` and `kdtree.c` (from `src/external/gifcap`) are `#include`d into the
fixture generator, so hand-built files can use `jo_gif_frame` and its LZW encoder.
Every fixture uses a 256-entry palette: index 0 is black, reserved for
transparent/delta entries; 1..255 repeat 64 colours with channels 0/85/170/255, so a
nearest-colour search can never pick wrong. `fixture_gif_color(index, &r, &g, &b)`
gives the expected colour.

| name | shape | writer | used by |
|---|---|---|---|
| `anim4.gif` | 8x8, four flat frames (indices 17/33/51/67), 100/200/300/400 ms, loops forever | gifcap | T8.20, T8.21, T8.22, T8.23, T13.16 |
| `zero_delay.gif` | 8x8, three flat frames (indices 17/33/51), graphic control delays 0, 1 and 2 centiseconds, loops forever | gifcap | T8.39, T8.81 |
| `slow75.gif` | 8x8, 75 flat frames (index `17 + f`), one second each, loops forever | gifcap | T12.11 |
| `anim_once.gif` | 8x8, two frames, no Netscape extension | gifcap | T8.20 |
| `delta.gif` | 16x16, frame 1 redraws only its left half | gifcap | T8.25 |
| `noisy.gif` | 100x100, three frames, per-pixel index `1 + (x*7 + y*13 + f*5) % 8` | gifcap | T8.35, T8.36, T8.37 |
| `anim_loop3.gif` | 6x6, three frames, loop count 3 | hand-built blocks | T8.20 |
| `interlaced.gif` | 8x8, one interlaced frame whose rows cycle four colours | hand-built blocks | T8.29 |
| `dispose2.gif` | 16x12 base, a 5x7 dispose-2 frame, then a 1x1 frame | hand-built blocks | T8.26 |
| `dispose3.gif` | 8x8 base, a 4x4 dispose-3 frame, then a 1x1 frame | hand-built blocks | T8.27 |
| `transparent.gif` | 6x6, one frame, transparent index 0, rows cycle 0..3 | hand-built blocks | T8.28 |
| `local_palette.gif` | 8x8, frame 1 carries a four-entry local palette | hand-built blocks | T8.30 |
| `gif87a.gif` | `GIF87a` magic, one frame, no Graphic Control Extension | hand-built blocks | T8.31 |
| `short_frame.gif` | 8x8 frame whose LZW data holds only 16 of its 64 pixels | hand-built blocks | T8.33 |
| `zero_frame.gif` | an 8x8 screen with a 0x5 image descriptor | hand-built blocks | T8.34 |
| `no_palette.gif` | an 8x8 screen with no global table and one descriptor carrying none | hand-built blocks | T8.38 |
| `cut_frame.gif` | the gif87a frames with the file's last 30 bytes removed | hand-built, then raw cut | T8.32 |
| `truncated_gif.gif` | 6 bytes | raw bytes | T3.x, T8.32 |

## Tests

T8.20–T8.39 (frame counts, delays, loops, disposal, transparency, interlacing, local
palettes, GIF87a, cut frames, missing palettes), T12.11 (a long GIF under the change
watch), T13.16 (playback through the preload cache). Full catalogue:
`doc/selftest.md`.
