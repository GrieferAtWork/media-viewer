#include "../definc.h"

#include "dec_psd.h"

#include <math.h>
#include <string.h>

#include "../../external/libopenpsd/include/openpsd/psd.h"

#include "../util.h"
#include "../image.h"
#include "../pixel.h"         /* pixel_bgra */
#include "../stream.h"
#include "dec_psd_blend.h"

/* --------------------------------------------------------------------------
   Photoshop documents (.psd, .psb): the "8BPS" header, the layer and mask
   section, then the flattened composite. libopenpsd parses the document and
   decodes a layer's channels when they are asked for; the file is fed to it
   through a custom stream built on the probe's handle, so the decoder never
   holds the whole file. Layer records run bottom-up in the file: the first is
   the bottom layer. The decoder's layer list is the display order the file
   means, top layer first. A record with channel data is a layer of the
   picture; group markers and adjustment layers are not. The canvas starts empty
   and each visible layer is put over it bottom-up with the blend mode and the
   opacity the record carries. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

#define PSD_READ_BLOCK  4096
#define PSD_FLAG_HIDDEN 0x02u   /* layer flag bit 1: the file hides this layer */

/* The byte source libopenpsd reads through. The cancel predicate of the decode
   in progress is consulted before every block. */
typedef struct PsdStream {
    ByteSource*   src;       /* [1..1] the context's handle, borrowed */
    CancelCheckFn cancel;    /* [0..1] the predicate of the read in progress */
    void*         cookie;    /* [0..1] handed to it */
    bool          cancelled;
} PsdStream;

static int64_t psd_io_read(psd_stream_t* stream, void* buffer, size_t count, void* user)
{
    (void)stream;
    PsdStream* s = (PsdStream*)user;
    size_t got = 0;

    while (got < count) {
        if (s->cancel && s->cancel(s->cookie)) {
            s->cancelled = true;
            return (int64_t)got;
        }

        size_t want = count - got;
        if (want > PSD_READ_BLOCK) want = PSD_READ_BLOCK;

        size_t read = source_read(s->src, (unsigned char*)buffer + got, want);
        if (read == 0) return (int64_t)got;
        got += read;
    }
    return (int64_t)got;
}

static int64_t psd_io_write(psd_stream_t* stream, const void* buffer, size_t count, void* user)
{
    (void)stream; (void)buffer; (void)count; (void)user;
    return 0;   /* the document is only read */
}

static int64_t psd_io_seek(psd_stream_t* stream, int64_t offset, void* user)
{
    (void)stream;
    ByteSource* src = ((PsdStream*)user)->src;

    if (offset < 0) return -PSD_ERR_STREAM_SEEK;

    long long here = source_pos(src);
    if (here == offset) return offset;
    if (here >= 0 && here < offset)
        return source_skip(src, (size_t)(offset - here)) ? offset : -PSD_ERR_STREAM_EOF;
    return source_seek(src, (long long)offset) ? offset : -PSD_ERR_STREAM_SEEK;
}

static int64_t psd_io_tell(psd_stream_t* stream, void* user)
{
    (void)stream;
    return source_pos(((PsdStream*)user)->src);
}

typedef struct PsdLayer {
    int   doc_index;      /* [const] position of this layer in the document's records */
    int   blend;          /* [const] PSD_BLEND_* the record's fourcc names */
    char* name;           /* [0..1] [owned] the name the file gives; NULL for none */
    bool  file_visible;   /* the visibility the file itself gives this layer */
} PsdLayer;

typedef struct PsdCtx {
    ByteSource    src;        /* [owned] the handle the probe opened */
    Application*  app;        /* [1..1] [const] the app its Images are booked on */
    bool          streaming;  /* LoaderOptions.stream_frames */

    PsdStream     io;         /* [const] the callbacks libopenpsd reads through */
    psd_stream_t* stream;     /* [0..1] [owned] the reader the document was parsed from */
    psd_document_t* doc;      /* [0..1] [owned] the parsed document */

    int           w, h;       /* the document's dimensions */
    PsdLayer*     layers;     /* [owned] [0..count] in file order, top layer first */
    int           count;

    Image         frame0;     /* [owned] the composited picture */
} PsdCtx;

/* ----------------------------------------------------------------- layers */

