# Decoders (`src/app/image.c`, plus `src/app/decoder/dec_*.c`)

Every decoder ends in the same shape, so nothing downstream cares which format the
pixels came from.

## The byte source (`src/app/stream.c`)

A media file is opened exactly once: the type probe opens it, and `source_open`
moves that handle — and the probe's head buffer — into a `ByteSource` (both probe
fields become NULL) and rewinds it to byte 0 for disk files. The head bytes the
probe read (64, or up to 2048 when the raw rule pre-read them) sit in front of
the stream, so a handle that cannot be re-wound (pipe, character device) still
reads from the beginning in one pass. `source_open` checks `GetFileType` once and stores
it in `ByteSource.seekable`; `source_seek`, `source_pos` and `LoaderInfo.can_seek`
follow from it. `source_read`/`source_skip`/`source_seek`/`source_pos` are the only
ways a decoder touches the file; the decoder's `close` closes the handle. All
assert their source.

Decoders report faults without the file name; the caller prefixes the basename:
`failed to read "<basename>": <decoder message>`.

## The decoded image

```c
typedef enum alpha_state { ALPHA_UNKNOWN, ALPHA_NO, ALPHA_YES } alpha_state;

typedef struct Image {
    int            w, h;
    unsigned char* bgra;              /* [0..w * h * 4] [owned] the pixels; NULL when empty */
    alpha_state    _alpha;            /* private: read with image_has_alpha() */
} Image;
```

`image_set()` adopts a decoder's heap buffer (exactly `w*h*4 bytes`; formats with
fewer channels are expanded first). Ownership moves to the `Image`; on failure the
buffer is freed and the image stays empty. Pixels are BGRA (the GDI DIB order) and
`image_has_alpha()` — some pixel with alpha < 255 — lets an opaque run skip the
media-background blend; a state of `ALPHA_UNKNOWN` is scanned once, on the first
read, and cached in the image. `set`/`alloc`/`reuse` take the state as an argument,
so a decoder that knows the answer passes it on; `image_set_alpha()` records it for
pixels written elsewhere. `pixels_to_bgra()` swaps R and B in place.
`image_alloc()` gives an empty image a zeroed buffer; `image_reuse()` refills an
owned image, keeping the buffer when the dimensions are unchanged; `image_copy()`
duplicates pixels into the caller's buffer, releasing what it held (an empty source
empties the destination); `image_take()` moves pixels from one image to another and
leaves the source empty. Every false return from `set`, `alloc`, `reuse` or `copy`
already names the reason in the thread's last-error slot: callers do not set one.
`test_image_px()` reads one pixel, `image_is_valid()` means a non-empty buffer,
`image_byte_count()` is `w*h*4`.

No maximum size — everything is sized from the decoded dimensions. The struct holds
pixels only: no channel count, no error string; the reason a decode failed belongs
to the media item. `image_init(im, app)` records the app the image belongs to;
`test_image_live_buffers()`/`test_image_live_bytes()` count the BGRA buffers that
app's images currently hold (every `image_alloc`/`image_set` increments, every
`image_clear`/`image_fini` decrements).

## `dec_stb.c` — bmp, tga, psd, ppm, pgm

One `open`/`load`/`first`/`close` set serves all five handlers; stb picks the
format from the bytes, not the name.

- `open` adopts the probe's `ByteSource` (no path, no second `fopen`), reads only
  the header via `stbi_info2_from_callbacks`, and reports `width`, `height`,
  `frames = 1`, `loops = 1`, `can_seek`. For a PSD it also records where the
  flattened preview plane begins (0 when there is none — not an error).
- `load` decodes frame 0: a re-windable handle is positioned with `stb_goto`, a
  non-windable one is already at byte 0 and read straight through. Decoding runs
  through `stbi_load_from_callbacks` on the same handle, so peak memory is the
  decoded image. Only PSD carries an embedded preview, handed to the sink before
  the main planes are read. stb converts everything to 8 bits per channel; its
  channel out-parameter reports the file's channel count, not the requested one.
- `first` delivers frame 0 via `loader_hand_over_frame` (buffer moved on the last
  call, copied while the caller streams), `index = 0`, `delay_ms = 0`.
- Cancellation: the read callback fetches at most `STB_READ_BLOCK` (4096) bytes and
  consults the predicate before each block. The decoder checks its own cancellation
  flag before stb's error, so a cancelled decode yields `LOAD_CANCELLED` with no
  pixels and no error text.
- Failure: `stb could not decode the image: <reason>`, `stb could not read the
  header: <reason>`, or `stb decoded the image as WxH`.
- `close` frees frame 0 (already empty if transferred), closes the handle and frees
  the context; it is also the cleanup path when `open` fails.

## `dec_png.c` — PNG and APNG (libpng)

libpng (`src\external\libpng`, built by `src\external\libpng\build.bat`, which
builds zlib in `src\external\zlib` when `src\external\zlib\lib\zlib-<d|r>.lib` is
missing) is linked into the exe and is the only route to PNG variants. The release
variant also compiles libpng's SSE2 filter kernels (`src\src\intel\`, enabled by
`PNG_INTEL_SSE`). `open` adopts
the `ByteSource`, reads the header (`png_read_info`), and reports geometry plus
`frames`/`loops` from `acTL` and `can_seek`. The read structure restarts from the
same handle per frame.

Transforms, in order:

| source | transform | result |
|---|---|---|
| palette | `png_set_palette_to_rgb` | RGB |
| gray < 8 bit | `png_set_expand_gray_1_2_4_to_8` | 8-bit gray |
| `tRNS` | `png_set_tRNS_to_alpha` | real alpha |
| 16-bit | `png_set_scale_16` | 8-bit, **rounded** (`(V*255+32895)>>16`) |
| any gray | `png_set_gray_to_rgb` | R=G=B |
| no alpha | `png_set_add_alpha(0xFF, PNG_FILLER_AFTER)` | opaque RGB+alpha |
| interlaced | `png_set_interlace_handling` | top-down rows, pass by pass |
| any | `png_set_bgr` | BGRA |

Afterwards a row is exactly 4 bytes per pixel, so libpng writes straight into the
destination buffer (canvas for a full-canvas frame, the scratch image otherwise)
with no temporary copy.

