# `dec_rast.c` — Sun Raster

`src/app/decoder/dec_rast.c`, `src/app/decoder/dec_rast.h`

A Sun Raster (Sun bitmap) is a 32-byte header of eight big-endian 32-bit fields, an
optional colour map, then the pixel data of one picture. A file can hold several
pictures one after another; each is a frame of the same item.

| part | contents |
|---|---|
| header | magic `59 A6 6A 95`, width, height, depth (`1/4/8/24/32`), length (hint), type (`0/1/2/3/4/5/65535`), map type (`0/1/2`), map length |
| map | type 1: three planes of `length/3` (red, green, blue); type 2: one gray per index |
| pixels | rows top to bottom, each `((width * depth + 15) / 16) * 2` bytes; the trailing padding byte holds no pixels |

- `open` reads the whole file into memory and walks it into a list of pictures: a
  magic, its header, its map, its pixel data (for type 2 the run-length stream is
  scanned to find its end), then the next magic if one follows. Bytes between one
  picture's data and the next magic are skipped. It reports the widest/tallest
  picture, `frames` = picture count, `loops = 1`, `can_seek = true`.
- Every header field must fit in a positive signed 32-bit value; width, height,
  depth, type, map type, map length and the map-type/length combination are checked
  before anything is trusted. Types 4, 5 and 65535 pass the header walk and are
  reported when their pixels are decoded.
- A map type 1 on a 24- or 32-bit picture is read and skipped; map type 1 with length
  0 behaves as no map. Indices the depth cannot address use the last map entry.
- Run-length (type 2): any byte other than `128` is literal; `128` is an escape whose
  following byte is the run length minus one (`128 0` is a literal `128`), and for a
  run of more than one byte the byte after that is the value. The stream covers the
  row padding bytes, so a run spans row boundaries.
- A 32-bit pixel is the colour first — red, green, blue for type 3, blue, green, red
  for every other type — followed by a byte that carries no colour. Pictures written
  by the format put the pixel's alpha in that byte (`0` transparent, `255` opaque); it
  reports alpha only when its pixels carry different alpha bytes and the pixels those
  bytes hide all have the same colour, otherwise every pixel is drawn fully opaque.
  - Decoders that take the uncoloured byte first put every channel one byte off.
    Pictures made while the format was in use decode correctly with the colour-first
    order.
- Cancellation is checked before the read, before every read block, before every
  picture decode and every row of the pixel expansion.
- Failures: `the media stream is closed`, `the sun raster file is empty`, `the sun
  raster file is too large to hold in memory`, `the sun raster file holds no picture:
  its header is shorter than 32 bytes` / `no magic 59 A6 6A 95 at its start (the
  first bytes are ...)`, `the sun raster width/height/pixel length is N`, `the sun
  raster depth is N; 1, 4, 8, 24 and 32 bits are read`, `the sun raster type is N;
  0, 1, 2, 3, 4, 5 and 65535 are read`, `the sun raster colour map type is N; 0, 1
  and 2 are read`, `the sun raster colour map is N bytes; at most 768 are read`,
  `the sun raster RGB colour map is N bytes; it is stored as three planes, so its
  length is a multiple of 3`, `the sun raster declares a colour map of N bytes with
  map type 0`, `the colour map of sun raster picture N runs past the end of the
  file`, `the sun raster picture is WxH: too many pixels to hold`, `the sun raster
  picture ends after N of its M rows`, `the sun raster run-length stream ends after
  N of its M bytes`, `the sun raster picture N is type M (name); that raster type is
  not decoded`, `picture N is out of range: the sun raster has M pictures`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame, the picture list, the file bytes and
  the context.

## Fixtures (`src/app/tests/fixtures_rast.c`)

`put_picture(spec)` writes a 32-byte big-endian header, an optional map and the pixel
data by hand. `fixture_rast_index(spec, x, y)` is the index or component stored at
(x,y): seeded gray for a seeded picture, `flat` everywhere except pixel 0,0 (which
stores 128 — the escape value — for run-length fixtures); `fixture_rast_pixel()` is
the colour the decoder shows. A 32-bit picture's alpha bytes come from `alpha_flat`
(all equal), `alpha_clear` (the last `alpha_clear` pixels are 0, the rest 255) or the
seed.

