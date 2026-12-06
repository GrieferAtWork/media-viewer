#ifndef APP_LOADER_H
#define APP_LOADER_H

#include "definc.h"
//

#include <limits.h>

#include "image.h"
#include "mediatype.h"
#include "stream.h"

/* --------------------------------------------------------------------------
   loader.c - the handler registry and the decode interface.

   One struct per handler, one opaque context per open file. The decoder never
   spawns a thread and never blocks: the consumer drives it step by step.

   | entry point | what it does                                            |
   |-------------|---------------------------------------------------------|
   | open        | adopt the stream, read the header only, report geometry|
   | load        | decode frame 0, fire the sink for an embedded preview   |
   | first       | hand frame 0 to the caller, rewind the frame cursor     |
   | next        | refill the caller's Image with the following frame      |
   | seek        | read an arbitrary frame index                           |
   | raster      | produce one raster for a zoom/region (vector formats)   |
   | text        | read the whole stream as one UTF-8 document (txt)       |
   | close       | release everything the context owns                     |

   Capability is which pointers exist, not a flag: `next != NULL` is animation,
   `raster != NULL` is raster-per-paint, `seek != NULL` is frame addressing. A
   handler is wired when it can open a stream and produce something.

    The ByteSource is the file's only handle: the probe opens it, open adopts it,
    close releases it. A handler never re-opens a file and never needs a path.
    `can_seek` says whether the handle can be re-wound; one that cannot is read in
    a single pass and `seek` is an error for it.

   Every entry point that can take time takes a cancel predicate, checked at each
   unit of work (header read, chunk read, row block, frame). A cancelled call
   returns LOAD_CANCELLED with no error text and leaves the previous media on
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

/* Returns true once the in-flight load must be abandoned. The state lives in
   the cookie; there are no globals. */
typedef bool (*CancelCheckFn)(void* cookie);

/* Called with an embedded preview as soon as the stream yields one. The sink
   owns the buffer it is handed: it adopts it or frees it. */
typedef void (*ThumbnailSinkFn)(void* cookie, Image* thumb);

typedef struct LoaderOptions {
    bool stream_frames;     /* true: the loader keeps frame 0 + current frame.
                             false: the caller caches every frame itself. */
} LoaderOptions;

/* Everything the UI needs before a single pixel is decoded. */
typedef struct LoaderInfo {
    int  width;             /* natural size of the media, 0 while unknown     */
    int  height;
    int  frames;            /* 1 for a still, 0 while unknown                 */
    int  loops;             /* 0 = forever, 1 = once, N = N passes then pause  */
    bool can_seek;          /* the byte source can be re-wound, so frames
                             can be streamed from it                           */
} LoaderInfo;

typedef struct FrameInfo {
    int index;              /* 0-based position of the delivered frame        */
    int delay_ms;          /* how long this frame stays on screen            */
} FrameInfo;

/* A frame that never ends on its own: the viewer shows it until the user asks
   for another one. Media whose frames all carry this delay has no play state -
   nothing to start and nothing to stop. */
#define FRAME_DELAY_FOREVER INT_MAX

/* Destination geometry for a format rasterized on demand: the handler fills a
   dst_w x dst_h raster whose pixel (x, y) shows the vector point
   (sub_x + x/zoom, sub_y + y/zoom). */
typedef struct RasterRequest {
    double zoom;            /* 1.0 = natural vector size                      */
    int    dst_w, dst_h;    /* raster size to produce                         */
    double sub_x, sub_y;    /* vector coords of the raster's first pixel      */
} RasterRequest;

/* A text media: its UTF-8 bytes and how many there are. Text can hold NUL
   bytes, so the count bounds it, never a terminator. */
typedef struct TextDoc {
    char*  data;
    size_t len;
} TextDoc;

typedef LoadStatus (*LoaderOpenFn)(ByteSource* src, const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);

typedef LoadStatus (*LoaderLoadFn)(LoaderCtx* ctx,
                                   ThumbnailSinkFn sink, void* sink_cookie,
                                   CancelCheckFn cancel, void* cancel_cookie);

/* last_call = true: this is the last call the caller will make on this context, so
   the frame-0 buffer moves into out and the loader keeps nothing. last_call = false:
   the loader retains frame 0 for looping and out is refilled in place. */
typedef LoadStatus (*LoaderFirstFn)(LoaderCtx* ctx, Image* out, bool last_call,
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

/* Text formats: the whole stream becomes one UTF-8 document. No context is
   opened; the handler reads the stream and hands over the bytes and their count. */
typedef LoadStatus (*LoaderTextFn)(ByteSource* src, TextDoc* out,
                                   CancelCheckFn cancel, void* cancel_cookie);

typedef struct Loader {
    const char*  name;      /* the library the handler wraps */
    MediaKind    kind;
    MediaFormat  formats[LOADER_FORMATS_PER_HANDLER];  /* FMT_UNKNOWN terminated */

    LoaderOpenFn   open;
    LoaderLoadFn   load;    /* NULL when the format has no embedded preview     */
    LoaderFirstFn  first;
    LoaderNextFn   next;    /* NULL => not animated                             */
    LoaderSeekFn   seek;    /* NULL => frames cannot be addressed by index      */
    LoaderRasterFn raster;  /* NULL => a bitmap format                          */
    LoaderTextFn   text;    /* NULL => not a text format                        */
    LoaderCloseFn  close;
} Loader;

const Loader* loader_find_format(MediaFormat fmt);   /* the handler this item routes to */

bool          loader_is_animated(const Loader* l);   /* next exists             */
bool          loader_is_text(const Loader* l);       /* text exists             */
bool          loader_decoder_ready(const Loader* l); /* text, or open && close &&
                                                        (first || raster)        */

/* Frame-0 ownership, shared by every bitmap handler: with last_call, or when the
   caller caches frames itself, the context gives up its frame-0 buffer to `out`
   and keeps nothing; otherwise `out` is refilled in place and the context keeps
   frame 0 for looping. Returns false when the refill could not be allocated. */
bool          loader_hand_over_frame(Image* out, Image* frame0,
                                     bool last_call, bool streaming);

#endif
