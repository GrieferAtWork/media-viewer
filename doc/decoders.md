# Decoders (`src/app/image.c`, `dec_stb.c`, `dec_png.c`, `dec_jpeg.c`, `dec_gif.c`, `dec_svg.c`, `dec_txt.c`)

Every decoder ends in the same shape, so nothing downstream knows or cares which
format the pixels came from.

## The byte source (`src/app/stream.c`)

A media file is opened exactly once. The type probe opens it and keeps the handle;
`source_open` moves that handle into a `ByteSource` (the probe's field becomes NULL)
and rewinds it to byte 0 when the handle is a disk file. The 64 head bytes the probe
read sit in front of the stream, so a handle that cannot be re-wound - a pipe, a
character device - still reads from the beginning in a single pass. `GetFileType` on
the CRT handle is checked once by `source_open` and kept in `ByteSource.seekable`;
`source_seek`, `source_pos` and the `LoaderInfo.can_seek` flag follow from it. `source_read`, `source_skip`, `source_seek` and `source_pos` are the only ways
a decoder touches the file, and the decoder's `close` closes the handle. Every one
of them asserts the source it is given.

Decoders report faults without the file name; the caller that owns the request
prefixes it with the file's basename (`failed to read "<basename>": <decoder
message>`).

## The decoded image

```c
typedef struct Image {
    int            w, h;
    unsigned char* bgra;              /* w*h*4 bytes, or NULL */
    bool           has_alpha;         /* some pixel has alpha < 255 */
};
```

`image_set()` adopts a decoder's heap buffer - it must be exactly `w*h*4 bytes`,
so a format with fewer channels is expanded before the call. Ownership moves to the
`Image`; on failure the buffer is freed and the image stays empty. Pixels are BGRA -
the order a GDI DIB reads - and `has_alpha` records whether any pixel carries
transparency, which lets an opaque run skip the media-background blend.
`pixels_to_bgra(px, count)` swaps R and B in place, turning a library's RGBA rows
into the internal layout.
`image_alloc()` gives an empty image a fresh zeroed BGRA buffer. A caller that
refills an image it already owns - a raster paint, a streaming loop - uses
`image_reuse()`, which sizes the image and keeps the buffer when the dimensions
are unchanged. `image_copy()` duplicates pixels into the caller's buffer,
releasing whatever it held,
`test_image_px()` reads one pixel, `image_is_valid()` is true only for a non-empty
buffer, `image_byte_count()` is `w*h*4`. There is no maximum size: everything is
sized from the decoded dimensions. The struct carries pixels only - no channel
count, no error string. The reason a decode failed belongs to whoever owns the
media item. `test_image_live_buffers()` and `test_image_live_bytes()` count the BGRA
buffers currently allocated - every `image_alloc`/`image_set` increments, every
`image_clear`/`image_fini` decrements - which is how a test measures what a decode is holding.

## `dec_stb.c` - bmp, tga, psd, ppm, pgm

One `open`/`load`/`first`/`close` set serves all five handlers: stb picks the
format from the bytes, not from the name.

- `open` adopts the probe's `ByteSource` (`src/app/stream.c`) - no path, no second
  `fopen`. It reads the header only, through `stbi_info2_from_callbacks`, and
  reports `width`, `height`, `frames = 1`, `loops = 1` from it, plus `can_seek`
  from the handle. For a PSD it also records where the
  flattened preview plane begins, or 0 when the file has no readable preview - that
  is not an error, the media simply has none.
- `load` decodes frame 0. A re-windable handle is positioned with `stb_goto`; a
  handle that cannot be re-wound is already on byte 0 and is read straight
  through. Only
  PSD carries an embedded preview that this decoder extracts, and it is handed to
  the sink before the main planes are read (see "Embedded previews"). Decoding runs
  through `stbi_load_from_callbacks` on the same handle, so stb streams from it and
  peak memory is the decoded image only. A handle that cannot be re-wound decodes
  frame 0 in the pass that follows the header. stb converts every source to 8 bits
  per channel; its channel out-parameter reports the channel count of the *file*,
  never the requested one.
- `first` delivers that frame through `loader_hand_over_frame`, so the buffer moves
  to the caller on the last call and is copied while the caller streams. It reports
  `index = 0`, `delay_ms = 0`.
- Cancellation: the read callback fetches at most `STB_READ_BLOCK` (4096) bytes per
  call and consults the predicate before each block, so a decode stops at its next
  unit of work even when stb asks for a whole pixel array in one go. A short return
  makes stb report a bad file, but the decoder checks its own cancellation flag
  first: a cancelled decode yields `LOAD_CANCELLED`, no pixels and no error text.
- Failure: `stb could not decode the image: <library reason>`, `stb could not read
  the header: <library reason>` or `stb decoded the image as WxH`. A handle whose
  stream ends before the header is read gives the same stb reason.
- `close` frees frame 0 (already empty when it was transferred), closes the adopted
  handle and frees the context. `close` is also the single cleanup path when `open`
  fails.

## `dec_png.c` - PNG and APNG (libpng)

libpng is linked into the exe; it is the only decoder that produces the PNG
variants the app must handle. `open` adopts the probe's `ByteSource`, reads the
header (`png_read_info`) and reports the geometry, plus `frames`/`loops` from `acTL`
when the file is animated and `can_seek` from the handle. The read structure restarts
from the same handle for each frame.
Transforms, in the order they matter:

| source | transform | result |
|---|---|---|
| palette | `png_set_palette_to_rgb` | RGB |
| gray < 8 bit | `png_set_expand_gray_1_2_4_to_8` | 8-bit gray |
| `tRNS` present | `png_set_tRNS_to_alpha` | real alpha channel |
| 16-bit | `png_set_scale_16` | 8-bit, **rounded** (`(V*255+32895)>>16`, not the high byte) |
| any gray | `png_set_gray_to_rgb` | R=G=B |
| no alpha | `png_set_add_alpha(0xFF, PNG_FILLER_AFTER)` | opaque RGB+alpha |
| interlaced | `png_set_interlace_handling` | top-down rows, pass by pass |
| any | `png_set_bgr` | BGRA, the internal layout |

After the transforms a row is exactly 4 bytes per pixel, so libpng writes straight
into the buffer the frame lands in - the canvas for a full-canvas frame, the
context's scratch image for a smaller one - and never into a temporary copy.

## APNG frames (libpng)

- A still (no `acTL`, or an `acTL` counting one frame) has no canvas: its single
  frame decodes into `frame0`, `next` answers `LOAD_END` and `seek(0)` re-decodes
  the same pixels.
- A hidden first frame - an `acTL` whose leading IDAT carries no fcTL - is painted
  as background and never delivered: `frames` counts the visible frames only, and
  `first`/`next`/`seek` index those.
- An animated file composites onto a full-size canvas. `png_paint` walks to the
  frame with `png_read_frame_head`, reads its fcTL rectangle, delay, dispose and
  blend op, and decodes its rows - directly into the canvas when the frame covers
  the whole canvas with blend `source`, otherwise into a scratch buffer that is then
  painted into the canvas. The frame owns its rectangle only once its rows are
  complete.
- `blend source` writes the frame's pixels over the canvas, alpha included;
  `blend over` composites: `out_a = a + b*(255-a)/255`, and per channel
  `(src*a + dst*b*(255-a)/255 + out_a/2) / out_a`, all zero when `out_a` is 0.
- A frame's dispose op takes effect before the next frame is painted: `none` leaves
  the pixels, `background` clears the frame's rectangle, `previous` restores the
  canvas snapshot taken under that rectangle before the frame was painted. A
  delivered frame therefore shows exactly what it drew.
- `delay_ms` is the fcTL delay rounded to whole milliseconds
  (`(delay_num*1000 + delay_den/2) / delay_den`, 0 when `delay_den` is 0).
- The stream is sequential. `next` continues from the last frame read; `seek`
  continues forward only while the read structure is open and the canvas holds a
  frame; otherwise it rewinds - a fresh read structure, the stream back at 0, the
  canvas zeroed - and replays up to the index.
  `first` rewinds and replays frame 0. A handle that cannot be re-wound has no `first`
  rewind and no `seek`: it reports `the frames of a PNG without a re-windable handle
  cannot be addressed by index`. An index outside `0..frames-1` fails with
  `frame N is outside the M frames`.
- A frame whose fcTL is invalid - zero size, a rectangle outside the image, an
  unknown dispose or blend op - fails while that frame is read: `open` succeeds and
  `next`/`seek` fail with libpng's own message.
- An interlaced file is read pass by pass: seven passes over each frame's height,
  each pass filling only its own columns of the same rows.
- Frame 0 is kept whole for a streaming loop and handed over with
  `loader_hand_over_frame`; `has_alpha` is scanned from the delivered pixels, so a
  frame whose blend closes every alpha to 255 reads as opaque.

libpng signals errors by `longjmp`. `png_set_error_fn` captures the library's
message into a heap string through the error pointer, and every guarded block
enters with `setjmp(png_jmpbuf(png))`. The captured message becomes the error text
(`libpng could not read the header: ...`, or `libpng could not decode frame N: ...`
when a frame fails); `png_release` is the single cleanup
path for the structure, the info, the handle, frame 0, the canvas, the scratch
frame, the row table, the disposal snapshot and the context. A header that yields
zero dimensions is a failure too, reported as `libpng read the image as WxH`.

The read function is the unit of work: each chunk read consults the cancel
predicate, and each 32-row block before it is read does the same. A cancelled read
raises `the PNG load was cancelled`, which is swallowed - the context records the
cancellation and no error text reaches the caller. A short read is reported the way
libpng reports it, as `Read Error`.

## `dec_jpeg.c` - JPEG (libjpeg)

libjpeg (the libjpeg-turbo static build) is linked into the exe and is the only
route to `jpg`. Its error manager has no jump buffer of its own, so the context
embeds a `jpeg_error_mgr` as the first member of a larger struct whose `error_exit`
formats the library's message into a heap string and `longjmp`s into that struct's
`jmp_buf`; `emit_message` returns 1, so library warnings never reach stderr. Every
guarded block enters with `setjmp`, and the same jump path destroys the decompressor,
frees the scratch rows and empties frame 0.

- `open` adopts the probe's `ByteSource`, installs the cancel predicate, reads the
  header with `jpeg_read_header` and reports `width`/`height` from the SOF marker,
  `frames = 1`, `loops = 1`, `can_seek` from the handle. A header with zero dimensions
  is a failure, and a predicate that turns true while the header is still arriving
  yields `LOAD_CANCELLED` with no error text.
- The library reads through a source manager with a 4096-byte window over the
  context's handle, so a decode never holds the whole file; the skip callback moves
  the file position when a marker is longer than the window.
- `jpeg_start_decompress` keeps the library's own output color space: one channel
  for a grayscale source, three for RGB or YCbCr, four for CMYK. `widen_row` turns
  each row into four bytes per pixel - grayscale repeats its sample, CMYK multiplies
  each primary by the key sample, since Adobe CMYK files store ink inverted (0 is
  full ink, 255 is bare paper) - and that is where the BGRA contract is met. Rows
  arrive in blocks of 32 and are written straight into frame 0's buffer.
- Cancellation: `fill_input_buffer` returns FALSE and the row loop breaks as soon as
  the predicate is true. The context records the cancellation, no library message is
  recorded, and the call returns `LOAD_CANCELLED` with no pixels and no error text.
- Failure: `libjpeg could not decode the image: <library message>`, or
  `libjpeg could not read the header: ...` when the header itself fails
  (`the JPEG header is not readable`). A scan that ends early yields no frame: the
  reason is libjpeg's own (`Application transferred too few scanlines` for a file
  cut inside the scan data), and `libjpeg stopped at row R of H` is the fallback
  when the library says nothing.
- Once frame 0 has been transferred, a further `first` destroys the decompressor,
  rewinds the stream (a re-windable handle only) and reads the header again, so the
  same file decodes to the same pixels every time. Every failure path closes the
  decompressor too, so a retry - even on a file whose scan data is unreadable -
  starts from the top of the file rather than tripping the library's state check.

## `dec_gif.c` - GIF

GIF frames are decoded from the adopted handle on demand onto a `width x height`
canvas, so an animated file never holds more than the canvas plus the frame being
delivered.

- `open` reads no pixels. It takes the magic (`GIF87a` or `GIF89a`), the logical
  screen, and the global colour table when the packed flag says one exists
  (`2 << (packed & 7)` entries). A re-windable handle then gets a header-only walk of
  the block chain, recording one entry per image descriptor: file offset, x/y/w/h,
  delay, dispose, transparent index, local palette size, interlace flag - `frames` is
  the number of descriptors found and `can_seek` is true. A handle that cannot be
  re-wound stops at the first image descriptor: `frames` is 0, `can_seek` is false,
  and the descriptor, its delay/dispose/transparent values and its palette are held in
  the context. A Graphic Control Extension applies to the descriptor that follows it;
  a `NETSCAPE2.0` extension sets `loops` (0 = forever), which stays 1 without it.
  A missing trailer, a zero-sized frame, a frame without any colour table, a minimum
  LZW code size above 12, or a block byte that is neither an extension nor an image
  are errors.
- A frame is composited by `first` (rewind, paint frame 0), `next` (continue) or
  `seek`. `seek` walks forward when the index is at or after the cursor; when it is
  behind and the frame covers the whole screen with opaque pixels and dispose is not
  "restore", the frame is read on its own - nothing painted earlier survives -
  otherwise the stream rewinds and paints up to the index. For a non-re-windable handle `first`
  decodes the frame at the cursor and `next` decodes the following descriptor; `seek`
  answers `LOAD_ERROR` with `the frames of a GIF without a re-windable handle cannot
  be addressed by index`. The disposal of the frame already delivered is applied
  before the next one is painted: 2 clears that frame's rect, 3 restores the canvas
  snapshot taken before it was painted. The frame then paints over the canvas, so a
  delivered frame shows exactly what it drew.
- LZW runs at `min code size + 1` bits with a 4096-entry dictionary, reading
  sub-blocks until the terminator. A clear code resets the dictionary, an
  end-of-information code ends the frame, and a code equal to the next free entry
  expands to the previous chain plus its own first byte. Code 0 is an ordinary
  palette index: the stream ends at the sub-block terminator, not at a code. Pixels
  are looked up in the frame's own palette when it carries one, otherwise the global
  one; an index beyond the table clamps to the last entry. An interlaced frame walks
  its rows in pass order 0,4,2,6,1,3,5,7. A transparent index writes nothing and
  leaves the canvas beneath it. Once a frame's pixels are complete its remaining
  sub-blocks are consumed, so a sequential cursor lands on the next block marker.
- `gif_deliver` copies the canvas to the caller and sets `has_alpha` from the
  delivered pixels; frame 0 is handed over with `loader_hand_over_frame`, so a
  streaming caller keeps the loop buffer and a caching caller takes it.
- Cancellation is checked at every byte and every sub-block read: `open`, `first`,
  `next` and `seek` all return `LOAD_CANCELLED` with no error text as soon as the
  predicate is true.
- Failure messages name the part that broke: `the screen descriptor is truncated`,
  `the GIF declares a 0x5 screen`, `the GIF frame has no color table`,
  `frame N has no image descriptor`, `the frame data ends after P of Q pixels
  (LZW code size N)`, `the media stream is closed`.

## `dec_ico.c` - icons

An icon is a directory of images: a 6-byte header (`00 00`, type, count), 16 bytes
per record (width, height, colour count, planes, byte length, file offset), then
one image per record. Every record is a frame; a directory size of 0 is 256.

- `open` reads the header and the records only. It accepts type 1 and rejects
  anything else (`the icon header type is %d; only icons (type 1) are read`), a
  count of 0, a record whose offset or length is not positive, and a directory
  the file cannot supply in full. `frames` is the record count, `loops` is 1,
  `can_seek` is the handle's seekability, and `width`/`height` are the largest
  record's size.
- Each entry is read whole into a scratch buffer: a seekable handle is positioned
  at the record's offset, a sequential one skips forward from the point already
  read and fails on a record behind it. The buffer starts with either a PNG
  signature or a bare 40-byte `BITMAPINFOHEADER`; anything else is an error.
- A PNG entry goes through libpng's simplified reader as `PNG_FORMAT_BGRA`.
- A BMP entry is uncompressed only (`BICompression != 0` is an error) and 4, 8,
  16, 24 or 32 bits per pixel. Its header height is the pixel rows, or twice them
  when a 1-bit AND mask follows the pixels; any other height is an error. Rows are
  bottom-up unless the height is negative. Indexed entries use the palette
  (`biClrUsed`, clamped to `1 << bpp`). A 32-bit entry's alpha is its fourth
  channel; every other entry takes alpha from the mask (a set mask bit is
  transparent) or is opaque without one.
- Every frame reports `FRAME_DELAY_FOREVER` as its delay, so playback never
  advances on its own (`doc/anim.md`). `next` past the last record is `LOAD_END`;
  an out-of-range `seek` index is `LOAD_ERROR`.
- `first` re-decodes record 0 unless the context already holds it, then hands it
  over with `loader_hand_over_frame`, so a streaming caller keeps the loop copy
  and a caching caller takes the buffer.
- Cancellation is checked before each 4096-byte read of an entry.

## `dec_svg.c` - SVG (nanosvg)

`open` reads the file in 4096-byte chunks - the cancel predicate is consulted
before each, and a file that will not fit in memory is an error - releases the
handle (the parse consumes the whole file, so no later entry point reads it) and
hands the text to `nsvgParse`. The parsed shape tree is the only thing the context
keeps; an svg never has a bitmap. `width`/`height` are the `<svg>` element's own
size, or the viewBox's when it carries no width or height; `frames = 1`,
`loops = 1`, `can_seek` is the handle's. Parse failures are reported through
`nsvgParseError()`, nanosvg's own message buffer: a file whose XML ends inside a
tag gives `unterminated tag "<rect ..."`, one whose root has no width, height or
viewBox gives `the svg element has no width, height or viewBox`; an empty file
gives `the svg file is empty` and a file whose text will not fit in memory gives
`the svg file is too large to hold in memory`.

`raster` is the pixel path. The request is a destination size `dst_w, dst_h` plus
the vector region it shows: raster pixel `(x, y)` carries vector point
`(sub_x + x/zoom, sub_y + y/zoom)`, so the region is translated to the
rasterizer's origin before it is drawn. nanosvg's fixed point counts 1024ths of a
device pixel in an `int`, so the scale is bounded by `SVG_RASTERIZER_RANGE
(1<<20) / extent` - the same bound the view model caps a vector's zoom at, which
keeps the raster and the media rect in step. The destination `Image` is refilled
with `image_reuse`, rasterized as RGBA (the rasterizer clears the buffer itself)
and swapped to BGRA. A rasterizer is created and destroyed per call, so nothing
resident grows with the zoom.

`test_svg_raster_alloc_count()` counts the pixel buffers the rasters have allocated;
`test_svg_last_raster_size()` reports the last request's destination size.

## `dec_txt.c` - text

The text handler has no context: its entry point is `text`, not `open`/`first`/`close`.
`dec_txt_read(src, out, cancel, cookie)` reads the stream in 4096-byte chunks -
checking the cancel predicate after each - and produces a `TextDoc`: UTF-8 bytes
and their count. NUL bytes are part of the text, so the count bounds it.

| step | what happens |
|---|---|
| encoding | a BOM decides: `00 00 FE FF` UTF-32 BE, `FF FE 00 00` UTF-32 LE, `EF BB BF` UTF-8, `FF FE` UTF-16 LE, `FE FF` UTF-16 BE |
| no BOM | every byte of a phase being zero says UTF-32 (three of four) or UTF-16 (every second one); the whole file is UTF-8 only when every byte sequence decodes as UTF-8, otherwise the whole file is read as CP1252 |
| conversion | code points are decoded and re-encoded by hand: UTF-16 pairs surrogates, UTF-32 rejects values above `0x10FFFF` and lone surrogates, CP1252 maps `0x80-0x9F` through a table (`0xA0-0xFF` are Latin-1, the five undefined entries keep their own value). A sequence its encoding cannot express becomes U+FFFD |
| line endings | CR and CRLF become LF; a leading U+FEFF is dropped |

`test_textview_text(tv)` reads the pane's document back as a `TextDoc`.

## Embedded previews

`load` takes a `ThumbnailSinkFn` (`doc/loader.md`). A decoder that finds an
embedded image hands it to the sink as a finished `Image` **before** the main
decode starts - the sink takes ownership of the buffer, and the loader turns it
into a stage the UI paints while the full media is still arriving. A decoder with
no preview simply never calls the sink; the sink is NULL when the caller has no
use for one.

| format | where the preview comes from |
|---|---|
| JPEG | the APP1 `Exif` marker, saved with `jpeg_save_markers(JPEG_APP0 + 1, 65535)` before the header is read; the TIFF inside it is walked (little- or big-endian, magic 42) through IFD0, its `ExifIFD` (tag `0x8769`) and the next-IFD pointer, looking for a sub-IFD whose `Compression` is 6 with `StripOffsets` and `StripByteCounts` present - that strip is a complete JPEG and is decoded from memory |
| PSD | Photoshop's flattened preview plane, located at `open` time (`preview_at`, `preview_planes`); its channel blocks are read as raw bytes and assembled into BGRA, with alpha only when a fourth plane exists |
| everything else | none |

A preview decode that is cancelled returns no preview and leaves the request's
error text empty; a file whose EXIF carries no JPEG strip is not an error, the
media just has no preview. The preview's own dimensions are its own - a 32x32
EXIF thumbnail of a 2000x2000 picture arrives as a 32x32 stage.

## Error reporting

A decoder never shows anything itself: it puts the technical message in the
thread's last-error slot (`util_set_error`), and `media.c` copies it into its own
error slot with `error_set()` (`error_get()` reads it, `error_clear()` releases it),
where the composite renders it (see `doc/media.md`). A cancelled call sets no
message at all, so an abandoned load leaves the previous item's text untouched.

## Tests

T4.1 bmp · T4.2 jpg (flat 8x8 blocks, tolerance 1 per channel) · T4.3 png ·
T4.4 tga · T4.5 ppm · T4.6 pgm (gray -> R=G=B) · T4.7 grayscale PNG ·
T4.8 alpha preserved · T4.9 16-bit PNG rounds rather than truncates ·
T4.10 uncompressed 3-plane PSD · T4.11 corrupt file (libpng "Read Error", libjpeg
"Application transferred too few scanlines", stb "unknown image type") · T4.12 1x1
and 8000x2000 · T4.14 still formats decode with no DLL loaded. Interface-level checks
on these decoders: T4.16 geometry from the header alone (a header-only PPM opens and
then fails to decode) · T4.17/T4.18 frame-0 transfer versus retention, including a
JPEG whose re-decode is byte-identical and one whose re-decode fails after the file
is cut short · T4.20 the cancel predicate stops each decoder mid-decode with no error
text · T4.25 a grayscale JPEG becomes a gray triple · T4.26 a CMYK JPEG's primaries
carry its key · T4.27 a JPEG that failed to decode is retried from the top · T4.28
the predicate is also consulted while the JPEG header is being read. Preview
checks: T5.1 an EXIF JPEG thumbnail is handed over while the 2000x2000 picture is
still decoding · T5.9 a PSD's flattened preview plane arrives before its pixels
are decoded · T5.10 an abandoned request publishes no stage. Fixture shapes:
`doc/media-fixtures.md`. GIF: T8.20 header geometry, frame count and loop count ·
T8.21 frame order and delays · T8.22 `first` rewinds and replays identically ·
T8.23/T8.24 `seek` by index, out of range is an error · T8.25–T8.27 partial frames
and disposal 2/3 · T8.28 a transparent index paints nothing · T8.29 interlaced pass
order · T8.30 a frame palette overriding the global one · T8.31 a GIF87a frame with
no delay · T8.32 truncated files fail to open with the reason · T8.33 frame data
short of its pixels · T8.34 a zero-sized frame · T8.35 the predicate stops `open`,
`first`, `next` and `seek` · T8.36/T8.37 frame-0 ownership while streaming · T8.38 a
frame with no colour table. APNG:
T8.40 geometry, frame and loop count · T8.41 frame order, delays, `LOAD_END` leaves
the frame untouched · T8.42/T8.43 still PNGs, interlaced ones included, decode
complete with one frame · T8.44 partial frames composite onto the canvas, walking
equals seeking · T8.45 dispose `background` clears · T8.46 dispose `previous`
restores · T8.47 blend `over` composites alpha · T8.48 blend `source` punches an
alpha hole · T8.49 interlaced APNG frames · T8.50 a hidden first frame · T8.51
`first` rewinds and replays identically · T8.52 `seek` out of range is an error ·
T8.53 a malformed fcTL fails its frame · T8.54 a truncated file fails mid-walk ·
T8.55 the predicate stops `open`, `first`, `next` and `seek`, and a fresh attempt
succeeds · T8.56/T8.57 live buffers while streaming and while caching · T8.58 a
single-frame `acTL` with a disposal op needs no canvas. Icons: T8.60–T8.62
directory geometry, entry order and forever delays, per-entry sizes · T8.63/T8.64
32-bit alpha channels and AND masks · T8.65 PNG entries · T8.66 a size of 0 as 256 ·
T8.67/T8.68 `seek` by entry and `first` rewinding · T8.70/T8.71 malformed headers
and broken entries · T8.72–T8.74 cancellation and pixel-buffer residency ·
T8.75–T8.77 the absent play state. SVG: T9.1 every raster
pixel at zoom 1 matches the fixture's shapes (interior exact, exterior alpha 0) ·
T9.2 rect and circle boundaries land at exactly 4x their zoom-1 raster columns and
rows, a `sub_x`-shifted raster starts at the right vector point, and re-rasterizing
into the same buffer holds only the new region · T9.5 an unterminated tag fails
`open` with nanosvg's message.
