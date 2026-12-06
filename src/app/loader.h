#ifndef APP_LOADER_H
#define APP_LOADER_H

#include "definc.h"
//

#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   loader.c - the handler registry and the decode interface.

   One struct per handler, one opaque context per open file. The decoder never
   spawns a thread and never blocks: the consumer drives it step by step.

   | entry point | what it does                                              |
   |-------------|---------------------------------------------------------|
   | open        | create the stream, read the header only, report geometry|
   | load        | decode frame 0, fire the sink for an embedded preview   |
   | first       | hand frame 0 to the caller, rewind the frame cursor     |
   | next        | refill the caller's Image with the following frame      |
   | seek        | read an arbitrary frame index                           |
   | raster      | produce one raster for a zoom/region (vector formats)   |
   | close       | release everything the context owns                     |

   Capability is which pointers exist, not a flag: `next != NULL` is animation,
   `raster != NULL` is raster-per-paint, `seek != NULL` is frame addressing. A
   handler is wired when it can open a stream and produce something.

   Every entry point that can take time takes a cancel predicate, checked at each
   unit of work (header read, chunk read, row block, frame). A cancelled call
   returns LOAD_CANCELLED and sets no error text, so the previous media stays on
   screen. On LOAD_ERROR the technical message sits in the calling thread's
   last-error slot.
   -------------------------------------------------------------------------- */

#define LOADER_FORMATS_PER_HANDLER 8

typedef struct LoaderCtx LoaderCtx;   /* opaque: each decoder defines its own state */

typedef enum LoadStatus {
    LOAD_OK        = 0,   /* the call produced what was asked for         */
    LOAD_ERROR     = 1,   /* the file or the decoder failed               */
    LOAD_CANCELLED = 2,   /* the predicate said stop; no error text is set*/
    LOAD_END       = 3    /* only from next: the frame stream is exhausted*/
} LoadStatus;

/* Returns nonzero once the in-flight load must be abandoned. The state lives in
   the cookie; there are no globals. */
typedef int (*CancelCheckFn)(void* cookie);

/* Called with an embedded preview as soon as the stream yields one. The sink
   owns the buffer it is handed: it adopts it or frees it. */
typedef void (*ThumbnailSinkFn)(void* cookie, Image* thumb);

typedef struct LoaderOptions {
    int stream_frames;      /* 1: the loader keeps frame 0 + current frame.
                             0: the caller caches every frame itself. */
} LoaderOptions;

/* Everything the UI needs before a single pixel is decoded. */
typedef struct LoaderInfo {
    int width;              /* natural size of the media, 0 while unknown     */
    int height;
    int frames;             /* 1 for a still, 0 while unknown                 */
    int loops;              /* 0 = forever, 1 = once, N = N passes then pause  */
    int seekable;           /* 0 forces the caller to cache frames            */
    int rasterize_at_zoom;  /* no cached bitmap exists (svg)                  */
} LoaderInfo;

typedef struct FrameInfo {
    int index;              /* 0-based position of the delivered frame        */
    int delay_ms;          /* how long this frame stays on screen            */
} FrameInfo;

/* Destination geometry for a format rasterized on demand. */
typedef struct RasterRequest {
    double zoom;            /* 1.0 = natural vector size                      */
    int dst_x, dst_y;       /* on-screen origin, device pixels                */
    int dst_w, dst_h;       /* raster size to produce                         */
    int sub_x, sub_y;       /* source sub-region in vector units (0 = whole)  */
    int sub_w, sub_h;
} RasterRequest;

typedef LoadStatus (*LoaderOpenFn)(const char* path, const MediaProbe* probe,
                                   const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);

typedef LoadStatus (*LoaderLoadFn)(LoaderCtx* ctx,
                                   ThumbnailSinkFn sink, void* sink_cookie,
                                   CancelCheckFn cancel, void* cancel_cookie);

/* last_call = 1: this is the last call the caller will make on this context, so
   the frame-0 buffer moves into out and the loader keeps nothing. last_call = 0:
   the loader retains frame 0 for looping and out is refilled in place. */
typedef LoadStatus (*LoaderFirstFn)(LoaderCtx* ctx, Image* out, int last_call,
                                    FrameInfo* info,
                                    CancelCheckFn cancel, void* cancel_cookie);

/* LOAD_END leaves inout exactly as it was and does not write info. */
typedef LoadStatus (*LoaderNextFn)(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                                   CancelCheckFn cancel, void* cancel_cookie);

/* An out-of-range index is LOAD_ERROR, never LOAD_END. */
typedef LoadStatus (*LoaderSeekFn)(LoaderCtx* ctx, int frame_index, Image* out,
                                   FrameInfo* info,
                                   CancelCheckFn cancel, void* cancel_cookie);

/* const ctx: a raster-capable handler parses everything in open, so a paint
   reads geometry only - no I/O, no scratch in the context. */
typedef LoadStatus (*LoaderRasterFn)(const LoaderCtx* ctx, Image* out,
                                     const RasterRequest* req,
                                     CancelCheckFn cancel, void* cancel_cookie);

typedef void (*LoaderCloseFn)(LoaderCtx* ctx);

typedef struct Loader {
    const char*  name;      /* the library the handler wraps */
    MediaKind    kind;
    MediaFormat  formats[LOADER_FORMATS_PER_HANDLER];  /* FMT_UNKNOWN terminated */

    int preloadable;        /* preloading prev/next is worth it for this family */

    LoaderOpenFn   open;
    LoaderLoadFn   load;    /* NULL when the format has no embedded preview     */
    LoaderFirstFn  first;
    LoaderNextFn   next;    /* NULL => not animated                             */
    LoaderSeekFn   seek;    /* NULL => frames cannot be addressed by index      */
    LoaderRasterFn raster;  /* NULL => a bitmap format                          */
    LoaderCloseFn  close;
} Loader;

int           loader_count(void);
const Loader* loader_at(int index);
const Loader* loader_find_format(MediaFormat fmt);
const Loader* loader_find_kind(MediaKind kind);      /* first handler for a kind */
const Loader* loader_for_probe(const MediaProbe* p); /* the handler this item routes to */

int           loader_is_animated(const Loader* l);   /* next exists             */
int           loader_can_seek(const Loader* l);      /* seek exists             */
int           loader_rasterizes(const Loader* l);    /* raster exists           */
int           loader_decoder_ready(const Loader* l); /* open && close && (first || raster) */

/* Frame-0 ownership, shared by every bitmap handler: with last_call, or when the
   caller caches frames itself, the context gives up its frame-0 buffer to `out`
   and keeps nothing; otherwise `out` is refilled in place and the context keeps
   frame 0 for looping. Returns 0 when the refill could not be allocated. */
int           loader_hand_over_frame(Image* out, Image* frame0,
                                     int last_call, int streaming);

int           loader_formats_covered(void);          /* formats claimed by the table */
int           loader_registry_consistent(void);      /* 1: no gaps, no double claims */

#endif
