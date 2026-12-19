# `dec_wbmp.c` — WBMP

`src/app/decoder/dec_wbmp.c`, `src/app/decoder/dec_wbmp.h`

A WBMP (the WAP wireless bitmap) is monochrome: the type field `0`, an extended
header of septets, the width and the height as septets, then
`ceil(width/8) * height` bitmap bytes — 1 bit per pixel, MSB first, each row
padded to a byte boundary, `0` black and `1` white.

| part | contents |
|---|---|
| header | type byte `0`, extended header (usually the single byte `00`), width and height septets |
| pixels | one bit per pixel, rows padded to whole bytes; the padding bits are ignored |

A septet ("MBI" integer) carries 7 data bits per byte; bit 7 set means another
septet follows, and the most significant septet comes first.

- `open` reads the header field by field and reports `width`, `height`,
  `frames = 1`, `loops = 1`, `can_seek` from the handle, then decodes the whole
  picture.
- Width and height are accepted in at most five septets each and must be
  non-zero. A row is read into a row buffer, so the file never sits in memory
  whole; every pixel is opaque (`ALPHA_NO`).
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the header read and before every row.
- Failures: `the media stream is closed`, `the wbmp header is empty`,
  `the wbmp type byte is N, not 0`, `the wbmp extended header runs past the end
  of the file`, `the wbmp width/height runs past the end of the file`,
  `the wbmp width/height is encoded in more than 5 septets`, `the wbmp
  width/height has a leading zero septet`, `wbmp read the image as WxH`,
  `the wbmp file ends after N of its M rows`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

WBMP has no magic: the septet header rule is what identifies it, and the `.wbmp`
extension decides on its own when the first byte is the type field `0`
(`doc/mediatype.md`).

## Fixtures (`src/app/tests/fixtures_wbmp.c`)

`fixture_write_wbmp(spec)` writes the header and the bitmap by hand. A pixel's
bit is `fixture_wbmp_bit(spec, x, y)`: white when `fixture_gray_at(seed, x, y)`
is 128 or more, black otherwise; the decoder reads white as 255,255,255 and
black as 0,0,0, both opaque.

| name | shape | used by |
|---|---|---|
| `wbmp_plain.wbmp` | 24x16, seed 130 | T30.2, T30.3, T30.4, T30.13, T30.14, T30.15 |
| `wbmp_odd.wbmp` | 13x7, seed 131: rows end in padding bits | T30.2, T30.3, T30.5 |
| `wbmp_big.wbmp` | 200x130, seed 132: both dimensions take two septets | T30.2, T30.3, T30.6, T30.13 |
| `wbmp_ext_header.wbmp` | 16x8, seed 133: a two-septet extended header | T30.2, T30.3, T30.6 |
| `wbmp_header_only.wbmp` | a 4x4 header and no bitmap | T30.7 |
| `wbmp_cut.wbmp` | 20x10 whose bitmap stops after 7 rows | T30.8 |
| `wbmp_zero_width.wbmp` | a width of 0 | T30.9 |
| `wbmp_zero_width.bin` | the same bytes, no `.wbmp` name | T30.9 |
| `wbmp_six_septets.bin` | a width encoded in six septets | T30.9 |
| `wbmp_bad_type.wbmp` | type byte 1 over a well-formed picture | T30.9 |
| `not_wbmp.wbmp` | 8 bytes matching no WBMP rule | T30.10 |
| `wbmp_odd.bin` | the bytes of `wbmp_odd.wbmp` under an unknown extension | T30.2 |
| `wbmp_as_txt.txt` | the bytes of `wbmp_odd.wbmp` under a `.txt` name | T30.12 |
| `wbmp_as_ico.ico` | the bytes of `wbmp_odd.wbmp` under the `.ico` name | T30.11 |
| `icon_as_wbmp.wbmp` | the bytes of `icon1.ico` under the `.wbmp` name | T30.11 |

## Tests

T30.1–T30.15 (routing and the septet rule, geometry, black/white pixels, padded
rows, multi-septet dimensions, a missing or cut bitmap, a bad type byte, an
oversized septet count, bytes named `.wbmp` that are none, the `.wbmp` name
beating another header, WBMP behind a text extension, cancellation, frame
handover, on-screen still media). Full catalogue: `doc/selftest.md`.
