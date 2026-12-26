# Decoders (`src/app/stream.c`, `src/app/image.c`, `src/app/decoder/dec_*.c`)

Every decoder ends in the same shape, so nothing downstream cares which format the
pixels came from. Each format has its own document below; the shared parts are here.

## The byte source (`src/app/stream.c`)

A media file is opened exactly once: the type probe opens it, and `source_open`
moves that handle — and the probe's head buffer — into a `ByteSource` (both probe
fields become NULL) and rewinds it to byte 0 for disk files. The head bytes the
probe read (64, or up to 2048 when the raw rule pre-read them) sit in front of
the stream, so a handle that cannot be re-wound (pipe, character device) still
reads from the beginning in one pass. `source_open` checks `GetFileType` once and stores
it in `ByteSource.seekable`; `source_seek`, `source_pos` and `LoaderInfo.can_seek`
follow from it. `source_read`/`source_skip`/`source_seek`/`source_pos` are the only
ways a decoder touches the file; `open` takes the source with `source_move`, which
copies it into the context and empties the caller's copy, and the decoder's `close`
closes the handle. All assert their source.

Decoders report faults without the file name; the caller prefixes the basename:
`failed to read "<basename>": <decoder message>`.

## The decoded image

```c
typedef enum alpha_state { ALPHA_UNKNOWN, ALPHA_NO, ALPHA_YES } alpha_state;

typedef struct Image {
    int         w, h;
    pixel_bgra* bgra;                 /* [0..w * h] [owned] the pixels; NULL when empty */
    alpha_state _alpha;               /* private: read with image_has_alpha() */
} Image;
```

`image_set()` adopts a decoder's heap buffer (exactly `w*h` `pixel_bgra` values;
formats with fewer channels are expanded first). Ownership moves to the `Image`; on
failure the buffer is freed and the image stays empty. Pixels are BGRA (the GDI DIB
order) and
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
`image_clear`/`image_fini` decrements). Each test has its own app (`test_app()` is
thread-local), so the counts of tests running in parallel never mix.

## Error reporting

A decoder never shows anything itself: it puts the technical message in the thread's
last-error slot (`util_set_error`), and `media.c` copies it into its own error slot
with `error_set()` (`error_get()` reads it, `error_clear()` releases it), where the
composite renders it (`doc/media.md`). A cancelled call sets no message, so an
abandoned load leaves the previous item's text untouched.

## Embedded previews

`load` takes a `ThumbnailSinkFn` (`doc/loader.md`). A decoder that finds an embedded
image hands it to the sink as a finished `Image` **before** the main decode starts;
the sink takes ownership and the loader turns it into a stage the UI paints while the
full media is still arriving. Decoders without a preview never call it; the sink is
NULL when the caller has no use for one. A cancelled preview decode returns nothing
and leaves the error text empty; an embedded preview that is absent is not an error.
The preview keeps its own dimensions (a 32x32 EXIF thumbnail of a 1200x900 picture
arrives as a 32x32 stage). Formats that carry one: JPEG (APP1 `Exif`), PSD, DNG,
JPEG XL, PDN (`<thumb png="...">` in the XML header).

## Documents

| Document | Decoder source | Formats |
|---|---|---|
| `psd.md` | `dec_psd.c`, `dec_psd_blend.c` | psd, psb |
| `stb.md` | `dec_stb.c` | bmp, tga, ppm, pgm |
| `jpeg.md` | `dec_jpeg.c` | jpg, jpeg, jpe, jif, jfif, jfi |
| `png.md` | `dec_png.c` | png, apng |
| `webp.md` | `dec_webp.c` | webp |
| `gif.md` | `dec_gif.c` | gif |
| `ico.md` | `dec_ico.c` | ico, cur |
| `ani.md` | `dec_ani.c` | ani |
| `svg.md` | `dec_svg.c` | svg |
| `txt.md` | `dec_txt.c` | txt, md |
| `raw.md` | `dec_raw.c` | camera raw (incl. DNG) |
| `pcx.md` | `dec_pcx.c` | pcx, pcc, dcx |
| `tiff.md` | `dec_tiff.c` | tif, tiff, BigTIFF |
| `jbig.md` | `dec_jbig.c` | jbg, jbig |
| `lerc.md` | `dec_lerc.c` | lerc1, lerc2 |
| `j2k.md` | `dec_j2k.c` | jp2, j2c, j2k, jpf, jpm |
| `jxl.md` | `dec_jxl.c` | jxl |
| `ff.md` | `dec_ff.c` | ff |
| `jxr.md` | `dec_jxr.c` | jxr, hdp, wdp |
| `avif.md` | `dec_avif.c` | avif, avifs |
| `wbmp.md` | `dec_wbmp.c` | wbmp |
| `rast.md` | `dec_rast.c` | ras, sun, sunras, im1, im8, im24, im32 |
| `sgi.md` | `dec_sgi.c` | sgi, rgb, rgba, bw, int, inta |
| `dds.md` | `dec_dds.c` | dds |
| `pdn.md` | `dec_pdn.c`, `dec_pdn_graph.c` | pdn |

Video containers are decoded by FFmpeg (`doc/video.md`, `doc/ffmpeg.md`).
