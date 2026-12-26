# Loader registry and decode interface (`src/app/loader.c`, `src/app/loader.h`)

One struct per handler, one opaque context per open file. The consumer drives the
decode step by step: a handler never spawns a thread, never blocks and never decodes
more than the caller asks for. Capability is *which entry points exist*, plus the bits
in `caps` for what no entry point can express.

## Lifecycle

```c
typedef LoadStatus (*LoaderOpenFn)(ByteSource* src, const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);

typedef enum LoadStatus { LOAD_OK, LOAD_ERROR, LOAD_CANCELLED, LOAD_END } LoadStatus;
```

| entry point | what it does |
|---|---|
| `open` | adopt the probe's stream, read the **header only**, fill `LoaderInfo` |
| `load` | decode frame 0, hand an embedded preview to the thumbnail sink |
| `first` | hand frame 0 to the caller, rewind the frame cursor |
| `next` | refill the caller's `Image` with the following frame |
| `seek` | read a frame by index |
| `raster` | produce one raster for a zoom/region (formats with no bitmap) |
| `text` | read the whole stream as one UTF-8 document (no context) |
| `close` | release everything the context owns, the handle included |

A media file is opened once: the type probe opens the handle (`doc/mediatype.md`),
`source_open` moves it into the `ByteSource` (`src/app/stream.c`), `open` adopts it with
`source_move` — leaving the caller's `ByteSource` empty — and `close` releases it. Handlers take no path and never re-open the file; the bytes the
probe read sit in `ByteSource.head`, so a handle that cannot be re-wound still starts
at byte 0.

Every entry point asserts the context it is handed — a handler is only ever driven
with a context its own `open` produced. `open` also asserts its source and out
arguments; a source with no handle behind it is reported as `LOAD_ERROR`.

`LOAD_OK` means the call produced what was asked. `LOAD_ERROR` means the file or
decoder failed, with the reason in the thread's last-error slot. `LOAD_CANCELLED`
means the predicate said stop: no error text, no pixels. `LOAD_END` comes only from
`next`: the stream is exhausted, `inout` is left exactly as it was and `FrameInfo` is
not written. Whether the sequence repeats is the caller's decision — `first` rewinds
the cursor, so looping needs no loader state. An out-of-range `seek` index is
`LOAD_ERROR`, never `LOAD_END`.

## Cancellation

Every entry point that can take time takes `bool (*CancelCheckFn)(void* cookie)`. The
state lives in the cookie; there are no globals. The predicate is consulted at each
unit of work — header read, chunk read, row block, frame — so an abandoned load
returns quickly and leaves nothing behind.

## Frame-0 ownership

```c
bool loader_hand_over_frame(Image* out, Image* frame0, bool last_call, bool streaming);
```

- `last_call` or `!streaming` (the caller caches every frame): frame 0's buffer moves
  into `out` and the context keeps nothing.
- otherwise the context retains frame 0 for the loop and `out` is refilled in place
  (`image_reuse`, so a same-size loop reuses one buffer).

Returns false only when the refill could not be allocated.

## What `open` reports before any pixel exists

```c
typedef struct LoaderInfo {
    int  width, height;         /* natural size, 0 while unknown */
    int  frames;                /* 1 for a still, 0 when the count is unknown*/
    int  loops;                 /* 0 = forever, 1 = once, N = N passes */
    bool can_seek;              /* the handle can be re-wound */
} LoaderInfo;

typedef struct LoaderOptions {
    Application* app;           /* the app the handler's Images belong to */
    bool stream_frames;         /* the config's "Stream animations" */
} LoaderOptions;
```

`can_seek` is false for a handle that refuses `source_seek` (a pipe, a
directory-change-notification stream): `first` decodes the frame at the cursor, `next`
continues it, `seek` answers `LOAD_ERROR`. `open` decides it, every entry point
respects it.

`FrameInfo { index, delay_ms, layers, layer_count }` describes a delivered frame.
`FRAME_DELAY_FOREVER` (`INT_MAX`) means playback of that media is permanently paused
(`doc/anim.md`). `layers` is the layer list of a layered picture:

```c
typedef struct LayerState { char* name; bool visible; bool file_visible; } LayerState;
```

The caller zeroes the struct. In: `layers`/`layer_count` are the visibility the caller
wants (NULL for none); the array belongs to the caller and a handler never writes into
it, and layers the request does not reach keep the visibility the file gives them.
`file_visible` is unread on the way in. Out: a handler with layers replaces them with
its own array - the layers it composited, in file order, names NULL when the file gives
none, `visible` the visibility it painted with and `file_visible` the one the file
itself gives - which the caller frees with `loader_layers_free(layers, count)`. A
handler without layers leaves both fields exactly as they arrived. A handler must accept
meaningless input (a count past the last layer, a negative count, NULL entries) and
always report sane output.
`RasterRequest` carries the zoom, the raster size to produce (`dst_w, dst_h`) and the
vector region it shows (`sub_x, sub_y`): raster pixel `(x, y)` samples
`(sub_x + x/zoom, sub_y + y/zoom)`.

