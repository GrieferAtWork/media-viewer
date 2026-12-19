# Self-test fixtures (`src/app/tests/fixtures*.c`)

Every fixture has a `require_fixture_<name>()` function, declared in
`src/app/tests/fixtures.h` and defined in the family file that writes it
(`seed8.png` -> `require_fixture_seed8_png()`). A test calls it before touching the
file; `InitOnceExecuteOnce` runs the writer exactly once, so tests on different
threads never race on it. Nothing is read from disk to know what a fixture
contains: expected pixels come from the same seed function the writer used.

## Files a test writes

Everything a test creates, rewrites or deletes sits in its own directory:
`build\selftest\media\private-<test id>-<thread id>`, created on demand
(`src/app/tests/test_core.c`). Fixture files stay read-only; a test that has to
modify one copies it there first.

```c
test_private_dir()                    /* the directory; heap string, caller frees */
test_private_name("pic.png")          /* "<private dir>/pic.png" - a fixture writer name */
test_private_path("pic.png")          /* full path of a file in it */
test_private_copy("handover.jpg")     /* copy a fixture into it */
test_write_png(name, w, h, seed)      /* writers aimed at the running test's own file */
test_write_bmp/ppm/pgm/tga/raw/txt(...)
```

Watches are per directory, so watch tests put their files in the private directory
(or a sub-directory of it for a second one) and assert the watch of
`test_private_dir()`; no test watches `build\selftest\media` itself.

## Seeded pixels

```c
fixture_expected_pixel(seed, x, y, &r, &g, &b, &a)
    r = (x*31 + y*17 + seed)      & 0xFF
    g = (x*7  + y*11 + seed*3)    & 0xFF
    b = (x*13 + y*5  + seed*5)    & 0xFF
    a = 255
```

Values below 16 are pushed up, so no fixture is near-black.
`fixture_alpha_at(seed,x,y) = (x*5 + y*3 + seed*11) & 0xFF` and
`fixture_png16_sample(seed,x,y,ch) = ((v & 0xFF) % 127 << 8) | 0xFF` — the low byte is
0xFF, so rounding and truncating always differ (T4.9).

## Files

| name | shape | writer | used by |
|---|---|---|---|
| `seed8.png/bmp/jpg/ppm/pgm/tga` | 8x8, seed 1 | stb writers (`stb_image_write.h`) | T3.x, T4.1, T4.4, T4.5, T4.6, T4.16-T4.18, T4.20, T13.16 |
| `seed64.png` | 64x64, seed 7 | libpng | T4.3, source of `truncated.png` |
| `blocks32.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | stb JPEG writer | T4.2, T4.16, T4.17, source of `truncated.jpg` and `header_only.jpg` |
| `gray_blocks32.jpg` | 32x32 of flat 8x8 blocks, one gray sample per pixel, seed 2, quality 100 | libjpeg writer (`JCS_GRAYSCALE`) | T4.25 |
| `cmyk_blocks32.jpg` | 32x32 of flat 8x8 blocks, four CMYK samples per pixel, seed 2, quality 100, Adobe marker | libjpeg writer (`JCS_CMYK`) | T4.26 |
| `handover.jpg` | 32x32 of flat 8x8 blocks, seed 2, quality 100 | libjpeg writer | T4.17 (its own bytes are cut 20 past the start-of-scan marker partway through that test) |
| `seed256.jpg` | 256x256, seed 9, quality 80 | stb JPEG writer | T4.20 |
| `exif_preview_4x.jpg` | 800x800 of flat 8x8 blocks, seed 3, quality 100, carrying a 200x200 seed-6 JPEG strip in its APP1 `Exif` IFD | libjpeg writer, then the strip spliced into a hand-built TIFF | T5.19 |
| `exif_preview.jpg` | 1200x900 of flat 8x8 blocks, seed 4, quality 100, carrying a 32x32 seed-9 JPEG strip in its APP1 `Exif` IFD | libjpeg writer, then the strip spliced into a hand-built TIFF | T5.1, T5.6, T5.8, T5.20, T16.21, T16.23, T16.35 |
| `gray8.png` | 8x8, 8-bit gray, seed 1 | libpng | T4.7 |
| `alpha8.png` | 8x8 RGBA, per-pixel alpha, seed 4 | libpng | T4.8 |
| `sample16.png` | 8x8, 16-bit RGB, seed 5 | libpng | T4.9 |
| `sample.psd` | 12x9, three uncompressed 8-bit planes (R,G,B), seed 6 | hand-written header + planes | T4.10 |
| `preview.psd` | 1200x900, three uncompressed planes seed 7, followed by Photoshop's flattened preview plane (seed 12) | hand-written header + planes | T5.8, T5.9 |
| `dot.png` | 1x1, seed 3 | libpng | T4.12 |
| `seed16.png` | 16x16, seed 11 | libpng | T5.3 |
| `media100x50.ppm` | 100x50, seed 13 | hand-written P6 | T6.1, T6.2, T6.5, T6.13, T6.14, T6.15, T6.20, T6.21 |
| `media1200x600.ppm` | 1200x600, seed 9 | hand-written P6 | T4.12, T4.20, T5.2, T5.4, T5.5, T5.7, T5.8, T5.10, T5.11, T5.12, T5.14, T6.22, T11.28, T11.33, T11.34, T11.35 |
| `clear8.png` | 8x8 RGBA, seed-1 colour, alpha 0 everywhere | libpng | T6.12, T6.18 |
| `header_only.ppm` | `P6\n8 8\n255\n` - a full header, no pixels | raw bytes | T4.16 |
| `truncated.png` | first 40 bytes of `seed64.png` | raw copy | T4.11, T4.13 |
| `truncated.jpg` | `blocks32.jpg` cut 20 bytes past its start-of-scan marker | raw copy | T4.11 |
| `header_only.jpg` | first 60 bytes of `blocks32.jpg`: no start-of-frame marker | raw copy | T4.11 |
| `square.svg`, `notes.txt` | 12x9 svg / mixed line endings | text | T3.x |
| `text_lf.txt`, `text_crlf.txt`, `text_cr.txt`, `text_utf8bom.txt`, `text_utf16le.txt`, `text_utf16be.txt`, `text_utf32le.txt`, `text_utf32be.txt`, `text_cp1252.txt`, `empty_text.txt` | `one\ntwo\nthree\n` in each encoding the pane reads; the CP1252 one carries é, curly quotes, the euro sign and a right single quote; the last is 0 bytes | `fixture_write_txt`, `fixture_write_txt_utf16`, `fixture_write_txt_utf32`, `fixture_write_txt_cp1252`, raw bytes | T11.3, T11.4, T11.7, T11.9 |
| `text_utf8_nul.txt`, `text_utf16le_nul.txt` | `a` NUL `b` LF - the same document in UTF-8 and in BOM-less UTF-16 LE | raw bytes, `fixture_write_txt_utf16` | T11.10 |
| `mixed_utf8.txt` | `caf` + `C3 A9` + space + `E9 FF` + LF: valid UTF-8 for "é" followed by two bytes that are not | raw bytes | T11.23 |
| `pair.png` / `pair.txt`, `PairCaps.PNG` / `paircaps.txt`, `lonely.png` / `other.txt` | 120x90 seed 31, 60x40 seed 32, 24x20 seed 33 with the `.txt` descriptions beside them - the pairs, the case-insensitive pair and the mismatched names | `fixture_write_png`, `fixture_write_txt` | T11.13-T11.18, T11.20-T11.22, T11.24, T11.33, T11.34 |
| `wrappair.png` / `wrappair.txt`, `scrollpair.png` / `scrollpair.txt` | 48x32 seed 34 with one 690-character line, and 60x40 seed 35 with 200 lines | `fixture_write_png`, `fixture_write_txt` | T11.19, T11.20, T11.21 |
| `mdpair.png` / `mdpair.md` | 40x30 seed 36 beside a 15-byte `# heading\nbody\n` | `fixture_write_png`, `fixture_write_txt` | T11.29, T11.30 |
| `tallpair.png` / `tallpair.txt`, `widepair.png` / `widepair.txt` | 900x1200 seed 37 and 1200x300 seed 38, each with its description: media whose shape pulls the separator away from the centre | `fixture_write_png`, `fixture_write_txt` | T11.37, T11.38 |
| `media1200x600.txt` | `the description beside the picture\n` beside `media1200x600.ppm` | `fixture_write_txt` | T11.28, T11.33, T11.34 |
| `clip.mp4/mkv/avi/flv`, `png_named_as_txt.txt` | header-only containers | raw bytes | T3.x |
| `extension_only.mov` | 4 bytes, no container magic: the extension alone identifies it | raw bytes | T3.8 |
| `empty.png` (0 B), `truncated_bmp.bmp` ("BMx"), `truncated_gif.gif` (6 B), `one_byte.ppm`, `mystery.dat` | deliberately broken | raw bytes | T3.x, T4.11, T8.32 |

