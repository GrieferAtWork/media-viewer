#ifndef LOADER_API_H
#define LOADER_API_H

#include <stddef.h>
#include <stdbool.h>

#include "mini_image.h"
#include "mini_mediatype.h"

/* ===========================================================================
 * Media-loader interface under test. One struct per handler, one opaque context
 * per open file; the consumer drives the decoder step by step, so a handler never
 * spawns a thread or blocks the UI. Rules: doc/loader.md, mock specifics:
 * doc/design.md.

 * Seven entry points: open (header only), load (frame 0, thumbnail through the
 * sink), first (frame 0 into the caller's Image, rewinds the frame cursor), next
 * (refill that Image with the following frame), seek (any frame), raster (one
 * raster for a zoom/region), close.

 * Capability is which pointers exist, not a flag: no `next` means no playback, no
 * `first` but a `raster` means pixels come per paint. Only `next` can report
 * LOAD_END - it means "no frame to give" and leaves the caller Image and `info`
 * untouched.
 * =========================================================================== */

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
 * ownership of thumb->rgba: it either adopts the buffer or frees it. When
 * there is no sink, or the format has no thumbnail, the callback never runs. */
typedef void (*ThumbnailSinkFn)(void* cookie, Image* thumb);

typedef struct LoaderOptions {
    bool stream_frames;     /* true: loader keeps only first+current+next.
                             * false: caller caches every frame itself. */
} LoaderOptions;

/* Everything the UI needs before a single pixel is decoded. */
typedef struct LoaderInfo {
    int  width;             /* natural size of the media, 0 if unknown yet */
    int  height;
    int  frames;            /* 0 = unknown until the stream is walked */
    int  loops;             /* 0 = forever, 1 = once, N = N passes, then pause */
    bool seekable;          /* frames can be re-read from the stream; when false,
                             * the loader falls back to caching all frames */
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
 * an animation is exactly "next != NULL", a raster-only format is
 * "raster != NULL", and a thumbnail is simply "the sink was called". */
bool loader_is_animated(const Loader* l);
bool loader_rasterizes(const Loader* l);
bool loader_can_seek(const Loader* l);
bool loader_decoder_ready(const Loader* l);

int           loader_count(void);
const Loader* loader_at(int index);
const Loader* loader_find_format(MediaFormat fmt);
const Loader* loader_for_probe(const MediaProbe* probe);

#endif
