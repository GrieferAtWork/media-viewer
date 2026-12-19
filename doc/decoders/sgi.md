# `dec_sgi.c` — Silicon Graphics Image

`src/app/decoder/dec_sgi.c`, `src/app/decoder/dec_sgi.h`

A 512-byte header followed by the pixel data of one picture. Every multi-byte value —
header fields, samples, run-length tokens — is big endian.

| part | contents |
|---|---|
| header | magic `01 DA`, storage (`0` plain, `1` run-length), bytes per sample (`1/2`), dimension (`1/2/3`), xsize, ysize, zsize, pixmin/pixmax, 80-byte name, colormap (`0` plain), 404 unused bytes |
| plain pixels | plane 0 red, plane 1 green, plane 2 blue, plane 3 alpha, one plane after another; inside a plane the scanlines run bottom row first, samples left to right, `width * bytes per sample` bytes each, no padding |
| run-length | `height * planes` big-endian offsets, then `height * planes` lengths, then the blocks; entry `y + z * height` is scanline `y` of plane `z` |

- `open` reads the header, checks it field by field and reports `width` = xsize,
  `height` = ysize (1 when the dimension is 1), `planes` = zsize for dimension 3 and
  1 for dimensions 1 and 2, `frames = 1`, `loops = 1`, `can_seek` from the handle.
- Dimension 3 accepts 1, 3 or 4 planes; dimensions 1 and 2 must declare one.
  `colormap` must be 0, `pixmin`/`pixmax` scale nothing.
- A 2-byte sample is unsigned and reduced by integer division by 257 (`65535` becomes
  `255`, `32767` becomes `127`). One plane is gray (red, green and blue get that
  value); the fourth plane is alpha (`0` transparent, `255` opaque) and makes the
  image report alpha when any of its values is below 255.
- Run-length tokens are one byte for 1-byte samples and a big-endian 16-bit value for
  2-byte samples (the high byte is ignored). `token & 0x7f` is the number of samples,
  `token & 0x80` means the samples follow the token; a count of 0 ends the scanline.
  Each scanline is seeked to its own offset and read into a buffer of `4 * width + 10`
  bytes: blocks may be in any order, overlap, leave gaps and start at odd offsets.
  The scanline is done when it holds `width` samples; the rest of its bytes are
  ignored.
- The plain path reads the first scanline before allocating the raster; the size of
  the pixel data is computed in 64 bits.
- Cancellation is checked before the header read, before the decode, before every
  plain scanline and before every run-length block.
- Failures: `the media stream is closed`, `the sgi file is empty`, `the sgi header is
  shorter than 512 bytes: N are readable`, `the sgi magic is XX YY; 01 DA is expected
  at the start`, `the sgi storage method is N; 0 (uncompressed) and 1 (run-length
  encoded) are read`, `the sgi sample size is N bytes; 1 and 2 are read`, `the sgi
  dimension is N; 1, 2 and 3 are read`, `the sgi pixel kind is N; only plain pixel
  data (0) is read - 1 (dithered packed RGB), 2 (palette indices) and 3 (palette only)
  are not`, `the sgi picture declares N planes; 1, 3 and 4 are read`, `the sgi picture
  of dimension N declares M planes; it holds one plane`, `the sgi width/height is 0`,
  `the sgi picture ends after N of its M scanlines`, `the sgi picture's pixel data at
  byte 512 cannot be reached`, `the run-length scanlines of an sgi picture sit at
  offsets that a stream which cannot be re-wound cannot reach`, `the sgi scanline
  tables are shorter than N bytes`, `the sgi scanline N of plane M starts at offset O,
  before the compressed data at F` / `past the end of the file` / `and runs past the
  end of the file`, `the sgi scanline N of plane M is L bytes; a row of W samples uses
  at most C`, `the sgi scanline ends after N of its M samples: its K bytes are used up`
  / `its K bytes hold no token left` / `a terminator follows`, `the sgi scanline runs
  N samples at sample M, past its K samples`, `the sgi scanline's literal run of N
  samples at sample M runs past its K bytes`, `the sgi scanline's run of N samples at
  sample M has no value inside its K bytes`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame, the scanline buffer and the context.

## Fixtures (`src/app/tests/fixtures_sgi.c`)

`put_picture(spec)` writes a 512-byte big-endian header and the planes by hand: plane
0 red, plane 1 green, plane 2 blue, plane 3 alpha, each plane's scanlines bottom row
first. `fixture_sgi_pixel(spec, x, y)` is the colour the decoder shows: seeded pixels
for a seeded picture, `flat` everywhere when the spec sets it, alpha from `alpha`
(flat) or the seed for a four-plane picture. A 2-byte sample stores `value * 257`.
Run-length specs write an offset table, a length table and one block per scanline;
`reversed` writes the blocks in reverse table order, `gap` inserts junk bytes between
them, `overlap` makes one table entry repeat entry 0's offset and length, and `term`
is the terminator token.