## GIF fixtures (`src/app/tests/fixtures_gif.c`)

`jo_gif.c` and `kdtree.c` (from `src/external/gifcap`) are `#include`d into the
fixture generator, so hand-built files can use `jo_gif_frame` and its LZW encoder.
Every fixture uses a 256-entry palette: index 0 is black, reserved for
transparent/delta entries; 1..255 repeat 64 colours with channels 0/85/170/255, so a
nearest-colour search can never pick wrong. `fixture_gif_color(index, &r, &g, &b)`
gives the expected colour.

| name | shape | writer | used by |
|---|---|---|---|
| `anim4.gif` | 8x8, four flat frames (indices 17/33/51/67), 100/200/300/400 ms, loops forever | gifcap | T8.20, T8.21, T8.22, T8.23, T13.16 |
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

## Icon fixtures (`src/app/tests/fixtures_ico.c`)

`fixture_write_ico(name, specs, count)` builds a directory and one body per record:
`IcoFrameSpec { w, h, bpp, seed, mask, rows, comp, offset }`, where `bpp == 0` embeds
a whole fixture PNG and every other depth writes a bare `BITMAPINFOHEADER` (bottom-up
rows, 4-byte stride, an optional 1-bit AND mask); `rows` and `comp` override the header's
height and compression, `offset` overrides where the record points. A size of 256 is
written as 0. `fixture_ico_pixel(seed, x, y, bpp, mask, &r, &g, &b, &a)` is the pixel the
tests compare against, so no assertion carries a hand-copied value.

