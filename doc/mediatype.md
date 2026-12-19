# Media type detection (`src/app/mediatype.c`)

Answers "what is this file?" before any decoder is touched, from the first 64
bytes (`MEDIATYPE_HEAD_BYTES`) and the path. Some rules pre-read more through the
probe's open handle: camera raw to `MEDIATYPE_HEAD_PROBE_BYTES` (2048) before
LibRaw's `identify()` runs, PCX to 128 bytes (its header size), SGI to 512 and DDS
to 128.

## Kinds and formats

| Kind | Formats |
|---|---|
| `KIND_IMAGE` | bmp, jpg/jpeg/jpe/jif/jfif/jfi, png/apng, webp, gif, svg, psd, tga, ppm, pgm, ico, cur, ani, raw, pcx/pcc/dcx, tif/tiff, jbg/jbig, lerc1/lerc2, jp2/j2c/j2k/jpf/jpm/jpg2/jpc/jpx/jpt, jxl, ff, jxr/hdp/wdp, avif/avifs, wbmp, ras/sun/sunras/im1/im8/im24/im32, sgi/rgb/rgba/bw/int/inta, dds |
| `KIND_TEXT`  | txt, md |
| `KIND_VIDEO` | mp4/mov/m4v/3gp/3g2, mkv/webm/mk3d, avi, flv, asf/wmv, mpeg, mpegts, ogv |
| `KIND_UNKNOWN` | anything else |

`MediaFormat` is the enum behind the table (`FMT_UNKNOWN` .. `FMT_COUNT-1`).
Extension ↔ format is `g_ext_table`; kind comes from `g_format_kinds`. Every
video extension in the table is a container FFmpeg demuxes, so a file of that
kind is handed to FFmpeg by name.

## Precedence

`mediatype_detect()` decides in this order:

1. **A conclusive header** (`header.conclusive`) — wins over the extension. A
   magic signature is conclusive, and so is a header identifying a family with no
   decoder: `P4` stays unknown even when named `bitmap.ppm`. WBMP is the one
   extension that decides on its own: a `.wbmp` file whose first byte is the type
   field `0` is WBMP whatever the rest of the head looks like.
2. **The extension** — when no signature matched. The one exception: MPEG-TS has
   no magic the head can show (its sync byte sits 188 bytes in), so a `.ts`/`.mts`/
   `.m2ts` file whose bytes are plain text is treated as text.
3. **"Looks like plain text"** — when 1 gave nothing and 2 has nothing to confirm,
   so `README` is text, `app.ts` holding source code is text, while a truncated
   `one_byte.ppm` is still PPM. This sets `format = FMT_TXT` with `conclusive = 0`:
   text has no magic and never overrides a signature.
4. Otherwise `KIND_UNKNOWN`.

Every binary magic is additionally gated by a "not plain text" check: the head
must contain a control byte (`< 0x20`), `0x7F`, or a byte `>= 0x80`. SVG is
exempt — an SVG file is text.

## Header rules, in test order

