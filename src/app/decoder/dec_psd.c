#include "../definc.h"

#include "dec_psd.h"

#include <math.h>
#include <setjmp.h>
#include <string.h>

#include "../../external/libopenpsd/include/openpsd/psd.h"
#include "../../external/libjpeg-turbo/include/jpeglib.h"

#include "../util.h"
#include "../image.h"
#include "../pixel.h"         /* pixel_bgra */
#include "../stream.h"
#include "dec_psd_blend.h"
#include "dec_psd_extra.h"
#include "dec_psd_path.h"

/* --------------------------------------------------------------------------
   Photoshop documents (.psd, .psb): the "8BPS" header, the layer and mask
   section, then the flattened composite. libopenpsd parses the document and
   decodes a layer's channels when they are asked for; the file is fed to it
   through a custom stream built on the probe's handle, so the decoder never
   holds the whole file. Layer records run bottom-up in the file: the first is
   the bottom layer. The decoder's layer list is the display order the file
   means, top layer first. A record with channel data or a solid fill is a layer of the
   picture; group markers and adjustment layers are not. The canvas starts empty
   and each visible layer is put over it bottom-up with the blend mode, opacity,
   raster mask, vector mask, blending ranges and clipping the record carries. The
preview is the flattened composite, or the embedded thumbnail when there is none.
   doc/decoders/psd.md.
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
    int           doc_index;      /* [const] position of this layer in the document's records */
    int           blend;          /* [const] PSD_BLEND_* the record's fourcc names */
    char*         name;           /* [0..1] [owned] the name the file gives; NULL for none */
    bool          file_visible;   /* the visibility the file itself gives this layer */
    bool          clipped;        /* the record's clipping byte: painted only where its base is */
    int           opacity;        /* the record's opacity times the opacity of every group around it */
    bool          solid;          /* a fill record: painted with solid_r/g/b over its bounds */
    unsigned char solid_r, solid_g, solid_b;
    PsdMask       mask;           /* [const] the record's layer mask header */
    PsdBlendIf    ranges;         /* [owned] the record's blending ranges */
    PsdVectorMask vmask;          /* [const] the record's vector mask, borrowed from the document */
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
       layers inside it, any hidden group in the chain hides them, and the
       opacity of every group around a layer scales that layer's own opacity. */
    typedef struct PsdGroup {
        char* prefix;   /* [1..1] [owned] "Outer/Inner/" of this group */
        bool  hidden;   /* the file hides this group */
        int   opacity;  /* the opacity the group carries, 0..255 */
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

    /* Records go bottom to top, so the group stack is only correct when read in
       that order; the list is flipped afterwards. */
    for (int i = 0; i < total; ++i) {
        psd_layer_features_t features;
        if (psd_document_get_layer_features(c->doc, i, &features) != PSD_OK) continue;

        uint8_t flags = 0, opacity = 255;
        psd_document_get_layer_properties(c->doc, i, &opacity, &flags);
        bool own_visible = (flags & PSD_FLAG_HIDDEN) == 0;

        const uint8_t* raw_name = NULL;
        size_t name_len = 0;
        psd_document_get_layer_name(c->doc, i, &raw_name, &name_len);
        char* own_name = (raw_name && name_len)
                       ? heap_dup_n((const char*)raw_name, name_len) : NULL;

        if (features.is_group_start) {
            const char* parent = depth ? stack[depth - 1].prefix : NULL;
            stack[depth].prefix  = psd_path_join(parent, own_name);
            stack[depth].hidden  = !own_visible;
            stack[depth].opacity = opacity;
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
        psd_document_get_layer_channel_count(c->doc, i, &channels);

        const uint8_t* extra  = NULL;
        uint64_t      extra_n = 0;
        psd_document_get_layer_extra_data(c->doc, i, &extra, &extra_n);

        PsdMask       mask;
        PsdBlendIf    ranges;
        PsdFill       fill;
        PsdVectorMask vmask;
        psd_extra_read(extra, (size_t)extra_n, &mask, &ranges, &fill, &vmask);

        /* A record without planes is a layer of the picture only when it fills
           an area by itself. */
        if (channels == 0 && !fill.solid) {
            free(own_name);
            continue;
        }

        uint32_t sig = 0, key = 0;
        psd_document_get_layer_blend_mode(c->doc, i, &sig, &key);

        uint8_t clipping = 0;
        psd_document_get_layer_clipping(c->doc, i, &clipping);

        int eff = opacity;
        for (int d = 0; d < depth; ++d)
            eff = (int)lroundf((float)eff * (float)stack[d].opacity / 255.0f);

        list[count].doc_index    = i;
        list[count].blend        = psd_blend_from_key(key);
        list[count].file_visible = own_visible && hidden == 0;
        list[count].clipped      = clipping != 0;
        list[count].opacity      = eff;
        list[count].solid        = fill.solid;
        list[count].solid_r      = fill.r;
        list[count].solid_g      = fill.g;
        list[count].solid_b      = fill.b;
        list[count].mask         = mask;
        list[count].ranges       = ranges;
        list[count].vmask        = vmask;
        list[count].name         = psd_path_join(depth ? stack[depth - 1].prefix
                                                      : NULL, own_name);
        free(own_name);
        ++count;
    }

    for (int d = 0; d < depth; ++d) free(stack[d].prefix);
    free(stack);

    /* Top layer first, the order the rest of the viewer uses. */
    for (int a = 0, b = count - 1; a < b; ++a, --b) {
        PsdLayer swap = list[a];
        list[a] = list[b];
        list[b] = swap;
    }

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

static unsigned psd_be32(const uint8_t* p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

typedef struct ThumbErr {
    struct jpeg_error_mgr pub;
    jmp_buf               jump;
} ThumbErr;

static void thumb_fail(j_common_ptr cinfo)
{
    ThumbErr* e = (ThumbErr*)cinfo->err;
    longjmp(e->jump, 1);
}

static void thumb_silent(j_common_ptr cinfo, int msg_level)
{
    (void)cinfo; (void)msg_level;
}

/* The JFIF block of a thumbnail resource as an Image. */
static bool psd_jpeg_image(const uint8_t* data, size_t len, Application* app, Image* out)
{
    struct jpeg_decompress_struct jpeg;
    ThumbErr err;

    jpeg.err = jpeg_std_error(&err.pub);
    err.pub.error_exit   = thumb_fail;
    err.pub.emit_message = thumb_silent;

    if (setjmp(err.jump)) { jpeg_destroy_decompress(&jpeg); return false; }
    jpeg_create_decompress(&jpeg);

    jpeg_mem_src(&jpeg, data, (unsigned long)len);

    if (jpeg_read_header(&jpeg, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }

    jpeg_start_decompress(&jpeg);

    int w = (int)jpeg.output_width, h = (int)jpeg.output_height;
    int comps = (int)jpeg.output_components;
    if (w <= 0 || h <= 0 || comps < 1 || comps > 4) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }

    if (!image_alloc(out, w, h, ALPHA_NO)) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }

    size_t row_bytes = (size_t)comps * (size_t)w;
    unsigned char* scratch = (unsigned char*)heap_alloc(row_bytes);
    if (!scratch) {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }

    bool ok = true;
    for (int y = 0; y < h; ++y) {
        JSAMPROW row = (JSAMPROW)scratch;
        if (jpeg_read_scanlines(&jpeg, &row, 1) != 1) { ok = false; break; }
        pixel_bgra* dst = &out->bgra[(size_t)y * (size_t)w];
        for (int x = 0; x < w; ++x) {
            unsigned r = row[x * (size_t)comps + 0];
            unsigned g = comps > 1 ? row[x * (size_t)comps + 1] : r;
            unsigned b = comps > 2 ? row[x * (size_t)comps + 2] : r;
            dst[x] = pixel_bgra_of(b, g, r, 255);
        }
    }

    free(scratch);
    jpeg_finish_decompress(&jpeg);
    jpeg_destroy_decompress(&jpeg);
    return ok;
}

/* The embedded thumbnail of the document as an Image, false when it carries
   none. Resource 1036 stores raw pixels in RGB order, 1033 in BGR order. */
static bool psd_thumbnail_image(PsdCtx* c, Image* out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    size_t count = 0;
    psd_document_get_resource_count(c->doc, &count);

    for (size_t i = 0; i < count; ++i) {
        uint16_t id = 0;
        const uint8_t* data = NULL;
        uint64_t      len = 0;
        if (psd_document_get_resource(c->doc, i, &id, &data, &len) != PSD_OK) continue;
        if (id != 1036 && id != 1033) continue;
        if (!data || len < 28) continue;

        image_init(out, c->app);

        unsigned format      = psd_be32(data);
        int width            = (int)psd_be32(data + 4);
        int height           = (int)psd_be32(data + 8);
        unsigned widthbytes  = psd_be32(data + 12);
        unsigned total       = psd_be32(data + 16);
        if (width <= 0 || height <= 0) { image_fini(out); return false; }

        const uint8_t* body  = data + 28;
        size_t         avail = (size_t)len - 28;

        if (format == 1) {
            size_t used = total && total <= avail ? (size_t)total : avail;
            if (!psd_jpeg_image(body, used, c->app, out)) { image_fini(out); return false; }
            return true;
        }

        pixel_bgra* px = (pixel_bgra*)heap_alloc_zero((size_t)width * (size_t)height * sizeof(pixel_bgra));
        if (!px) { image_fini(out); return false; }

        bool bgr = (id == 1033);
        for (int y = 0; y < height; ++y) {
            const uint8_t* row = body + (size_t)y * (size_t)widthbytes;
            if ((size_t)y * (size_t)widthbytes + (size_t)width * 3u > avail) break;
            for (int x = 0; x < width; ++x) {
                unsigned r = bgr ? row[x * 3u + 2] : row[x * 3u + 0];
                unsigned g = row[x * 3u + 1];
                unsigned b = bgr ? row[x * 3u + 0] : row[x * 3u + 2];
                px[(size_t)y * (size_t)width + (size_t)x] = pixel_bgra_of(b, g, r, 255);
            }
        }

        if (!image_set(out, width, height, px, ALPHA_NO)) { free(px); image_fini(out); return false; }
        return true;
    }

    return false;
}

/* A sample of a plane of the document's bit depth: 1-bit planes are packed
   eight pixels to a byte, most significant bit first. */
static int psd_plane_sample(const uint8_t* p, size_t index, int depth, size_t len)
{
    if (!p) return 255;

    if (depth == 1) {
        size_t byte = index >> 3;
        if (byte >= len) return 0;
        return (p[byte] & (1u << (7 - (index & 7u)))) ? 255 : 0;
    }
    if (depth == 16) {
        if (index * 2 + 1 >= len) return 0;
        unsigned v = ((unsigned)p[index * 2] << 8) | p[index * 2 + 1];
        return (int)((v * 255u + 32767u) / 65535u);
    }
    if (depth == 32) {
        if (index * 4 + 3 >= len) return 0;
        union { unsigned u; float f; } cvt;
        cvt.u = ((unsigned)p[index * 4] << 24) | ((unsigned)p[index * 4 + 1] << 16) |
                ((unsigned)p[index * 4 + 2] << 8) | p[index * 4 + 3];
        float v = cvt.f;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        return (int)lroundf(v * 255.0f);
    }
    if (index >= len) return 0;
    return p[index];
}

/* The mask plane (-3 preferred, else -2) of a record, or NULL when it carries
   none. Its length is returned in `out_len`. */
static const uint8_t* psd_mask_plane(PsdCtx* c, int doc_index, size_t* out_len)
{
    app_assert(c != NULL);
    app_assert(out_len != NULL);

    size_t channels = 0;
    psd_document_get_layer_channel_count(c->doc, doc_index, &channels);

    const uint8_t* fallback = NULL;
    uint64_t      fallback_len = 0;

    for (size_t i = 0; i < channels; ++i) {
        int16_t  id = 0;
        const uint8_t* data = NULL;
        uint64_t  len = 0;
        if (psd_document_get_layer_channel_data(c->doc, doc_index, i, &id, &data, &len, NULL) != PSD_OK)
            continue;

        if (id == -3) { *out_len = (size_t)len; return data; }
        if (id == -2) { fallback = data; fallback_len = len; }
    }

    *out_len = (size_t)fallback_len;
    return fallback;
}

/* The raster mask of a record at a layer-local pixel: 255 when there is no
   mask, the mask value inside the mask rectangle and the rectangle's default
   colour outside it. */
static int psd_mask_alpha(const PsdLayer* l, const uint8_t* plane, size_t plane_len,
                         int depth, long long lw, long long left, long long top,
                         long long lx, long long ly)
{
    if (!l->mask.present || l->mask.disabled) return 255;

    int v;
    if (l->mask.relative) {
        v = (lx < l->mask.left || lx >= l->mask.right ||
             ly < l->mask.top  || ly >= l->mask.bottom)
            ? l->mask.default_value
            : (plane ? psd_plane_sample(plane, (size_t)ly * (size_t)lw + (size_t)lx,
                                        depth, plane_len) : 255);
    } else {
        long long x = left + lx, y = top + ly;
        v = (x < l->mask.left || x >= l->mask.right ||
             y < l->mask.top  || y >= l->mask.bottom)
            ? l->mask.default_value
            : (plane ? psd_plane_sample(plane, (size_t)ly * (size_t)lw + (size_t)lx,
                                        depth, plane_len) : 255);
    }

    return l->mask.inverted ? 255 - v : v;
}

/* The vector mask of a record rasterized over its bounds, or NULL when the
   record has none. */
static unsigned char* psd_vector_alpha(PsdCtx* c, int index, long long lw, long long lh)
{
    const PsdVectorMask* vm = &c->layers[index].vmask;
    if (!vm->data || vm->len == 0 || vm->disabled) return NULL;

    unsigned char* mask = (unsigned char*)heap_alloc_zero((size_t)lw * (size_t)lh);
    if (!mask) return NULL;

    if (!psd_path_mask(vm->data, vm->len, (int)lw, (int)lh, mask)) {
        free(mask);
        return NULL;
    }

    if (vm->inverted) {
        for (size_t i = 0; i < (size_t)lw * (size_t)lh; ++i) mask[i] = (unsigned char)(255 - mask[i]);
    }
    return mask;
}

/* One layer put over the canvas with its blend mode, its opacity, its masks and
   the coverage of the base layer it is clipped to. */
static bool psd_paint_layer(PsdCtx* c, pixel_bgra* canvas, int index,
                            uint8_t** scratch, size_t* scratch_cap,
                            uint8_t* coverage)
{
    app_assert(c != NULL);
    app_assert(canvas != NULL);

    const PsdLayer* layer = &c->layers[index];

    int32_t top = 0, left = 0, bottom = 0, right = 0;
    if (psd_document_get_layer_bounds(c->doc, layer->doc_index, &top, &left, &bottom, &right) != PSD_OK) {
        util_set_error("openpsd could not read the bounds of psd layer %d", index);
        return false;
    }

    long long lw = (long long)right - left;
    long long lh = (long long)bottom - top;
    if (lw <= 0 || lh <= 0) return true;

    int depth = 8;
    uint16_t raw_depth = 8;
    psd_document_get_depth(c->doc, &raw_depth);
    depth = (int)raw_depth;

    if (!layer->solid) {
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

        psd_status_t st = psd_document_render_layer_rgba8(c->doc, layer->doc_index,
                                                          *scratch, need, NULL);
        if (st != PSD_OK) {
            util_set_error("openpsd could not decode psd layer %d: %s", index, psd_error_string(st));
            return false;
        }
    }

    const uint8_t* mask_plane = NULL;
    size_t mask_len = 0;
    if (layer->mask.present && !layer->mask.disabled)
        mask_plane = psd_mask_plane(c, layer->doc_index, &mask_len);

    unsigned char* vector = psd_vector_alpha(c, index, lw, lh);

    int x0 = left   > 0 ? left   : 0;
    int y0 = top    > 0 ? top    : 0;
    int x1 = right  < c->w ? right  : c->w;
    int y1 = bottom < c->h ? bottom : c->h;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            long long lx = x - left, ly = y - top;
            pixel_bgra* cv = &canvas[(size_t)y * (size_t)c->w + (size_t)x];

            int r = 0, g = 0, b = 0, a = 0;
            if (layer->solid) {
                r = layer->solid_r; g = layer->solid_g; b = layer->solid_b; a = 255;
            } else {
                const uint8_t* l = *scratch + ((size_t)ly * (size_t)lw + (size_t)lx) * 4u;
                r = l[0]; g = l[1]; b = l[2]; a = l[3];
            }

            /* The blending ranges move the value of every channel of the record
               from its source range into its destination range. */
            r = psd_blend_if_map(&layer->ranges, 0, r);
            g = psd_blend_if_map(&layer->ranges, 1, g);
            b = psd_blend_if_map(&layer->ranges, 2, b);

            a = (int)lroundf((float)a * (float)layer->opacity / 255.0f);
            a = (int)lroundf((float)a * (float)psd_mask_alpha(layer, mask_plane, mask_len,
                                                             depth, lw, left, top, lx, ly) / 255.0f);
            if (vector)
                a = (int)lroundf((float)a * (float)vector[(size_t)ly * (size_t)lw + (size_t)lx] / 255.0f);
            if (layer->clipped && coverage)
                a = (int)lroundf((float)a * (float)coverage[(size_t)y * (size_t)c->w + (size_t)x] / 255.0f);

            pixel_bgra painted = pixel_bgra_of(b, g, r, 255);
            *cv = psd_composite_pixel(*cv, painted, a, layer->blend, x, y);

            if (coverage) {
                size_t at = (size_t)y * (size_t)c->w + (size_t)x;
                if (a > coverage[at]) coverage[at] = (uint8_t)a;
            }
        }
    }

    free(vector);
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

        /* The painted alpha per pixel: a layer marked as clipped is only painted
           where its base layer (and the layers clipped to it) already are. */
        uint8_t* coverage = (uint8_t*)heap_alloc_zero((size_t)c->w * (size_t)c->h);
        if (!coverage) {
            util_set_error("out of memory for the psd clipping coverage");
            free(canvas);
            return false;
        }

        ok = true;
        for (int i = c->count - 1; i >= 0; --i) {
            if (!psd_layer_visible(c, i, want, want_count)) continue;
            if (!psd_paint_layer(c, canvas, i, &scratch, &scratch_cap, coverage)) { ok = false; break; }
        }
        free(coverage);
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

    /* The preview: the flattened composite plane when the document carries one,
    otherwise the embedded thumbnail. Neither is kept. */
    if (sink) {
        Image thumb;
        image_init(&thumb, c->app);
        bool have = false;

        pixel_bgra* px = (pixel_bgra*)heap_alloc_zero((size_t)c->w * (size_t)c->h * sizeof(pixel_bgra));
        if (px && psd_composite_pixels(c, px)) {
            bool alpha = false;
            for (size_t i = 0; i < (size_t)c->w * (size_t)c->h; ++i) {
                if (pixel_bgra_geta(px[i]) < 255) { alpha = true; break; }
            }
            have = image_set(&thumb, c->w, c->h, px, alpha ? ALPHA_YES : ALPHA_NO);
        } else {
            free(px);
        }

        if (!have) have = psd_thumbnail_image(c, &thumb);

        if (have) sink(sink_cookie, &thumb);
        image_fini(&thumb);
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

    for (int i = 0; i < c->count; ++i) {
        free(c->layers[i].name);
        psd_blend_if_free(&c->layers[i].ranges);
    }
    free(c->layers);

    image_fini(&c->frame0);
    source_close(&c->src);
    free(c);
}