| name | shape | used by |
|---|---|---|
| `icon3.ico` | 16x16 32-bit with a mask (seed 1), 8x8 24-bit with a mask (seed 2), 32x32 16-bit without one (seed 3) | T8.60–T8.64, T8.67, T8.68, T8.72–T8.78 |
| `icon1.ico` | one 24x24 32-bit entry | T8.60, T8.77 |
| `iconpng.ico` | two PNG entries, 10x10 (seed 5) and 20x20 (seed 6) | T8.60, T8.65 |
| `icon256.ico` | one record sized 0x0, 8-bit with a mask (seed 7) | T8.60, T8.66 |
| `icon_type0.ico` | header type 0, one record | T8.70 |
| `icon_empty.ico` | type 1, record count 0 | T8.70 |
| `icon_dir_cut.ico` | three records promised, two written | T8.70 |
| `icon_rle.ico` | one 8x8 entry with `BICompression = 1` | T8.71 |
| `icon_far.ico` | one record pointing at offset 100000 of an 80-byte file | T8.71 |
| `icon_rows.ico` | a 6x6 record whose header declares 18 rows | T8.71 |
| `cursor.ico` | a raw type-2 cursor head, one record | T17.1 |
| `cursor_arrow.cur` | type 2, hotspot (12,12): 16x16 32-bit with a mask (seed 1), 8x8 24-bit with a mask (seed 2), 24x24 32-bit without one (seed 3) | T17.1, T17.4, T17.5, T17.15, T17.22 |
| `cursor_png.cur` | type 2, two PNG entries 10x10 (seed 5) and 20x20 (seed 6) | T17.6 |
| `cursor_far.cur` | one record pointing at offset 100000 of an 80-byte file | T17.7 |
| `cursor_empty.cur` | type 2, record count 0 | T17.7 |
| `cursor_mono.cur` | type 2, one 32x32 1-bit entry with a mask (seed 7) | T17.25 |

## Animated cursor fixtures (`src/app/tests/fixtures_ani.c`)

`fixture_write_ani(name, const AniSpec* spec)` builds a RIFF/`ACON` container: an
`anih` chunk of the given head size, optional `rate` and `seq ` tables, then a
`LIST`/`fram` chunk of `icon` sub-chunks. Each frame is a complete cursor written
by `fixture_cur_blob`; `cut` truncates a frame's bytes and `type` sets its
directory type.

| name | shape | used by |
|---|---|---|
| `ani_spin.ani` | 3 frames, 3 steps, jifRate 6 (100 ms), 24x24 | T17.2, T17.8, T17.9, T17.13, T17.14, T17.21, T17.22 |
| `ani_seq.ani` | 2 frames, 4 steps (`0,1,1,0`), jifRate 30 | T17.10 |
| `ani_rate.ani` | 4 steps, rates 6/12/6/18 jiffies | T17.11 |
| `ani_sizes.ani` | frames 16x16 and 40x40 | T17.8 |
| `ani_big.ani` | 1 frame, 65536 steps, seq and rate tables of 65536 | T17.23 |
| `ani_bad_head.ani` | `anih` declared 40 bytes | T17.16 |
| `ani_no_frames.ani` | no frame list | T17.17 |
| `ani_no_icon.ani` | a frame chunk fourcc'd `fram` instead of `icon` | T17.17 |
| `ani_bad_cur.ani` | a frame whose cursor header type is 5 | T17.19 |
| `ani_bad_seq.ani` | 3 steps naming frame 2 of a 2-frame file | T17.18 |
| `ani_bad_rate.ani` | 3 steps, a 2-entry rate table | T17.18 |
| `ani_zero_frames.ani` | `cFrames` 0 | T17.16 |
| `ani_zero_steps.ani` | `cSteps` 0 | T17.16 |
| `ani_no_flag.ani` | `AF_ICON` clear | T17.16 |
| `ani_cut_frame.ani` | a frame whose bytes are cut to 60 | T17.19 |
| `ani_cut_head.ani` | `RIFF` + size only, no `ACON` | T17.23 |

## SVG fixtures (`src/app/tests/fixtures_svg.c`)

The raster tests read the fixture's geometry from `fixture_svg_shape()`: a
100x100 drawing with a `#ff0000` rect at (10,10) 60x40 and a `#0000ff` circle at
(80,80) radius 15; `pixel_coverage()` in `test_phase9_svg.c` derives from those
constants which shape covers a raster pixel, so an assertion never carries a
hand-copied pixel value. `fixture_write_svg_viewbox(name, vbw, vbh)` writes an
`<svg>` with only a `viewBox` and a full-size green rect;
`fixture_write_svg_open_tag(name)` writes a file whose `<rect>` element is never
closed.

| name | shape | used by |
|---|---|---|
| `shapes100.svg` | 100x100: red rect (10,10) 60x40, blue circle (80,80) r 15 | T9.1, T9.2, T9.3, T9.6, T9.8 |
| `viewbox64x32.svg` | `viewBox="0 0 64 32"`, one green rect covering it | T9.4, T9.9 |
| `broken.svg` | an `<svg>` whose `<rect ...` tag never closes | T9.5 |

## APNG fixtures (`src/app/tests/fixtures_apng.c`)

APNG fixtures go through libpng's own writer: IHDR, `acTL` (frame count, plays),
then per frame `fcTL` + rows + `fcTL` tail. Every frame is a flat RGBA fill of one
palette colour; `fixture_apng_color(index, &r, &g, &b)` is the same 64-colour cycle
of 0/85/170/255 used by the GIF fixtures. Delays are written as `delay_num = ms`,
`delay_den = 1000`. `fixture_write_apng(name, w, h, plays, frames, count,
hidden_first)` takes `ApngFrameSpec { x, y, w, h, index, alpha, delay_ms, dispose,
blend, interlaced }`.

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
| `png_interlaced.png` | 8x8 Adam7 RGB still, no `acTL` | T8.42, T8.43 |

The JPEG fixtures are the only lossy ones: flat blocks at quality 100 use unit
quantization tables and no chroma subsampling, so the DCT round trip leaves at most
one unit per channel (two for CMYK, whose ink samples are multiplied by the key).
T4.2 checks that tolerance and that every decoded block is uniform. Gray fixtures
store `fixture_gray_at(seed,x,y)`, the luminance `(r*299 + g*587 + b*114)/1000` of the
seeded pixel. `seed256.jpg` has no pixel assertions — its size is what makes a decode
long enough for the cancel predicate to stop it mid-file.