### APNG frames

- A still (no `acTL`, or an `acTL` with one frame) has no canvas: frame 0 decodes
  into `frame0`, `next` answers `LOAD_END`, `seek(0)` re-decodes the same pixels.
- A hidden first frame (`acTL` whose leading IDAT has no fcTL) is painted as
  background and never delivered: `frames` counts visible frames only.
- An animated file composites onto a full-size canvas. `png_paint` walks to the
  frame with `png_read_frame_head`, reads its fcTL rectangle, delay, dispose and
  blend op, and decodes its rows — directly into the canvas when the frame covers
  it wholly with blend `source`, otherwise into a scratch buffer painted into the
  canvas. A frame owns its rectangle only once its rows are complete.
- `blend source` writes pixels over the canvas, alpha included. `blend over`
  composites: `out_a = a + b*(255-a)/255`, per channel
  `(src*a + dst*b*(255-a)/255 + out_a/2) / out_a`, all zero when `out_a` is 0.
- Dispose applies before the next frame is painted: `none` leaves the pixels,
  `background` clears the frame's rectangle, `previous` restores the canvas
  snapshot taken under that rectangle beforehand. A delivered frame shows exactly
  what it drew.
- `delay_ms` is the fcTL delay rounded to whole ms
  (`(delay_num*1000 + delay_den/2) / delay_den`, 0 when `delay_den` is 0).
- The stream is sequential: `next` continues from the last frame read; `seek`
  continues forward while the read structure is open and the canvas holds a frame,
  otherwise rewinds (fresh structure, stream at 0, canvas zeroed) and replays up to
  the index. `first` rewinds and replays frame 0. A non-windable handle has no
  `first` rewind and no `seek`: `the frames of a PNG without a re-windable handle
  cannot be addressed by index`. An index outside `0..frames-1` fails with
  `frame N is outside the M frames`.
- An invalid fcTL (zero size, rectangle outside the image, unknown dispose/blend)
  fails while that frame is read: `open` succeeds, `next`/`seek` fail with libpng's
  message. Interlaced files are read in seven passes per frame.
- Frame 0 is kept whole for a streaming loop and handed over with
  `loader_hand_over_frame`. A frame that covers the whole canvas with source
  blending and comes from a color type without alpha is recorded `ALPHA_NO`;
  otherwise the state is `ALPHA_UNKNOWN`, settled by the first read.

libpng errors come through `longjmp`: `png_set_error_fn` captures the message into
a heap string and every guarded block enters with `setjmp(png_jmpbuf(png))`. The
message becomes the error text (`libpng could not read the header: ...`,
`libpng could not decode frame N: ...`). `png_release` is the single cleanup path
(structure, info, handle, frame 0, canvas, scratch frame, row table, disposal
snapshot, context). Zero dimensions from the header is a failure: `libpng read the
image as WxH`.

The read function is the unit of work: each chunk and each 32-row block consults the
cancel predicate. A cancelled read raises `the PNG load was cancelled`, which is
swallowed — the context records the cancellation and no error text reaches the
caller. A short read is reported as libpng's `Read Error`.

## `dec_webp.c` — WebP (libwebp)

libwebp is linked into the exe and is the only route to `webp`. `build.bat` links
`src\external\libwebp\lib\libwebp-d.lib` or `libwebp-r.lib`, building it with
`src\external\libwebp\build.bat` (plus `--release` for the release build) when it
is missing; that static library holds the
decoder, the demuxer and the x86-64 dsp units. `open` adopts the
`ByteSource` and reads the file whole into one buffer in `WEBP_READ_BLOCK` (4096)
byte chunks; `WebPGetFeatures` and `WebPAnimDecoderNew` (`MODE_BGRA`,
`use_threads = 0`) give the canvas size, the frame count and the loop count.
`can_seek` is true: the frames are addressed from the held bitstream, not from the
file.

- Every delivered frame is the whole canvas. libwebp's animation decoder composites
  the ANMF frames onto it itself: blend "over" composites, blend "no-blend" writes the
  frame pixels straight, disposal 0 leaves the frame on the canvas and 1 clears its
  rectangle. A frame that does not fit the canvas is a bitstream error.
- `delay_ms` is the difference between two consecutive decoder timestamps, which is
  the frame's own ANMF duration.
- Frame 0 is kept whole for a streaming loop and handed over with
  `loader_hand_over_frame`; `next` past the last frame is `LOAD_END`. The walk only
  moves forward, so `seek` to an index at or behind the cursor resets the decoder
  (`WebPAnimDecoderReset`) and runs up to the index. An index outside `0..frames-1`
  fails with `frame N is outside the M frames`.
- A still whose bitstream carries no alpha is recorded `ALPHA_NO`; anything else is
  `ALPHA_UNKNOWN`, settled by the first read.
- Cancellation is checked before the file is read, before each read block, before
  `first`, before `next` and before every frame of a `seek` walk: `LOAD_CANCELLED`
  with no error text.
- Failures: `libwebp could not read the WebP header: the bitstream is truncated /
  malformed / ...`, `libwebp could not decode the WebP bitstream`, `libwebp read the
  WebP image as WxH with N frames`, `the WebP file is empty`, `the WebP file is too
  large to hold in memory`.

## `dec_jpeg.c` — JPEG (libjpeg)

libjpeg (libjpeg-turbo static build) is the only route to `jpg`. Its error manager
has no jump buffer of its own, so the context embeds a `jpeg_error_mgr` as the first
member of a larger struct whose `error_exit` formats the message into a heap string
and `longjmp`s into that struct's `jmp_buf`; `emit_message` returns 1, so warnings
never reach stderr. Every guarded block enters with `setjmp`; the same jump path
destroys the decompressor, frees scratch rows and empties frame 0.

- `open` adopts the `ByteSource`, installs the cancel predicate, reads the header
  with `jpeg_read_header`, and reports `width`/`height` from the SOF marker,
  `frames = 1`, `loops = 1`, `can_seek`. Zero dimensions fail; a predicate turning
  true during the header yields `LOAD_CANCELLED` with no error text.
