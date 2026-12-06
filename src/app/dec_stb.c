#include "definc.h"
//

#include "dec_stb.h"

#include <stdio.h>
#include <string.h>

#include "util.h"
#include "mediatype.h"
#include "image.h"

/* --------------------------------------------------------------------------
   The stb decoder: bmp, jpg, tga, psd, ppm and pgm.

   stb identifies the format from the bytes themselves, so one set of entry
   points covers every handler that routes to it. The handle opened at "open"
   stays in the context: `open` reads the header through it, `load`/`first`
   decode frame 0 through it, `close` releases it.

   Bytes reach stb through callbacks rather than through FILE*, so every 128
   byte refill is a unit of work at which the cancel predicate is consulted. A
   cancelled read returns 0 - stb then stops at "end of file" and produces no
   pixels, and the decoder reports LOAD_CANCELLED with no error text.

   stb always delivers 8 bits per channel: a 16-bit source is converted by the
   library on the way out.
   -------------------------------------------------------------------------- */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_THREAD_LOCAL __declspec(thread)
#include "../external/stb/stb_image.h"

typedef struct StbStream {
    FILE*         file;
    CancelCheckFn cancel;
    void*         cookie;
    int           cancelled;
} StbStream;

static int stb_stream_read(void* user, char* data, int size)
{
    StbStream* s = (StbStream*)user;
    if (s->cancelled) return 0;
    if (s->cancel && s->cancel(s->cookie)) {
        s->cancelled = 1;
        return 0;
    }
    return (int)fread(data, 1, (size_t)size, s->file);
}

static void stb_stream_skip(void* user, int n)
{
    if (n) fseek(((StbStream*)user)->file, n, SEEK_CUR);
}

static int stb_stream_eof(void* user)
{
    return feof(((StbStream*)user)->file) ? 1 : 0;
}

static const stbi_io_callbacks g_stb_io = {
    stb_stream_read, stb_stream_skip, stb_stream_eof
};

typedef struct StbCtx {
    char*       path;
    MediaFormat format;      /* the format the probe routed this file to */
    FILE*       file;        /* left open: stb reads the bytes as it decodes */
    int         w, h;        /* geometry read from the header */
    int         streaming;   /* LoaderOptions.stream_frames: the caller streams frames */
    Image       frame0;      /* decoded frame 0, owned by the context until handed over */
} StbCtx;

/* -1: cancelled. 0: failed (reason in the thread's last-error slot). 1: frame 0
   is available in c->frame0. */
static int stb_frame0(StbCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (cancel && cancel(cancel_cookie)) return -1;

    StbStream s;
    s.file      = c->file;
    s.cancel    = cancel;
    s.cookie    = cancel_cookie;
    s.cancelled = 0;

    if (fseek(c->file, 0, SEEK_SET) != 0) {
        util_set_error("could not read \"%s\"", c->path);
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
        util_set_error("stb could not decode \"%s\" (%s): %s", c->path,
                       mediatype_format_name(c->format), stbi_failure_reason());
        return 0;
    }
    if (w <= 0 || h <= 0) {
        stbi_image_free(px);
        util_set_error("stb decoded \"%s\" as %dx%d", c->path, w, h);
        return 0;
    }

    c->frame0.w   = w;
    c->frame0.h   = h;
    c->frame0.rgba = px;
    return 1;
}

LoadStatus dec_stb_open(const char* path, const MediaProbe* probe,
                        const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx_out, LoaderInfo* info)
{
    (void)probe;
    if (!path || !ctx_out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    FILE* file = file_open_read(path);
    if (!file) return LOAD_ERROR;

    StbCtx* c = (StbCtx*)heap_alloc_zero(sizeof(StbCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the stb context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->path = heap_strdup(path);
    if (!c->path) {
        fclose(file);
        free(c);
        util_set_error("out of memory for the stb context of \"%s\"", path);
        return LOAD_ERROR;
    }

    c->file      = file;
    c->format    = probe ? probe->format : FMT_UNKNOWN;
    c->streaming = opts ? opts->stream_frames : 1;
    image_init(&c->frame0);

    if (cancel && cancel(cancel_cookie)) {
        dec_stb_close((LoaderCtx*)c);
        return LOAD_CANCELLED;
    }

    /* Header only: dimensions and channel count, no pixel data. */
    StbStream s;
    s.file      = file;
    s.cancel    = cancel;
    s.cookie    = cancel_cookie;
    s.cancelled = 0;

    stbi_info_res r = stbi_info2_from_callbacks(&g_stb_io, &s);
    if (s.cancelled) {
        dec_stb_close((LoaderCtx*)c);
        return LOAD_CANCELLED;
    }
    if (r.type == STBI_type_unsupported || r.x <= 0 || r.y <= 0) {
        util_set_error("stb could not read the header of \"%s\" (%s): %s", path,
                       mediatype_format_name(c->format), stbi_failure_reason());
        dec_stb_close((LoaderCtx*)c);
        return LOAD_ERROR;
    }

    c->w = r.x;
    c->h = r.y;

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = 1;      /* no handler here carries a second frame */
        info->loops             = 1;
        info->seekable          = 1;      /* the handle stays open and can be rewound */
        info->rasterize_at_zoom = 0;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_stb_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    (void)sink;         /* no stb format exposes an embedded preview through this
                           decoder, so the sink is never called */
    (void)sink_cookie;

    StbCtx* c = (StbCtx*)ctx_;
    if (!c) return LOAD_ERROR;

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    return r ? LOAD_OK : LOAD_ERROR;
}

LoadStatus dec_stb_first(LoaderCtx* ctx_, Image* out, int last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    StbCtx* c = (StbCtx*)ctx_;
    if (!c || !out) return LOAD_ERROR;

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r)      return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame of \"%s\"", c->path);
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
    if (!c) return;

    image_free(&c->frame0);
    if (c->file) fclose(c->file);
    free(c->path);
    free(c);
}