| Bytes | Format | Notes |
|---|---|---|
| `BM` | bmp | needs 26 bytes |
| `89 50 4E 47 0D 0A 1A 0A` | png | |
| `FF D8 FF` | jpg | `.jpe`, `.jif`, `.jfif` and `.jfi` are the same container |
| `GIF87a` / `GIF89a` | gif | |
| `59 A6 6A 95` at offset 0 | sun raster | the big-endian Sun Raster magic; a little-endian head is none. `min_header_bytes` is 32, so the whole header must be readable before the format is trusted |
| `01 DA` at offset 0 | sgi | the big-endian SGI magic; `DA 01` is none. `min_header_bytes` is 512, so the whole header is pre-read before the format is trusted |
| `DDS ` + `7C 00 00 00` at offset 0 | dds | the ascii magic followed by the little-endian header size 124; plain text starting with "DDS " is none. `min_header_bytes` is 128 |
| `8BPS` | psd | |
| `1A 45 DF A3` | mkv | EBML top-level tag, so `.webm` and `.mk3d` land here too; 16 bytes minimum |
| `ftyp` at offset 4 with brand `avif`/`avis` at offset 8 | avif | checked before the generic MP4 rule; 12 bytes minimum |
| `ftyp` at offset 4 | mp4 | also `.mov`, `.m4v`, `.3gp`, `.3g2` |
| `RIFF` + `AVI ` at offset 8 | avi | |
| `FLV` | flv | |
| `30 26 B2 75` | asf | ASF header GUID; also `.wmv` |
| `00 00 01 BA` / `00 00 01 B3` | mpeg | MPEG-1/2 program stream sequence or GOP header |
| `OggS` | ogv | Ogg page header |
| `RIFF` + `WEBP` at offset 8 | webp | 12 bytes minimum |
| — | mpegts | no signature fits in 64 bytes: the packets are 188 bytes wide, so only the extension identifies `.ts`, `.mts`, `.m2ts` |
| `00 00 01 00` + non-zero entry count | ico | 6 bytes minimum; the count keeps a JBIG picture header (no resolution layers, one plane), which starts with the same four bytes, out |
| `00 00 02 00` + non-zero entry count | cur | 6 bytes minimum; the count keeps a raw TGA header out, which starts with the same bytes |
| `RIFF` + `ACON` at offset 8 | ani | 12 bytes minimum |
| `B1 68 DE 3A` | pcx | DCX container magic |
| `0A` + version 0..5 + compression 1 + plane bits 1/2/4/8, ordered corners, 1..4 planes | pcx | a plain PCX header; the head is pre-read to 128 bytes to check it |
| `P2`/`P5` | pgm | |
| `P3`/`P6` | ppm | |
| `P1`/`P4` | — | PBM: unsupported, decisive header |
| structural 18-byte TGA header | tga | as `stbi__tga_info` accepts: colour-map flag 0/1; paletted ⇒ type 1/9, palette bits 8/15/16/24/32, non-empty palette, bpp 8/16; unpaletted ⇒ type 2/3/10/11, bpp 8/15/16/24/32; non-zero w/h |
| LibRaw's `identify()` picks a decoder for the head | raw | camera raw: before the check the head is pre-read to 2048 bytes through the probe's handle. The head is handed to `is_raw_image_header()` (`src/external/libraw/src/src/utils/raw_header_probe.cpp`), which runs it through a buffer datastream; a set decoder means the head is a raw format LibRaw knows. The extension table maps every extension a known raw format uses (`.3fr`, `.arw`, `.dng`, `.nef`, `.raw`, ...) to `raw`; without a matching header the extension alone identifies it (`from_header` false) |
| `II` + `BC` at offset 2 | jxr | the HD Photo container marker; 4 bytes minimum; libjxr rejects a big-endian head |
| `II`/`MM` + version 42 (classic) or 43 (BigTIFF), version read in the file's own byte order | tiff | 8 bytes minimum; raw formats are TIFF containers too, so LibRaw's verdict wins only when the extension does not already say `tif`/`tiff` or `txt` |
| BIH: `DL <= D`, non-zero planes, reserved 0, non-zero xd/yd/L0, `MX <= 127`, legal SDE order, options below 0x80 | jbig | a JBIG picture header; the head is pre-read to 20 bytes to check it |
| type byte `0`, extended header `00`, then non-zero width and height septets inside the head | wbmp | WBMP has no magic; septets carry 7 bits per byte (bit 7 = "another follows"), so the header is checked byte by byte instead of matched. Width and height take at most five septets each and have no leading zero septet. Tried after every rule whose head starts with a zero byte, so ico, cur, mpeg, jbig and tga win |
| `Lerc2 ` at offset 0 | lerc | a Lerc 2.x blob key |
| `CntZImage ` at offset 0 | lerc | a Lerc 1.0 blob key |
| `jP  ` at offset 4 + `0D 0A 87 0A` at offset 8 | jp2 | the JP2 signature box |
| `FF 4F` at offset 0 | jp2 | the SOC marker of a JPEG 2000 codestream |
| `FF 0A` at offset 0 | jxl | the codestream marker of a JPEG XL codestream |
| `00 00 00 0C 'J' 'X' 'L' ' ' 0D 0A 87 0A` at offset 0 | jxl | the JXL container signature box |
| `farbfeld` at offset 0 | ff | a farbfeld picture; 16 bytes minimum |
| `<svg` after optional BOM/whitespace | svg | |
| `<?xml` + `svg` element | svg | XML without `svg` ⇒ unknown |
| printable bytes, or NULs shaped like UTF-16/UTF-32 | txt | weak rule |
| nothing | unknown | |

Animation is not part of the sniff: `header` carries no frame information.

## The text sniff

- UTF-8 BOM (`EF BB BF`) is text immediately.
- NULs must fit a 16- or 32-bit encoding: all on one side of every code unit
  (UTF-16), or at least one byte of every 4-byte code unit free (UTF-32).
  Otherwise binary.
- Non-NUL bytes must be printable, or tab/LF/CR/form feed.

## Truncation

`min_header_bytes()` is how many bytes a format needs before its header is
trustworthy. A shorter head reports `the header is truncated (N of M bytes
readable)`; an empty file reports `the file is empty`. Detection still names the
format so the error view can show it; the decode error comes from the loader.

## The probe

```c
MediaProbe p;                                 /* zero-initialised */
mediatype_probe_file(cfg, "holiday.png", &p); /* one open, 64 bytes read up front */
p.format;  p.kind;  p.from_header;  p.detail;  p.extension;
p.stream;  p.head;  p.head_len;               /* the handle the decoder adopts */
mediatype_probe_fini(&p);
```

`cfg` decides whether the open carries the last-access guard (`doc/config.md`,
`preserve-access-time`). Self-tests use `test_mediatype_probe_file(path, &p)`,
which passes the running test's config.