| name | shape | used by |
|---|---|---|
| `rast_mono.ras` | 24x16, 1 bit, no map, seed 140 | T31.2, T31.3, T31.5, T31.6, T31.12, T31.20, T31.21 |
| `rast_4bit.ras` | 13x7, 4 bits, rows end in a padding byte, seed 141 | T31.2, T31.5, T31.6, T31.12 |
| `rast_8bit.ras` | 10x8, 8 bits, seed 142 | T31.2, T31.5, T31.12 |
| `rast_map_rgb.ras` | 12x9, 8 bits, 768-byte RGB map, seed 143 | T31.3, T31.7, T31.12, T31.19 |
| `rast_map_raw.ras` | 12x9, 4 bits, 16-byte raw map, seed 144 | T31.7, T31.12 |
| `rast_map_1bit.ras` | 8x6, 1 bit, 6-byte RGB map, seed 145 | T31.7, T31.12 |
| `rast_map_long.ras` | 8x6, 1 bit, 768-byte RGB map: two usable entries | T31.7 |
| `rast_map24.ras` | 6x5, 24 bits with a map the reader skips | T31.7 |
| `rast_rgb24.ras` | 16x12, 24 bits, type 3 (red first), seed 147 | T31.8, T31.12 |
| `rast_bgr24.ras` | 16x12, 24 bits, type 1 (blue first), seed 147 | T31.8, T31.12 |
| `rast_rgba.ras` | 8x6, 32 bits, type 3, alpha per pixel, seed 148 | T31.2, T31.9, T31.12 |
| `rast_bgra32.ras` | 8x6, 32 bits, type 1, alpha per pixel, seed 149 | T31.9, T31.12 |
| `rast_alpha0.ras` | 6x4, 32 bits, every alpha byte 0 | T31.9 |
| `rast_alpha_diff.ras` | 6x4, 32 bits, last 3 pixels alpha 0, colours differ | T31.9 |
| `rast_alpha_flat.ras` | 6x4, 32 bits, last 3 pixels alpha 0, all one colour | T31.9 |
| `rast_rle8.ras` | 9x4, 8 bits, run-length, flat 200 with a 128 pixel, 4 junk bytes after | T31.3, T31.10, T31.11, T31.12 |
| `rast_rle1.ras` | 24x16, 1 bit, run-length | T31.10, T31.11, T31.12 |
| `rast_rle4.ras` | 13x7, 4 bits, run-length | T31.10, T31.11, T31.12 |
| `rast_rle24.ras` | 6x4, 24 bits, run-length, type 3 | T31.11, T31.12 |
| `rast_rle32.ras` | 6x4, 32 bits, run-length | T31.11, T31.12 |
| `rast_rle_long.ras` | 20x16, 8 bits, run-length: the longest run `128 255 value` | T31.10 |
| `rast_wronglen.ras` | 10x8, 8 bits, length field 0 | T31.3, T31.13 |
| `rast_biglen.ras` | 10x8, 8 bits, length field 99999 | T31.13, T31.19 |
| `rast_two.ras` | two pictures: 24x16 1-bit and 10x8 8-bit, junk between them | T31.3, T31.14, T31.22 |
| `rast_zero_w.ras`, `rast_zero_h.ras`, `rast_bad_depth.ras`, `rast_bad_type.ras`, `rast_bad_maplen.ras`, `rast_map_big.ras`, `rast_map_no_type.ras`, `rast_huge_field.ras` | headers that refuse themselves | T31.15 |
| `rast_type4.ras`, `rast_type5.ras`, `rast_type65535.ras` | valid headers, pixel data no decoder reads | T31.18 |
| `rast_le.ras` | the magic written little-endian | T31.4 |
| `rast_truncated.ras` | the first 20 bytes of `rast_mono.ras` | T31.16 |
| `rast_cut.ras` | a picture whose pixel data stops after 3 of 16 rows | T31.17 |
| `rast_rle_cut.ras` | a run-length stream cut inside a run | T31.17 |
| `rast_odd.bin` | raster bytes under an unknown extension | T31.2 |
| `rast_as_txt.txt` | raster bytes under a `.txt` name | T31.2 |
| `png_as_rast.ras` | the bytes of `truncated.png` under a `.ras` name | T31.16 |
| `not_rast.ras` | 8 bytes that are no raster | T31.16 |

## Tests

T31.1–T31.22 (routing and the extension list, the magic and a little-endian head,
geometry and picture counts, 1/4/8-bit depths, word-aligned rows, RGB and raw maps,
red-first and blue-first 24-bit pixels, 32-bit alpha and the opaque fallback,
run-length at every depth, the length field as a hint, concatenated pictures as
frames, refused headers, a short header, cut pixel data, types 4/5/65535,
cancellation, frame handover, on-screen still and stepped media). Full catalogue:
`doc/selftest.md`.