- The library reads through a source manager with a 4096-byte window over the
  handle, so a decode never holds the whole file; the skip callback moves the file
  position when a marker exceeds the window.
- `jpeg_start_decompress` keeps the library's output color space: 1 channel for
  grayscale, 3 for RGB/YCbCr, 4 for CMYK. `widen_row` makes four bytes per pixel —
  grayscale repeats its sample, CMYK multiplies each primary by the key sample
  (Adobe CMYK stores ink inverted: 0 is full ink). Rows arrive in blocks of 32 and
  are written straight into frame 0.
- Cancellation: `fill_input_buffer` returns FALSE and the row loop breaks. The
  context records it and returns `LOAD_CANCELLED` with no pixels or error text.
- Failure: `libjpeg could not decode the image: <message>`, `libjpeg could not read
  the header: ...` (`the JPEG header is not readable`). A scan ending early gives
  libjpeg's own reason (`Application transferred too few scanlines` for a file cut
  inside the scan data), or `libjpeg stopped at row R of H` when the library says
  nothing.
- After frame 0 is transferred, a further `first` destroys the decompressor,
  rewinds (re-windable handle only) and re-reads the header, so the same file
  decodes identically every time. Every failure path closes the decompressor, so a
  retry starts from the top of the file rather than tripping the library's state
  check.

## `dec_gif.c` — GIF

Frames are decoded from the adopted handle on demand onto a `width x height`
canvas, so an animated file never holds more than the canvas plus the frame being
delivered.

- `open` reads no pixels: magic (`GIF87a`/`GIF89a`), logical screen, and the global
  colour table when the packed flag says one exists (`2 << (packed & 7)` entries).
  A re-windable handle gets a header-only walk of the block chain, recording one
  entry per image descriptor: offset, x/y/w/h, delay, dispose, transparent index,
  local palette size, interlace flag — `frames` is the descriptor count, `can_seek`
  is true. A non-windable handle stops at the first descriptor: `frames` is 0,
  `can_seek` false, and that descriptor's data is held in the context. A Graphic
  Control Extension applies to the descriptor that follows it; `NETSCAPE2.0` sets
  `loops` (0 = forever), otherwise 1. Errors: missing trailer, zero-sized frame,
  frame with no colour table, LZW min code size above 12, a block byte that is
  neither extension nor image.
- Frames are composited by `first` (rewind, paint frame 0), `next` (continue) or
  `seek`. `seek` walks forward when the index is at or after the cursor; when it is
  behind and the frame covers the whole screen opaquely with dispose not "restore",
  it is read alone (nothing painted earlier survives); otherwise the stream rewinds
  and paints up to the index. For a non-windable handle `first` decodes the frame at
  the cursor and `next` the following descriptor; `seek` answers `LOAD_ERROR` with
  `the frames of a GIF without a re-windable handle cannot be addressed by index`.
  The disposal of the delivered frame is applied before the next is painted: 2
  clears its rect, 3 restores the canvas snapshot taken before it.
- LZW runs at `min code size + 1` bits with a 4096-entry dictionary, reading
  sub-blocks until the terminator. Clear code resets the dictionary;
  end-of-information ends the frame; a code equal to the next free entry expands to
  the previous chain plus its own first byte. Code 0 is an ordinary palette index —
  the stream ends at the sub-block terminator, not at a code. Pixels use the frame's
  own palette if it has one, else the global; an index beyond the table clamps to the
  last entry. Interlaced frames walk rows in pass order 0,4,2,6,1,3,5,7. A
  transparent index writes nothing. Once a frame's pixels are complete its remaining
  sub-blocks are consumed, so a sequential cursor lands on the next block marker.
- `gif_deliver` copies the canvas to the caller; frame 0 is handed over with
  `loader_hand_over_frame`. The canvas is recorded `ALPHA_YES` when it is cleared
  or rewound, `ALPHA_NO` when a whole frame of opaque pixels covers it, and
  `ALPHA_UNKNOWN` after a partial blend or a snapshot restore.
- Cancellation is checked at every byte and sub-block read: `open`, `first`, `next`
  and `seek` return `LOAD_CANCELLED` with no error text.
- Failures name the part that broke: `the screen descriptor is truncated`, `the GIF
  declares a 0x5 screen`, `the GIF frame has no color table`, `frame N has no image
  descriptor`, `the frame data ends after P of Q pixels (LZW code size N)`, `the
  media stream is closed`.

## `dec_ico.c` — icons and cursors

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

## `dec_ani.c` — animated cursors

An `.ani` is a RIFF container: `RIFF`, size, `ACON`, then fourcc+size chunks.
`open` walks the chunks and keeps only what playback needs.

- `anih` must be 36 bytes (`the animation header is %lld bytes; it is 36`) with
  `cbSizeof == 36`, `cFrames` and `cSteps` in 1..65536, and the flags bit
  `AF_ICON` set (`the animation header does not mark its frames as icons`).
  `jifRate` gives every step the same delay.
- The frames live in a top-level `LIST` chunk whose type is `fram`; each
  sub-chunk is `icon` and holds one complete cursor directory
  (`the frame chunk is '%c%c%c%c'; every frame is an icon`). Optional `rate` and
  `seq ` tables override the delay and the frame order; unknown chunks are
  skipped. `frames` = steps, `loops` = 0, `can_seek` = the handle's,
  `width`/`height` = the largest directory entry across all frames. A frame list
  whose count does not match the header is an error at open
  (`the frame list holds %d frames; the header declares %d`).
- Step `i` shows frame `seq[i]` when a table exists, else `i`; its delay is
  `rate[i]` when present, else `jifRate`. Jiffies become milliseconds through
  `(jiffies * 1000 + 30) / 60`. A `seq` entry naming a frame the file does not
  have, or a `rate` table shorter than the step count, fails at open.
- Decoded frames are kept in a heap array of `cFrames` images, so a step that
  revisits a frame does not re-read it. Each frame is delivered at the size of
  its own largest directory entry. `seek` past the last step is `LOAD_ERROR`
  (`step %d is out of range: the animation has %d steps`); `next` past it is
  `LOAD_END`. Cancellation is checked before each 4096-byte read.

## `dec_svg.c` — SVG (nanosvg)

