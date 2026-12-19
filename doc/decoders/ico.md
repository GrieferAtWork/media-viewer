# `dec_ico.c` — icons and cursors

`src/app/decoder/dec_ico.c`, `src/app/decoder/dec_ico.h`

An icon or cursor is a directory of images: 6-byte header (`00 00`, type, count),
16 bytes per record (width, height, colour count, planes, byte length, file
offset), then one image per record. Every record is a frame; a directory size of
0 is 256.

The directory walk and the per-record decode are shared helpers, so an `.ani`
frame is parsed the same way:

```c
LoadStatus ico_directory_parse(const unsigned char* blob, size_t len,
                               IcoEntry** out, int* out_count);
LoadStatus ico_decode_record(const IcoEntry* e, const unsigned char* blob,
                             size_t len, Image* out);
```

`ico_decode_record` is handed the record's own bytes, not the file.

- `open` reads header and records only. It accepts type 1 (icon) and type 2
  (cursor) and rejects anything else (`the icon header type is %d; only icons
  (1) and cursors (2) are read`), a count of 0, a record with non-positive offset
  or length, and a directory the file cannot supply in full. For type 2 the
  hotspot lives in the planes and bit-count fields, so those two fields are not
  read as depth: the entry's own `BITMAPINFOHEADER` gives the depth.
  `frames` = record count, `loops` = 1, `can_seek` = the handle's,
  `width`/`height` = the largest record.
- Each entry is read whole into a scratch buffer: a seekable handle is positioned at
  the record's offset, a sequential one skips forward and fails on a record behind
  it. The buffer starts with a PNG signature or a bare 40-byte `BITMAPINFOHEADER`;
  anything else is an error.
- A PNG entry goes through libpng's simplified reader as `PNG_FORMAT_BGRA`.
- A BMP entry must be uncompressed (`BICompression != 0` is an error) and 1, 4, 8,
  16, 24 or 32 bpp. Header height is the pixel rows, or twice them when a 1-bit AND mask
  follows; any other height is an error. Rows are bottom-up unless the height is
  negative. Indexed entries (1, 4 and 8 bpp) use the palette (`biClrUsed`, clamped to
  `1 << bpp`); a 1-bit entry indexes two palette entries. A
  32-bit entry's alpha is its fourth channel; every other entry takes alpha from the
  mask (set bit = transparent) or is opaque.
- Every frame reports `FRAME_DELAY_FOREVER`, so playback never advances on its own
  (`doc/anim.md`). `next` past the last record is `LOAD_END`; an out-of-range
  `seek` is `LOAD_ERROR`.
- `first` re-decodes record 0 unless already held, then hands it over with
  `loader_hand_over_frame`. Cancellation is checked before each 4096-byte read.

A media item of several entries is zoomed at the size of the entry it shows, not at
the directory's largest record (`doc/media.md`).

## Fixtures (`src/app/tests/fixtures_ico.c`)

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
| `icon1.ico` | one 24x24 32-bit entry | T8.60, T8.77; its bytes under the `.wbmp` name: T30.11 |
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

## Tests

T8.60–T8.78 (directory walking, every BMP depth and its AND mask, PNG entries, size 0
as 256, refused types/empty directories/cut directories, compressed or out-of-range
records), T17.1/T17.4–T17.7/T17.15/T17.22/T17.25 (cursors, hotspots, forever delay).
Full catalogue: `doc/selftest.md`.