| name | shape | used by |
|---|---|---|
| `sgi_gray.sgi` | 24x16, one plane, 1 byte, seed 200 | T32.2, T32.3, T32.6, T32.10, T32.19, T32.20 |
| `sgi_rgb.sgi` | 20x12, three planes, 1 byte, seed 201 | T32.2, T32.3, T32.5, T32.7, T32.10, T32.21 |
| `sgi_rgba.sgi` | 16x10, four planes, 1 byte, seed 202 | T32.2, T32.5, T32.7 |
| `sgi_rgb16.sgi` | 12x8, three planes, 2 bytes, seed 203 | T32.2, T32.5, T32.10 |
| `sgi_rgba16.sgi` | 12x8, four planes, 2 bytes, seed 204 | T32.5, T32.7, T32.10 |
| `sgi_rle_gray/rgb/rgba/rgb16/rgba16.sgi` | the five pictures above, run-length | T32.10, T32.22 |
| `sgi_dim1.sgi` | 5x1, flat 120, ysize 7 ignored | T32.3, T32.9 |
| `sgi_dim2.sgi` | 8x4, flat 90 | T32.3, T32.9 |
| `sgi_scale16.sgi` | 3x2, one plane, samples 65535, 32767, 257, 256, 128, 0 | T32.8 |
| `sgi_rle_maxrun.sgi` | 127x1, flat 90: one token covers the row | T32.11 |
| `sgi_rle_term8.sgi` | 6x2, three planes, flat 150, terminator `80` | T32.11 |
| `sgi_rle_term16.sgi` | 6x2, three planes, 2 bytes, terminator `00 80` | T32.11 |
| `sgi_rle_unsort.sgi` | 10x4, three planes, 2 bytes, flat 200: reversed blocks, 1-byte gaps, odd offsets, entry 3 repeats entry 0 | T32.3, T32.12 |
| `sgi_rle_extra.sgi` | 6x1: a run of 6, then bytes that carry nothing | T32.11 |
| `sgi_bad_storage.sgi`, `sgi_bad_bpc.sgi`, `sgi_bad_dim.sgi`, `sgi_cmap1/2/3.sgi`, `sgi_zsize2.sgi`, `sgi_zsize5.sgi`, `sgi_zsize_dim2.sgi`, `sgi_zero_width.sgi`, `sgi_zero_height.sgi` | headers that refuse themselves | T32.13 |
| `sgi_le.sgi` | the magic written `DA 01` | T32.4 |
| `sgi_truncated.sgi` | the first 300 bytes of `sgi_gray.sgi` | T32.14 |
| `sgi_cut.sgi` | 10x8, one plane, pixel data stops after 3 of 8 scanlines | T32.16 |
| `sgi_huge.sgi` | header only: 65535x65535, four planes, 2 bytes | T32.15 |
| `sgi_rle_tables.sgi` | a run-length header whose tables stop at 4 of 8 bytes | T32.17 |
| `sgi_rle_lowoffset.sgi` | 2x1, offset 500, below the data at 520 | T32.17 |
| `sgi_rle_pastend.sgi` | 2x1, offset 100000 | T32.17 |
| `sgi_rle_biglen.sgi` | 2x1, length 19 | T32.17 |
| `sgi_rle_short.sgi` | 6x1: a terminator after 4 of the 6 samples | T32.18 |
| `sgi_rle_over.sgi` | 4x1: a run of 5 samples | T32.18 |
| `sgi_rle_cut.sgi` | 6x1: a literal run of 3 inside 3 bytes | T32.18 |
| `sgi_odd.bin` | sgi bytes under an unknown extension | T32.2 |
| `sgi_as_txt.txt` | sgi bytes under a `.txt` name | T32.2 |
| `png_as_sgi.sgi` | the bytes of `truncated.png` under an `.sgi` name | T32.2 |

## Tests

T32.1–T32.22 (routing and the extension list, the magic and a little-endian head,
geometry, plane order and bottom-row-first scanlines, gray/colour planes, the alpha
plane, 2-byte samples divided by 257, dimensions 1 and 2, run-length against plain,
runs, literal runs and terminators, blocks at their own offsets, refused headers, a
short header, the 64-bit pixel-data size, cut pixel data, bad run-length tables,
short scanlines, cancellation, frame handover, on-screen still media). Full
catalogue: `doc/selftest.md`.
