# Still-image decoders (`src/app/image.c`, `dec_stb.c`, `dec_png.c`)

Every decoder ends in the same shape, so nothing downstream knows or cares which
format the pixels came from.

## The decoded image

```c
typedef struct Image {
    int            w, h;
    unsigned char* rgba;              /* w*h*4 bytes, or NULL */
};
```

`image_set()` adopts a decoder's heap buffer - it must be exactly `w*h*4` bytes,
so a format with fewer channels is expanded before the call. Ownership moves to the
`Image`; on failure the buffer is freed and the image stays empty.
`image_alloc()` gives an empty image a fresh zeroed RGBA buffer. A caller that
refills an image it already owns - a raster paint, a streaming loop - uses
`image_reuse()`, which sizes the image and keeps the buffer when the dimensions
are unchanged. `image_copy()` duplicates pixels into the caller's buffer,
releasing whatever it held,
`image_px()` reads one pixel, `image_is_valid()` is true only for a non-empty
buffer, `image_byte_count()` is `w*h*4`. There is no maximum size: everything is
sized from the decoded dimensions. The struct carries pixels only - no channel
count, no error string. The reason a decode failed belongs to whoever owns the
media item.

## `dec_stb.c` - bmp, jpg, tga, psd, ppm, pgm

One `open`/`load`/`first`/`close` set serves all six handlers, because stb picks
the format from the bytes rather than from the name.

- `open` widens the path and opens it with `_wfopen` (`file_open_read`), keeping the
  `FILE*` in the context; no file bytes are read yet. It also remembers the format
  the probe routed the file to. It reads the header only, through
  `stbi_info2_from_callbacks`, and reports `width`, `height`, `frames = 1`,
  `loops = 1` and `seekable = 1` from it.
- `load` decodes frame 0 (rewinding to the start of the handle with `fseek`) and
  never fires a sink: none of these formats carries an embedded preview that this
  decoder extracts. Decoding runs through `stbi_load_from_callbacks` on the same
  handle, so stb streams from it and peak memory is the decoded image only. stb
  converts every source to 8 bits per channel; its channel out-parameter reports the
  channel count of the *file*, never the requested one.
- `first` delivers that frame through `loader_hand_over_frame`, so the buffer moves
  to the caller on the last call and is copied while the caller streams. It reports
  `index = 0`, `delay_ms = 0`.
- Cancellation: the read callback returns 0 as soon as the predicate is true, so
  stb stops at its next 128-byte refill. A cancelled decode yields
  `LOAD_CANCELLED`, no pixels and no error text.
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
the geometry, plus `frames`/`loops` from `acTL` when the file is animated - the
frame loop is not wired yet, so the handler has no `next`. The same handle stays
open in the context, which is why `seekable` is 1. Transforms, in the order they
matter:

| source | transform | result |
|---|---|---|
| palette | `png_set_palette_to_rgb` | RGB |
| gray < 8 bit | `png_set_expand_gray_1_2_4_to_8` | 8-bit gray |
| `tRNS` present | `png_set_tRNS_to_alpha` | real alpha channel |
| 16-bit | `png_set_scale_16` | 8-bit, **rounded** (`(V*255+32895)>>16`, not the high byte) |
| any gray | `png_set_gray_to_rgb` | R=G=B |
| no alpha | `png_set_add_alpha(0xFF, PNG_FILLER_AFTER)` | opaque RGBA |
| interlaced | `png_set_interlace_handling` | one pass, top-down rows |

After the transforms a row is exactly 4 bytes per pixel, so libpng writes straight
into the final RGBA buffer - no scratch copy. `load`/`first` decode frame 0 into
that buffer and deliver it with `loader_hand_over_frame`; a row-pointer table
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
T4.10 uncompressed 3-plane PSD · T4.11 corrupt file (libpng "Read Error", stb
"unknown image type") · T4.12 1x1 and 8000x2000 · T4.14 still formats decode with
no DLL loaded. Interface-level checks on these two decoders: T4.16 geometry from
the header alone (a header-only PPM opens and then fails to decode) · T4.17/T4.18
frame-0 transfer versus retention · T4.20 the cancel predicate stops both decoders
mid-decode with no error text. Fixture shapes: `doc/media-fixtures.md`.