`fixture_decode_rgba(path, &w, &h)` decodes any fixture back to RGBA through stb
(caller frees) for tests that need the bytes rather than the media engine.

## WebP fixtures (`src/app/tests/fixtures_webp.c`)

A still picture is encoded by FFmpeg as lossless WebP from a seeded RGBA raw file, so
its pixels are `fixture_expected_pixel(seed,x,y)` and its alpha is
`fixture_webp_alpha_at(seed,x,y)` (128..255). An animation is assembled by hand: a
`VP8X` canvas, one `ANIM` chunk (background colour, play count) and one `ANMF` per
frame - the picture FFmpeg encoded for that frame, placed at its rectangle with its
duration, dispose and blend flags. Fully transparent fixture pixels decode to
`0,0,0,0`; only their alpha is asserted.

| name | shape | used by |
|---|---|---|
| `webp_still.webp` | 40x30, seed 11, no alpha channel | T19.2, T19.13 |
| `webp_alpha.webp` | 36x24, seed 7, varied alpha | T19.2, T19.3 |
| `webp_clear.webp` | 20x16, seed 5, alpha 0 everywhere | T19.2, T19.4 |
| `webp_spin.webp` | 32x24, four full-canvas frames, 100/200/50/300 ms, plays 0, seeds 101..104 | T19.5, T19.7, T19.10, T19.11, T19.12, T19.13 |
| `webp_canvas.webp` | 48x32, plays 2: full frame (seed 201), 24x16 at (12,8) blend "no-blend" dispose 1 (seed 202, 150 ms), 16x16 at (4,4) blend "over" dispose 0 (seed 203, 180 ms) | T19.6 |
| `webp_outside.webp` | 20x20 canvas, a 10x10 frame at (15,15) - off the canvas | T19.9 |
| `webp_cut.webp` | the first 20 bytes of `webp_still.webp` | T19.8 |

## Camera raw fixtures (`src/app/tests/fixtures_raw.c`)

`fixture_write_dng(name, w, h, bands, tw, th, preview_seed)` writes a little-endian
DNG by hand: TIFF magic `II`, revision 42, IFD0 with `NewSubfileType` 0,
`BitsPerSample` 16, `Compression` 1, `PhotometricInterpretation` 34892,
`SamplesPerPixel` 3 and `DNGVersion` 1.0 - no colour filter array, so the samples
are straight RGB. The raw plane is `w*h*3` 16-bit samples: row `y` of band
`y / (h / bands)` is the flat value `fixture_raw_band_value(band) = (band+1)*10000`.
When `tw` and `th` are non-zero a second IFD follows - `NewSubfileType` 1, 8-bit
RGB, uncompressed - carrying `fixture_expected_pixel(preview_seed, x, y)`.
`fixture_write_dng_short(name, w, h, bands)` declares the full strip in
`StripByteCounts` and writes only half of it.

| name | shape | used by |
|---|---|---|
| `raw_bands.dng` | 64x48, four twelve-row bands, 16x12 preview (seed 301) | T20.2, T20.3, T20.4, T20.6, T20.8, T20.9 |
| `raw_plain.dng` | 32x24, two twelve-row bands, no preview | T20.2, T20.5 |
| `raw_short.dng` | 32x32, two bands, half the declared strip present | T20.7 |

## PCX fixtures (`src/app/tests/fixtures_pcx.c`)

`fixture_write_pcx(name, pages, count)` writes pages back to back;
`fixture_write_dcx(name, pages, count)` puts the `B1 68 DE 3A` magic and one
little-endian offset per page (ended by `00 00 00 00`) in front of the same pages.
A page is a 128-byte header, run-length encoded scanlines and - for an 8-bit
indexed page - the `0C` marker plus 768 palette bytes. Pixels of an indexed page
carry `fixture_expected_pixel(seed, fixture_pcx_index(x,y,planes,bits), 0)`; a
true colour page carries `fixture_expected_pixel(seed, x, y)` and, with four
planes, `fixture_alpha_at(seed, x, y)` as alpha. `fixture_pcx_pixel(seed, x, y,
planes, bits, flat, ...)` is what the assertions read back.
`fixture_write_pcx_header(name, page, planes, compression, stride)` writes a header
only, with the given fields overridden; `fixture_write_dcx_bad_index(name, page)`
writes an index whose single offset points past the end of the file.

| name | shape | used by |
|---|---|---|
| `pcx_256.pcx` | 40x30, one 8-bit indexed page, header origin (3,2), seed 12, file palette | T21.1, T21.2, T21.3, T21.16 |
| `pcx_ega.pcx` | 16x12, one 4-bit indexed page, seed 13, header palette only | T21.2, T21.4 |
| `pcx_mono.pcx` | 22x6, one 1-bit page, seed 14, stride 4 | T21.2, T21.4 |
| `pcx_rgb.pcx` | 24x18, three 8-bit planes, seed 15 | T21.2, T21.5, T21.13 |
| `pcx_rgba.pcx` | 12x10, four 8-bit planes, seed 16 | T21.5 |
| `pcx_rgi.pcx` | 10x8, four 1-bit planes indexing the 16 header colours, seed 17 | T21.6 |
| `pcx_runs.pcx` | 200x4, one flat 8-bit page, seed 18: every row is four 63/63/63/11 runs | T21.2, T21.10 |
| `pcx_two.pcx` | two 10x10 indexed pages (seeds 111, 112) under a plain `.pcx` name | T21.2, T21.9 |
| `pcx_pages.dcx` | three pages: 20x16 indexed (seed 101), 12x12 4-bit (seed 102), 8x8 RGB (seed 103) | T21.2, T21.7, T21.8, T21.13, T21.17 |
| `pcx_as_txt.txt` | the bytes of `pcx_256.pcx` under a `.txt` name | T21.15 |
| `pcx_planes.pcx` | header only, 5 planes | T21.11 |
| `pcx_no_rle.pcx` | header only, compression 0 | T21.11 |
| `pcx_stride.pcx` | header only, stride 10 for a 24-pixel 8-bit row | T21.11 |
| `pcx_index.dcx` | DCX magic, one offset of `0xFFFFFFF0`, terminator, then a page | T21.9 |
| `pcx_cut.pcx` | a full 24x18 header plus 7 of its scanline bytes | T21.12 |
| `not_pcx.pcx` | 16 bytes matching no PCX rule | T21.15 |