`path`, `detail`, `extension` and `head` are heap-allocated; there are no fixed
buffers. `head` holds `head_len` bytes and is grown in place while sniffing
(`head_preload`); `mediatype_detect()` never grows it, since its caller supplies
the bytes. The handle stays in `stream` and is adopted by `source_open`
(`doc/decoders.md`), which takes `head` over as well (the probe's fields become
NULL), so no decoder reopens the file; `mediatype_probe_fini` closes the handle
and frees the head if nobody took it. `mediatype_probe_file()` opens the file
once; `mediatype_probe_fini` must be called before a probe is reused.
`mediatype_error_text()` is never NULL and is what the error view shows.

If the file cannot be opened or read, the probe is still filled: `format`/`kind`
are `FMT_UNKNOWN` and `detail` carries the read error (`could not read
'<basename>' (error <n>)` — basename only, never the directory). Opening a
directory is one such failure: the head read uses `CreateFileW` without
`FILE_FLAG_BACKUP_SEMANTICS`.

`detail` states the decided format plus why another source was overridden, e.g.:

```
image (png) identified by PNG signature 89 50 4E 47 0D 0A 1A 0A; the extension 'txt' says txt, but the header wins
image (bmp) identified by the file extension; the header is truncated (3 of 26 bytes readable)
text (txt) identified by content looks like plain text; the extension 'ts' says mpegts, but the contents are plain text
unrecognised file type: Netpbm bitmap magic 'P1'/'P4' (PBM) is not supported; the extension '.ppm' (ppm) is supported, but the header rules it out
```

A probe only answers "what is this file?"; it filters nothing. Only the media
view-order applies a name filter (`doc/vieworder.md`).
`test_mediatype_supported_extension_count()` / `test_mediatype_supported_extension(i)`
list the supported extensions in table order.

## Tests

T3.1–T3.13 (`src/app/tests/test_phase3.c`): magic table, header beats extension,
unknown types, truncated/empty headers, view-order pattern, loader routing,
handler capabilities, real fixtures, text encodings, unreadable files, the
binary-head gate, the raw rule's dynamic head pre-read. `T17.1`/`T17.2`
(`src/app/tests/test_phase17_cur_ani.c`) cover
the cursor and animated-cursor signatures. `T21.1`/`T21.15`
(`src/app/tests/test_phase21.c`) cover the PCX and DCX signatures and the
extension mapping; `T22.1`/`T22.11`/`T22.16`
(`src/app/tests/test_phase22.c`) the TIFF and BigTIFF signatures, the `.tif`/
`.tiff` extensions and a header beating the extension; `T23.1`/`T23.9`/`T23.10`
(`src/app/tests/test_phase23.c`) the JBIG BIH rule, the `.jbg`/`.jbig` extensions
and a JBIG header beating a text extension; `T24.1`/`T24.12`/`T24.13`
(`src/app/tests/test_phase24.c`) the Lerc blob keys, the `.lerc1`/`.lerc2`
extensions and a Lerc blob key beating a text extension; `T25.1`/`T25.2`/`T25.10`
(`src/app/tests/test_phase25.c`) the JP2 signature box, the `FF 4F` codestream
marker, the JPEG 2000 extensions and a header beating the extension; `T26.1`/
`T26.2`/`T26.10` (`src/app/tests/test_phase26.c`) the JXL signature box, the
`FF 0A` codestream marker, the `.jxl` extension and a header beating the
extension; `T27.1`/`T27.2`/`T27.11` (`src/app/tests/test_phase27.c`) the
`farbfeld` magic, the `.ff` extension and a farbfeld header beating a text
extension; `T28.1`/`T28.2`/`T28.11`/`T28.12`
(`src/app/tests/test_phase28.c`) the `II` + `BC` container marker, the
`.jxr`/`.hdp`/`.wdp` extensions and a JPEG XR header beating a text extension;
`T29.1`/`T29.2`/`T29.13`/`T29.14` (`src/app/tests/test_phase29.c`) the `ftyp` +
`avif`/`avis` brand rule, the `.avif`/`.avifs` extensions, bytes that name an AVIF
but are none, and an AVIF header beating a text extension; `T30.2`/`T30.9`/
`T30.10`/`T30.11`/`T30.12` (`src/app/tests/test_phase30.c`) the WBMP septet rule,
a header the rule refuses, bytes named `.wbmp` that are none, the `.wbmp` name
beating another format's header and WBMP bytes behind a text extension; `T31.2`/
`T31.4`/`T31.16` (`src/app/tests/test_phase31.c`) the `59 A6 6A 95` magic, a
little-endian head that is none, raster bytes under an unknown or text extension and
a real signature under a `.ras` name; `T32.1`/`T32.2`/`T32.4` (`src/app/tests/
test_phase32.c`) the `01 DA` magic and its 512-byte preload, the `.sgi`/`.rgb`/
`.rgba`/`.bw`/`.int`/`.inta` extensions, SGI bytes under an unknown or text extension
and a little-endian head that is none; `T33.1`/`T33.2` (`src/app/tests/test_phase33.c`)
the `DDS ` + `7C 00 00 00` magic and its 128-byte preload, the `.dds` extension, a
surface under an unknown or text name and a PNG header under a `.dds` name.
See `doc/selftest.md`.
