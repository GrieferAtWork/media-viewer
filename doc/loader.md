# Loader registry and decode interface (`src/app/loader.c`, `src/app/loader.h`)

One struct per handler, one opaque context per open file. The consumer drives the
decode step by step: a handler never spawns a thread, never blocks and never
decodes more than the caller asks for. Routing, "which formats exist at all" and
capability all come from the table - capability is *which entry points exist*, not
a flag.

## Lifecycle

| entry point | what it does |
|---|---|
| `open` | create the stream, read the **header only**, fill `LoaderInfo` |
| `load` | decode frame 0, hand an embedded preview to the thumbnail sink |
| `first` | hand frame 0 to the caller, rewind the frame cursor |
| `next` | refill the caller's `Image` with the following frame |
| `seek` | read a frame by index |
| `raster` | produce one raster for a zoom/region (formats with no bitmap) |
| `close` | release everything the context owns |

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

Every entry point that can take time takes `int (*CancelCheckFn)(void* cookie)`.
The state lives in the cookie; there are no globals. The predicate is consulted at
each unit of work - the header read, each chunk read, each row block, each frame -
so an abandoned load returns `LOAD_CANCELLED` quickly and leaves nothing behind.

## Frame-0 ownership

```c
int loader_hand_over_frame(Image* out, Image* frame0, int last_call, int streaming);
```

- `last_call` (no further call will come from this context) **or** `streaming == 0`
  (the caller caches every frame itself): frame 0's buffer moves into `out` and
  the context keeps nothing.
- otherwise: the context retains frame 0 for the loop and `out` is refilled in
  place (`image_reuse`, so a same-size loop reuses one buffer).

Returns 0 only when the refill could not be allocated.

## What `open` reports before any pixel exists

```c
typedef struct LoaderInfo {
    int width, height;          /* natural size, 0 while unknown            */
    int frames;                 /* 1 for a still, 0 when the count is unknown*/
    int loops;                  /* 0 = forever, 1 = once, N = N passes      */
    int seekable;               /* 0 forces the caller to cache the frames  */
    int rasterize_at_zoom;      /* no cached bitmap exists (vector formats)  */
} LoaderInfo;
```

`FrameInfo { index, delay_ms }` describes a delivered frame; `RasterRequest`
carries the destination rect, the zoom and the source sub-region for a raster.

## Handlers

| Handler | Kind | Formats | Entry points | preloadable |
|---|---|---|---|---|
| `stb bmp` | image | bmp | open, load, first, close | yes |
| `libjpeg` | image | jpg/jpeg | open, load, first, close | yes |
| `stb tga` | image | tga | open, load, first, close | yes |
| `stb psd` | image | psd | open, load, first, close | yes |
| `stb ppm` | image | ppm | open, load, first, close | yes |
| `stb pgm` | image | pgm | open, load, first, close | yes |
| `libpng` | image | png (incl. apng) | open, load, first, close | yes |
| `stb gif` | image | gif | none | yes |
| `nanosvg` | image | svg | none | no |
| `ffmpeg` | video | mp4/mov, mkv, avi, flv | none | no |
| `gdi textbox` | text | txt | none | no |

Read straight off that table:

- animated = `next != NULL` (`loader_is_animated`)
- addressable by index = `seek != NULL` (`loader_can_seek`)
- rasterized per paint = `raster != NULL` (`loader_rasterizes`)
- decodable = `open && close && (first || raster)` (`loader_decoder_ready`)

`preloadable` is the only capability that is data rather than a pointer: it says
whether preloading prev/next is worth it, and only image handlers set it. A handler
with no decoder compiled in has all-NULL entry points; the media engine reports it
as "no decoder yet" and the composite draws the technical message instead of
pixels. `LoaderInfo.seekable` is set by the file-based decoders because their
handle stays open and can be rewound.

There is no separate "streaming" flag: **Stream animations** in the config becomes
`LoaderOptions.stream_frames`, which decides whether the loader or the caller holds
the frames.

## API

```c
int           loader_count(void);
const Loader* loader_at(i);              /* index into the table */
const Loader* loader_find_format(fmt);   /* NULL for FMT_UNKNOWN */
const Loader* loader_find_kind(kind);    /* first handler of that kind */
const Loader* loader_for_probe(&probe);  /* routes a MediaProbe */
int           loader_is_animated(l);     /* next exists            */
int           loader_can_seek(l);        /* seek exists            */
int           loader_rasterizes(l);      /* raster exists          */
int           loader_decoder_ready(l);   /* open && close && (first || raster) */
int           loader_hand_over_frame(out, frame0, last_call, streaming);
int           loader_formats_covered(void);
int           loader_registry_consistent(void);
```

`loader_registry_consistent()` is the guard against table mistakes: every supported
format is claimed by exactly one handler, every handler's kind matches the formats
it claims, no handler claims a format the detector cannot produce, and no handler
is empty. It returns 0 on a gap or a double claim.

Adding a format = one row in the extension table (`mediatype.c`) plus one entry in
a handler's `formats[]` (or a new handler struct).

## Tests

T3.6 registry routing (every format maps to exactly one handler, none for unknown;
handlers are split per decoder) · T3.7 capabilities are the declared entry points
(wired handlers report ready, unwired ones report nothing, preloadable matches the
table) · T4.16 `open` geometry without pixels · T4.17 `last_call` transfers frame 0 ·
T4.18 frame 0 stays with the loader while streaming · T4.19 the hand-over helper and
`image_reuse`/`image_copy` · T4.20 the cancel predicate stops stb, libpng and
libjpeg at each unit of work and sets no error · T4.21 a synthetic sequence: `LOAD_END`,
rewind by `first`, `seek` out of range, `raster` · T4.22 the sink owns what it is
handed · T4.23 capability helpers · T4.24 what the media item keeps.