## TIFF fixtures (`src/app/tests/fixtures_tiff.c`)

`fixture_write_tiff(name, pages, count)` writes one directory per page through
libtiff; `fixture_write_tiff_big(name, page)` uses mode `"w8"` (BigTIFF) and
`fixture_write_tiff_be(name, page)` mode `"wb"` (big-endian). A page is written
scanline by scanline, or tile by tile when it has a tile size. Stored samples come
from `fixture_expected_pixel` (gray pages from `fixture_gray_at`, bilevel from the
parity of `x+y`, palette pages from index `fixture_tiff_index(x,y) = (x*7 + y*11)
% 256` against a 256-entry Colormap); an RGBA page carries
`fixture_alpha_at(seed,x,y)` as an **associated** sample, so its RGB channels are
pre-multiplied by that alpha. `fixture_tiff_pixel(seed, x, y, samples, bits,
palette, alpha, ...)` is what the assertions read back.

| name | shape | used by |
|---|---|---|
| `tiff_rgb.tif` | 24x18 RGB, seed 21 | T22.1, T22.2, T22.3, T22.14, T22.15 |
| `tiff_gray.tif` | 16x12 8-bit gray, seed 22 | T22.2, T22.4 |
| `tiff_mono.tif` | 12x10 bilevel, seed 23 | T22.2, T22.4 |
| `tiff_cmap.tif` | 20x16 8-bit palette, seed 24 | T22.2, T22.5 |
| `tiff_rgba.tif` | 12x10 RGB with associated alpha, seed 25 | T22.2, T22.6 |
| `tiff_packbits.tif` | 200x4 RGB, PackBits, seed 26 | T22.2, T22.7 |
| `tiff_lzw.tif` | 32x24 RGB, LZW, seed 27 | T22.2, T22.7 |
| `tiff_jbig.tif` | 12x10 bilevel, JBIG, seed 30 | T22.7 |
| `tiff_lzma.tif` | 40x32 RGB, LZMA2, seed 31 | T22.7 |
| `tiff_zstd.tif` | 40x32 RGB, Zstd, seed 32 | T22.7 |
| `tiff_lerc.tif` | 40x32 RGB, LERC, seed 33 | T22.7 |
| `tiff_strips.tif` | 16x12 RGB in strips of 2 rows, seed 28 | T22.2, T22.14 |
| `tiff_tiles.tif` | 64x64 RGB in 32x32 tiles, seed 29 | T22.2, T22.8 |
| `tiff_two.tif` | two pages: 20x16 RGB (seed 101), 12x8 gray (seed 102) | T22.2, T22.9, T22.10, T22.18 |
| `tiff_big.tiff` | BigTIFF, 24x18 RGB, seed 21 | T22.2, T22.11 |
| `tiff_be.tif` | big-endian classic TIFF, 24x18 RGB, seed 21 | T22.2, T22.11 |
| `tiff_as_txt.txt` | the bytes of `tiff_rgb.tif` under a `.txt` name | T22.16 |
| `tiff_cut.tif` | `tiff_rgb.tif` minus its last 300 bytes (the tail directory) | T22.12 |
| `tiff_no_dir.tif` | a valid `II`/42 header whose directory claims 65535 entries | T22.13 |
| `tiff_12bit.tif` | `tiff_gray.tif` with every BitsPerSample value rewritten to 12 | T22.19 |
| `tiff_dng.tif` | the bytes of `raw_plain.dng` (32x24, 2 bands) under a `.tif` name | T22.21 |
| `not_tiff.tif` | 16 bytes matching no TIFF rule | T22.16 |

## JBIG fixtures (`src/app/tests/fixtures_jbig.c`)

`fixture_write_jbig(name, spec)` encodes with libjbig's encoder; the pixel value of
a fixture is `fixture_jbig_value(seed, x, y, planes) = (x*7 + y*11 + seed) &
((1 << planes) - 1)`, spread most significant bit first over `planes` bit planes.
The decoder reads that value back as the gray level
`fixture_jbig_luma(seed, x, y, planes)`: with one plane a set bit is ink, so the
level is 0 or 255; with several planes it is `value * 255 / ((1 << planes) - 1)`.

