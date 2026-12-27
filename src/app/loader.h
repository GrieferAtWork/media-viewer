#ifndef APP_LOADER_H
#define APP_LOADER_H

#include "definc.h"

#include <limits.h>

#include "image.h"
#include "mediatype.h"
#include "stream.h"

/* --------------------------------------------------------------------------
 * loader.c - handler registry and decode interface: one struct per handler,
 * one opaque context per open file. The consumer drives the decode step by
 * step, so a handler never spawns a thread or blocks. Capability is which
 * entry points exist: next = animation, seek = frame addressing,
 * raster = raster-per-paint, text = text. Full interface: doc/loader.md.
 * -------------------------------------------------------------------------- */

#define LOADER_FORMATS_PER_HANDLER 12   /* widest formats[] in the registry (ffmpeg) */

/* Capabilities an entry point cannot express, one bit per flag in `Loader.caps`. */
#define LOADER_CAP_LAYERS  1u           /* the handler composites layers and reports them */

typedef struct LoaderCtx LoaderCtx;   /* opaque: each decoder defines its own state */

typedef enum LoadStatus {
    LOAD_OK        = 0,   /* the call produced what was asked for */
    LOAD_ERROR     = 1,   /* the file or the decoder failed */
    LOAD_CANCELLED = 2,   /* the predicate said stop; no error text is set*/
    LOAD_END       = 3    /* only from next: the frame stream is exhausted*/
} LoadStatus;

/* Returns true once the in-flight load must be abandoned. The state lives in
 * the cookie; there are no globals. */
typedef bool (*CancelCheckFn)(void* cookie);

/* Called with an embedded preview as soon as the stream yields one. The sink
 * owns the buffer it is handed: it adopts it or frees it. */
typedef void (*ThumbnailSinkFn)(void* cookie, Image* thumb);

typedef struct LoaderOptions {
    Application* app;       /* [1..1] [const] the app a handler's Images belong to */
    bool stream_frames;     /* true: the loader keeps frame 0 + current frame.
                             * false: the caller caches every frame itself. */
} LoaderOptions;

/* Everything the UI needs before a single pixel is decoded. */
typedef struct LoaderInfo {
    int  width;             /* natural size of the media, 0 while unknown */
    int  height;
    int  frames;            /* 1 for a still, 0 while unknown */
    int  loops;             /* 0 = forever, 1 = once, N = N passes then pause */
    bool can_seek;          /* the byte source can be re-wound, so frames
                             * can be streamed from it */
} LoaderInfo;

/* One layer of a layered picture: its own name and how it is painted. */
typedef struct LayerState {
    char* name;           /* [0..1] [owned by the array's owner] the name the file gives;
                           * NULL when it gives none */
    bool  visible;        /* the layer is composited */
    bool  file_visible;   /* the visibility the file itself gives this layer */
} LayerState;

/* A frame that never advances: media whose frames all carry this delay has no
 * play state. */
#define FRAME_DELAY_FOREVER INT_MAX

/* Layers travel with the frame: on entry `layers` may hold `layer_count` entries
 * whose `visible` the decoder applies to its picture (names are ignored); a
 * decoder without layers ignores the field. On exit it holds one entry per layer
 * of the file, in file order, with `visible` the visibility that was composited
 * and `file_visible` the one the file gives. The decoder that reports layers
 * allocates that array, and the caller of the frame owns it. The caller zeroes
 * the struct. */
typedef struct FrameInfo {
    int index;              /* 0-based position of the delivered frame */
    int delay_ms;           /* how long this frame stays on screen */

    LayerState* layers;     /* [0..1] [owned] [0..layer_count] */
    int         layer_count;
} FrameInfo;

/* Destination geometry for a format rasterized on demand: the handler fills a
 * dst_w x dst_h raster whose pixel (x, y) shows the vector point
 * (sub_x + x/zoom, sub_y + y/zoom). */
typedef struct RasterRequest {
    double zoom;            /* 1.0 = natural vector size */
    int    dst_w, dst_h;    /* raster size to produce */
    double sub_x, sub_y;    /* vector coords of the raster's first pixel */
} RasterRequest;

/* A text media: its UTF-8 bytes and how many there are. Text can hold NUL
 * bytes, so the count bounds it, never a terminator. */
typedef struct TextDoc {
    char*  data;          /* [0..len] [owned] the UTF-8 bytes */
    size_t len;           /* how many bytes data holds */
} TextDoc;

typedef LoadStatus (*LoaderOpenFn)(ByteSource* src, const LoaderOptions* opts,
                                   CancelCheckFn cancel, void* cancel_cookie,
                                   LoaderCtx** ctx, LoaderInfo* info);

typedef LoadStatus (*LoaderLoadFn)(LoaderCtx* ctx,
                                   ThumbnailSinkFn sink, void* sink_cookie,
                                   CancelCheckFn cancel, void* cancel_cookie);

/* last_call: the frame-0 buffer moves into out and the loader keeps nothing;
 * otherwise out is refilled in place and the context retains frame 0 for looping. */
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
 * reads geometry only - no I/O, no scratch in the context. */
typedef LoadStatus (*LoaderRasterFn)(const LoaderCtx* ctx, Image* out,
                                     const RasterRequest* req,
                                     CancelCheckFn cancel, void* cancel_cookie);

typedef void (*LoaderCloseFn)(LoaderCtx* ctx);

/* Text formats: the whole stream becomes one UTF-8 document. No context is
 * opened; the handler reads the stream and hands over the bytes and their count. */
typedef LoadStatus (*LoaderTextFn)(ByteSource* src, TextDoc* out,
                                   CancelCheckFn cancel, void* cancel_cookie);

typedef struct Loader {
    const char*  name;      /* the library the handler wraps */
    MediaKind    kind;
    MediaFormat  formats[LOADER_FORMATS_PER_HANDLER];  /* FMT_UNKNOWN terminated */
    unsigned     caps;        /* bit set for each LOADER_CAP_* the handler offers */

    LoaderOpenFn   open;
    LoaderLoadFn   load;    /* NULL when the format has no embedded preview */
    LoaderFirstFn  first;   /* NULL => not a regular image */
    LoaderNextFn   next;    /* NULL => not animated */
    LoaderSeekFn   seek;    /* NULL => frames cannot be addressed by index */
    LoaderRasterFn raster;  /* NULL => a bitmap format */
    LoaderTextFn   text;    /* NULL => not a text format */
    LoaderCloseFn  close;
} Loader;

const Loader* loader_find_format(MediaFormat fmt);   /* the handler this item routes to */

bool          loader_is_animated(const Loader* l);   /* next exists */
bool          loader_is_text(const Loader* l);       /* text exists */
bool          loader_has_layers(const Loader* l);    /* LOADER_CAP_LAYERS is set */
bool          loader_decoder_ready(const Loader* l); /* text, or open && close &&
                                                      * (first || raster) */

/* Frame-0 ownership, shared by every bitmap handler: with last_call, or when the
 * caller caches frames itself, the context gives up its frame-0 buffer to `out`
 * and keeps nothing; otherwise `out` is refilled in place and the context keeps
 * frame 0 for looping. Returns false when the refill could not be allocated. */
bool          loader_hand_over_frame(Image* out, Image* frame0,
                                     bool last_call, bool streaming);

/* Release a layer array a decoder handed out: every entry's name, then the array. */
void          loader_layers_free(LayerState* layers, int count);

#endif
