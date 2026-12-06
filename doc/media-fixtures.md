# Self-test fixtures (`src/app/tests/fixtures.c`)

`fixtures_prepare()` writes every file into `build\selftest\media\` before the
first assertion runs. Nothing is read from disk to know what a fixture contains:
the expected pixels come from the same seed function the writer used.

## Seeded pixels

```c
fixture_expected_pixel(seed, x, y, &r, &g, &b, &a)
    r = (x*31 + y*17 + seed)      & 0xFF
    g = (x*7  + y*11 + seed*3)    & 0xFF
    b = (x*13 + y*5  + seed*5)    & 0xFF
    a = 255
```
Values below 16 are pushed up, so no fixture is ever near-black.
`fixture_alpha_at(seed,x,y) = (x*5 + y*3 + seed*11) & 0xFF` and
`fixture_png16_sample(seed,x,y,ch) = ((v & 0xFF) % 127 << 8) | 0xFF`, whose low
byte is 0xFF: rounding and truncating always differ (T4.9).

## Files

| name | shape | writer | used by |
|---|---|---|---|
| `seed8.png/bmp/jpg/ppm/pgm/tga` | 8x8, seed 1 | stb writers (`stb_image_write.h`) | T3.x, T4.1, T4.4, T4.5, T4.6, T4.16-T4.18, T4.20 |
| `seed64.png` | 64x64, seed 7 | libpng | T4.3, source of `truncated.png` |
| `blocks32.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | stb JPEG writer | T4.2, T4.16, T4.17, source of `truncated.jpg` and `header_only.jpg` |
| `gray_blocks32.jpg` | 32x32 of flat 8x8 blocks, one gray sample per pixel, seed 2, quality 100 | libjpeg writer (`JCS_GRAYSCALE`) | T4.25 |
| `cmyk_blocks32.jpg` | 32x32 of flat 8x8 blocks, four CMYK samples per pixel, seed 2, quality 100, Adobe marker | libjpeg writer (`JCS_CMYK`) | T4.26 |
| `handover.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | libjpeg writer | T4.17 (its own bytes are cut 20 past the start-of-scan marker partway through that test) |
| `seed256.jpg` | 256x256, seed 9, quality 80 | stb JPEG writer | T4.20 |
| `exif_thumb.jpg` | 2000x2000 of flat 8x8 blocks, seed 2, quality 100, carrying a 32x32 seed-5 JPEG strip in its APP1 `Exif` IFD | libjpeg writer, then the strip spliced into a hand-built TIFF | T5.1, T5.6, T5.8 |
| `gray8.png` | 8x8, 8-bit gray, seed 1 | libpng | T4.7 |
| `alpha8.png` | 8x8 RGBA, per-pixel alpha, seed 4 | libpng | T4.8 |
| `sample16.png` | 8x8, 16-bit RGB, seed 5 | libpng | T4.9 |
| `sample.psd` | 12x9, three uncompressed 8-bit planes (R,G,B), seed 6 | hand-written header + planes | T4.10 |
| `preview.psd` | 1200x900, three uncompressed planes seed 7, followed by Photoshop's flattened preview plane (seed 12) | hand-written header + planes | T5.8, T5.9 |
| `dot.png` | 1x1, seed 3 | libpng | T4.12 |
| `seed16.png` | 16x16, seed 11 | libpng | T5.3 |
| `media100x50.ppm` | 100x50, seed 13 | hand-written P6 | T6.1, T6.2, T6.5, T6.13, T6.14, T6.15, T6.20, T6.21 |
| `media1200x600.ppm` | 1200x600, seed 9 | hand-written P6 | T6.22 |
| `clear8.png` | 8x8 RGBA, seed-1 colour, alpha 0 everywhere | libpng | T6.12, T6.18 |
| `huge.ppm` | 8000x2000, seed 9 | hand-written P6 | T4.12, T4.20, T5.2, T5.4, T5.5, T5.7, T5.8, T5.10 |
| `header_only.ppm` | `P6\n8 8\n255\n` - a full header, no pixels | raw bytes | T4.16 |
| `truncated.png` | first 40 bytes of `seed64.png` | raw copy | T4.11, T4.13 |
| `truncated.jpg` | `blocks32.jpg` cut 20 bytes past its start-of-scan marker | raw copy | T4.11 |
| `header_only.jpg` | first 60 bytes of `blocks32.jpg`: no start-of-frame marker | raw copy | T4.11 |
| `square.svg`, `notes.txt` | 12x9 svg / mixed line endings | text | T3.x |
| `clip.mp4/mkv/avi/flv`, `png_named_as_txt.txt` | header-only containers | raw bytes | T3.x |
| `extension_only.mov` | 4 bytes, no container magic: the extension alone identifies it | raw bytes | T3.8 |
| `empty.png` (0 B), `truncated_bmp.bmp` ("BMx"), `truncated_gif.gif` (6 B), `one_byte.ppm`, `mystery.dat` | deliberately broken | raw bytes | T3.x, T4.11 |

The JPEG fixtures are the only lossy ones. Flat blocks at quality 100 mean unit
quantization tables and no chroma subsampling, so a block survives the DCT intact;
the YCbCr round trip and the decoder's fixed-point IDCT still leave at most one unit
per channel, which T4.2 allows and T4.2 also checks that every decoded block is
uniform. Every gray fixture stores `fixture_gray_at(seed,x,y)`, the luminance
`(r*299 + g*587 + b*114)/1000` of the seeded pixel (block-quantised in the JPEG
fixtures). The CMYK fixture's ink samples are `fixture_cmyk_block(seed,bx,by,s)` -
stored ink (0 is full ink), so the pixel the decoder must produce is
`s[0]*s[3]/255, s[1]*s[3]/255, s[2]*s[3]/255`; the product takes the tolerance to
two units per channel. `seed256.jpg` carries no pixel assertions: its size is what
makes a decode long enough for the cancel predicate to stop it in the middle.

`fixture_decode_rgba(path, &w, &h)` decodes any fixture back to RGBA through stb
(caller frees); it exists for tests that need the bytes, not the media engine.
