#include "../definc.h"

#include "dec_wbmp.h"

#include <limits.h>
#include <string.h>

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   WBMP (.wbmp), the WAP wireless bitmap: the type field 0, an extended header
   of septets ("MBI" integers: 7 data bits per byte, bit 7 set when another
   septet follows, most significant first), then the width and the height as
   septets, then ceil(width/8) * height bitmap bytes - 1 bit per pixel, MSB
   first, every row padded to a byte boundary, 0 black and 1 white. The rows
   are read one at a time, so only the decoded image and one row are resident.
   doc/decoders/wbmp.md.
   -------------------------------------------------------------------------- */

#define WBMP_MAX_SEPTETS 5

typedef struct WbmpCtx {
    ByteSource    src;        /* [owned] the handle the probe opened */
    Application*  app;        /* [1..1] [const] the app its Images are booked on */
    bool          streaming;  /* LoaderOptions.stream_frames */
    Image         frame0;     /* [owned] the decoded image, kept until handed over */
    int           w, h;       /* the dimensions the header declared */
    size_t        row_bytes;  /* bytes of one padded bitmap row */
} WbmpCtx;

/* One septet number off the stream. false on a truncated or malformed one,
   with the reason in util_last_error(). */
static bool read_septet(ByteSource* src, unsigned int* out, const char* what)
{
    unsigned int value = 0;
    int count = 0;

    for (;;) {
        unsigned char b;
        if (source_read(src, &b, 1) < 1) {
            util_set_error("the wbmp %s runs past the end of the file", what);
            return false;
        }
        if (++count > WBMP_MAX_SEPTETS) {
            util_set_error("the wbmp %s is encoded in more than %d septets",
                           what, WBMP_MAX_SEPTETS);
            return false;
        }
        if (count == 1 && b == 0) {
            util_set_error("the wbmp %s has a leading zero septet", what);
            return false;
        }
        value = (value << 7) | (unsigned int)(b & 0x7Fu);
        if (!(b & 0x80u)) { *out = value; return true; }
    }
}

/* The type field and the extended header. false with the reason recorded. */
static bool read_header(ByteSource* src, unsigned int* w, unsigned int* h)
{
    unsigned char type;
    if (source_read(src, &type, 1) < 1) {
        util_set_error("the wbmp header is empty");
        return false;
    }
    if (type != 0) {
        util_set_error("the wbmp type byte is %u, not 0", (unsigned)type);
        return false;
    }

    /* The extended header is a septet number of at least one byte: the septets
       run until one has bit 7 clear. Its value is not used. */
    for (;;) {
        unsigned char b;
        if (source_read(src, &b, 1) < 1) {
            util_set_error("the wbmp extended header runs past the end of the file");
            return false;
        }
        if (!(b & 0x80u)) break;
    }

    unsigned int width, height;
    if (!read_septet(src, &width,  "width"))  return false;
    if (!read_septet(src, &height, "height")) return false;

    if (width == 0 || height == 0 ||
        width > (unsigned int)INT_MAX || height > (unsigned int)INT_MAX ||
        (size_t)width > SIZE_MAX / (size_t)height / 4) {
        util_set_error("wbmp read the image as %ux%u", width, height);
        return false;
    }

    *w = (unsigned)width;
    *h = (unsigned)height;
    return true;
}

static void wbmp_release(WbmpCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

/* The bitmap into frame0: a row at a time, one bit per pixel. */
static LoadStatus wbmp_decode(WbmpCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(c->w > 0 && c->h > 0);

    unsigned char* row = (unsigned char*)heap_alloc(c->row_bytes);
    if (!row) {
        util_set_error("out of memory for a wbmp row of %u bytes", (unsigned)c->row_bytes);
        return LOAD_ERROR;
    }

    unsigned char* raster = (unsigned char*)heap_alloc((size_t)c->w * (size_t)c->h * 4);
    if (!raster) {
        free(row);
        util_set_error("out of memory for the wbmp image %dx%d", c->w, c->h);
        return LOAD_ERROR;
    }

    size_t rows_read = 0;
    for (int y = 0; y < c->h; ++y) {
        if (cancel && cancel(cancel_cookie)) {
            free(row);
            free(raster);
            return LOAD_CANCELLED;
        }
        if (source_read(&c->src, row, c->row_bytes) < c->row_bytes) {
            free(row);
            free(raster);
            util_set_error("the wbmp file ends after %u of its %u rows",
                           (unsigned)rows_read, (unsigned)c->h);
            return LOAD_ERROR;
        }
        ++rows_read;

        for (int x = 0; x < c->w; ++x) {
            unsigned char bit = (unsigned char)((row[x >> 3] >> (7 - (x & 7))) & 1u);
            unsigned char v = (unsigned char)(bit ? 255 : 0);

            size_t i = ((size_t)y * (size_t)c->w + (size_t)x) * 4;
            raster[i]     = v;   /* b */
            raster[i + 1] = v;   /* g */
            raster[i + 2] = v;   /* r */
            raster[i + 3] = 255; /* a */
        }
    }

    free(row);

    if (!image_set(&c->frame0, c->w, c->h, raster, ALPHA_NO)) return LOAD_ERROR;
    return LOAD_OK;
}

LoadStatus dec_wbmp_open(ByteSource* src, const LoaderOptions* opts,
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

    WbmpCtx* c = (WbmpCtx*)heap_alloc_zero(sizeof(WbmpCtx));
    if (!c) {
        util_set_error("out of memory for the wbmp context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { wbmp_release(c); return LOAD_CANCELLED; }

    unsigned int w = 0, h = 0;
    if (!read_header(&c->src, &w, &h)) { wbmp_release(c); return LOAD_ERROR; }
    c->w         = (int)w;
    c->h         = (int)h;
    c->row_bytes = ((size_t)w + 7) / 8;

    LoadStatus st = wbmp_decode(c, cancel, cancel_cookie);
    if (st != LOAD_OK) { wbmp_release(c); return st; }

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_wbmp_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    WbmpCtx* c = (WbmpCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first wbmp frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_wbmp_close(LoaderCtx* ctx_)
{
    wbmp_release((WbmpCtx*)ctx_);
}
