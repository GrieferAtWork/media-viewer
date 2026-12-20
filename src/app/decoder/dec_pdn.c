#include "../definc.h"

#include "dec_pdn.h"
#include "dec_pdn_graph.h"

#include <math.h>
#include <setjmp.h>
#include <string.h>

#include "../../external/libpng/include/png.h"
#include "../../external/zlib/include/zlib.h"

#include "../util.h"
#include "../image.h"
#include "../pixel.h"    /* pixel_bgra */
#include "../stream.h"

/* --------------------------------------------------------------------------
   Paint.NET (.pdn): the ascii magic "PDN3", three little-endian bytes with the
   length of the UTF-8 XML header, that header, 00 01, then the .NET
   BinaryFormatter object graph (dec_pdn_graph.c) describing the document and
   its layers. Each layer surface follows the graph's MessageEnd as a deferred
   block: one format byte (0 gzip, 1 raw), one big-endian chunk size, then per
   chunk a big-endian index, a big-endian compressed size and the data. Surfaces
   are BGRA rows. Visible layers are composited bottom-up with their opacity and
   blend op. doc/decoders/pdn.md.
   -------------------------------------------------------------------------- */

#define PDN_MAGIC "PDN3"

/* Paint.NET names its blend ops after these classes; LayerBlendMode numbers
   them in the same order. */
enum pdn_blend {
    BLEND_NORMAL      = 0,
    BLEND_MULTIPLY    = 1,
    BLEND_ADDITIVE    = 2,
    BLEND_COLOR_BURN  = 3,
    BLEND_COLOR_DODGE = 4,
    BLEND_REFLECT     = 5,
    BLEND_GLOW        = 6,
    BLEND_OVERLAY     = 7,
    BLEND_DIFFERENCE  = 8,
    BLEND_NEGATION    = 9,
    BLEND_LIGHTEN     = 10,
    BLEND_DARKEN      = 11,
    BLEND_SCREEN      = 12,
    BLEND_XOR         = 13
};

typedef struct PdnLayer {
    int            w, h;
    int            stride;        /* bytes in one surface row */
    long long      length;        /* bytes in the deferred block */
    bool           visible;       /* the visibility the document gives this layer */
    int            opacity;       /* 0..255 */
    int            blend;         /* BLEND_* */
    char*          name;          /* [0..1] [owned] the name the document gives; NULL for none */
    unsigned char* px;            /* [0..1] [owned] [0..length] the surface bytes */
} PdnLayer;

typedef struct PdnCtx {
    ByteSource     src;        /* [owned] the handle the probe opened */
    Application*   app;        /* [1..1] [const] the app its Images are booked on */
    bool           streaming;  /* LoaderOptions.stream_frames */

    char*          xml;        /* [owned] the header XML */
    size_t         xml_len;

    PdnLayer*      layers;     /* [owned] [0..count] bottom layer first */
    int            count;

    int            w, h;       /* the document's dimensions */
    Image          frame0;     /* [owned] the composited picture */
} PdnCtx;

/* ----------------------------------------------------------------- layers */

static int pdn_blend_from_name(const char* cls)
{
    app_assert(cls != NULL);
    static const struct { const char* part; int mode; } g_blends[] = {
        { "NormalBlendOp",     BLEND_NORMAL      },
        { "MultiplyBlendOp",   BLEND_MULTIPLY    },
        { "AdditiveBlendOp",   BLEND_ADDITIVE    },
        { "ColorBurnBlendOp",  BLEND_COLOR_BURN  },
        { "ColorDodgeBlendOp", BLEND_COLOR_DODGE },
        { "ReflectBlendOp",    BLEND_REFLECT     },
        { "GlowBlendOp",       BLEND_GLOW        },
        { "OverlayBlendOp",    BLEND_OVERLAY     },
        { "DifferenceBlendOp", BLEND_DIFFERENCE  },
        { "NegationBlendOp",   BLEND_NEGATION    },
        { "LightenBlendOp",    BLEND_LIGHTEN     },
        { "DarkenBlendOp",     BLEND_DARKEN      },
        { "ScreenBlendOp",     BLEND_SCREEN      },
        { "XorBlendOp",        BLEND_XOR         }
    };

    for (int i = 0; i < (int)countof(g_blends); ++i)
        if (strstr(cls, g_blends[i].part)) return g_blends[i].mode;
    return BLEND_NORMAL;
}

