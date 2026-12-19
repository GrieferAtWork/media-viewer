# Pixel type (`src/app/pixel.h`)

`pixel_bgra` is a `uint32_t` holding one 8-bit BGRA pixel. Storing the value writes
its bytes in address order B, G, R, A — blue in bits 0..7, green 8..15, red 16..23,
alpha 24..31 — so a run of `pixel_bgra` is exactly the B8G8R8A8 raster every DIB,
`Image` buffer and composite cell in the app holds. Channels are always passed and
read in B, G, R, A order.

| Macro | Result |
|---|---|
| `pixel_bgra_of(b, g, r, a)` | the pixel with those channels |
| `pixel_bgra_getb/g/r/a(px)` | one channel, as a `pixel_channel` in `0..255` |
| `pixel_bgra_withb/g/r/a(px, x)` | `px` with that channel replaced, the other three untouched |
| `pixel_bgra_rd(src)` | the pixel at the address `src` |
| `pixel_bgra_wr(dst, px)` | writes `px` at the address `dst` |

`pixel_channel` is a `uint8_t`: one channel of a pixel. `pixel_bgra_rd`/`pixel_bgra_wr`
move a whole pixel to or from an address in a BGRA raster through `pixel_bgra_cell`, a
union of the value and its four bytes; a pixel value is never copied with `memcpy`.
Working channel by channel is fine as it is: indexing the bytes of a raster, or taking
the channels of a pixel with the getters, is just as valid as reading the whole pixel.

Every component passed in — to `pixel_bgra_of` or to a `with*` — is masked to 8
bits, so an out-of-range value never bleeds into a neighbouring channel:
`pixel_bgra_of(256, -1, 300, 1024)` is the pixel `0, 255, 44, 0`.

A colour is written as its components: `pixel_bgra_of(255, 0, 0, 255)`, never as a
packed value such as `0xFF0000FFu`. The macros are the only place the bit positions
are written out; nothing else in the app shifts a pixel by hand. Reading a raster as a
`pixel_bgra` and reading it byte by byte give the same channels, and `pixels_to_bgra()`
(which trades bytes 0 and 2 of an RGBA pixel) leaves a value that `pixel_bgra` reads
back unchanged.

## Colour type (`src/app/pixel.h`)

`color_bgr` is a `uint32_t` holding a colour without alpha: blue in bits 0..7, green
8..15, red 16..23, the top byte always zero. It is used wherever a colour is carried
without a pixel (config colours, brush and background settings, the checkerboard
tiles). Its alpha byte is never read or written: there is no `color_bgr_geta`,
`color_bgr_witha` or alpha parameter.

| Macro | Result |
|---|---|
| `color_bgr_of(b, g, r)` | the colour with those components, alpha zero |
| `color_bgr_getb/g/r(cl)` | one component, as a `pixel_channel` in `0..255` |
| `color_bgr_withb/g/r(cl, x)` | `cl` with that component replaced, the other two untouched |
| `pixel_bgra_ascolor(px)` | `px` as a `color_bgr`: its alpha dropped |
| `color_bgr_aspixel(cl, a)` | `cl` as a `pixel_bgra` with alpha `a` |

`pixel_bgra` and `color_bgr` are separate types: the only way between them is
`pixel_bgra_ascolor()` and `color_bgr_aspixel()`. Two colours compare as equal with
`==`, so comparing the expected colour of 2 pixels is
`pixel_bgra_ascolor(got) == pixel_bgra_ascolor(want)`, not three channel comparisons.
Components are masked to 8 bits like the pixel ones.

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
