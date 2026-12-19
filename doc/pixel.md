# Pixel type (`src/app/pixel.h`)

`pixel_bgra` is a `uint32_t` holding one 8-bit BGRA pixel. Storing the value writes
its bytes in address order B, G, R, A — blue in bits 0..7, green 8..15, red 16..23,
alpha 24..31 — so a run of `pixel_bgra` is exactly the B8G8R8A8 raster every DIB,
`Image` buffer and composite cell in the app holds. Channels are always passed and
read in B, G, R, A order.

| Macro | Result |
|---|---|
| `pixel_bgra_of(b, g, r, a)` | the pixel with those channels |
| `pixel_bgra_getb/g/r/a(px)` | one channel, as an `int` in `0..255` |
| `pixel_bgra_withb/g/r/a(px, x)` | `px` with that channel replaced, the other three untouched |

Every component passed in — to `pixel_bgra_of` or to a `with*` — is masked to 8
bits, so an out-of-range value never bleeds into a neighbouring channel:
`pixel_bgra_of(256, -1, 300, 1024)` is the pixel `0, 255, 44, 0`.

A colour is written as its components: `pixel_bgra_of(255, 0, 0, 255)`, never as a
packed value such as `0xFF0000FFu`. The macros are the only place the bit positions
are written out; nothing else in the app shifts a pixel by hand. Reading a raster as
a `pixel_bgra` and reading it byte by byte give the same channels, and
`pixels_to_bgra()` (which trades bytes 0 and 2 of an RGBA pixel) leaves a value that
`pixel_bgra` reads back unchanged.

## Tests

- **T0.33** — `pixel_bgra stores its channels B,G,R,A`: the pixel is written into a
  union of the value and a `uint8_t[4]`, whose elements then read B,G,R,A; the getters
  read those bytes back, a three-pixel row is a 12-byte run with no padding, and an
  RGBA pixel run through `pixels_to_bgra()` packs to the same value.
  (`src/app/tests/test_phase0_pixel.c`)
- **T0.34** — `pixel_bgra_of/get*/with* round trip`: each `with*` changes exactly one
  channel and nothing else, the four chained edits equal the `of` of the same
  components, out-of-range components mask to 8 bits, and `of` after the four getters
  returns the original pixel for 256 patterns.
