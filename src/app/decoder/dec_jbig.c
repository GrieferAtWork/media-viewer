#include "../definc.h"

#include "dec_jbig.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* _LIB keeps jbig.h's prototypes plain: libjbig.lib is linked statically, and
   without it the header decorates them with dllimport when _MT and _DLL are set.
   src\external\libjbig\build.bat passes the same define to the library itself. */
#ifndef _LIB
#define _LIB
#endif
#include "../../external/libjbig/include/jbig.h"

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   libjbig (JBIG-KIT), delivering the whole picture as 8-bit BGRA. The file is
   fed to jbg_dec_in in blocks through the handle the probe opened, so the
   cancel predicate is consulted before every block. One BIE is one image, so
   playback never advances on its own. doc/decoders.md.
   -------------------------------------------------------------------------- */

#define JBIG_READ_BLOCK 4096
#define JBIG_MAX_PLANES 8     /* a JBIG image carries one bit plane per bit */

typedef struct JbigCtx {
    ByteSource         src;            /* [owned] the handle the probe opened */
    Application*       app;            /* [1..1] [const] the app its Images are booked on */
    struct jbg_dec_state dec;          /* [1..1] released by jbg_dec_free in close */
    int                planes;         /* bit planes of the decoded image, 1..JBIG_MAX_PLANES */
    bool               streaming;      /* LoaderOptions.stream_frames */
    Image              frame0;         /* [owned] the decoded image, kept until handed over */
    CancelCheckFn      cancel;         /* [0..1] the predicate of the call in flight */
    void*              cancel_cookie;
    bool               read_any;       /* at least one byte of the file was read */
} JbigCtx;

static void jbig_release(JbigCtx* c)
{
    app_assert(c != NULL);
    jbg_dec_free(&c->dec);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

/* Feed the stream until libjbig has read a complete BIE. */
static LoadStatus jbig_feed(JbigCtx* c)
{
    app_assert(c != NULL);

    unsigned char block[JBIG_READ_BLOCK];
    for (;;) {
        if (c->cancel && c->cancel(c->cancel_cookie)) return LOAD_CANCELLED;

        size_t got = source_read(&c->src, block, sizeof block);
        if (got == 0) {
            if (!c->read_any) util_set_error("the JBIG file is empty");
            else util_set_error("libjbig could not decode the JBIG image: "
                                "the stream ends before the image is complete");
            return LOAD_ERROR;
        }
        c->read_any = true;

        int r = jbg_dec_in(&c->dec, block, got, NULL);
        if (r == JBG_EAGAIN) continue;                  /* more bytes still needed */
        if (r == JBG_EOK || r == JBG_EOK_INTR) return LOAD_OK;
        util_set_error("libjbig could not decode the JBIG image: %s",
                       jbg_strerror(r, JBG_EN));
        return LOAD_ERROR;
    }
}

/* The decoded bit planes as BGRA: plane 0 holds the most significant bit of the
   pixel value, so the planes stack into a gray level. A bi-level picture carries
   ink in a set bit (1 black, 0 background); a multi-plane one carries the pixel
   value itself (0 black, all planes set white). */
static LoadStatus jbig_raster(JbigCtx* c, Image* out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    int w = (int)jbg_dec_getwidth(&c->dec);
    int h = (int)jbg_dec_getheight(&c->dec);
    if (w <= 0 || h <= 0) {
        util_set_error("libjbig read the JBIG image as %dx%d", w, h);
        return LOAD_ERROR;
    }

    const unsigned char* plane[JBIG_MAX_PLANES];
    for (int p = 0; p < c->planes; ++p) {
        plane[p] = jbg_dec_getimage(&c->dec, p);
        if (!plane[p]) {
            util_set_error("libjbig decoded no bit plane %d of the JBIG image", p);
            return LOAD_ERROR;
        }
    }

    size_t   pixels    = (size_t)w * (size_t)h;
    size_t   line_bytes = (size_t)((w + 7) / 8);
    unsigned scale     = (1u << (unsigned)c->planes) - 1u;

    unsigned char* raster = (unsigned char*)heap_alloc(pixels * 4);
    if (!raster) {
        util_set_error("out of memory for the JBIG image %dx%d", w, h);
        return LOAD_ERROR;
    }

    for (int y = 0; y < h; ++y) {
        if (c->cancel && c->cancel(c->cancel_cookie)) {
            free(raster);
            return LOAD_CANCELLED;
        }
        for (int x = 0; x < w; ++x) {
            unsigned v = 0;
            for (int p = 0; p < c->planes; ++p) {
                unsigned char byte = plane[p][(size_t)y * line_bytes + ((size_t)x >> 3)];
                v = (v << 1) | (unsigned)((byte >> (7 - (x & 7))) & 1u);
            }
            unsigned gray = (c->planes == 1) ? (v ? 0u : 255u)
                                            : v * 255u / scale;
            size_t i      = ((size_t)y * (size_t)w + (size_t)x) * 4;
            raster[i]     = (unsigned char)gray;
            raster[i + 1] = (unsigned char)gray;
            raster[i + 2] = (unsigned char)gray;
            raster[i + 3] = 255;
        }
    }

    if (!image_set(out, w, h, raster, ALPHA_NO)) {
        util_set_error("out of memory for the JBIG image %dx%d", w, h);
        return LOAD_ERROR;
    }
    return LOAD_OK;
}

LoadStatus dec_jbig_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    JbigCtx* c = (JbigCtx*)heap_alloc_zero(sizeof(JbigCtx));
    if (!c) {
        util_set_error("out of memory for the JBIG context");
        return LOAD_ERROR;
    }
    c->src           = *src;
    c->app           = opts ? opts->app : NULL;
    c->streaming     = opts ? opts->stream_frames : true;
    c->cancel        = cancel;
    c->cancel_cookie = cancel_cookie;
    jbg_dec_init(&c->dec);
    image_init(&c->frame0, c->app);

    LoadStatus st = jbig_feed(c);
    if (st != LOAD_OK) { jbig_release(c); return st; }

    c->planes = jbg_dec_getplanes(&c->dec);
    if (c->planes < 1 || c->planes > JBIG_MAX_PLANES) {
        util_set_error("libjbig read the JBIG image with %d bit planes; up to %d are decoded",
                       c->planes, JBIG_MAX_PLANES);
        jbig_release(c);
        return LOAD_ERROR;
    }

    st = jbig_raster(c, &c->frame0);
    if (st != LOAD_OK) { jbig_release(c); return st; }

    info->width    = c->frame0.w;
    info->height   = c->frame0.h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_jbig_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    JbigCtx* c = (JbigCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    c->cancel = cancel;
    c->cancel_cookie = cancel_cookie;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first JBIG frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_jbig_close(LoaderCtx* ctx_)
{
    jbig_release((JbigCtx*)ctx_);
}
