#include "../definc.h"

#include "dec_ff.h"

#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   Farbfeld (.ff): a 16-byte header - the magic `farbfeld` and the width and
   height as big-endian 32-bit unsigned integers - followed by width*height
   big-endian 16-bit RGBA samples, row by row. A sample becomes its value
   divided by 257. The rows are read one at a time, so only the decoded image
   and a single row are resident. doc/decoders.md.
   -------------------------------------------------------------------------- */

static const char FF_MAGIC[] = "farbfeld";
#define FF_HEADER_BYTES 16

typedef struct FfCtx {
    ByteSource    src;        /* [owned] the handle the probe opened */
    Application*  app;        /* [1..1] [const] the app its Images are booked on */
    bool          streaming;  /* LoaderOptions.stream_frames */
    Image         frame0;     /* [owned] the decoded image, kept until handed over */
    int           w, h;       /* the dimensions the header declared */
} FfCtx;

static unsigned int ff_be32(const unsigned char* p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8)  | (unsigned int)p[3];
}

static unsigned int ff_be16(const unsigned char* p)
{
    return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
}

static void ff_release(FfCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

/* The header and every pixel row into frame0. The row buffer holds one row of
   samples, so the file never sits in memory whole. */
static LoadStatus ff_decode(FfCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(c->w > 0 && c->h > 0);

    size_t row_bytes = (size_t)c->w * 8;
    unsigned char* row = (unsigned char*)heap_alloc(row_bytes);
    if (!row) {
        util_set_error("out of memory for a farbfeld row of %u pixels", c->w);
        return LOAD_ERROR;
    }

    unsigned char* raster = (unsigned char*)heap_alloc((size_t)c->w * (size_t)c->h * 4);
    if (!raster) {
        free(row);
        util_set_error("out of memory for the farbfeld image %dx%d", c->w, c->h);
        return LOAD_ERROR;
    }

    alpha_state state = ALPHA_NO;
    size_t rows_read = 0;

    for (int y = 0; y < c->h; ++y) {
        if (cancel && cancel(cancel_cookie)) {
            free(row);
            free(raster);
            return LOAD_CANCELLED;
        }
        if (source_read(&c->src, row, row_bytes) < row_bytes) {
            free(row);
            free(raster);
            util_set_error("the farbfeld file ends after %u of its %u rows",
                           (unsigned)rows_read, (unsigned)c->h);
            return LOAD_ERROR;
        }
        ++rows_read;

        for (int x = 0; x < c->w; ++x) {
            const unsigned char* s = row + (size_t)x * 8;
            unsigned char r = (unsigned char)(ff_be16(s)     / 257);
            unsigned char g = (unsigned char)(ff_be16(s + 2) / 257);
            unsigned char b = (unsigned char)(ff_be16(s + 4) / 257);
            unsigned char a = (unsigned char)(ff_be16(s + 6) / 257);

            if (a < 255) state = ALPHA_YES;

            size_t i = ((size_t)y * (size_t)c->w + (size_t)x) * 4;
            raster[i]     = b;
            raster[i + 1] = g;
            raster[i + 2] = r;
            raster[i + 3] = a;
        }
    }

    free(row);

    if (!image_set(&c->frame0, c->w, c->h, raster, state)) {
        util_set_error("out of memory for the farbfeld image %dx%d", c->w, c->h);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_ff_open(ByteSource* src, const LoaderOptions* opts,
                       CancelCheckFn cancel, void* cancel_cookie,
                       LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }

    FfCtx* c = (FfCtx*)heap_alloc_zero(sizeof(FfCtx));
    if (!c) {
        util_set_error("out of memory for the farbfeld context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { ff_release(c); return LOAD_CANCELLED; }

    unsigned char head[FF_HEADER_BYTES];
    if (source_read(&c->src, head, sizeof head) < sizeof head) {
        util_set_error("the farbfeld header is shorter than %u bytes",
                       (unsigned)FF_HEADER_BYTES);
        ff_release(c);
        return LOAD_ERROR;
    }

    if (memcmp(head, FF_MAGIC, sizeof(FF_MAGIC)) != 0) {
        util_set_error("the farbfeld magic \"farbfeld\" is missing");
        ff_release(c);
        return LOAD_ERROR;
    }

    unsigned int w = ff_be32(head + 8);
    unsigned int h = ff_be32(head + 12);
    if (w == 0 || h == 0 || w > (unsigned int)INT_MAX || h > (unsigned int)INT_MAX ||
        (size_t)w > SIZE_MAX / (size_t)h / 4) {
        util_set_error("farbfeld read the image as %ux%u", w, h);
        ff_release(c);
        return LOAD_ERROR;
    }
    c->w = (int)w;
    c->h = (int)h;

    LoadStatus st = ff_decode(c, cancel, cancel_cookie);
    if (st != LOAD_OK) { ff_release(c); return st; }

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_ff_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    FfCtx* c = (FfCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first farbfeld frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_ff_close(LoaderCtx* ctx_)
{
    ff_release((FfCtx*)ctx_);
}