/* "parent/child", or whichever of the two is missing. */
static char* psd_path_join(const char* parent, const char* child)
{
    if (!parent || !*parent) return child ? heap_strdup(child) : NULL;
    if (!child || !*child)   return heap_strdup(parent);

    size_t plen = strlen(parent), clen = strlen(child);
    char* out = (char*)heap_alloc(plen + clen + 2);
    if (!out) return NULL;

    memcpy(out, parent, plen);
    out[plen] = '/';
    memcpy(out + plen + 1, child, clen);
    out[plen + 1 + clen] = '\0';
    return out;
}

static bool psd_collect_layers(PsdCtx* c)
{
    app_assert(c != NULL);

    int32_t total = 0;
    psd_status_t st = psd_document_get_layer_count(c->doc, &total);
    if (st != PSD_OK) {
        util_set_error("openpsd could not read the layer list: %s", psd_error_string(st));
        return false;
    }
    if (total <= 0) { c->layers = NULL; c->count = 0; return true; }

    PsdLayer* list = (PsdLayer*)heap_alloc_zero((size_t)total * sizeof(PsdLayer));
    if (!list) {
        util_set_error("out of memory for the %d psd layers", total);
        return false;
    }

    /* Open groups, outermost first: the innermost one's path prefixes the
       layers inside it, and any hidden group in the chain hides them. */
    typedef struct PsdGroup {
        char* prefix;   /* [1..1] [owned] "Outer/Inner/" of this group */
        bool  hidden;   /* the file hides this group */
    } PsdGroup;

    PsdGroup* stack = (PsdGroup*)heap_alloc_zero((size_t)total * sizeof(PsdGroup));
    if (!stack) {
        util_set_error("out of memory for the psd group stack");
        free(list);
        return false;
    }

    int depth        = 0;
    int hidden       = 0;
    int count        = 0;

    for (int i = total - 1; i >= 0; --i) {
        psd_layer_features_t features;
        if (psd_document_get_layer_features(c->doc, i, &features) != PSD_OK) continue;

        uint8_t flags = 0;
        psd_document_get_layer_properties(c->doc, i, NULL, &flags);
        bool own_visible = (flags & PSD_FLAG_HIDDEN) == 0;

        const uint8_t* raw_name = NULL;
        size_t name_len = 0;
        psd_document_get_layer_name(c->doc, i, &raw_name, &name_len);
        char* own_name = (raw_name && name_len)
                       ? heap_dup_n((const char*)raw_name, name_len) : NULL;

        if (features.is_group_start) {
            const char* parent = depth ? stack[depth - 1].prefix : NULL;
            stack[depth].prefix = psd_path_join(parent, own_name);
            stack[depth].hidden = !own_visible;
            ++depth;
            if (!own_visible) ++hidden;
            free(own_name);
            continue;
        }
        if (features.is_group_end) {
            if (depth > 0) {
                --depth;
                if (stack[depth].hidden) --hidden;
                free(stack[depth].prefix);
                stack[depth].prefix = NULL;
            }
            free(own_name);
            continue;
        }

        size_t channels = 0;
        if (psd_document_get_layer_channel_count(c->doc, i, &channels) != PSD_OK ||
            channels == 0) {
            free(own_name);
            continue;
        }

        uint32_t sig = 0, key = 0;
        psd_document_get_layer_blend_mode(c->doc, i, &sig, &key);

        list[count].doc_index    = i;
        list[count].blend        = psd_blend_from_key(key);
        list[count].file_visible = own_visible && hidden == 0;
        list[count].name         = psd_path_join(depth ? stack[depth - 1].prefix
                                                      : NULL, own_name);
        free(own_name);
        ++count;
    }

    for (int d = 0; d < depth; ++d) free(stack[d].prefix);
    free(stack);

    c->layers = list;
    c->count  = count;
    return true;
}

static bool psd_layer_visible(const PsdCtx* c, int index, const LayerState* want, int want_count)
{
    if (!want || want_count <= 0 || index >= want_count) return c->layers[index].file_visible;
    return want[index].visible;
}

/* The flattened composite plane of the document as `w`x`h` BGRA pixels. False
   when the file carries none or the plane cannot be read. */
