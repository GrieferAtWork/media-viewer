# `dec_dds.c` — DirectDraw Surface

`src/app/decoder/dec_dds.c`, `src/app/decoder/dec_dds.h`

The ascii magic `DDS `, a 124-byte little-endian header and the pixel data of the
top level. The whole 128-byte head is read before the header is trusted.

| part | contents |
|---|---|
| header | size 124, flags, height, width, pitch, depth, mip count, 44 reserved bytes, pixel format at header offset 72 (size 32, flags, fourcc, bit count, then the red/green/blue/alpha masks) |
| DX10 extension | 20 bytes after the header when the fourcc is `DX10`: dxgi format code, texture type, depth, mip count, flags |
| pixels | `height` rows of `width * bytes per pixel`, or `ceil(height / 4)` rows of 4x4 blocks for a block format |

- Uncompressed formats come from the masks: a channel is the contiguous run of bits
  its mask names, scaled to 8 bits as `raw * 255 / (2^width - 1)`. A format with one
  channel (luminance or alpha) writes that value to red, green and blue. Alpha is
  read when `DDPF_ALPHAPIXELS` (1) or `DDPF_ALPHA` (2) is set, otherwise it is 255.
- `dxgi` codes read as uncompressed: R8G8B8A8 (27-32), R16G16 (33-38, 34/35 float),
  D32/R32 float (40, 41), R8G8 (48-52), R16 (53-59, 54/55 float), R8 (60-64), A8 (65),
  B5G6R5 (85), B5G5R5A1 (86), B8G8R8A8 (87, 90, 91), B8G8R8X8 (88, 92, 93),
  B4G4R4A4 (115). Float channels are widened to double and clamped to 0..255.
- Block formats: fourcc `DXT1` (BC1, 8 bytes per block), `DXT2`/`DXT3` (BC2, 16),
  `DXT4`/`DXT5` (BC3, 16) and dxgi codes 70-78 (BC1, BC2, BC3). BC1 keeps its two
  5:6:5 colours at bytes 0-3 and sixteen 2-bit indices at 4-7; BC2 and BC3 put alpha
  first (8 bytes of nibbles, or two alpha endpoints plus six bytes of 3-bit codes),
  then the colours at 8 and the indices at 12. Texel `dy * 4 + dx` of the block.
- Each 5-bit or 6-bit block colour channel is spread to 8 bits before the indices are
  interpolated: index 2 is `(2*c0 + c1) / 3`, index 3 `(c0 + 2*c1) / 3`. In BC1 with
  `c0 <= c1` index 3 is transparent (alpha 0) and index 2 the midpoint; every other BC1 texel is
  opaque, a black one included. BC2 alpha is the
  4-bit nibble times 17; BC3 alpha uses the two endpoints, picking 0 and 255 for
  codes 6 and 7 when the endpoints are in ascending order.
- `open` validates the header and decodes the picture in one row pass, reporting
  `frames = 1`, `loops = 1` and `can_seek` from the handle. Only the first mip level,
  array layer or volume slice is read. The last block column and row are clipped to
  the declared size. Cancellation is checked before the header and before every row.
- Failures: `the media stream is closed`, `the dds header is shorter than 128 bytes`,
  `the dds magic "DDS " is missing`, `the dds header declares a size of N; 124 is
  expected`, `the dds header flags are N; caps, height, width and pixel format (1, 2,
  4 and 4096) are required`, `the dds image is WxH`, `the dds pixel format declares a
  size of N; 32 is expected`, `the dds fourcc 'WXYZ' is not decoded`, `the dds file
  has no DX10 header after its 128-byte header`, `the dds dxgi format N is not
  decoded` (with ` (only BC1..BC3 of the BCn family are read)` for a BCn code),
  `the dds pixel format has N bits per pixel; 8, 16, 24, 32 and 64 are read`,
  `the dds pixel format flags are N; rgb, luminance and alpha formats (64, 131072 and
  2) are read`, `the dds pixel format masks A B C D do not fit N bits as one run
  each`, `the dds pixel format names no channel`, `the dds picture ends after N of
  its M rows` (`... its M block rows` for a block format),
  `out of memory for a dds row of N bytes`, `out of memory for the dds image WxH`,
  `out of memory for the first dds frame`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## Fixtures (`src/app/tests/fixtures_dds.c`)

