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
`image_alloc()` allocates a zeroed RGBA buffer, `image_px()` reads one pixel,
`image_is_valid()` is true only for a non-empty buffer, `image_byte_count()` is
`w*h*4`. There is no maximum size: everything is sized from the decoded dimensions.
The struct carries pixels only - no channel count, no error string. The reason a
decode failed belongs to whoever owns the media item.

## `dec_stb.c` - bmp, jpg, tga, psd, ppm, pgm

One `open`/`load_frame`/`close` trio serves all six handlers, because stb picks
the format from the bytes rather than from the name.

- `open` widens the path and opens it with `_wfopen`, keeping the `FILE*` in the
  context; no file bytes are read yet. It also remembers the format the probe
  routed the file to.
- `load_frame` rewinds to the start of that handle and decodes with
  `stbi_load_from_file(file, ..., 4)`: stb streams from the handle, so peak memory
  is the decoded image only. stb converts every source to 8 bits per channel; its
  channel out-parameter reports the channel count of the *file*, never the
  requested one.
- Failure: `util_set_error("stb could not decode \"%s\" (%s): %s", path, format,
  stbi_failure_reason())` - the library's reason is always in the message. A
  decoded size of 0 is a failure too. An unopenable file gives
  `could not open "%s": %s` with `strerror(errno)`.
- `close` closes the handle and frees the context.

## `dec_png.c` - PNG (libpng)

libpng is linked into the exe; it is the only decoder that produces the PNG
variants the app must handle. Transforms, in the order they matter:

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
into the final RGBA buffer - no scratch copy.

libpng signals errors by `longjmp`. `png_set_error_fn` captures the library's
message into a heap string through the error pointer, and the guarded block enters
with `setjmp(png_jmpbuf(png))` - the buffer libpng owns. The captured message
becomes the error text; buffers are released on the single cleanup path.

## Error reporting

A decoder never shows anything itself: it puts the technical message in the
thread's last-error slot (`util_set_error`), and `media.c` copies it into its own
error slot with `error_set()` (`error_get()` reads it, `error_clear()` releases it),
where the composite renders it (see `doc/media.md`).

## Tests

T4.1 bmp · T4.2 jpg (flat 8x8 blocks, tolerance 1 per channel) · T4.3 png ·
T4.4 tga · T4.5 ppm · T4.6 pgm (gray -> R=G=B) · T4.7 grayscale PNG ·
T4.8 alpha preserved · T4.9 16-bit PNG rounds rather than truncates ·
T4.10 uncompressed 3-plane PSD · T4.11 corrupt file (libpng "Read Error", stb
"unknown image type") · T4.12 1x1 and 8000x2000 · T4.14 still formats decode with
no DLL loaded. Fixture shapes: `doc/media-fixtures.md`.
