# Media type detection (`src/app/mediatype.c`)

Answers "what is this file?" before any decoder is touched. Two inputs: the
first 64 bytes of the file and the path. No I/O inside the sniff itself.

## Kinds and formats

| Kind | Formats |
|---|---|
| `KIND_IMAGE` | bmp, jpg/jpeg, png/apng, gif, svg, psd, tga, ppm, pgm, ico |
| `KIND_TEXT`  | txt, md |
| `KIND_VIDEO` | mp4, mov, mkv, avi, flv |
| `KIND_UNKNOWN` | anything else |

`MediaFormat` is the enum behind the table (`FMT_UNKNOWN` .. `FMT_COUNT-1`).
Extension → format lives in `g_ext_table`; kind comes from `g_format_kinds`.

## Precedence

`mediatype_detect()` combines the two sources in this fixed order:

1. **A conclusive header rule** — decides, whatever the extension says. A real
   magic signature is conclusive, and so is a header that identifies a family
   no decoder supports: `P4` bitmap stays unknown even when it is named
   `bitmap.ppm`. A PNG named `holiday.txt` is an image (PNG).
   Every binary format's magic is validated by one more condition: the head must
   contain at least one byte plain text cannot produce — a control byte (below
   `0x20`) or `0x7F`, or a byte `>= 0x80`. A magic that matches inside a head of
   purely printable ASCII ("BMP files were introduced in 1990.") is a
   coincidence. SVG is exempt: an SVG file is text.
2. **The extension** — used when no signature matched.
3. **The weak "looks like plain text" rule** — used only when 1 and 2 both came
   up empty, so `README` (no extension, printable bytes) is text, while a
   truncated `one_byte.ppm` is still reported as PPM.
4. Otherwise `KIND_UNKNOWN`, and the error text explains why.

"Conclusive" means the header settles the question (`header.conclusive`). The
text heuristic sets `format = FMT_TXT` but `conclusive = 0` on purpose: text has
no magic, so it must never override a real extension.

## Header rules, in the order they are tested

| Bytes | Format | Notes |
|---|---|---|
| `BM` | bmp | needs 26 bytes |
| `89 50 4E 47 0D 0A 1A 0A` | png | |
| `FF D8 FF` | jpg | |
| `GIF87a` / `GIF89a` | gif | |
| `8BPS` | psd | |
| `1A 45 DF A3` | mkv | EBML top-level tag; 16 bytes are the minimum trustworthy header |
| `ftyp` at offset 4 | mp4 | also covers `.mov` |
| `RIFF` + `AVI ` at offset 8 | avi | |
| `FLV` | flv | |
| `00 00 01 00` | ico | icon directory header; 4 bytes are the minimum trustworthy header |
| `00 00 02 00` with a non-zero entry count | — | cursors: a known family with no decoder; the count is required because a raw TGA header starts with the same four bytes |
| `P2`/`P5` at offset 0 | pgm | ASCII and binary PGM |
| `P3`/`P6` at offset 0 | ppm | ASCII and binary PPM |
| `P1`/`P4` at offset 0 | — | PBM bitmaps: no decoder supports them, and the header is decisive, so a `.ppm` name does not rescue them |
| structural 18-byte TGA header | tga | exactly what `stbi__tga_info` accepts: colour-map flag 0 or 1; paletted ⇒ type 1/9, palette bits 8/15/16/24/32, non-empty palette, bpp 8 or 16; unpaletted ⇒ type 2/3/10/11, bpp 8/15/16/24/32; non-zero w/h (`id_length` is arbitrary, like in stb) |
| `<svg` after an optional BOM/whitespace | svg | |
| `<?xml` + an `svg` element | svg | XML without `svg` ⇒ unknown ("XML that is not an SVG document") |
| printable bytes, or NULs shaped like UTF-16/UTF-32 | txt | weak rule, see above |
| nothing matched | unknown | "no known header signature" |