## Handlers

| Handler | Kind | Formats | Entry points |
|---|---|---|---|
| `stb bmp` | image | bmp | open, load, first, close |
| `libjpeg` | image | jpg/jpeg/jpe/jif/jfif/jfi | open, load, first, close |
| `stb tga` | image | tga | open, load, first, close |
| `openpsd psd` | image | psd, psb | open, load, first, close |
| `stb ppm` | image | ppm | open, load, first, close |
| `stb pgm` | image | pgm | open, load, first, close |
| `libpng` | image | png (incl. apng) | open, load, first, next, seek, close |
| `libwebp` | image | webp (incl. animated) | open, first, next, seek, close |
| `gif` | image | gif | open, first, next, seek, close |
| `icon` | image | ico, cur | open, first, next, seek, close |
| `ani reader` | image | ani | open, first, next, seek, close |
| `nanosvg` | image | svg | open, raster, close |
| `scintilla text` | text | txt | text |
| `ffmpeg` | video | mp4/mov/m4v/3gp, mkv/webm, avi, flv, asf/wmv, mpeg, mpegts, ogv | none |
| `libraw` | image | raw (camera raw) | open, load, first, close |
| `pcx reader` | image | pcx, pcc, dcx | open, first, next, seek, close |
| `libtiff` | image | tif, tiff | open, first, next, seek, close |
| `libjbig` | image | jbg, jbig | open, first, close |
| `liblerc` | image | lerc1, lerc2 | open, first, close |
| `libopenjpeg` | image | jp2 (JP2/JPF/JPM/MJ2 containers and bare J2K codestreams) | open, first, close |
| `libjxl` | image | jxl (bare codestreams and JXL containers, incl. animations) | open, load, first, next, seek, close |
| `farbfeld reader` | image | ff | open, first, close |
| `libjxr` | image | jxr, hdp, wdp | open, first, close |
| `libavif` | image | avif, avifs (stills and image sequences) | open, first, next, seek, close |
| `wbmp reader` | image | wbmp | open, first, close |
| `sun raster reader` | image | ras, sun, sunras, im1, im8, im24, im32 | open, first, next, seek, close |
| `sgi reader` | image | sgi, rgb, rgba, bw, int, inta | open, first, close |
| `dds reader` | image | dds | open, first, close |

From that table: animated = `next != NULL` (`loader_is_animated`), index-addressable =
`seek != NULL`, rasterized per paint = `raster != NULL`, text = `text != NULL`
(`loader_is_text`), decodable = `text` or (`open && close && (first || raster)`)
(`loader_decoder_ready`). A handler with no decoder compiled in has all-NULL entry
points; the media engine reports "no decoder yet" and the composite draws the technical
message instead of pixels.

`Loader.caps` carries the capabilities no entry point shows. `LOADER_CAP_LAYERS` is set
for `openpsd psd`, `libjxl` and `pdn reader`: those handlers composite a layer list and
report one. Every other handler leaves the bit clear, so a picture it decodes is never
asked for remembered layer visibility (`doc/posstore.md`).

GIF, APNG, WebP, icons/cursors, animated cursors, PCX/DCX, JPEG XL and Sun Raster are the
animated decoders: `open`
already knows `frames` and `loops` (GIF from a header-only walk of the block chain,
APNG from `acTL`, WebP from the animation decoder's own info, icons and cursors from
the directory, animated cursors from the `anih` chunk, PCX from its page count, JPEG
XL from the animation header - where `frames` stays 0 while the frames are still being
walked),
`next` continues the cursor and
`seek` rewinds and composites up to an index. A raster-only handler (nanosvg) publishes geometry but no pixels and keeps its
context open for the paints that follow. File-based decoders keep the handle open in
the context so the frame cursor can be rewound.

There is no separate "streaming" flag: the config's **Stream animations** becomes
`LoaderOptions.stream_frames`, deciding whether the loader or the caller holds the
frames.

The text handler has no context: `dec_txt_read` takes the `ByteSource` and returns a
`TextDoc` — UTF-8 bytes and their count. Text can contain NUL bytes, so the count
bounds the document, never a terminator (`doc/textview.md`).

## API

```c
const Loader* loader_find_format(fmt);   /* NULL for FMT_UNKNOWN, and for a format with no handler */
bool          loader_is_animated(l);     /* next exists */
bool          loader_is_text(l);         /* text exists */
bool          loader_has_layers(l);      /* LOADER_CAP_LAYERS is set */
bool          loader_decoder_ready(l);   /* decodable */
bool          loader_hand_over_frame(out, frame0, last_call, streaming);
void          loader_layers_free(layers, count);   /* releases a handler's out array */
```

The capability probes answer false for a NULL handler. Adding a format = one row in the
extension table (`mediatype.c`) plus one entry in a handler's `formats[]` (or a new
handler struct).

## Tests

T3.6–T3.7 (routing, capabilities), T4.16–T4.24 (lifecycle, frame-0 hand-over,
cancellation, raster, sink ownership) — see `doc/selftest.md`.