| name | shape | used by |
|---|---|---|
| `jbg_mono.jbg` | 24x18 bi-level, seed 30 | T23.1, T23.2, T23.3, T23.11, T23.12, T23.13 |
| `jbg_wide.jbg` | 13x9 bi-level (plane rows padded to a byte), seed 31 | T23.2, T23.4 |
| `jbg_gray.jbg` | 16x12, 4 bit planes, seed 32 | T23.2, T23.5 |
| `jbg_gray8.jbg` | 8x8, 8 bit planes, seed 33 | T23.2, T23.5 |
| `jbg_layers.jbg` | 32x24 bi-level over 2 resolution layers, seed 34 | T23.2, T23.6 |
| `jbg_stripes.jbg` | 20x16 bi-level, 2 layer-0 lines per stripe, seed 35 | T23.2, T23.7 |
| `jbg_plain.jbg` | 12x10 bi-level, no ordering bits, no prediction, seed 36 | T23.2, T23.7 |
| `jbg_as_txt.txt` | the bytes of `jbg_mono.jbg` under a `.txt` name | T23.10 |
| `jbg_cut.jbg` | `jbg_mono.jbg` minus its last 40 bytes | T23.8 |
| `not_jbig.jbg` | 16 bytes matching no BIH rule | T23.9 |

## Lerc fixtures (`src/app/tests/fixtures_lerc.c`)

`fixture_write_lerc(name, spec)` encodes with liblerc's encoder at `maxZErr = 0`,
optionally with an older codec version. An 8-bit blob holds `fixture_expected_pixel`'s
channels (the luminance for one-value blobs) plus `fixture_alpha_at` as the fourth
value; a float blob is a ramp `min + span * i / n` along `axis` (1 = x, 2 = y). Values
are laid out band by band, row by row.

| name | shape | used by |
|---|---|---|
| `lerc_rgb.lerc2` | 24x18 interleaved RGB, seed 40 | T24.1, T24.2, T24.3, T24.14, T24.16 |
| `lerc_gray.lerc2` | 16x12 8-bit gray, seed 41 | T24.2, T24.4, T24.13 |
| `lerc_planar.lerc2` | 20x16 RGB in 3 bands, seed 42 | T24.2, T24.5 |
| `lerc_rgba.lerc2` | 14x10 RGBA, seed 43 | T24.2, T24.6 |
| `lerc_masked.lerc2` | 18x14 gray, `(x + y) % 3 == 0` marked invalid, seed 44 | T24.2, T24.7 |
| `lerc_float.lerc2` | 12x10 float ramp 0..255 along x | T24.2, T24.8 |
| `lerc_old.lerc2` | 10x11 gray written by codec version 4 (v2.4), seed 46 | T24.2, T24.9 |
| `lerc1_world.lerc1` | 257x257 float Lerc 1.0 blob, byte copy of `src\external\liblerc\src\testData\world.lerc1` | T24.2, T24.10 |
| `lerc1_cut.lerc1` | the first 26 bytes of `world.lerc1`, header only | T24.11 |
| `lerc_as_txt.txt` | the bytes of `lerc_gray.lerc2` under a `.txt` name | T24.13 |
| `lerc_cut.lerc2` | the first 20 bytes of `lerc_gray.lerc2` | T24.11 |
| `not_lerc.lerc2` | 16 bytes starting `4C 65 72 63 33 20`, no blob key | T24.12 |

## JPEG 2000 fixtures (`src/app/tests/fixtures_j2k.c`)

`fixture_write_j2k(spec)` encodes a seeded raw picture with FFmpeg's native
`jpeg2000` encoder at `-pred dwt53`, the reversible transform, so a fixture
reproduces the seeded pixels bit for bit. `-format j2k` writes the bare
codestream; without it FFmpeg writes the JP2 container.

| name | shape | used by |
|---|---|---|
| `jp2_rgb.jp2` | 40x30 RGB, seed 60 | T25.1, T25.2, T25.3, T25.4, T25.12, T25.13, T25.14 |
| `jp2_gray.jp2` | 24x18 gray, seed 61 | T25.2, T25.3, T25.5 |
| `jp2_rgba.jp2` | 20x16 RGBA, seed 62 | T25.3, T25.6 |
| `jp2_tiles.jp2` | 64x48 RGB in 16x16 tiles, seed 63 | T25.3, T25.7 |
| `j2k_raw.j2c` | 32x24 RGB bare codestream, seed 64 | T25.2, T25.3, T25.8 |
| `jp2_head_only.jp2` | the first 12 bytes of `jp2_rgb.jp2`, signature box only | T25.9 |
| `j2k_cut.j2c` | the first 60 bytes of `j2k_raw.j2c` | T25.9 |
| `not_jp2.jp2` | 16 bytes matching no JPEG 2000 rule | T25.10 |
| `jpm_wrapped.jpm` | `j2k_raw.j2c` inside a container with boxes ahead of the `jp2c` box | T25.15 |
| `jpf_wrapped.jpf` | the same, with the `jp2c` box sized by the 64-bit field a size of 1 introduces | T25.16 |
| `jp2_as_txt.txt` | the bytes of `jp2_gray.jp2` under a `.txt` name | T25.11 |

## JPEG XL fixtures (`src/app/tests/fixtures_jxl.c`)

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

## Farbfeld fixtures (`src/app/tests/fixtures_ff.c`)

`fixture_write_ff(spec)` writes the header and the samples by hand. A seeded
sample is the 8-bit channel value times 257; `spec->alpha` puts
`fixture_alpha_at` in the fourth channel; `spec->raw16` writes
`mod(x*1000 + y*333 + channel*111 + seed*7, 65536)`, values 257 does not divide.
`fixture_ff_sample(spec, x, y, channel)` is the sample in the file and
`fixture_ff_pixel(spec, x, y, ...)` the byte the decoder reads back from it.

