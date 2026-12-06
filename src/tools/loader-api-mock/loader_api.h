#ifndef LOADER_API_H
#define LOADER_API_H

#include <stddef.h>
#include <stdbool.h>

#include "mini_image.h"
#include "mini_mediatype.h"

/* ===========================================================================
   The loader interface (mock of the Phase-5+ design).

   Shape of a decode, in order:

     open    -> create the file stream + read only the header. No pixels,
                no whole-file read. Gives the UI its geometry early, and is
                cancellable: header walks can be long (big palettes, chunk
                scanning).
     load    -> decode the first frame; deliver an embedded thumbnail to the
                caller's sink as soon as it is found. Cancellable.
     first   -> hand the first frame to the caller's Image buffer and rewind
               the frame cursor, so `next` continues from frame 1.
     next    -> turn the caller's Image buffer into the next frame, in place.
                NULL for still images: its absence IS "not animated".
                LOAD_END when the stream is exhausted, buffer untouched.
     seek    -> jump to a frame index (streaming/seek-bar support).
     raster  -> produce a raster for a given zoom/region. NULL except for
                formats that are rasterized per render (svg).
     close   -> release the stream and everything the context owns.

   Threading contract
   ------------------
   The Loader object itself never spawns a thread and never locks. Every entry
   point runs on whichever thread the caller designates as the loader thread,
   and a LoaderCtx may be touched by exactly one thread at a time. The only
   entry point the UI thread may call is `raster`: it takes `const LoaderCtx*`,
   so the compiler enforces what the contract promises - nothing a raster can
   touch is changed after `open`. A raster-capable handler therefore finishes
   all of its parsing inside `open` (and closes the stream there): raster does
   no I/O and keeps no scratch in the context; the caller-provided `out` Image
   is the scratch, and the temporary vector state is a local. Everything else
   belongs to the loader thread.

   Cancellation
   ------------
   `cancel` is a caller-supplied predicate, called on the loader thread at
   every unit of work (header read, chunk read, row block, frame). It returns
   nonzero once the in-flight load must be abandoned. It must be cheap and must
   not do I/O. The `cookie` carries the state it needs - no globals. A
   cancelled call returns LOAD_CANCELLED and leaves no error message: the UI
   keeps showing the previous media.

   Ownership of pixels
   -------------------
   `first` and `next` fill a caller-provided Image. The loader never returns a
   pointer into its own buffers unless it also gives up those buffers:

     - `first(..., last_call = true)`: the caller will not ask for another frame
       from this context - it caches the frames itself, or the format has no
       `next` - so the loader transfers ownership of the frame-0 buffer into
       `out` and keeps nothing.
     - `first(..., last_call = false)`: the loader keeps frame 0 so the animation
       can loop, and `out` is refilled in place (reallocating only when the
       dimensions differ). Ignored when `next` is NULL.
     - `next(...)` and `seek(...)`: afterwards the caller-provided Image owns
       exactly the new frame's buffer. If it already holds a buffer of the same
       dimensions it is refilled in place; otherwise the loader frees it and
       allocates a new one. A streaming caller therefore reuses one buffer for
       the whole run, while a caching caller starts each frame from an empty
       Image and takes ownership of the result.
     - `raster(...)`: same rule for `out`; each paint produces a fresh raster.

   Errors and status
   -----------------
   Every entry point returns a LoadStatus. On LOAD_ERROR the technical message
   goes into the calling thread's last-error slot (util_set_error /
   util_last_error) and the consumer copies it into its own error slot before
   the loader thread moves on. On LOAD_CANCELLED no message is set: the UI keeps
   showing the previous media.

   Which status each entry point may return:

     open    OK, ERROR, CANCELLED
     load    OK, ERROR, CANCELLED
     first   OK, ERROR, CANCELLED
     next    OK, ERROR, CANCELLED, END   <- the only one that can END
     seek    OK, ERROR, CANCELLED
     raster  OK, ERROR, CANCELLED
     close   (void)

   LOAD_END means "there is no frame to give". The stream is exhausted, `inout`
   is left exactly as it was - it still owns the last frame delivered - and
   `info` is not written. It never means "this was the last frame": that frame
   came back from the previous LOAD_OK call. Calling `next` again keeps
   returning LOAD_END until the caller restarts with `first`. The loader does not
   decide whether playback wraps; the caller does, from LoaderInfo.loops. An
   out-of-range index for `seek` is LOAD_ERROR, not LOAD_END.

   Loop count
   ----------
   LoaderInfo.loops comes from the header (gif's Netscape iteration count, apng's
   frame count, ...): 0 = play forever, 1 = play once then pause, N = play N
   complete passes then pause. A header that names no count reports 1.
   =========================================================================== */

