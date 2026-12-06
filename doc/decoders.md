# Still-image decoders (`src/app/image.c`, `dec_stb.c`, `dec_png.c`)

Every decoder ends in the same shape, so nothing downstream knows or cares which
format the pixels came from.

## The decoded image

```c
typedef struct Image {
    int            w, h;
    int            channels;          /* always 4: RGBA */
    unsigned char* rgba;              /* w*h*4 bytes, or NULL */
    char*          source_error;      /* the library's own message, or NULL */
};
```

`image_set()` adopts a decoder's heap buffer (ownership moves to the `Image`; on
failure the buffer is freed and the image stays empty). `image_alloc()` allocates
a zeroed RGBA buffer, `image_px()` reads one pixel, `image_note_error()` stores a
message, `image_byte_count()` is `w*h*4`. There is no maximum size: everything is
sized from the decoded dimensions.

## `dec_stb.c` - bmp, jpg, tga, psd, ppm, pgm

One `open`/`load_frame`/`close` trio serves all six handlers, because stb picks
the format from the bytes rather than from the name.

- `open` reads the whole file into a heap buffer and remembers the format the
  probe routed the file to.
- `load_frame` decodes from that buffer with `stbi_load_from_memory(..., 4)`, so
  the file is read once even when open and load are separate calls. stb converts
  every source to 8 bits per channel.
- Failure: `util_set_error("stb could not decode \"%s\" (%s): %s", path, format,
  stbi_failure_reason())` - the library's reason is always in the message. A
  decoded size of 0 is a failure too.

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
thread's last-error slot (`util_set_error`), and `media.c` copies it into the
media item's own error slot, where the composite renders it (see `doc/media.md`).

## Tests

T4.1 bmp · T4.2 jpg (flat 8x8 blocks, tolerance 1 per channel) · T4.3 png ·
T4.4 tga · T4.5 ppm · T4.6 pgm (gray -> R=G=B) · T4.7 grayscale PNG ·
T4.8 alpha preserved · T4.9 16-bit PNG rounds rather than truncates ·
T4.10 uncompressed 3-plane PSD · T4.11 corrupt file (libpng "Read Error", stb
"unknown image type") · T4.12 1x1 and 8000x2000 · T4.14 still formats decode with
no DLL loaded. Fixture shapes: `doc/media-fixtures.md`.