static void pdn_graph_free(PdnGraph* g)
{
    app_assert(g != NULL);
    for (int i = 0; i < g->n; ++i) {
        pdn_obj_free(g->objs[i]);
        free(g->objs[i]);
    }
    free(g->objs);
}

static bool pdn_collect_layers(PdnGraph* g, PdnCtx* c)
{
    app_assert(g != NULL);
    app_assert(c != NULL);

    PdnObject* root = pdn_obj_find(g, g->root);
    if (!root && g->n) root = g->objs[0];
    if (!root) {
        util_set_error("the pdn object graph holds no document");
        return false;
    }

    c->w = (int)pdn_member_num(root, "width", 0);
    c->h = (int)pdn_member_num(root, "height", 0);
    if (c->w <= 0 || c->h <= 0) {
        util_set_error("the pdn document is %dx%d", c->w, c->h);
        return false;
    }

    PdnObject* list = pdn_member_object(g, root, "layers");
    if (!list) {
        util_set_error("the pdn document has no layer list");
        return false;
    }

    PdnObject* items = pdn_member_object(g, list, "ArrayList+_items");
    int size = (int)pdn_member_num(list, "ArrayList+_size", items ? items->item_count : 0);
    if (size < 0) size = 0;
    if (items && size > items->item_count) size = items->item_count;

    c->layers = (PdnLayer*)heap_alloc_zero((size_t)(size > 0 ? size : 1) * sizeof(PdnLayer));
    if (!c->layers) {
        util_set_error("out of memory for the %d pdn layers", size);
        return false;
    }

    for (int i = 0; i < size; ++i) {
        PdnObject* o = pdn_obj_find(g, items ? items->items[i] : -1);
        if (!o) continue;   /* a padded list slot: nothing is painted */

        PdnLayer* L = &c->layers[c->count++];
        L->w       = (int)pdn_member_num(o, "Layer+width",  c->w);
        L->h       = (int)pdn_member_num(o, "Layer+height", c->h);
        L->visible = true;
        L->opacity = 255;
        L->blend   = BLEND_NORMAL;

        PdnObject* props = pdn_member_object(g, o, "Layer+properties");
        if (props) {
            const char* nm = pdn_member_string(g, props, "name");
            if (nm && nm[0]) L->name = heap_strdup(nm);

            L->visible = pdn_member_num(props, "visible", 1) != 0;
            L->opacity = (int)pdn_member_num(props, "opacity", 255);
            if (L->opacity < 0)   L->opacity = 0;
            if (L->opacity > 255) L->opacity = 255;

            PdnObject* mode = pdn_member_object(g, props, "blendMode");
            if (mode) {
                int m = (int)pdn_member_num(mode, "value__", BLEND_NORMAL);
                if (m >= BLEND_NORMAL && m <= BLEND_XOR) L->blend = m;
            }
        }

        PdnObject* blprops = pdn_member_object(g, o, "properties");
        if (blprops) {
            PdnObject* op = pdn_member_object(g, blprops, "blendOp");
            if (op && op->cls) L->blend = pdn_blend_from_name(op->cls);
        }

        PdnObject* surface = pdn_member_object(g, o, "surface");
        if (!surface) {
            util_set_error("the pdn layer %d has no surface", i);
            return false;
        }

        L->stride  = (int)pdn_member_num(surface, "stride", 0);
        L->length  = 0;
        PdnObject* block = pdn_member_object(g, surface, "scan0");
        if (block) L->length = pdn_member_num(block, "length64", 0);
        if (L->length <= 0) L->length = (long long)L->stride * (long long)L->h;

        if (L->w <= 0 || L->h <= 0) {
            util_set_error("the pdn layer %d is %dx%d", i, L->w, L->h);
            return false;
        }
        if (L->stride < L->w * 4) {
            util_set_error("the pdn layer %d has a stride of %d; %d bytes per row are needed",
                           i, L->stride, L->w * 4);
            return false;
        }
        if (L->length < (long long)L->stride * (long long)L->h) {
            util_set_error("the pdn layer %d holds %lld bytes, less than its %d rows of %d",
                           i, L->length, L->h, L->stride);
            return false;
        }
    }

    if (c->count == 0) {
        util_set_error("the pdn document has no layer");
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ pixels */

static bool pdn_inflate(const unsigned char* in, size_t in_len,
                        unsigned char* out, size_t out_cap, size_t* out_len)
{
    app_assert(in != NULL);
    app_assert(out != NULL);
    app_assert(out_len != NULL);

    z_stream z;
    memset(&z, 0, sizeof z);
    if (inflateInit2(&z, 15 + 16) != Z_OK) {
        util_set_error("zlib could not start the inflation of a pdn chunk");
        return false;
    }

    z.next_in   = (Bytef*)in;
    z.avail_in  = (uInt)in_len;
    z.next_out  = out;
    z.avail_out = (uInt)out_cap;

    int r = inflate(&z, Z_FINISH);
    *out_len = z.total_out;
    inflateEnd(&z);

    if (r != Z_STREAM_END) {
        util_set_error("the pdn chunk is not a valid gzip stream");
        return false;
    }
    return true;
}

/* One deferred block: the whole surface of one layer. */
static bool pdn_read_surface(PdnCtx* c, PdnLayer* L,
                             CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(L != NULL);

    if (cancel && cancel(cancel_cookie)) return false;

    unsigned char head[5];
    if (source_read(&c->src, head, sizeof head) < sizeof head) {
        util_set_error("the pdn layer data ends before its header");
        return false;
    }

    int format = head[0];
    unsigned chunk = pdn_be32(head + 1);
    if (format != 0 && format != 1) {
        util_set_error("the pdn layer data uses format %d; gzip (0) and raw (1) are read", format);
        return false;
    }
    if (chunk == 0) chunk = (unsigned)L->length;
    if (L->length <= 0) return true;

    L->px = (unsigned char*)heap_alloc_zero((size_t)L->length);
    if (!L->px) {
        util_set_error("out of memory for the pdn layer of %lld bytes", L->length);
        return false;
    }

    unsigned char* scratch = (unsigned char*)heap_alloc(chunk);
    if (!scratch) {
        util_set_error("out of memory for a pdn chunk of %u bytes", chunk);
        return false;
    }
    size_t cap = chunk;

    long long written = 0;
    while (written < L->length) {
        if (cancel && cancel(cancel_cookie)) { free(scratch); return false; }

        unsigned char ch[8];
        if (source_read(&c->src, ch, sizeof ch) < sizeof ch) {
            util_set_error("the pdn layer data ends inside a chunk header");
            free(scratch);
            return false;
        }

        unsigned index = pdn_be32(ch);
        unsigned csize = pdn_be32(ch + 4);
        long long off  = (long long)index * (long long)chunk;

        if (off >= L->length) {
            util_set_error("the pdn layer data has chunk %u, past its %lld bytes",
                           index, L->length);
            free(scratch);
            return false;
        }

        size_t want = (size_t)((long long)chunk < L->length - off ? (long long)chunk : L->length - off);

        /* A chunk that does not compress can be longer than its chunk size. */
        if (csize > cap) {
            free(scratch);
            scratch = (unsigned char*)heap_alloc(csize);
            cap = csize;
            if (!scratch) {
                util_set_error("out of memory for the pdn chunk %u of %u bytes", index, csize);
                return false;
            }
        }
        if (csize && source_read(&c->src, scratch, csize) < csize) {
            util_set_error("the pdn chunk %u ends before its %u bytes", index, csize);
            free(scratch);
            return false;
        }

        size_t out_len = 0;
        if (format == 0) {
            if (!pdn_inflate(scratch, csize, L->px + off, want, &out_len)) {
                free(scratch);
                return false;
            }
        } else {
            out_len = csize < want ? csize : want;
            memcpy(L->px + off, scratch, out_len);
        }

        if (out_len != want) {
            util_set_error("the pdn chunk %u inflates to %u bytes, not its %u",
                           index, (unsigned)out_len, (unsigned)want);
            free(scratch);
            return false;
        }
        written += (long long)out_len;
    }

    free(scratch);
    return true;
}

/* ------------------------------------------------------------------- blend */

static int pdn_blend_channel(int mode, int a, int b)
{
    app_assert(a >= 0 && a <= 255);
    app_assert(b >= 0 && b <= 255);

    if (mode == BLEND_XOR) return a ^ b;

    double A = a / 255.0, B = b / 255.0, f;
    switch (mode) {
        case BLEND_NORMAL:      return b;
        case BLEND_MULTIPLY:    f = A * B; break;
        case BLEND_ADDITIVE:    f = A + B; break;
        case BLEND_COLOR_BURN:  f = (B == 0.0) ? 0.0 : 1.0 - (1.0 - A) / B; break;
        case BLEND_COLOR_DODGE: f = (B == 1.0) ? 1.0 : A / (1.0 - B); break;
        case BLEND_REFLECT:     f = (B == 1.0) ? 1.0 : (A * A) / (1.0 - B); break;
        case BLEND_GLOW:        f = (A == 1.0) ? 1.0 : (B * B) / (1.0 - A); break;
        case BLEND_OVERLAY:     f = (A < 0.5) ? 2.0 * A * B : 1.0 - 2.0 * (1.0 - A) * (1.0 - B); break;
        case BLEND_DIFFERENCE:  f = fabs(A - B); break;
        case BLEND_NEGATION:    f = 1.0 - fabs(1.0 - A - B); break;
        case BLEND_LIGHTEN:     f = (A > B) ? A : B; break;
        case BLEND_DARKEN:      f = (A < B) ? A : B; break;
        case BLEND_SCREEN:      f = A + B - A * B; break;
        default:                return b;
    }

    if (f < 0.0) f = 0.0;
    if (f > 1.0) f = 1.0;
    return (int)(f * 255.0 + 0.5);
}

/* G(A,a,B,b,F) = (a - ab)A + (b - ab)B + ab F(A,B) over every channel, with a
   the canvas alpha and b the layer alpha times its opacity. */
static pixel_bgra pdn_blend_pixel(pixel_bgra dst, pixel_bgra src, int blend, int opacity)
{
    double a = pixel_bgra_geta(dst) / 255.0;
    double b = (pixel_bgra_geta(src) / 255.0) * (opacity / 255.0);
    if (b <= 0.0) return dst;

    double ka = a - a * b;
    double kb = b - a * b;
    double kf = a * b;

    int out[3];
    const int srcc[3] = { pixel_bgra_getb(src), pixel_bgra_getg(src), pixel_bgra_getr(src) };
    const int dstc[3] = { pixel_bgra_getb(dst), pixel_bgra_getg(dst), pixel_bgra_getr(dst) };

    for (int i = 0; i < 3; ++i) {
        double f = pdn_blend_channel(blend, dstc[i], srcc[i]);
        double v = ka * dstc[i] + kb * srcc[i] + kf * f;
        if (v < 0.0) v = 0.0;
        if (v > 255.0) v = 255.0;
        out[i] = (int)(v + 0.5);
    }

    int na = (int)((a + b - a * b) * 255.0 + 0.5);
    if (na < 0) na = 0;
    if (na > 255) na = 255;

    return pixel_bgra_of(out[0], out[1], out[2], na);
}

/* The visibility a layer is painted with: the caller's request where it reaches,
   the visibility the document gives beyond it. */
static bool pdn_layer_visible(const PdnCtx* c, int index, const LayerState* want, int want_count)
{
    app_assert(c != NULL);
    if (want && want_count > 0 && index < want_count) return want[index].visible;
    return c->layers[index].visible;
}

static bool pdn_composite(PdnCtx* c, const LayerState* want, int want_count, pixel_bgra** out)
{
    app_assert(c != NULL);
    app_assert(out != NULL);

    pixel_bgra* canvas = (pixel_bgra*)heap_alloc_zero((size_t)c->w * (size_t)c->h * 4);
    if (!canvas) {
        util_set_error("out of memory for the pdn image %dx%d", c->w, c->h);
        return false;
    }

    for (int i = 0; i < c->count; ++i) {
        const PdnLayer* L = &c->layers[i];
        if (!pdn_layer_visible(c, i, want, want_count) || !L->px || L->opacity == 0) continue;

        int rows = L->h < c->h ? L->h : c->h;
        int cols = L->w < c->w ? L->w : c->w;

        for (int y = 0; y < rows; ++y) {
            const unsigned char* row = L->px + (size_t)y * (size_t)L->stride;
            pixel_bgra* dst = canvas + (size_t)y * (size_t)c->w;
            for (int x = 0; x < cols; ++x) {
                pixel_bgra_cell cell;
                cell.bytes[0] = row[x * 4 + 0];
                cell.bytes[1] = row[x * 4 + 1];
                cell.bytes[2] = row[x * 4 + 2];
                cell.bytes[3] = row[x * 4 + 3];
                dst[x] = pdn_blend_pixel(dst[x], cell.value, L->blend, L->opacity);
            }
        }
    }

    *out = canvas;
    return true;
}

/* --------------------------------------------------------------- thumbnail */

typedef struct PdnMemPng {
    const unsigned char* p;   /* [1..1] [const] the PNG bytes */
    size_t               n;
    size_t               pos;
} PdnMemPng;

static void pdn_png_read(png_structp png, png_bytep out, png_size_t count)
{
    PdnMemPng* m = (PdnMemPng*)png_get_io_ptr(png);
    app_assert(m != NULL);
    if (m->pos + count > m->n) { png_error(png, "Read Error"); return; }
    memcpy(out, m->p + m->pos, count);
    m->pos += count;
}

static int pdn_b64_value(char ch)
{
    if (ch >= 'A' && ch <= 'Z') return ch - 'A';
    if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9') return ch - '0' + 52;
    if (ch == '+') return 62;
    if (ch == '/') return 63;
    return -1;
}

static size_t pdn_b64_decode(const char* s, size_t n, unsigned char* out)
{
    app_assert(s != NULL);
    app_assert(out != NULL);

    size_t o = 0;
    unsigned acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; ++i) {
        int v = pdn_b64_value(s[i]);
        if (v < 0) continue;
        acc = (acc << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out[o++] = (unsigned char)((acc >> bits) & 0xFF);
        }
    }
    return o;
}

/* The header's <thumb png="..."> becomes an Image; a header without one, or a
   preview libpng cannot read, leaves the image empty. */
static bool pdn_header_thumb(PdnCtx* c, Image* out)
{
    app_assert(c != NULL);
    app_assert(c->xml != NULL);
    image_init(out, c->app);

    const char* at = strstr(c->xml, "png=\"");
    if (!at) return false;
    at += 5;
    const char* end = strchr(at, '"');
    if (!end) return false;

    size_t b64_len = (size_t)(end - at);
    if (b64_len == 0) return false;

    unsigned char* png = (unsigned char*)heap_alloc_zero(b64_len / 4 * 3 + 3);
    if (!png) {
        util_set_error("out of memory for the pdn preview of %u bytes", (unsigned)b64_len);
        return false;
    }
    size_t png_len = pdn_b64_decode(at, b64_len, png);
    if (png_len < 8) { free(png); return false; }

    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!p) { free(png); return false; }
    png_infop inf = png_create_info_struct(p);
    if (!inf) {
        png_destroy_read_struct(&p, NULL, NULL);
        free(png);
        return false;
    }

    png_bytep* rows = NULL;
    pixel_bgra* raster = NULL;
    if (setjmp(png_jmpbuf(p))) {
        free(rows);
        free(raster);
        png_destroy_read_struct(&p, &inf, NULL);
        free(png);
        return false;
    }

    PdnMemPng m;
    m.p   = png;
    m.n   = png_len;
    m.pos = 0;
    png_set_read_fn(p, &m, pdn_png_read);
    png_read_info(p, inf);

    int w = (int)png_get_image_width(p, inf);
    int h = (int)png_get_image_height(p, inf);
    if (w <= 0 || h <= 0) {
        png_destroy_read_struct(&p, &inf, NULL);
        free(png);
        return false;
    }

    if (png_get_color_type(p, inf) == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(p);
    if (png_get_color_type(p, inf) == PNG_COLOR_TYPE_GRAY && png_get_bit_depth(p, inf) < 8)
        png_set_expand_gray_1_2_4_to_8(p);
    if (png_get_valid(p, inf, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(p);
    if (png_get_bit_depth(p, inf) == 16) png_set_strip_16(p);
    png_set_gray_to_rgb(p);
    if (png_get_color_type(p, inf) != PNG_COLOR_TYPE_RGB_ALPHA)
        png_set_add_alpha(p, 0xFF, PNG_FILLER_AFTER);
    png_set_bgr(p);
    png_set_interlace_handling(p);
    png_read_update_info(p, inf);

    raster = (pixel_bgra*)heap_alloc_zero((size_t)w * (size_t)h * 4);
    rows   = (png_bytep*)heap_alloc_zero((size_t)h * sizeof(png_bytep));
    if (!raster || !rows) {
        free(rows);
        free(raster);
        png_destroy_read_struct(&p, &inf, NULL);
        free(png);
        util_set_error("out of memory for the pdn preview %dx%d", w, h);
        return false;
    }
    for (int y = 0; y < h; ++y) rows[y] = (png_bytep)(raster + (size_t)y * (size_t)w);

    png_read_image(p, rows);
    png_destroy_read_struct(&p, &inf, NULL);
    free(rows);
    free(png);

    if (!image_set(out, w, h, raster, ALPHA_UNKNOWN)) return false;
    return true;
}

/* ------------------------------------------------------------------- entry */

static void pdn_release(PdnCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    free(c->xml);
    for (int i = 0; i < c->count; ++i) {
        free(c->layers[i].px);
        free(c->layers[i].name);
    }
    free(c->layers);
    image_fini(&c->frame0);
    free(c);
}

LoadStatus dec_pdn_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    memset(info, 0, sizeof *info);

    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }

    PdnCtx* c = (PdnCtx*)heap_alloc_zero(sizeof(PdnCtx));
    if (!c) {
        util_set_error("out of memory for the pdn context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { pdn_release(c); return LOAD_CANCELLED; }

    unsigned char head[7];
    if (source_read(&c->src, head, sizeof head) < sizeof head) {
        util_set_error("the pdn header is shorter than 7 bytes");
        pdn_release(c);
        return LOAD_ERROR;
    }
    if (memcmp(head, PDN_MAGIC, sizeof(PDN_MAGIC) - 1) != 0) {
        util_set_error("the pdn magic \"PDN3\" is missing");
        pdn_release(c);
        return LOAD_ERROR;
    }

    size_t xml_len = (size_t)(head[4] | ((size_t)head[5] << 8) | ((size_t)head[6] << 16));
    if (xml_len == 0) {
        util_set_error("the pdn header declares an XML block of 0 bytes");
        pdn_release(c);
        return LOAD_ERROR;
    }

    c->xml     = (char*)heap_alloc_zero(xml_len + 1);
    c->xml_len = xml_len;
    if (!c->xml) {
        util_set_error("out of memory for the pdn header of %u bytes", (unsigned)xml_len);
        pdn_release(c);
        return LOAD_ERROR;
    }
    if (source_read(&c->src, c->xml, xml_len) < xml_len) {
        util_set_error("the pdn XML header ends inside its %u bytes", (unsigned)xml_len);
        pdn_release(c);
        return LOAD_ERROR;
    }

    unsigned char ind[2];
    if (source_read(&c->src, ind, sizeof ind) < sizeof ind) {
        util_set_error("the pdn header has no object graph after its XML block");
        pdn_release(c);
        return LOAD_ERROR;
    }
    if (ind[0] != 0x00 || ind[1] != 0x01) {
        util_set_error("the pdn object graph starts with %02x %02x; 00 01 is expected",
                       ind[0], ind[1]);
        pdn_release(c);
        return LOAD_ERROR;
    }

    PdnGraph g;
    memset(&g, 0, sizeof g);
    g.src = &c->src;

    bool ok = pdn_read_graph(&g, cancel, cancel_cookie);
    bool cancelled = !ok && cancel && cancel(cancel_cookie);

    if (cancelled) {
        pdn_graph_free(&g);
        pdn_release(c);
        return LOAD_CANCELLED;
    }
    if (!ok) {
        pdn_graph_free(&g);
        pdn_release(c);
        return LOAD_ERROR;
    }

    if (!pdn_collect_layers(&g, c)) {
        pdn_graph_free(&g);
        pdn_release(c);
        return LOAD_ERROR;
    }

    pdn_graph_free(&g);

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_pdn_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    PdnCtx* c = (PdnCtx*)ctx_;
    app_assert(c != NULL);

    /* The header preview is a bonus: it is handed to the sink straight away and
       never kept in the context. */
    if (sink) {
        Image thumb;
        image_init(&thumb, c->app);
        if (pdn_header_thumb(c, &thumb)) sink(sink_cookie, &thumb);   /* the sink owns it */
        else image_fini(&thumb);
    }

    for (int i = 0; i < c->count; ++i) {
        if (!pdn_read_surface(c, &c->layers[i], cancel, cancel_cookie))
            return (cancel && cancel(cancel_cookie)) ? LOAD_CANCELLED : LOAD_ERROR;
    }

    return LOAD_OK;
}

/* The canvas of the document composed with the visibility the caller asks for:
   every painted layer with a non-zero opacity, bottom-up. */
static bool pdn_compose(PdnCtx* c, const LayerState* want, int want_count)
{
    pixel_bgra* raster = NULL;
    if (!pdn_composite(c, want, want_count, &raster)) return false;

    bool alpha = false;
    for (size_t i = 0; i < (size_t)c->w * (size_t)c->h; ++i) {
        if (pixel_bgra_geta(raster[i]) < 255) { alpha = true; break; }
    }

    if (!image_set(&c->frame0, c->w, c->h, raster, alpha ? ALPHA_YES : ALPHA_NO))
        return false;
    return true;
}

/* The layers of the document, in file order, with the visibility they were
   composited with. */
static bool pdn_report_layers(const PdnCtx* c, const LayerState* want, int want_count,
                              FrameInfo* info)
{
    app_assert(c != NULL);
    app_assert(info != NULL);

    LayerState* out = (LayerState*)heap_alloc_zero((size_t)c->count * sizeof(LayerState));
    if (!out) {
        util_set_error("out of memory for the %d pdn layers", c->count);
        return false;
    }

    for (int i = 0; i < c->count; ++i) {
        out[i].visible      = pdn_layer_visible(c, i, want, want_count);
        out[i].file_visible = c->layers[i].visible;
        if (c->layers[i].name) out[i].name = heap_strdup(c->layers[i].name);
    }

    info->layers      = out;
    info->layer_count = c->count;
    return true;
}

LoadStatus dec_pdn_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    PdnCtx* c = (PdnCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    const LayerState* want       = info ? info->layers : NULL;
    int               want_count = info ? info->layer_count : 0;

    if (!pdn_compose(c, want, want_count)) return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first pdn frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
        if (!pdn_report_layers(c, want, want_count, info)) return LOAD_ERROR;
    }
    return LOAD_OK;
}

void dec_pdn_close(LoaderCtx* ctx_)
{
    PdnCtx* c = (PdnCtx*)ctx_;
    if (!c) return;
    pdn_release(c);
}