static bool psd_composite_pixels(PsdCtx* c, pixel_bgra* out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    const uint8_t* plane = NULL;
    uint64_t len = 0;
    if (psd_document_get_composite_image(c->doc, &plane, &len, NULL) != PSD_OK || !plane || !len)
        return false;

    size_t need = (size_t)c->w * (size_t)c->h * 4u;
    uint8_t* rgba = (uint8_t*)heap_alloc(need);
    if (!rgba) {
        util_set_error("out of memory for the psd composite");
        return false;
    }

    psd_status_t st = psd_document_render_composite_rgba8(c->doc, rgba, need, NULL);
    if (st != PSD_OK) {
        util_set_error("openpsd could not decode the psd composite: %s", psd_error_string(st));
        free(rgba);
        return false;
    }

    for (size_t i = 0; i < (size_t)c->w * (size_t)c->h; ++i)
        out[i] = pixel_bgra_of(rgba[i * 4 + 2], rgba[i * 4 + 1], rgba[i * 4], rgba[i * 4 + 3]);

    free(rgba);
    return true;
}

/* One layer put over the canvas with its blend mode and its own opacity. */
static bool psd_paint_layer(PsdCtx* c, pixel_bgra* canvas, int index,
                            uint8_t** scratch, size_t* scratch_cap)
{
    app_assert(c != NULL);
    app_assert(canvas != NULL);

    int32_t top = 0, left = 0, bottom = 0, right = 0;
    if (psd_document_get_layer_bounds(c->doc, c->layers[index].doc_index,
                                     &top, &left, &bottom, &right) != PSD_OK) {
        util_set_error("openpsd could not read the bounds of psd layer %d", index);
        return false;
    }

    long long lw = (long long)right - left;
    long long lh = (long long)bottom - top;
    if (lw <= 0 || lh <= 0) return true;

    size_t need = (size_t)lw * (size_t)lh * 4u;
    if (need > *scratch_cap) {
        free(*scratch);
        *scratch     = (uint8_t*)heap_alloc(need);
        *scratch_cap = need;
        if (!*scratch) {
            util_set_error("out of memory for psd layer %d", index);
            return false;
        }
    }

    psd_status_t st = psd_document_render_layer_rgba8(c->doc, c->layers[index].doc_index,
                                                      *scratch, need, NULL);
    if (st != PSD_OK) {
        util_set_error("openpsd could not decode psd layer %d: %s", index, psd_error_string(st));
        return false;
    }

    uint8_t opacity = 255;
    psd_document_get_layer_properties(c->doc, c->layers[index].doc_index, &opacity, NULL);

    int x0 = left   > 0 ? left   : 0;
    int y0 = top    > 0 ? top    : 0;
    int x1 = right  < c->w ? right  : c->w;
    int y1 = bottom < c->h ? bottom : c->h;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const uint8_t* l = *scratch + ((size_t)(y - top) * (size_t)lw + (size_t)(x - left)) * 4u;
            pixel_bgra* cv = &canvas[(size_t)y * (size_t)c->w + (size_t)x];

            int alpha = (int)lroundf((float)l[3] * (float)opacity / 255.0f);
            pixel_bgra layer = pixel_bgra_of(l[2], l[1], l[0], 255);

            *cv = psd_composite_pixel(*cv, layer, alpha, c->layers[index].blend, x, y);
        }
    }
    return true;
}

/* The canvas composed with the visibility the caller asks for. A document with
   no layers shows its flattened composite. */
static bool psd_compose(PsdCtx* c, const LayerState* want, int want_count)
{
    app_assert(c != NULL);

    pixel_bgra* canvas = (pixel_bgra*)heap_alloc_zero((size_t)c->w * (size_t)c->h * sizeof(pixel_bgra));
    if (!canvas) {
        util_set_error("out of memory for the %dx%d psd picture", c->w, c->h);
        return false;
    }

    bool ok;
    if (c->count > 0) {
        uint8_t* scratch     = NULL;
        size_t   scratch_cap = 0;
        ok = true;
        for (int i = c->count - 1; i >= 0; --i) {
            if (!psd_layer_visible(c, i, want, want_count)) continue;
            if (!psd_paint_layer(c, canvas, i, &scratch, &scratch_cap)) { ok = false; break; }
        }
        free(scratch);
    } else {
        ok = psd_composite_pixels(c, canvas);
    }

    if (!ok) { free(canvas); return false; }

    bool alpha = false;
    for (size_t i = 0; i < (size_t)c->w * (size_t)c->h; ++i) {
        if (pixel_bgra_geta(canvas[i]) < 255) { alpha = true; break; }
    }

    if (!image_set(&c->frame0, c->w, c->h, canvas, alpha ? ALPHA_YES : ALPHA_NO)) return false;
    return true;
}