| name | shape | used by |
|---|---|---|
| `ff_rgb.ff` | 40x30 RGBA, seed 80, alpha 255 | T27.2, T27.3, T27.4, T27.12, T27.13 |
| `ff_alpha.ff` | 20x16 RGBA, seed 81, per-pixel alpha | T27.2, T27.3, T27.5, T27.14 |
| `ff_16bit.ff` | 8x8, samples 257 does not divide, seed 82 | T27.2, T27.3, T27.6 |
| `ff_header_only.ff` | a 4x4 header and no pixel data | T27.7 |
| `ff_zero_size.ff` | a header declaring a width of 0, 16 pixel bytes | T27.9 |
| `ff_cut.ff` | `ff_rgb.ff` cut 20 bytes into its last row | T27.8 |
| `not_ff.ff` | 16 bytes matching no farbfeld rule | T27.10 |
| `ff_as_txt.txt` | the bytes of `ff_rgb.ff` under a `.txt` name | T27.11 |


## JPEG XR fixtures (`src/app/tests/fixtures_jxr.c`)

Encoded with the vendored libjxr encoder (`PKImageEncode_Create_WMP`), all
subbands kept and no flex bits trimmed, so the decoded samples are the seeded
ones. The samples come from `fixture_expected_pixel(seed, x, y, ...)`; a 16-bit
fixture stores `value * 257`, so the 8-bit raster reads back the same value.
`fixture_jxr_sample(spec, x, y, channel)` is the sample in the file and
`fixture_jxr_pixel(spec, x, y, ...)` the byte the decoder reads back from it.
Subsampled and CMYK pictures are a single flat colour; a decoded pixel of those
may differ from the encoded one by up to `fixture_jxr_tolerance(spec)`.

| name | shape | used by |
|---|---|---|
| `jxr_rgb.jxr` | 40x30 RGB, seed 90 | T28.2, T28.3, T28.4, T28.13, T28.14 |
| `jxr_alpha.jxr` | 20x16 RGBA with planar alpha, seed 91 | T28.2, T28.3, T28.5, T28.15 |
| `jxr_gray.jxr` | 24x18 gray, seed 92 | T28.2, T28.3, T28.6 |
| `jxr_16bit.jxr` | 8x8 RGB with 16-bit samples, seed 93 | T28.2, T28.3, T28.7 |
| `jxr_gray16.jxr` | 12x10 gray with 16-bit samples, seed 94 | T28.3, T28.16 |
| `jxr_rgba16.jxr` | 10x8 RGBA with 16-bit samples and planar alpha, seed 95 | T28.3, T28.17 |
| `jxr_yuv422.jxr` | 32x24 one colour encoded as YUV 4:2:2, seed 96 | T28.3, T28.18 |
| `jxr_yuv420.jxr` | 32x24 one colour encoded as YUV 4:2:0, seed 97 | T28.3, T28.18 |
| `jxr_cmyk.jxr` | 16x12 one colour encoded as CMYK, seed 98 | T28.3, T28.19 |
| `jxr_head_only.jxr` | the first 20 bytes of `jxr_rgb.jxr` | T28.8 |
| `jxr_cut.jxr` | `jxr_rgb.jxr` cut to 40 bytes | T28.9 |
| `not_jxr.jxr` | 16 bytes matching no container rule | T28.10 |
| `jxr_as_txt.txt` | the bytes of `jxr_rgb.jxr` under a `.txt` name | T28.11 |
| `jxr_as_wdp.wdp` | the bytes of `jxr_rgb.jxr` under a `.wdp` name | T28.12 |
| `jxr_as_hdp.hdp` | the bytes of `jxr_rgb.jxr` under a `.hdp` name | T28.12 |

## AVIF fixtures (`src/app/tests/fixtures_avif.c`)

Encoded by FFmpeg with `libaom-av1` at `crf 0` (libavif here is decode-only). A
fixture is a flat colour, or a grid of flat 8x8 blocks; the colour of frame N adds
53 per frame to the seed. `fixture_avif_pixel(spec, frame, x, y, ...)` is what the
decoder reads back, and a decoded sample never differs from it by more than
`AVIF_TOLERANCE` (2). Pictures with 4:2:0 chroma are one flat colour: chroma
interpolation between two neighbouring block colours shifts samples by tens.
`repetitionCount` of the container is the number of extra passes, so a sequence
written with `-loop 2` reports 2 passes.

| name | shape | used by |
|---|---|---|
| `avif_rgb.avif` | 32x24 flat 4:2:0 colour, seed 110 | T29.2, T29.3, T29.4 |
| `avif_alpha.avif` | 24x16 flat colour plus a second AV1 stream as the alpha plane, 8x8 blocks, seed 111 | T29.3, T29.5, T29.18 |
| `avif_gray.avif` | 24x24 monochrome, 8x8 blocks, seed 112 | T29.3, T29.6 |
| `avif_444.avif` | 32x16 4:4:4, 8x8 blocks, seed 113 | T29.3, T29.7 |
| `avif_10bit.avif` | 24x16 flat colour with 10-bit samples, seed 114 | T29.3, T29.8 |
| `avif_anim.avif` | 16x12, 4 frames at 2 fps, no `loop` box, seed 115 | T29.3, T29.9, T29.10, T29.19 |
| `avif_anim_loop.avif` | the same with `-loop 2`, seed 116 | T29.3 |
| `avif_head_only.avif` | the first 12 bytes of `avif_rgb.avif` | T29.11 |
| `avif_cut.avif` | `avif_rgb.avif` cut in the middle of its payload | T29.12 |
| `avif_avis_head.avif` | 12 bytes: `ftyp` with the `avis` brand, no picture | T29.2 |
| `not_avif.avif` | 16 bytes matching no container rule | T29.13 |
| `avif_as_txt.txt` | the bytes of `avif_rgb.avif` under a `.txt` name | T29.14 |
| `avif_as_avifs.avifs` | the bytes of `avif_rgb.avif` under the `.avifs` name | T29.15 |