Animation is not part of the sniff: `header` carries no frame information.

## The text sniff

Text has no magic: the rule is a pattern test, not a signature:

- a UTF-8 BOM (`EF BB BF`) is text immediately;
- if the head contains NULs, they must fit a 16- or 32-bit encoding: all on one
  side of every code unit (UTF-16), or with at least one byte of every 4-byte
  code unit free (UTF-32, little or big endian). Anything else is binary;
- the non-NUL bytes must be printable, or one of tab, LF, CR, form feed.

## Truncation

`min_header_bytes()` gives the number of bytes each format needs before its
header is trustworthy. When the readable head is shorter, the detail text says
`the header is truncated (N of M bytes readable)`.
An empty file is reported as `the file is empty`. Detection still reports the
format, so the error view can name it; the decode error text comes from the
loader.

## The probe

```c
MediaProbe p;                       /* zero-initialised */
mediatype_probe_file("holiday.png", &p);   /* one open, up to 64 bytes read */
p.format;  p.kind;  p.from_header;  p.detail;  p.extension;
p.stream;  p.head;  p.head_len;     /* the handle the decoder adopts        */
mediatype_probe_free(&p);
```

All strings in the probe are heap-allocated (`path`, `detail`, `extension`);
there are no fixed-size buffers. `mediatype_probe_file()` opens the file once,
reads `MEDIATYPE_HEAD_BYTES` (64) of it into `head`, and keeps the handle in
`stream`: `source_open` takes it (`doc/decoders.md`), so no decoder opens the file
again. `mediatype_probe_free` closes the handle if nobody adopted it.
`mediatype_detect()` zero-initialises `*out`,
so a probe must be freed before it is reused. `mediatype_error_text()` is never
NULL for a probe built by `mediatype_detect()` and is what the error view shows.
Every entry point asserts the probe and path it is handed.

When `mediatype_probe_file()` cannot open or read the file, the probe is still
filled: `format`/`kind` are `FMT_UNKNOWN` and `detail` carries the read error, so
the failing item is described without consulting the thread-local
`util_last_error()`. That detail is the reader's own message
(`could not read '<basename>' (error <n>)` - the file is named by its name, never
by the directory it lives in), so the name is named once. (Opening a
directory is one of those failures: the head read uses `CreateFileW` without
`FILE_FLAG_BACKUP_SEMANTICS`.)

A probe is short-lived - built for one item, then freed.

Detail text is assembled from the decided format plus the reasons it was
overridden, e.g.:

```
image (png) identified by PNG signature 89 50 4E 47 0D 0A 1A 0A; the extension 'txt' says txt, but the header wins
text (txt) identified by the file extension; the contents only look like txt (content looks like plain text), so the extension decides
image (bmp) identified by the file extension; the header is truncated (3 of 26 bytes readable)
unrecognised file type: no known header signature and the extension '.dat' is not a supported media type
unrecognised file type: Netpbm bitmap magic 'P1'/'P4' (PBM) is not supported; the extension '.ppm' (ppm) is supported, but the header rules it out
```

Nothing here filters: a probe only answers "what is this file?". A file that is
opened is displayed, whatever its extension; only the media view-order applies a
name filter (`doc/vieworder.md`).

The extension table is readable: `test_mediatype_supported_extension_count()` and
`test_mediatype_supported_extension(i)` list the supported extensions in table order.

## Tests

T3.1 magic table (incl. Netpbm variants, icon and cursor headers, and the TGA structural rule) · T3.2 header
beats extension · T3.3 unknown · T3.4 truncated/empty headers · T3.5 the
view-order pattern matches names (its default lists every supported extension) ·
T3.6 loader registry routing · T3.7 handler capabilities · T3.8 real
fixture files · T3.9 text encodings (UTF-8/16/32, form feed) · T3.10 unreadable
file · T3.11 the binary-head gate (`src/app/tests/test_phase3.c`).