#define LOADER_FORMATS_PER_HANDLER 8

typedef struct LoaderCtx LoaderCtx;    /* opaque: each decoder defines its own */

typedef enum LoadStatus {
    LOAD_OK = 0,        /* pixels delivered */
    LOAD_ERROR,         /* failed; util_last_error() explains */
    LOAD_CANCELLED,     /* abandoned on request; no error message */
    LOAD_END            /* no more frames: the stream is exhausted */
} LoadStatus;

#define LOAD_SUCCEEDED(s) ((s) == LOAD_OK)

/* Called on the loader thread; true means "stop". */
typedef bool (*CancelCheckFn)(void* cookie);

/* Called on the loader thread with an embedded preview. The sink takes
   ownership of thumb->rgba: it either adopts the buffer or frees it. When
   there is no sink, or the format has no thumbnail, the callback never runs. */
typedef void (*ThumbnailSinkFn)(void* cookie, Image* thumb);

typedef struct LoaderOptions {
    bool stream_frames;     /* true: loader keeps only first+current+next.
                             false: caller caches every frame itself. */
} LoaderOptions;

/* Everything the UI needs before a single pixel is decoded. */
typedef struct LoaderInfo {
    int  width;             /* natural size of the media, 0 if unknown yet */
    int  height;
    int  frames;            /* 0 = unknown until the stream is walked */
    int  loops;             /* 0 = forever, 1 = once, N = N passes, then pause */
    bool seekable;          /* frames can be re-read from the stream; when false,
                            the loader falls back to caching all frames */
    bool rasterize_at_zoom; /* svg-style: no cached bitmap exists */
} LoaderInfo;

typedef struct FrameInfo {
    int index;              /* 0-based position of the delivered frame */
    int delay_ms;           /* how long this frame stays on screen */
} FrameInfo;

/* Destination geometry for a format rasterized on demand (svg). */
typedef struct RasterRequest {
    double zoom;            /* 1.0 = natural vector size */
    int dst_x, dst_y;       /* on-screen origin, device pixels */
    int dst_w, dst_h;       /* raster size to produce */
    int sub_x, sub_y;       /* source sub-region in vector units (0 = whole) */
    int sub_w, sub_h;
} RasterRequest;

typedef LoadStatus (*LoaderOpenFn)(const char* path, const MediaProbe* probe,
                                   const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);
typedef LoadStatus (*LoaderLoadFn)(LoaderCtx* ctx,
                                   ThumbnailSinkFn sink, void* sink_cookie,
                                   CancelCheckFn cancel, void* cancel_cookie);
typedef LoadStatus (*LoaderFirstFn)(LoaderCtx* ctx, Image* out, bool last_call,
                                    FrameInfo* info,
                                    CancelCheckFn cancel, void* cancel_cookie);
typedef LoadStatus (*LoaderNextFn)(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                                   CancelCheckFn cancel, void* cancel_cookie);
typedef LoadStatus (*LoaderSeekFn)(LoaderCtx* ctx, int frame_index, Image* out,
                                   FrameInfo* info,
                                   CancelCheckFn cancel, void* cancel_cookie);
typedef LoadStatus (*LoaderRasterFn)(const LoaderCtx* ctx, Image* out,
                                     const RasterRequest* req,
                                     CancelCheckFn cancel, void* cancel_cookie);
typedef void       (*LoaderCloseFn)(LoaderCtx* ctx);

typedef struct Loader {
    const char*  name;                  /* the library the handler wraps */
    MediaKind    kind;
    MediaFormat  formats[LOADER_FORMATS_PER_HANDLER];  /* FMT_UNKNOWN terminated */

    bool preloadable;                   /* prev/next preloading is allowed (images) */

    LoaderOpenFn   open;
    LoaderLoadFn   load;
    LoaderFirstFn  first;
    LoaderNextFn   next;                /* NULL => not animated */
    LoaderSeekFn   seek;               /* NULL => frame addressing unsupported */
    LoaderRasterFn raster;             /* NULL => a bitmap format */
    LoaderCloseFn  close;
} Loader;

/* Capabilities are derived from the entry points, never from a redundant flag:
   an animation is exactly "next != NULL", a raster-only format is
   "raster != NULL", and a thumbnail is simply "the sink was called". */
bool loader_is_animated(const Loader* l);
bool loader_rasterizes(const Loader* l);
bool loader_can_seek(const Loader* l);
bool loader_decoder_ready(const Loader* l);

int           loader_count(void);
const Loader* loader_at(int index);
const Loader* loader_find_format(MediaFormat fmt);
const Loader* loader_for_probe(const MediaProbe* probe);

#endif