## WBMP fixtures (`src/app/tests/fixtures_wbmp.c`)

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

## Sun Raster fixtures (`src/app/tests/fixtures_rast.c`)

`put_picture(spec)` writes a 32-byte big-endian header, an optional map and the pixel
data by hand. `fixture_rast_index(spec, x, y)` is the index or component stored at
(x,y): seeded gray for a seeded picture, `flat` everywhere except pixel 0,0 (which
stores 128 - the escape value - for run-length fixtures); `fixture_rast_pixel()` is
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

## SGI fixtures (`src/app/tests/fixtures_sgi.c`)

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

## DDS fixtures (`src/app/tests/fixtures_dds.c`)

`build_dds(buf, spec)` writes the `"DDS "` magic, a 124-byte little-endian header and
the pixel data of one level. `fixture_dds_pixel(spec, x, y)` is the colour the decoder
shows: the seeded pixel, `alpha` when the spec sets it, the one channel value for a
luminance or alpha format, and the block's colour (or its interpolated index) for a
block format. `fixture_dds_code(value, bits)` is the stored sample, `fixture_dds_quant
(value, bits)` the 8-bit value it decodes to. A BC block packs its two colours from the
seed of the block's top-left texel; `transparent` sets every BC1 index to 3, `ramp`
walks the indices - and the BC3 alpha codes - 0..3 across a block.

| name | shape | used by |
|---|---|---|
| `dds_rgba.dds` | 16x12, 32-bit RGBA, seed 300, alpha 200 | T33.2, T33.3, T33.4, T33.15 |
| `dds_bgra.dds`, `dds_rgb24.dds` | 8x8 / 10x6, red and blue swapped, seeds 301 / 302 | T33.2, T33.4, T33.17 |
| `dds_565.dds`, `dds_4444.dds` | 9x7 5:6:5 seed 303 / 8x8 4:4:4:4, alpha 128, seed 304 | T33.4 |
| `dds_lum8.dds`, `dds_lum16.dds`, `dds_a8.dds` | 8x6 / 6x4 / 5x5, one channel, seeds 305, 306, 307 | T33.3, T33.5 |
| `dds_r10a2.dds` | 8x8, 10:10:10:2, seed 308, alpha 100 | T33.4 |
| `dds_bc1.dds`, `dds_bc1_trans.dds`, `dds_bc1_ramp.dds` | 8x8 DXT1, seed 309: plain, every index 3, indices 0..3 | T33.6, T33.18 |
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




## Video fixtures (`src/app/tests/fixtures_video.c`)

`build.bat` copies `ffmpeg.exe` (and every FFmpeg dll it needs) next to the exe;
`run_ffmpeg(args)` runs it from the module directory with stdout/stderr redirected
to `build\selftest\ffmpeg.log`, waits up to 20 s and reports a non-zero exit
through `util_set_error`. Every writer returns early when its output file already
exists, so a fixture is encoded once and reused by later runs.

The picture comes from lavfi: `nullsrc=WxH:r=FPS,format=rgb24,geq=...` where the
channel values are `mod(N*53+41,256)`, `mod(N*89+71,256)` and `mod(N*37+103,256)`
(`N` = frame index). FFV1 (`-c:v ffv1`) is lossless, so `fixture_frame_colour(frame,
&r, &g, &b)` reproduces every pixel exactly. The sound is two identical
`aevalsrc` expressions - one per channel - that flip between 0.25 and 0.75 every
half second of sample index `n`, encoded as `pcm_s16le`; `fixture_audio_sample(index,
sample_rate)` is the resulting 8192 / 24576.

`fixture_write_video_bands(name, w, h, frames, fps, split)` writes `yuv420p` FFV1
instead: horizontal bands of `split` rows, band `b` grey at `mod(N*53+41+b*60,256)`,
the value `fixture_band_colour(frame, band, &r, &g, &b)` returns. Grey keeps the
subsampled chroma neutral, so a band decodes to exactly that value.

| name | shape | used by |
|---|---|---|
| `video10.mkv`, `video_av.mkv` | 32x24, ten frames at 10 fps, 1 s of 48000 Hz stereo audio | T7.11, T7.14, T7.19, T7.27, T7.53, T13.1-T13.4, T13.10, T13.15, T13.16, T13.19 |
| `video_noaudio.mkv` | the same picture, no audio stream | T13.5, T13.8, T13.9, T13.10 |
| `video_long.mkv` | 64x48, 600 frames at 10 fps with audio | T13.6 |
| `video_100s.mkv` | 32x24, 1000 frames at 10 fps, no audio: a seek bar range past 65535 | T13.14 |
| `video_bands.mkv` | 32x24, ten frames at 10 fps, three eight-row bands of flat grey, `yuv420p` | T13.12 |
| `broken.mkv` | the first 256 bytes of a real MKV - FFmpeg's three truncation messages are asserted by the tests that open it | T12.30, T13.7 |
| `container.webm/m4v/wmv/mpg/m2ts/ts/ogv` | 32x24, ten frames at 10 fps, muxed into every container the format table routes to FFmpeg, each with the codec that container defaults to (`mpeg2video` for `.mpg`) - lossy, so only geometry and the arrival of a frame are checked | T3.8, T13.17 |

`fixture_write_video_container(name, w, h, frames, fps, codec)` writes one of those:
FFmpeg picks the codec from the extension unless `codec` names one.