`open` reads the file in 4096-byte chunks (cancel predicate before each; a file
that won't fit in memory is an error), releases the handle — the parse consumes the
whole file — and hands the text to `nsvgParse`. The shape tree is the only thing the
context keeps; an svg never has a bitmap. `width`/`height` are the `<svg>` element's
size, or the viewBox's when it carries neither; `frames = 1`, `loops = 1`,
`can_seek` from the handle. Parse failures come from `nsvgParseError()`: an XML
ending inside a tag gives `unterminated tag "<rect ..."`, a root without width,
height or viewBox gives `the svg element has no width, height or viewBox`; an empty
file gives `the svg file is empty`, an oversized one `the svg file is too large to
hold in memory`.

`raster` is the pixel path: given a destination size `dst_w, dst_h` and the vector
region it shows, raster pixel `(x, y)` carries vector point `(sub_x + x/zoom,
sub_y + y/zoom)`, so the region is translated to the rasterizer's origin first.
nanosvg's fixed point counts 1024ths of a device pixel in an `int`, so the scale is
bounded by `SVG_RASTERIZER_RANGE (1<<20) / extent` — the same bound the view model
caps a vector's zoom at, keeping raster and media rect in step. The destination
`Image` is refilled with `image_reuse`, rasterized as RGBA (the rasterizer clears the
buffer itself) and swapped to BGRA, so a paint at the same size keeps the buffer it
had. The rasterizer is created and destroyed per call, so nothing resident grows with
the zoom.

## `dec_txt.c` — text

The text handler has no context: its entry point is `text`, not
`open`/`first`/`close`. `dec_txt_read(src, out, cancel, cookie)` reads the stream in
4096-byte chunks (cancel checked after each) and produces a `TextDoc`: UTF-8 bytes
and their count. NUL bytes are part of the text, so the count bounds it.

| step | what happens |
|---|---|
| encoding | a BOM decides: `00 00 FE FF` UTF-32 BE, `FF FE 00 00` UTF-32 LE, `EF BB BF` UTF-8, `FF FE` UTF-16 LE, `FE FF` UTF-16 BE |
| no BOM | all bytes of a phase being zero means UTF-32 (three of four) or UTF-16 (every second); otherwise the file is UTF-8 if every sequence decodes as UTF-8, else CP1252 |
| conversion | code points decoded and re-encoded by hand: UTF-16 pairs surrogates, UTF-32 rejects values above `0x10FFFF` and lone surrogates, CP1252 maps `0x80-0x9F` through a table (`0xA0-0xFF` are Latin-1, the five undefined entries keep their own value). An unrepresentable sequence becomes U+FFFD |
| line endings | CR and CRLF become LF; a leading U+FEFF is dropped |

`test_textview_text(tv)` reads the pane's document back as a `TextDoc`.

## `dec_raw.c` — camera raw (LibRaw)

Any file LibRaw identifies (`FMT_RAW`) goes through `libraw_init` →
`libraw_open_buffer` → `libraw_unpack` → `libraw_dcraw_process` →
`libraw_dcraw_make_mem_image`, the C API of the statically linked
`src\external\libraw\lib\libraw-d.lib` / `libraw-r.lib` (`LIBRAW_NODLL` is defined before
`libraw.h` so the symbols are not `dllimport`-decorated).

| step | what happens |
|---|---|
| open | the stream is read whole into memory in 4096-byte blocks (LibRaw seeks inside it); `libraw_open_buffer` identifies the format, `libraw_get_iwidth`/`get_iheight` give the geometry, `frames`/`loops` are 1 and `can_seek` is false |
| load | `libraw_unpack_thumb` + `libraw_dcraw_make_mem_thumb`; a `LIBRAW_IMAGE_BITMAP` preview of 8 bits and 1 or 3 channels is converted and handed to the sink. No preview, or a JPEG one, is not an error |
| first | `libraw_unpack` once per context, `libraw_dcraw_process`, `libraw_dcraw_make_mem_image`, RGB → BGRA with alpha 255, then `loader_hand_over_frame` |
| close | `libraw_close`, the source handle, the buffered bytes |

Cancellation is wired to LibRaw's progress handler (`libraw_set_progress_handler`):
`raw_progress_cb` asks the loader's cancel predicate and returns non-zero to stop.
Every call that can be cut short - `open_buffer`, `unpack`, `unpack_thumb`,
`dcraw_process`, `make_mem_image`/`make_mem_thumb` - is preceded by `raw_hook` and
maps `LIBRAW_CANCELLED_BY_CALLBACK` to `LOAD_CANCELLED`. Failures report
`libraw_strerror(code)` plus the code.

## `dec_pcx.c` — PCX and DCX

The file is read whole into memory in `PCX_READ_BLOCK` (4096) byte chunks, so every
page is reachable by offset: `can_seek` is true, `width`/`height` are the largest page
in the file, `frames` is the page count and `loops` is 1.

| part | contents |
|---|---|
| header | 128 bytes: `0A`, version 0..5, compression (must be 1), bits per plane (1, 2, 4, 8), min x/y then max x/y, dpi, 16 RGB triples, plane count 1..4, bytes per plane of a scanline, palette mode |
| scanlines | top-down rows; within a row the planes sit one after the other, each `stride` bytes wide; sub-8-bit pixels are packed most significant bit first and the row is padded to a whole byte |
| palette | for an 8-bit indexed page, `0C` followed by 768 RGB triples after the scanline data |
| RLE | a byte with its top two bits set is a run of `b & 0x3F` copies of the byte that follows; every other byte is literal. A run is clamped to the bytes the row still needs |

A plain file holds its pages back to back: the next page begins where the previous
page's data (or palette) ends, and a page whose header does not parse ends the walk.
A file whose first four bytes are `B1 68 DE 3A` is a **DCX**: one little-endian 4-byte
offset per page, ended by `00 00 00 00`, each offset pointing at a complete page header.
The extension never decides how many pages there are.

- `planes * bits <= 8` is an indexed page: the planes of one pixel stack into a single
  index (plane 0 in the low bits), and the index selects the page's own 256-colour
  table when it has one, otherwise the 16 triples in its header. An index past the
  table clamps to the last entry.
- `planes * bits > 8` is true colour: planes 0, 1, 2 are R, G, B; a fourth plane is
  alpha, recorded `ALPHA_YES` when any pixel carries alpha < 255.
- Every frame reports `FRAME_DELAY_FOREVER`, so playback never advances on its own.
  `next` past the last page is `LOAD_END` and leaves the frame info untouched; an
  out-of-range `seek` is `LOAD_ERROR` (`page N is out of range: the PCX has M pages`).
- Cancellation is checked before the file is read, before each read block, before
  `first`/`next`/`seek` and before every scanline of a page.
- Failures: `page N of the PCX starts with %02x; the header byte is 0A`, `... is
  version V; 0 to 5 are read`, `... encodes its pixels with method M; only
  run-length encoding (1) is read`, `... has B bits per plane; 1, 2, 4 and 8 are read`,
  `... has P color planes; 1 to 4 are read`, `... ends at (x,y) before starting at
  (x,y)`, `... declares S bytes per plane of a scanline; N pixels at B bits need K`,
  `page N of the PCX ends after P of its Q scanline bytes`, `the DCX index points at
  offset O, past the end of the file`, `the DCX index lists no page`, `the PCX holds
  no page: its header is shorter than 128 bytes`, `the PCX file is empty`,
  `the PCX file is too large to hold in memory`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` frees the pages, the buffered file and the handle.

## `dec_tiff.c` — TIFF and BigTIFF (libtiff)

libtiff (`src/external/libtiff`, statically linked) does the parsing; the decoder
only feeds it the probe's handle and converts the raster it returns.

`TIFFClientOpen` is given read/seek/size callbacks over the `ByteSource`: reads go
to `source_read`, seeks to `source_seek` (`SEEK_END` resolved through `_fstat`),
writes are refused, and mapping is NULL (no mmap). The cancel predicate is checked
before `open`, inside every libtiff read and seek, and before each raster row; a
cancelled read returns 0 bytes, so libtiff fails and the call reports
`LOAD_CANCELLED`.

- `open` counts the directories with `TIFFNumberOfDirectories` and takes each one's
  declared `ImageWidth`/`ImageLength`: `frames` is the directory count, `width`/
  `height` the largest of them, `loops` 1, `can_seek` the source's seekability.
- A page is decoded with `TIFFReadRGBAImageOriented(..., ORIENTATION_TOPLEFT, 1)`
  into a 32-bit raster, then converted in place to BGRA. Strips, tiles, both byte
  orders, classic and BigTIFF, palette, gray, bilevel, RGB and extra-sample alpha
  are libtiff's job; whatever it can read becomes 8-bit BGRA. The compiled codecs
  are CCITT G3/G4, JPEG, old JPEG, LZW, PackBits, ThunderScan, NeXT RLE, LogLuv,
  Zip, PixarLog, WebP, JBIG, LZMA, Zstd and LERC (libtiff's WebP unit decodes
  through libwebp; its encoder entry points are stubs, since the libwebp library is
  decode-only, the JBIG unit decodes through libjbig, the LZMA unit through liblzma,
  the Zstd unit through libzstd (built with `ZSTD_LEGACY_SUPPORT`=1, so pre-1.0 Zstd
  frames decode too) and the LERC unit through liblerc, built by
  src\external\liblerc\build.bat.)
- Alpha: libtiff turns unassociated alpha into associated (pre-multiplied) samples
  while reading, so the stored pixels are already premultiplied. The frame is
  `ALPHA_YES` when any pixel's alpha is below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; `next` past the last directory is
  `LOAD_END` and leaves the frame info untouched; an out-of-range `seek` is
  `LOAD_ERROR` (`TIFF page N is out of range: the file has M`).
- libtiff's error handler is replaced per context and its last message kept, giving
  `libtiff could not read the TIFF header: ...`, `libtiff could not read page N of
  the TIFF: ...`, `libtiff could not decode the TIFF page: ...`. Warnings are
  swallowed.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the TIFF handle, the source and the frame.
- Sub-decoder: any `TIFF*` call in `open` that fails, and a failing page decode in
  `first` of a single-directory file, rewind the `ByteSource` and open
  `dec_raw_open` on it. When that succeeds, `tif` is closed and every later
  `first`/`next`/`seek` goes through the libraw context: `frames`/`width`/`height`
  come from libraw, `next` is `LOAD_END`, `seek` of page 0 is a libraw `first`.
  The stream is owned by libraw from that point on.
- When libraw cannot read the file either, the error slot is restored to the
  libtiff message that triggered the attempt, and the attempt is not repeated:
  further calls report that message again (`open` then returns `LOAD_ERROR`).

## `dec_jbig.c` — JBIG (libjbig)

libjbig (JBIG-KIT 1.6, `src\external\libjbig`, statically linked by
`src\external\libjbig\build.bat`) does the whole decode; the decoder only feeds it
bytes and copies the planes it returns. `_LIB` is defined before `jbig.h` in every
file that includes it, keeping the prototypes plain.

| part | contents |
|---|---|
| BIH | 20 bytes: DL, D (resolution layers), planes, reserved, xd, yd, L0, MX, MY, SDE order, options |
| SDE | marker segments (`FF` + `SDNORM`/`SDRST`/`ATMOVE`/`NEWLEN`/`ABORT`/`COMMENT`) carrying the arithmetic-coded scan data |
| planes | bit plane 0 is the most significant bit; `line_bytes = (width + 7) / 8`, packed most significant bit first |

- `open` reads the file in `JBIG_READ_BLOCK` (4096) byte chunks into
  `jbg_dec_in` until it returns `JBG_EOK` or `JBG_EOK_INTR`, then reports
  `width`/`height` from `jbg_dec_getwidth`/`getheight`, `frames = 1`, `loops = 1`,
  `can_seek` from the handle.
- The bit planes are stacked into one gray level: plane 0 is the most significant
  bit. A bi-level picture's set bit is ink, so `1` becomes black and `0` white; a
  multi-plane one carries the pixel value, scaled to 0..255 by
  `v * 255 / ((1 << planes) - 1)`. The frame is recorded `ALPHA_NO`. More than
  `JBIG_MAX_PLANES` (8) planes is a failure.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before each read block and before every raster row.
- Failures: `the JBIG file is empty`, `libjbig could not decode the JBIG image:
  <jbg_strerror(JBG_EN)>`, `libjbig read the JBIG image with N bit planes; up to 8
  are decoded`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` frees the decoder state, the handle, the frame and the context.

## `dec_lerc.c` — Lerc (liblerc)

liblerc (Lerc 4.3.1, `src\external\liblerc`, statically linked by
`src\external\liblerc\build.bat`) does the whole decode; `LERC_STATIC` is defined
before `Lerc_c_api.h` in every file that includes it, keeping the prototypes plain.

| part | contents |
|---|---|
| key | `Lerc2 ` for a Lerc 2.x blob, `CntZImage ` for a Lerc 1.0 blob, at offset 0 |
| header | version, data type, values per pixel, columns, rows, bands, valid pixels, blob size, mask count |
| data | the pixel values, band by band, row by row, compressed per micro block |

- `open` reads the whole file in `LERC_READ_BLOCK` (4096) byte chunks, then
  `lerc_getBlobInfo` gives the dimensions and mask count and `lerc_decode` fills
  the value array; it reports `width`/`height`, `frames = 1`, `loops = 1`,
  `can_seek` from the handle.
- 1, 3 or 4 values per pixel are decoded; any other count is a failure. Band 0
  comes first, and inside a pixel the depth values are adjacent.
- A signed/unsigned 8-bit sample becomes its byte as-is; every wider data type is
  scaled from the decoded values' own minimum/maximum per component to 0..255.
- One value is gray, three are r/g/b with alpha 255, four make the fourth the alpha.
- A pixel its mask marks invalid is `0,0,0,0`; the frame is `ALPHA_YES` when any
  alpha is below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before each read block and before every raster row.
- Failures: `the Lerc file is empty`, `the Lerc file is too large to decode`,
  `the Lerc file is too large to hold in memory`, `liblerc could not read the Lerc
  blob header: <lerc_status>`, `liblerc could not decode the Lerc blob:
  <lerc_status>`, `liblerc read the Lerc image as WxH`, `liblerc read the Lerc
  image with N values per pixel; 1, 3 and 4 are decoded`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## `dec_j2k.c` — JPEG 2000 (libopenjpeg)

libopenjpeg (OpenJPEG 2.5.4, `src\external\libopenjpeg`, statically linked by
`src\external\libopenjpeg\build.bat`) does the whole decode; `OPJ_STATIC` is
defined before `openjpeg.h` in every file that includes it.

| part | contents |
|---|---|
| codestream | starts with the SOC marker `FF 4F`; the image size is the CSIZ box's reference-grid area (`x1 - x0`, `y1 - y0`) |
| container | the JP2 signature box `jP  ` + `0D 0A 87 0A`, then boxes; the codestream is the body of the first `jp2c` box. A box whose size field is 1 carries its real size in the 8 bytes after the type |
| components | one per band; `prec`/`sgnd` describe the sample, `dx`/`dy` the sampling grid |

- `open` locates the codestream - offset 0 for a bare one, the byte after the
  header of the first `jp2c` box for a container - and builds an
  `opj_stream_t` over the handle with `J2K_READ_BLOCK` (4096) byte reads, a skip
  function and, for a re-windable handle, a seek function. The read callback
  returns `-1` at the end of the stream. It reports `width`/`height`,
  `frames = 1`, `loops = 1`, `can_seek` from the handle.
- 1 component is gray (r=g=b), 3 are r/g/b, 4 make the fourth the alpha; any
  other count is a failure. A signed sample is biased by `1 << (prec - 1)`, and
  a precision above 8 is scaled to 0..255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the header read, before the decode and before
  every raster row; the read callback ends the stream when it fires.
- Failures: `the JPEG 2000 file carries no codestream`,
  `libopenjpeg could not read the JPEG 2000 header: <message>`,
  `libopenjpeg could not decode the image: <message>`,
  `libopenjpeg read the JPEG 2000 image as WxH`,
  `libopenjpeg decoded N components; 1, 3 and 4 are read`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## `dec_jxl.c` — JPEG XL (libjxl)

libjxl (JPEG XL 0.13.0, `src\external\libjxl`, statically linked by
`src\external\libjxl\build.bat`) does the whole decode. The codestream is fed to
the decoder in `JXL_READ_BLOCK` (4096) byte chunks from the `ByteSource`, so the
file never sits in memory whole; `JxlDecoderReleaseInput` keeps the unconsumed
tail of the block for the next turn.

| part | contents |
|---|---|
| codestream | starts with `FF 0A`; `JXL_DEC_BASIC_INFO` gives `xsize`/`ysize`, `alpha_bits`, `have_animation` and the animation's `tps_numerator`/`tps_denominator`/`num_loops` |
| container | the signature box `00 00 00 0C 'J' 'X' 'L' ' ' 0D 0A 87 0A`, then an `ftyp` box and the `jxlc`/`jxlp` boxes whose bodies are the codestream |
| frames | `JXL_DEC_FRAME` reports the frame header (`duration`), `JXL_DEC_FULL_IMAGE` the composited frame |

- `open` subscribes to basic info, frames, full images and the preview, reads the
  basic info and reports `width`/`height`, `frames = 1` for a still and `0` while
  an animation is being walked, `loops` from the animation header (0 = forever),
  and `can_seek` from the handle.
- Each frame is delivered as 8-bit RGBA, converted to BGRA by `pixels_to_bgra`.
  A codestream with `alpha_bits == 0` is recorded `ALPHA_NO`; anything else is
  `ALPHA_UNKNOWN`, settled by the first read.
- `delay_ms` is `duration * 1000 * tps_denominator / tps_numerator`; a frame with
  duration 0 is held `FRAME_DELAY_FOREVER`. A still is one frame and is held
  forever; `next` on it is `LOAD_END`.
- Frame 0 is kept in the context for looping and handed over with
  `loader_hand_over_frame`. `streaming` is off for a one-pass (non-seekable)
  handle and off when `opts.stream_frames` is off. `seek` to an index at or
  behind the cursor restarts the walk (`JxlDecoderDestroy` + `source_seek(0)`) and
  runs up to that index; an index outside the frame count fails with
  `frame N is outside the M frames`, and a one-pass handle fails with
  `the frames of a JPEG XL animation read from a one-pass stream cannot be
  addressed by index`.
- The preview frame a codestream carries (`have_preview`, `preview.xsize/ysize`)
  is decoded by `load` into a local `Image` handed to the thumbnail sink, which
  owns it afterwards; the context keeps no copy of it. A codestream with no
  preview hands over nothing.
- Cancellation is checked before every decoder turn and before every frame of a
  `seek` walk: `LOAD_CANCELLED` with no error text.
- Failures: `libjxl could not read the JPEG XL codestream: <libjxl message>`,
  `libjxl could not read the JPEG XL basic info`,
  `libjxl read the JPEG XL image as WxH`, `the JPEG XL codestream is truncated`,
  `libjxl produced no JPEG XL frame`, `libjxl ran out of frames before frame N`.
  Every libjxl call that can fail is preceded by `JxlClearDebugMessage()`; the
  message libjxl kept in its per-thread message slot (`JxlLastDebugMessage()`) is
  appended to the text when there is one. Its `<file>:<line>: ` prefix is kept,
  reduced to the basename of the libjxl unit.

## `dec_ff.c` — farbfeld (`.ff`)

A farbfeld picture is raw pixels: 8 bytes of magic `farbfeld`, the width and the
height as big-endian 32-bit unsigned integers, then `w*h` big-endian 16-bit RGBA
samples, row-major.

| part | contents |
|---|---|
| header | `farbfeld` + two big-endian 32-bit dimensions; 16 bytes |
| pixels | 8 bytes per pixel: R, G, B, A, each big-endian 16-bit |

- `open` reads the header and reports `width`, `height`, `frames = 1`,
  `loops = 1`, `can_seek` from the handle, then decodes the whole picture.
- A sample becomes `sample / 257`, so `65535` is `255`. The rows are read one at
  a time into a row buffer, so the file never sits in memory whole; the alpha
  state is `ALPHA_YES` as soon as a row carries a sample below 255.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the header read and before every row.
- Failures: `the farbfeld header is shorter than 16 bytes`,
  `the farbfeld magic "farbfeld" is missing`,
  `farbfeld read the image as WxH` (a zero or oversized dimension),
  `the farbfeld file ends after N of its M rows`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` closes the handle, frees the frame and the context.

## `dec_jxr.c` — JPEG XR (`.jxr`, `.hdp`, `.wdp`)

The HD Photo container is read through a `struct WMPStream` built on the decoder's
`ByteSource` (`src\external\libjxr`, built by `src\external\libjxr\build.bat`), so
the file is never held whole in memory; libjxr's format converter brings the
samples to 8-bit gray, RGB or RGBA and the reader turns those into BGRA.

| part | contents |
|---|---|
| header | `II`, the compression marker `BC` with the version byte, the PFD offset and the PFD entries |
| pixels | the tile data, in the pixel format the PFD names |

- `open` streams the container in 4096-byte blocks, decodes it and reports
  `width`, `height`, `frames = 1`, `loops = 1`, `can_seek` from the handle.
- The stream's `Read` reports `WMP_errFileIO` when the source runs out, so a cut
  container fails inside libjxr rather than silently decoding a short picture;
  `EOS` answers from that same flag; `Write` refuses with
  `WMP_errInvalidArgument`; `Close` only clears the pointer, the object is freed
  by the reader.
- The target pixel format is `32bppRGBA` when the picture carries alpha,
  `8bppGray` when it is `Y_ONLY`, `24bppRGB` otherwise. `PKFormatConverter` does
  the sample-depth work (48bppRGB, 16bppGray, BlackWhite, 32bppRGB101010, half
  and fixed-point formats); when it refuses a format, the reader copies the
  samples itself and scales 16-bit samples by 257. A picture whose converted
  depth is not 1 or 2 bytes per component is refused.
- CMYK, YUV 4:2:0, YUV 4:2:2 and N-component tiles are decoded as RGB by setting
  `guidPixFormat` and `wmiI` before the converter runs; a planar alpha band is
  requested with `wmiSCP.uAlphaMode = 2` when the pixel format has the alpha bit.
- Every frame reports `FRAME_DELAY_FOREVER`; there is no `next` and no `seek`.
- Cancellation is checked before the container read and on every stream read; a
  cancelled read returns `WMP_errFileIO` and the decode stops with
  `LOAD_CANCELLED`.
- Failures name the libjxr call and its error code: `libjxr could not create a
  JPEG XR decoder: <libjxr message> (code N)`, `libjxr could not read the JPEG XR
  container: ...`, `libjxr could not read the size of the JPEG XR picture: ...`,
  `libjxr read the JPEG XR picture as WxH`, `the JPEG XR picture is WxH, too large
  to decode`, `libjxr could not read the pixel format of the JPEG XR picture: ...`,
  `libjxr has no RGB pixel format for a JPEG XR picture ...`, `libjxr cannot
  convert a JPEG XR picture of <format> to <format> ...`, `libjxr decoded the JPEG
  XR picture as <n>-component <color> in <depth> samples (N bits per pixel), which
  the viewer cannot display`, `libjxr could not decode the JPEG XR picture: ...`.
- Frame 0 is kept in the context and handed over with `loader_hand_over_frame`;
  `close` releases the decoder, the converter, the stream object, the buffers,
  the handle and the context.

## `dec_avif.c` — AVIF (`.avif`, `.avifs`)

libavif (`src\external\libavif`, built by `src\external\libavif\build.bat`, which
also builds the AV1 decoder libdav1d in `src\external\libdav1d`) reads the ISOBMFF
container and the AV1 payload of its items. The file is read whole into memory in
4096-byte blocks, so any frame of a sequence can be addressed by index; the frames
are decoded one at a time on demand. `avifImageYUVToRGB` converts every frame to
8-bit BGRA, including the alpha plane, so 10- and 12-bit samples are scaled down.

| part | contents |
|---|---|
| container | the boxes libavif parses: `ftyp` brand, `meta`/`ihdr` with the item list, the `aviC`/`aopc` colour configuration |
| items | one AV1 colour stream, plus a second single-plane AV1 stream when the picture carries alpha |
| frames | `imageCount` items of the sequence, each with its own timing on the container's timescale |

- `open` parses the container and reports `width`, `height`, `frames`, `loops`,
  `can_seek = true`. `imageDimensionLimit` and `imageCountLimit` are set to 0 (no
  limit); libavif's own pixel-count cap stays. `maxThreads = 1`.
- `repetitionCount` counts the repeats after the first pass, so `loops` is
  `repetitionCount + 1`; `AVIF_REPETITION_COUNT_INFINITE` becomes 0 (forever),
  `AVIF_REPETITION_COUNT_UNKNOWN` becomes 1. A still has `frames = 1` and `loops = 1`.
- `first` decodes frame 0, keeps it in the context and hands it over with
  `loader_hand_over_frame`; `next` returns `LOAD_END` for a still and after the last
  frame of a sequence. `seek` decodes any index; an index outside the sequence is a
  `LOAD_ERROR`.
- `delay_ms` comes from `avifDecoderNthImageTiming`: the frame duration rounded to
  the nearest millisecond, never zero; a still reports `FRAME_DELAY_FOREVER`.
- Alpha is reported by scanning the raster of the delivered frame for a sample below
  255 (`image_set_alpha`), so an alpha plane that is entirely opaque is `ALPHA_NO`.
- Cancellation is checked before the container read, on every read block and before
  each frame decode; a cancelled decode returns `LOAD_CANCELLED`.
- Failures name the libavif call and its result: `libavif could not read the AVIF
  container: <libavif message> (<reason>, code N)`, `libavif could not decode AVIF
  frame N: ...`, `libavif could not convert AVIF frame N to BGRA: ...`,
  `libavif decoded AVIF frame N with no pixels`, `the AVIF file is empty`,
  `the AVIF file is too large to hold in memory`, `AVIF frame N is outside the M
  frames of the sequence`.
- `close` destroys the decoder, closes the handle, releases the held frame 0, the
  container bytes and the context.

## `dec_wbmp.c` — WBMP (`.wbmp`)

A WBMP (the WAP wireless bitmap) is monochrome: the type field `0`, an extended
header of septets, the width and the height as septets, then
`ceil(width/8) * height` bitmap bytes - 1 bit per pixel, MSB first, each row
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

## `dec_rast.c` — Sun Raster (`.ras`, `.sun`, `.sunras`, `.im1`, `.im8`, `.im24`, `.im32`)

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
- A 32-bit pixel is the colour first - red, green, blue for type 3, blue, green, red
  for every other type - followed by a byte that carries no colour. Pictures written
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

## `dec_sgi.c` — Silicon Graphics Image (`.sgi`, `.rgb`, `.rgba`, `.bw`, `.int`, `.inta`)

A 512-byte header followed by the pixel data of one picture. Every multi-byte value -
header fields, samples, run-length tokens - is big endian.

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

## `dec_dds.c` — DirectDraw Surface (`.dds`)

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
  `c0 <= c1` index 3 is transparent and index 2 the midpoint. BC2 alpha is the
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

## Embedded previews

`load` takes a `ThumbnailSinkFn` (`doc/loader.md`). A decoder that finds an embedded
image hands it to the sink as a finished `Image` **before** the main decode starts;
the sink takes ownership and the loader turns it into a stage the UI paints while the
full media is still arriving. Decoders without a preview never call it; the sink is
NULL when the caller has no use for one.

| format | preview source |
|---|---|
| JPEG | the APP1 `Exif` marker, saved with `jpeg_save_markers(JPEG_APP0 + 1, 65535)` before the header; the TIFF inside is walked (little/big-endian, magic 42) through IFD0, its `ExifIFD` (tag `0x8769`) and next-IFD pointers, looking for a sub-IFD with `Compression` 6 and `StripOffsets`/`StripByteCounts` — that strip is a complete JPEG, decoded from memory |
| PSD | Photoshop's flattened preview plane, located at `open` (`preview_at`, `preview_planes`); channel blocks read as raw bytes and assembled into BGRA, alpha only when a fourth plane exists |
| DNG | the IFD1 preview, decoded by LibRaw as an 8-bit bitmap |
| JPEG XL | the codestream's preview frame, emitted before the display frames (`JXL_DEC_PREVIEW_IMAGE`) |
| other | none |

A cancelled preview decode returns nothing and leaves the error text empty; EXIF with
no JPEG strip is not an error. The preview keeps its own dimensions (a 32x32 EXIF
thumbnail of a 1200x900 picture arrives as a 32x32 stage).

## Error reporting

A decoder never shows anything itself: it puts the technical message in the thread's
last-error slot (`util_set_error`), and `media.c` copies it into its own error slot
with `error_set()` (`error_get()` reads it, `error_clear()` releases it), where the
composite renders it (`doc/media.md`). A cancelled call sets no message, so an
abandoned load leaves the previous item's text untouched.

## Tests

Per-decoder tests: T4.x (still formats, alpha, 16-bit rounding, errors, lifecycle,
cancellation, frame-0 ownership), T5.1/T5.9/T5.10 (previews), T8.20–T8.38 (GIF),
T8.40–T8.58 (APNG), T19.1–T19.13 (WebP), T8.60–T8.78 (icons), T9.1–T9.5 (SVG),
T17.1–T17.25 (cursors and animated cursors), T20.1–T20.9 (camera raw), T21.1–T21.17
(PCX and DCX), T22.1–T22.21 (TIFF), T23.1–T23.13 (JBIG), T24.1-T24.16 (Lerc), T25.1–T25.16 (JPEG 2000),
T26.1–T26.18 (JPEG XL), T27.1–T27.14 (farbfeld), T28.1–T28.19 (JPEG XR), T29.1–T29.19
(AVIF), T30.1–T30.15 (WBMP), T31.1–T31.22 (Sun Raster), T32.1–T32.22 (SGI), T33.1–T33.18 (DDS). Fixture shapes:
`doc/media-fixtures.md`; full catalogue: `doc/selftest.md`.
