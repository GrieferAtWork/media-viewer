#include "definc.h"
//

#include "dec_svg.h"

#include <string.h>

/* nanosvg's internals convert between float and double throughout. */
#pragma warning(disable: 4244)
#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "../external/nanosvg/src/nanosvg.h"
#include "../external/nanosvg/src/nanosvgrast.h"
#pragma warning(default: 4244)

#include "util.h"
#include "image.h"
#include "mediatype.h"
#include "stream.h"

/*
   SVG handler: open reads the file and hands it to nanosvg in full; the parsed
   geometry is the only thing kept. Every paint rasterizes the region it is
   about to show, so no full-resolution bitmap is ever resident.

   nanosvg's rasterizer keeps coordinates in 1024ths of a device pixel and
   stores them in ints. The transform caps a vector's zoom so the raster region
   plus the shapes that stick out of it stay inside that range; the rasterizer
   clamps the scale as its own guard against a request beyond it.
*/

typedef struct SvgCtx {
    NSVGimage* image;
    int w, h;                /* natural size at zoom 1, in device pixels */
    double extent;           /* longest side of the drawing, in vector units */
} SvgCtx;

#ifndef WITHOUT_TESTS
static long long g_test_raster_allocs = 0;
static int g_test_last_raster_w = 0;
static int g_test_last_raster_h = 0;
#endif // !WITHOUT_TESTS


static void svg_release(SvgCtx* c)
{
    app_assert(c != NULL);
    nsvgDelete(c->image);
    free(c);
}

LoadStatus dec_svg_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    (void)opts;
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    Buf text;
    buf_init(&text);

    unsigned char chunk[4096];
    size_t got;
    while ((got = source_read(src, chunk, sizeof chunk)) > 0) {
        if (cancel && cancel(cancel_cookie)) {
            buf_free(&text);
            source_close(src);
            return LOAD_CANCELLED;
        }
        if (!buf_reserve(&text, text.len + got)) {
            buf_free(&text);
            source_close(src);
            util_set_error("the svg file is too large to hold in memory");
            return LOAD_ERROR;
        }
        buf_append(&text, chunk, got);
    }

    bool seekable = src->seekable;
    source_close(src);

    if (text.len == 0) {
        buf_free(&text);
        util_set_error("the svg file is empty");
        return LOAD_ERROR;
    }

    char* body = buf_take(&text);              /* NUL-terminated, owned here */
    NSVGimage* image = nsvgParse(body, "px", 96.0f);
    free(body);

    if (!image) {
        util_set_error("%s", nsvgParseError());
        return LOAD_ERROR;
    }

    SvgCtx* c = (SvgCtx*)heap_alloc_zero(sizeof(SvgCtx));
    if (!c) {
        nsvgDelete(image);
        util_set_error("could not allocate the svg context");
        return LOAD_ERROR;
    }

    c->image   = image;
    c->w       = (int)(image->width + 0.5f);
    c->h       = (int)(image->height + 0.5f);
    c->extent  = c->w > c->h ? (double)c->w : (double)c->h;
    if (c->extent < 1.0) c->extent = 1.0;

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_svg_raster(const LoaderCtx* ctx_, Image* out, const RasterRequest* req,
                          CancelCheckFn cancel, void* cancel_cookie)
{
    const SvgCtx* c = (const SvgCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(c->image != NULL);
    app_assert(out != NULL);
    app_assert(req != NULL);
    app_assert(req->dst_w > 0);
    app_assert(req->dst_h > 0);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    double scale = req->zoom;
    if (scale <= 0.0) {
        util_set_error("the svg raster was requested at zoom %g", req->zoom);
        return LOAD_ERROR;
    }
    /* nanosvg keeps device coordinates in an int counting 1024ths of a pixel.
       The transform never asks for a zoom past SVG_RASTERIZER_RANGE / extent;
       this is the handler's own bound for a request beyond it. */
    double limit = (double)SVG_RASTERIZER_RANGE / c->extent;
    if (scale > limit) scale = limit;

    unsigned char* held = out->bgra;
    if (!image_reuse(out, req->dst_w, req->dst_h)) return LOAD_ERROR;
#ifndef WITHOUT_TESTS
    if (out->bgra != held) ++g_test_raster_allocs;
#endif // !WITHOUT_TESTS

    /* Raster pixel (x, y) shows vector point
       (sub_x + x / scale, sub_y + y / scale): the region starts at the
       rasterizer's own origin, and nsvgRasterize clears the buffer first. */
    NSVGrasterizer* r = nsvgCreateRasterizer();
    if (!r) {
        util_set_error("could not create the svg rasterizer");
        return LOAD_ERROR;
    }

    nsvgRasterize(r, c->image, (float)(-req->sub_x * scale), (float)(-req->sub_y * scale),
                  (float)scale, out->bgra, req->dst_w, req->dst_h, req->dst_w * 4);
    nsvgDeleteRasterizer(r);

    pixels_to_bgra(out->bgra, (size_t)req->dst_w * (size_t)req->dst_h);

#ifndef WITHOUT_TESTS
    g_test_last_raster_w = req->dst_w;
    g_test_last_raster_h = req->dst_h;
#endif // !WITHOUT_TESTS
    return LOAD_OK;
}

void dec_svg_close(LoaderCtx* ctx_)
{
    svg_release((SvgCtx*)ctx_);
}

#ifndef WITHOUT_TESTS
long long test_svg_raster_alloc_count(void) { return g_test_raster_allocs; }

void test_svg_last_raster_size(int* w, int* h)
{
    if (w) *w = g_test_last_raster_w;
    if (h) *h = g_test_last_raster_h;
}
#endif // !WITHOUT_TESTS
