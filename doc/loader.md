# Loader registry and decode interface (`src/app/loader.c`, `src/app/loader.h`)

One struct per handler, one opaque context per open file. The consumer drives the
decode step by step: a handler never spawns a thread, never blocks and never
decodes more than the caller asks for. Routing, "which formats exist at all" and
capability all come from the table - capability is *which entry points exist*, not
a flag.

## Lifecycle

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

```c
typedef LoadStatus (*LoaderOpenFn)(ByteSource* src, const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);
```

A media file is opened once. The type probe opens the handle (`doc/mediatype.md`)
and `source_open` moves it into the `ByteSource` (`src/app/stream.c`); `open`
adopts that source and its `close` releases it. Handlers take no path and never
re-open the file. The bytes the probe already read sit in `ByteSource.head`, so a
handle that cannot be re-wound still starts at byte 0.

Every handler entry point asserts the context it is handed: a handler is only
ever driven with a context its own `open` produced. `open` also asserts its
source and its out arguments; a source with no handle behind it is a state it
reports as `LOAD_ERROR`.

```c
typedef enum LoadStatus { LOAD_OK, LOAD_ERROR, LOAD_CANCELLED, LOAD_END } LoadStatus;
```

`LOAD_END` comes only from `next`: the frame stream is exhausted, `inout` is left
exactly as it was and `FrameInfo` is not written. Whether the sequence repeats is
the caller's decision - `first` rewinds the cursor, so a loop needs no loader
state. An out-of-range `seek` index is `LOAD_ERROR`, never `LOAD_END`.

| status | meaning |
|---|---|
| `LOAD_OK` | the call produced what was asked for |
| `LOAD_ERROR` | the file or the decoder failed; the reason is in the thread's last-error slot |
| `LOAD_CANCELLED` | the predicate said stop; no error text is set, no pixels are produced |
| `LOAD_END` | only from `next`: nothing left to deliver |

## Cancellation

Every entry point that can take time takes `bool (*CancelCheckFn)(void* cookie)`.
The state lives in the cookie; there are no globals. The predicate is consulted at
each unit of work - the header read, each chunk read, each row block, each frame -
so an abandoned load returns `LOAD_CANCELLED` quickly and leaves nothing behind.

## Frame-0 ownership

```c
bool loader_hand_over_frame(Image* out, Image* frame0, bool last_call, bool streaming);
```

- `last_call` (no further call will come from this context) **or** `!streaming`
  (the caller caches every frame itself): frame 0's buffer moves into `out` and
  the context keeps nothing.
- otherwise: the context retains frame 0 for the loop and `out` is refilled in
  place (`image_reuse`, so a same-size loop reuses one buffer).

Returns false only when the refill could not be allocated.

## What `open` reports before any pixel exists

```c
typedef struct LoaderInfo {
    int  width, height;         /* natural size, 0 while unknown            */
    int  frames;                /* 1 for a still, 0 when the count is unknown*/
    int  loops;                 /* 0 = forever, 1 = once, N = N passes      */
    bool can_seek;              /* the handle can be re-wound               */
} LoaderInfo;

typedef struct LoaderOptions {
    bool stream_frames;         /* the config's "Stream animations"         */
} LoaderOptions;
```

`can_seek` is false for a handle that refuses `source_seek` (a pipe, a
directory-change-notification stream). Such a context reads the file in one pass:
`first` decodes the frame at the cursor, `next` continues it, and `seek` answers
`LOAD_ERROR`. `open` decides it and every entry point respects it.

`FrameInfo { index, delay_ms }` describes a delivered frame. A delay of
`FRAME_DELAY_FOREVER` (`INT_MAX`) means the frame is never left by itself: playback
of such media is permanently paused (`doc/anim.md`). `RasterRequest`
carries the zoom, the size of the raster to produce (`dst_w, dst_h`) and the vector
region it shows (`sub_x, sub_y`): raster pixel `(x, y)` samples the point
`(sub_x + x/zoom, sub_y + y/zoom)`.

## Handlers

| Handler | Kind | Formats | Entry points |
|---|---|---|---|
| `stb bmp` | image | bmp | open, load, first, close |
| `libjpeg` | image | jpg/jpeg | open, load, first, close |
| `stb tga` | image | tga | open, load, first, close |
| `stb psd` | image | psd | open, load, first, close |
| `stb ppm` | image | ppm | open, load, first, close |
| `stb pgm` | image | pgm | open, load, first, close |
| `libpng` | image | png (incl. apng) | open, load, first, next, seek, close |
| `gif` | image | gif | open, first, next, seek, close |
| `icon` | image | ico | open, first, next, seek, close |
| `nanosvg` | image | svg | open, raster, close |
| `scintilla text` | text | txt | text |
| `ffmpeg` | video | mp4/mov, mkv, avi, flv | none |

The text handler has no context: `dec_txt_read` (`src/app/dec_txt.c`) takes the
`ByteSource` and returns a `TextDoc` - UTF-8 bytes and their count. Text can
contain NUL bytes, so the count bounds the document, never a terminator. The
pane itself is `doc/textview.md`.

Read straight off that table:

- animated = `next != NULL` (`loader_is_animated`)
- addressable by index = `seek != NULL`
- rasterized per paint = `raster != NULL`
- a text media = `text != NULL` (`loader_is_text`)
- decodable = `text` or (`open && close && (first || raster)`) (`loader_decoder_ready`)

A handler with no decoder compiled in has all-NULL entry points; the media engine
reports it as "no decoder yet" and the composite draws the technical message
instead of pixels. The file-based decoders keep their handle open in the context,
so a frame cursor can be rewound. GIF, APNG and icon files are the animated decoders: `next`
continues the frame cursor, `seek` rewinds and composites up to an index, and `open`
already knows `frames` and `loops` - GIF from a header-only walk of the block chain,
APNG from its `acTL` chunk, an icon from its directory. A handler with `raster` and no `first` (nanosvg)
publishes geometry and no pixels, and the media item keeps its context open for the
paints that follow.

There is no separate "streaming" flag: **Stream animations** in the config becomes
`LoaderOptions.stream_frames`, which decides whether the loader or the caller holds
the frames.

## API

```c
const Loader* loader_find_format(fmt);   /* NULL for FMT_UNKNOWN */
bool          loader_is_animated(l);     /* next exists            */
bool          loader_is_text(l);         /* text exists            */
bool          loader_decoder_ready(l);   /* decodable             */
bool          loader_hand_over_frame(out, frame0, last_call, streaming);
```

Adding a format = one row in the extension table (`mediatype.c`) plus one entry in
a handler's `formats[]` (or a new handler struct).

`loader_find_format` hands out NULL for a format with no handler; the three
capability probes answer false for a NULL handler.

## Tests

T3.6 registry routing (every format maps to exactly one handler, none for unknown;
handlers are split per decoder) · T3.7 capabilities are the declared entry points
(wired handlers report ready, unwired ones report nothing, the nanosvg handler has
`raster` and no frame path, preloadable matches the table) · T4.16 `open` geometry without pixels · T4.17 `last_call` transfers frame 0 ·
T4.18 frame 0 stays with the loader while streaming · T4.19 the hand-over helper and
`image_reuse`/`image_copy` · T4.20 the cancel predicate stops stb, libpng and
libjpeg at each unit of work and sets no error · T4.21 a synthetic sequence: `LOAD_END`,
rewind by `first`, `seek` out of range, `raster` · T4.22 the sink owns what it is
handed · T4.23 capability helpers · T4.24 what the media item keeps.
