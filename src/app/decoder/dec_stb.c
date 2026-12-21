#include "../definc.h"

#include "dec_stb.h"

#include <stdio.h>

#include "../util.h"
#include "../mediatype.h"
#include "../image.h"

/* --------------------------------------------------------------------------
   bmp, tga, ppm, pgm through stb, which identifies the format from the
   bytes, so one set of entry points covers them all. The probe's handle stays in
   the context: open reads the header through it, load/first decode frame 0
   through it, close releases it; a handle that cannot be re-wound is decoded in
   one pass at open. Every stb refill consults the cancel predicate - a cancelled
   read stops at "end of file" and reports LOAD_CANCELLED with no error text. stb
   always delivers 8 bits per channel. doc/decoders/stb.md.
   -------------------------------------------------------------------------- */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_THREAD_LOCAL __declspec(thread)
#include "../../external/stb/stb_image.h"

/* Bytes fetched per unit of work. */
#define STB_READ_BLOCK 4096

typedef struct StbStream {
    ByteSource*   src;           /* [0..1] the context's handle, borrowed */
    CancelCheckFn cancel;        /* [0..1] the predicate of the read in progress */
    void*         cookie;        /* [0..1] handed to it */
    bool          cancelled;
} StbStream;

static int stb_stream_read(void* user, char* data, int size)
{
    StbStream* s = (StbStream*)user;
    size_t got = 0;

    /* stb asks for 128-byte refills, but a bulk read (a binary PPM's pixels) can
       ask for megabytes. Reading in blocks makes every request a unit of work:
       the cancel predicate is consulted before each block. */
    while (got < (size_t)size) {
        if (s->cancelled) return (int)got;
        if (s->cancel && s->cancel(s->cookie)) {
            s->cancelled = true;
            return (int)got;
        }

        size_t want = (size_t)size - got;
        if (want > STB_READ_BLOCK) want = STB_READ_BLOCK;

        size_t read = source_read(s->src, data + got, want);
        if (read == 0) return (int)got;
        got += read;
    }
    return (int)got;
}

static void stb_stream_skip(void* user, int n)
{
    if (n) source_skip(((StbStream*)user)->src, (size_t)n);
}

static int stb_stream_eof(void* user)
{
    StbStream* s = (StbStream*)user;
    if (s->src->head_pos < s->src->head_len) return 0;
    return feof(s->src->file) ? 1 : 0;
}

static const stbi_io_callbacks g_stb_io = {
    stb_stream_read, stb_stream_skip, stb_stream_eof
};

typedef struct StbCtx {
    ByteSource    src;           /* [owned] the handle the probe opened */
    Application*  app;           /* [1..1] [const] the app its Images are booked on */
    bool          sequential;    /* the handle cannot be re-wound */
    int           w, h;          /* geometry read from the header */
    bool          streaming;     /* LoaderOptions.stream_frames: the caller streams frames */
    Image         frame0;        /* [owned] decoded frame 0 until it is handed over */
} StbCtx;

/* Move the stream to an absolute offset: forward by skipping, otherwise by
   re-winding. FALSE when the handle allows neither. */
static bool stb_goto(StbCtx* c, long long offset)
{
    long long here = source_pos(&c->src);
    if (here == offset) return true;
    if (here >= 0 && here < offset) return source_skip(&c->src, (size_t)(offset - here));
    return source_seek(&c->src, offset);
}

/* -1: cancelled. 0: failed (reason in the thread's last-error slot). 1: frame 0
   is available in c->frame0. */
static int stb_frame0(StbCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (cancel && cancel(cancel_cookie)) return -1;

    StbStream s;
    s.src       = &c->src;
    s.cancel    = cancel;
    s.cookie    = cancel_cookie;
    s.cancelled = false;

    /* A sequential handle is already sitting on byte 0: only a re-windable one
       has to be positioned. */
    if (!c->sequential && !stb_goto(c, 0)) {
        util_set_error("the stream cannot be re-wound");
        return 0;
    }

    /* stb's out-parameter is the number of channels the *file* has; the pixel
       count is what was requested, so 4 bytes per pixel are guaranteed. */
    int channels_in_file = 0;
    int w = 0, h = 0;
    unsigned char* px = stbi_load_from_callbacks(&g_stb_io, &s, &w, &h,
                                                &channels_in_file, 4);

    if (s.cancelled) {
        if (px) stbi_image_free(px);
        return -1;
    }
    if (!px) {
        util_set_error("stb could not decode the image: %s", stbi_failure_reason());
        return 0;
    }
    if (w <= 0 || h <= 0) {
        stbi_image_free(px);
        util_set_error("stb decoded the image as %dx%d", w, h);
        return 0;
    }

    /* image_set() takes ownership of the buffer and records it as live. */
    pixels_to_bgra((pixel_bgra*)px, (size_t)w * (size_t)h);
    return image_set(&c->frame0, w, h, (pixel_bgra*)px, ALPHA_UNKNOWN);
}

LoadStatus dec_stb_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx_out, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx_out != NULL);
    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    StbCtx* c = (StbCtx*)heap_alloc_zero(sizeof(StbCtx));
    if (!c) {
        util_set_error("out of memory for the stb context");
        return LOAD_ERROR;
    }

    c->src        = *src;
    c->app        = opts ? opts->app : NULL;
    c->sequential = !source_seek(&c->src, 0);
    c->streaming  = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    if (c->sequential) {
        /* A handle that cannot be re-wound is read once: the pixels are decoded
           together with the header and stay in the context. */
        int r = stb_frame0(c, cancel, cancel_cookie);
        if (r == -1) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_CANCELLED;
        }
        if (!r) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_ERROR;
        }
        c->w = c->frame0.w;
        c->h = c->frame0.h;
    } else {
        /* Header only: dimensions and channel count, no pixel data. The stream
           read consults the cancel predicate, so a cancelled request stops here. */
        StbStream s;
        s.src       = &c->src;
        s.cancel    = cancel;
        s.cookie    = cancel_cookie;
        s.cancelled = false;

        stbi_info_res r = stbi_info2_from_callbacks(&g_stb_io, &s);
        if (s.cancelled) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_CANCELLED;
        }
        if (r.type == STBI_type_unsupported || r.x <= 0 || r.y <= 0) {
            util_set_error("stb could not read the header: %s", stbi_failure_reason());
            dec_stb_close((LoaderCtx*)c);
            return LOAD_ERROR;
        }
        c->w = r.x;
        c->h = r.y;
    }

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = 1;      /* no handler here carries a second frame */
        info->loops             = 1;
        info->can_seek          = !c->sequential;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_stb_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    return r ? LOAD_OK : LOAD_ERROR;
}

LoadStatus dec_stb_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r)      return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_stb_close(LoaderCtx* ctx_)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);

    image_fini(&c->frame0);
    source_close(&c->src);
    free(c);
}