static bool psd_report_layers(PsdCtx* c, const LayerState* want, int want_count, FrameInfo* info)
{
    app_assert(c != NULL);
    app_assert(info != NULL);

    if (c->count <= 0) { info->layers = NULL; info->layer_count = 0; return true; }

    LayerState* out = (LayerState*)heap_alloc_zero((size_t)c->count * sizeof(LayerState));
    if (!out) {
        util_set_error("out of memory for the %d psd layers", c->count);
        return false;
    }

    for (int i = 0; i < c->count; ++i) {
        out[i].visible      = psd_layer_visible(c, i, want, want_count);
        out[i].file_visible = c->layers[i].file_visible;
        if (c->layers[i].name) out[i].name = heap_strdup(c->layers[i].name);
    }

    info->layers      = out;
    info->layer_count = c->count;
    return true;
}

/* ------------------------------------------------------------ entry points */

LoadStatus dec_psd_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(opts != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    PsdCtx* c = (PsdCtx*)heap_alloc_zero(sizeof(PsdCtx));
    if (!c) {
        util_set_error("out of memory for the psd decoder");
        return LOAD_ERROR;
    }

    c->src      = *src;
    c->app      = opts->app;
    c->streaming = opts->stream_frames;
    image_init(&c->frame0, c->app);

    c->io.src      = &c->src;
    c->io.cancel   = cancel;
    c->io.cookie   = cancel_cookie;
    c->io.cancelled = false;

    psd_stream_vtable_t v = {0};
    v.read  = psd_io_read;
    v.write = psd_io_write;
    v.seek  = psd_io_seek;
    v.tell  = psd_io_tell;

    c->stream = psd_stream_create_custom(NULL, &v, &c->io);
    if (!c->stream) {
        util_set_error("openpsd could not open the byte source");
        dec_psd_close((LoaderCtx*)c);
        return LOAD_ERROR;
    }

    psd_status_t st = PSD_OK;
    c->doc = psd_parse_ex(c->stream, NULL, &st);
    if (!c->doc) {
        LoadStatus status = c->io.cancelled ? LOAD_CANCELLED : LOAD_ERROR;
        if (!c->io.cancelled)
            util_set_error("openpsd could not read the document: %s", psd_error_string(st));
        dec_psd_close((LoaderCtx*)c);
        return status;
    }

    uint32_t w = 0, h = 0;
    psd_document_get_dimensions(c->doc, &w, &h);
    c->w = (int)w;
    c->h = (int)h;

    if (c->w <= 0 || c->h <= 0) {
        util_set_error("openpsd read a psd document of %dx%d", c->w, c->h);
        dec_psd_close((LoaderCtx*)c);
        return LOAD_ERROR;
    }

    if (!psd_collect_layers(c)) { dec_psd_close((LoaderCtx*)c); return LOAD_ERROR; }

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_psd_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PsdCtx* c = (PsdCtx*)ctx_;
    app_assert(c != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    /* The flattened preview plane is a bonus: it goes to the sink straight away
       and is never kept. A document without one has no preview, which is not an
       error. */
    if (sink) {
        pixel_bgra* px = (pixel_bgra*)heap_alloc_zero((size_t)c->w * (size_t)c->h * sizeof(pixel_bgra));
        if (px && psd_composite_pixels(c, px)) {
            bool alpha = false;
            for (size_t i = 0; i < (size_t)c->w * (size_t)c->h; ++i) {
                if (pixel_bgra_geta(px[i]) < 255) { alpha = true; break; }
            }

            Image thumb;
            image_init(&thumb, c->app);
            if (image_set(&thumb, c->w, c->h, px, alpha ? ALPHA_YES : ALPHA_NO))
                sink(sink_cookie, &thumb);
            image_fini(&thumb);
        } else {
            free(px);
        }
    }

    return LOAD_OK;
}

LoadStatus dec_psd_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    PsdCtx* c = (PsdCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    const LayerState* want       = info ? info->layers : NULL;
    int               want_count = info ? info->layer_count : 0;

    if (!psd_compose(c, want, want_count)) return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first psd frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
        if (!psd_report_layers(c, want, want_count, info)) return LOAD_ERROR;
    }
    return LOAD_OK;
}

void dec_psd_close(LoaderCtx* ctx_)
{
    PsdCtx* c = (PsdCtx*)ctx_;
    if (!c) return;

    if (c->doc)    psd_document_free(c->doc);
    if (c->stream) psd_stream_destroy(c->stream);

    for (int i = 0; i < c->count; ++i) free(c->layers[i].name);
    free(c->layers);

    image_fini(&c->frame0);
    source_close(&c->src);
    free(c);
}