`build_dds(buf, spec)` writes the `"DDS "` magic, a 124-byte little-endian header and
the pixel data of one level. `fixture_dds_pixel(spec, x, y)` is the colour the decoder
shows: the seeded pixel, `alpha` when the spec sets it, the one channel value for a
luminance or alpha format, and the block's colour (or its interpolated index) for a
block format. `fixture_dds_code(value, bits)` is the stored sample, `fixture_dds_quant
(value, bits)` the 8-bit value it decodes to. A BC block packs its two colours from the
seed of the block's top-left texel; `transparent` sets every BC1 index to 3, `opaque`
makes colour 1 black, `ramp` walks the indices — and the BC3 alpha codes — 0..3 across
a block.

| name | shape | used by |
|---|---|---|
| `dds_rgba.dds` | 16x12, 32-bit RGBA, seed 300, alpha 200 | T33.2, T33.3, T33.4, T33.15 |
| `dds_bgra.dds`, `dds_rgb24.dds` | 8x8 / 10x6, red and blue swapped, seeds 301 / 302 | T33.2, T33.4, T33.17 |
| `dds_565.dds`, `dds_4444.dds` | 9x7 5:6:5 seed 303 / 8x8 4:4:4:4, alpha 128, seed 304 | T33.4 |
| `dds_lum8.dds`, `dds_lum16.dds`, `dds_a8.dds` | 8x6 / 6x4 / 5x5, one channel, seeds 305, 306, 307 | T33.3, T33.5 |
| `dds_r10a2.dds` | 8x8, 10:10:10:2, seed 308, alpha 100 | T33.4 |
| `dds_bc1.dds`, `dds_bc1_trans.dds`, `dds_bc1_ramp.dds`, `dds_bc1_opaque.dds` | 8x8 DXT1, seed 309 / 327: plain, every index 3, indices 0..3, indices 0..3 with colour1 0 | T33.6, T33.18 |
| `dds_bc2.dds` | 8x8 DXT3, seed 311, alpha nibbles `255 - 60 * (x % 4)` | T33.2, T33.7 |
| `dds_bc3.dds`, `dds_bc3_ramp.dds` | 8x8 DXT5, seed 312 / alpha 210, codes 0..3 and alpha1 0 | T33.8, T33.16 |
| `dds_dx10.dds`, `dds_dx10_bc3.dds` | 8x8 DX10 header, R8G8B8A8 / BC3, seeds 313, 314 | T33.3, T33.9 |
| `dds_bc1_odd.dds` | 6x5 DXT1: the clipped last block row and column | T33.3, T33.10 |
| `dds_mip.dds` | 8x8 RGBA with three mip levels | T33.3, T33.11 |
| `dds_bad_size.dds`, `dds_bad_flags.dds`, `dds_zero_size.dds`, `dds_bad_pfsize.dds`, `dds_bad_bits.dds`, `dds_bad_masks.dds`, `dds_bad_cc.dds` | headers that refuse themselves | T33.12 |
| `dds_bad_dxgi.dds`, `dds_bad_bc4.dds` | DX10 headers with dxgi codes 98 and 80 | T33.9 |
| `dds_cut.dds` | 8x8 32-bit, pixel data stops after 3 of its 8 rows | T33.14 |
| `dds_short.dds` | the magic and 56 header bytes | T33.2, T33.13 |
| `dds_odd.bin`, `dds_as_txt.txt` | surface bytes under an unknown or `.txt` name | T33.2 |
| `png_as_dds.dds` | the bytes of `truncated.png` under a `.dds` name | T33.2 |

## Tests

T33.1–T33.18 (routing and the `.dds` name, the magic and its 128-byte preload,
geometry, mask-driven channels, luminance and alpha formats, BC1 two-colour blocks
and the transparent index, BC2 nibbles, BC3 alpha endpoints, DX10 headers, mip
levels, clipped block rows and columns, refused headers, a short header, cut pixel
data, cancellation, frame handover, on-screen still media). Full catalogue:
`doc/selftest.md`.
