# Still-image decoders (`src/app/image.c`, `dec_stb.c`, `dec_png.c`, `dec_jpeg.c`)

Every decoder ends in the same shape, so nothing downstream knows or cares which
format the pixels came from.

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
`image_px()` reads one pixel, `image_is_valid()` is true only for a non-empty
buffer, `image_byte_count()` is `w*h*4`. There is no maximum size: everything is
sized from the decoded dimensions. The struct carries pixels only - no channel
count, no error string. The reason a decode failed belongs to whoever owns the
media item.

## `dec_stb.c` - bmp, tga, psd, ppm, pgm

One `open`/`load`/`first`/`close` set serves all five handlers: stb picks the
format from the bytes, not from the name.

- `open` widens the path and opens it with `_wfopen` (`file_open_read`), keeping the
  `FILE*` in the context; no file bytes are read yet. It also remembers the format
  the probe routed the file to. It reads the header only, through
  `stbi_info2_from_callbacks`, and reports `width`, `height`, `frames = 1`,
  `loops = 1` from it. For a PSD it also records where the
  flattened preview plane begins, or 0 when the file has no readable preview - that
  is not an error, the media simply has none.
- `load` decodes frame 0 (rewinding to the start of the handle with `fseek`). Only
  PSD carries an embedded preview that this decoder extracts, and it is handed to
  the sink before the main planes are read (see "Embedded previews"). Decoding runs
  through `stbi_load_from_callbacks` on the same handle, so stb streams from it and
  peak memory is the decoded image only. stb converts every source to 8 bits per
  channel; its channel out-parameter reports the channel count of the *file*, never
  the requested one.
- `first` delivers that frame through `loader_hand_over_frame`, so the buffer moves
  to the caller on the last call and is copied while the caller streams. It reports
  `index = 0`, `delay_ms = 0`.
- Cancellation: the read callback fetches at most `STB_READ_BLOCK` (4096) bytes per
  call and consults the predicate before each block, so a decode stops at its next
  unit of work even when stb asks for a whole pixel array in one go. A short return
  makes stb report a bad file, but the decoder checks its own cancellation flag
  first: a cancelled decode yields `LOAD_CANCELLED`, no pixels and no error text.
- Failure: `util_set_error("stb could not decode \"%s\" (%s): %s", path, format,
  stbi_failure_reason())` - the library's reason is always in the message, and
  `stbi_info2_from_callbacks` failing on the header gives the same shape with
  "could not read the header". A decoded size of 0 is a failure too. An unopenable
  file gives `could not open "%s": %s` with `strerror(errno)`.
- `close` frees frame 0 (already empty when it was transferred), closes the handle
  and frees the context. `close` is also the single cleanup path when `open` fails.

## `dec_png.c` - PNG (libpng)

libpng is linked into the exe; it is the only decoder that produces the PNG
variants the app must handle. `open` reads the header (`png_read_info`) and reports
the geometry, plus `frames`/`loops` from `acTL` when the file is animated; the handler
has no `next`. The same handle stays open in the context. Transforms, in the order they
matter:

| source | transform | result |
|---|---|---|
| palette | `png_set_palette_to_rgb` | RGB |
| gray < 8 bit | `png_set_expand_gray_1_2_4_to_8` | 8-bit gray |
| `tRNS` present | `png_set_tRNS_to_alpha` | real alpha channel |
| 16-bit | `png_set_scale_16` | 8-bit, **rounded** (`(V*255+32895)>>16`, not the high byte) |
| any gray | `png_set_gray_to_rgb` | R=G=B |
| no alpha | `png_set_add_alpha(0xFF, PNG_FILLER_AFTER)` | opaque RGB+alpha |
| interlaced | `png_set_interlace_handling` | one pass, top-down rows |
| any | `png_set_bgr` | BGRA, the internal layout |

After the transforms a row is exactly 4 bytes per pixel, so libpng writes straight
into the final BGRA buffer - no scratch copy. `has_alpha` comes from the header's
colour type (or `tRNS`), not from a scan of the pixels. `load`/`first` decode frame 0
into that buffer and deliver it with `loader_hand_over_frame`; a row-pointer table
points directly into it. Once frame 0 has been transferred, the context has no
pixels left, so a further `first` rewinds the handle, builds a fresh read
structure and reads the header again.

libpng signals errors by `longjmp`. `png_set_error_fn` captures the library's
message into a heap string through the error pointer, and every guarded block
enters with `setjmp(png_jmpbuf(png))`. The captured message becomes the error text
(`libpng could not decode "<path>": <library message>`, or `libpng could not read
the header of "<path>": ...` when the header itself fails); `png_release` is the
single cleanup path for the structure, the info, the handle, frame 0 and the
context. A header that yields zero dimensions is a failure too, reported as
`libpng read "<path>" as WxH`.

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

- `open` opens the handle, installs the cancel predicate, reads the header with
  `jpeg_read_header` and reports `width`/`height` from the SOF marker, `frames = 1`,
  `loops = 1`. A header with zero dimensions is a failure, and a
  predicate that turns true while the header is still arriving yields
  `LOAD_CANCELLED` with no error text.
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
- Failure: `libjpeg could not decode "<path>": <library message>`, or
  `libjpeg could not read the header of "<path>": ...` when the header itself fails
  (`the JPEG header is not readable`). A scan that ends early yields no frame: the
  reason is libjpeg's own (`Application transferred too few scanlines` for a file
  cut inside the scan data), and `libjpeg stopped at row R of H` is the fallback
  when the library says nothing.
- Once frame 0 has been transferred, a further `first` destroys the decompressor,
  rewinds the handle and reads the header again, so the same file decodes to the
  same pixels every time. Every failure path closes the decompressor too, so a
  retry - even on a file whose scan data is unreadable - starts from the top of the
  file rather than tripping the library's state check.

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
`doc/media-fixtures.md`.
