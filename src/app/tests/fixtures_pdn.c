#include "../definc.h"

#include "fixtures.h"
#include "fixtures_pdn.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "../util.h"
#include "../pixel.h"
#include "../../external/zlib/include/zlib.h"

/* --------------------------------------------------------------------------
   fixtures_pdn.c - Paint.NET fixtures: the "PDN3" magic, a length-prefixed XML
   header, a hand-written .NET BinaryFormatter graph and one chunk stream per
   layer surface. fixture_pdn_pixel() is the composited value the assertions
   read back. doc/decoders/pdn.md.
   -------------------------------------------------------------------------- */

void require_fixture_pdn_thumb_png(void);

static const char* g_blend_names[] = {
    "NormalBlendOp",     "MultiplyBlendOp",   "AdditiveBlendOp",
    "ColorBurnBlendOp",  "ColorDodgeBlendOp", "ReflectBlendOp",
    "GlowBlendOp",       "OverlayBlendOp",    "DifferenceBlendOp",
    "NegationBlendOp",   "LightenBlendOp",    "DarkenBlendOp",
    "ScreenBlendOp",     "XorBlendOp"
};

static void put_u32(Buf* b, unsigned v)
{
    unsigned char t[4] = { (unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF),
                           (unsigned char)((v >> 16) & 0xFF), (unsigned char)((v >> 24) & 0xFF) };
    buf_append(b, t, sizeof t);
}

static void put_be32(Buf* b, unsigned v)
{
    unsigned char t[4] = { (unsigned char)((v >> 24) & 0xFF), (unsigned char)((v >> 16) & 0xFF),
                           (unsigned char)((v >> 8) & 0xFF), (unsigned char)(v & 0xFF) };
    buf_append(b, t, sizeof t);
}

static void put_byte(Buf* b, unsigned char v) { buf_append(b, &v, 1); }

/* A LengthPrefixedString: the byte count in little-endian 7-bit groups. */
static void put_string(Buf* b, const char* s)
{
    unsigned v = (unsigned)strlen(s);
    while (v >= 128u) {
        put_byte(b, (unsigned char)((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
    put_byte(b, (unsigned char)v);
    buf_append(b, s, strlen(s));
}

static int layer_w(const PdnSpec* s, int i) { return s->layer[i].w > 0 ? s->layer[i].w : s->w; }
static int layer_h(const PdnSpec* s, int i) { return s->layer[i].h > 0 ? s->layer[i].h : s->h; }
static int layer_stride(const PdnSpec* s, int i)
{
    return layer_w(s, i) * 4 + s->layer[i].stride_extra;
}

static long long layer_length(const PdnSpec* s, int i)
{
    long long n = (long long)layer_stride(s, i) * (long long)layer_h(s, i);
    return s->bad_length ? n - 4 : n;
}

static int blend_mode(const PdnSpec* s, int i)
{
    return (s->layer[i].blend >= 0) ? s->layer[i].blend : PDN_NORMAL;
}

/* The byte a surface stores at (row, col). */
static unsigned char surface_byte(const PdnSpec* s, int i, int row, int col)
{
    if (col >= layer_w(s, i) * 4) return 0;   /* the stride's padding */

    pixel_bgra px = fixture_expected_pixel(s->layer[i].seed, col / 4, row);
    switch (col % 4) {
        case 0: return (unsigned char)pixel_bgra_getb(px);
        case 1: return (unsigned char)pixel_bgra_getg(px);
        case 2: return (unsigned char)pixel_bgra_getr(px);
        default:
            return (unsigned char)((s->layer[i].alpha >= 0) ? s->layer[i].alpha
                                                            : pixel_bgra_geta(px));
    }
}

/* One record header: the id, the class, and the members with their types. A
   member whose type is a class names that class and the library defining it. */
static void put_class(Buf* b, int rectype, int id, const char* cls, int count,
                      const char* names[], const unsigned char types[],
                      const unsigned char prims[], const char* member_classes[])
{
    put_byte(b, (unsigned char)rectype);
    put_u32(b, (unsigned)id);
    put_string(b, cls);
    put_u32(b, (unsigned)count);

    for (int i = 0; i < count; ++i) put_string(b, names[i]);
    for (int i = 0; i < count; ++i) put_byte(b, types[i]);

    for (int i = 0; i < count; ++i) {
        if (types[i] == 0 || types[i] == 7) put_byte(b, prims[i]);
        else if (types[i] == 3) put_string(b, member_classes[i]);
        else if (types[i] == 4) { put_string(b, member_classes[i]); put_u32(b, 2u); }
    }
    if (rectype == 5) put_u32(b, 2u);   /* the library this class belongs to */
}

static void put_int(Buf* b, unsigned char pt, long long v)
{
    switch (pt) {
        case 1: case 2: case 10: put_byte(b, (unsigned char)v); break;
        case 7: case 14:
            put_byte(b, (unsigned char)(v & 0xFF));
            put_byte(b, (unsigned char)((v >> 8) & 0xFF));
            break;
        case 8: case 15: put_u32(b, (unsigned)v); break;
        case 9: case 16:
            put_u32(b, (unsigned)(v & 0xFFFFFFFFLL));
            put_u32(b, (unsigned)((v >> 32) & 0xFFFFFFFFLL));
            break;
        default: break;
    }
}

static void put_ref(Buf* b, int id) { put_byte(b, 9); put_u32(b, (unsigned)id); }

static void put_string_record(Buf* b, int id, const char* s)
{
    put_byte(b, 6);
    put_u32(b, (unsigned)id);
    put_string(b, s);
}

static const char* blend_class(int mode)
{
    static char cls[64];
    sprintf(cls, "PaintDotNet.UserBlendOps+%s", g_blend_names[mode]);
    return cls;
}

/* The type Paint.NET writes for a document's or layer's user metadata. */
#define META_TYPE "System.Collections.Generic.KeyValuePair`2[[System.String, mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089],[System.String, mscorlib, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089]]"
#define META_ITEMS_TYPE META_TYPE "[]"

static void put_metadata(Buf* b, int id)
{
    put_byte(b, 7);            /* BinaryArray */
    put_u32(b, (unsigned)id);
    put_byte(b, 0);            /* single, offset-free */
    put_u32(b, 1u);            /* one rank */
    put_u32(b, 0u);            /* no entries */
    put_byte(b, 3);            /* the element type is a system class */
    put_string(b, META_TYPE);
}

static void put_block(Buf* b, int id, long long length)
{
    static const char* names[] = { "length64", "hasParent", "deferred" };
    static const unsigned char types[] = { 0, 0, 0 };
    static const unsigned char prims[] = { 9, 1, 1 };
    static const char* classes[] = { "", "", "" };

    put_class(b, 5, id, "PaintDotNet.MemoryBlock", 3, names, types, prims, classes);
    put_int(b, 9, length);
    put_int(b, 1, 0);
    put_int(b, 1, 1);
}

static void put_blend_mode(Buf* b, int id, int mode)
{
    static const char* names[] = { "value__" };
    static const unsigned char types[] = { 0 };
    static const unsigned char prims[] = { 8 };
    static const char* classes[] = { "" };

    put_class(b, 5, id, "PaintDotNet.LayerBlendMode", 1, names, types, prims, classes);
    put_int(b, 8, mode);
}

static void put_blend_op(Buf* b, int id, int mode)
{
    put_class(b, 5, id, blend_class(mode), 0, NULL, NULL, NULL, NULL);
}

static void put_props(Buf* b, int id, const PdnSpec* s, int i)
{
    static const char* names[] = { "name", "userMetadataItems", "visible", "isBackground",
                                   "opacity", "blendMode" };
    static const unsigned char types[] = { 1, 3, 0, 0, 0, 4 };
    static const unsigned char prims[] = { 0, 0, 1, 1, 2, 0 };
    static const char* classes[] = { "", META_ITEMS_TYPE, "", "", "",
                                     "PaintDotNet.LayerBlendMode" };

    put_class(b, 5, id, "PaintDotNet.Layer+LayerProperties", 6, names, types, prims, classes);
    put_string_record(b, 1000 + i, s->layer[i].name ? s->layer[i].name : "");
    put_ref(b, id + 6);
    put_int(b, 1, s->layer[i].visible ? 1 : 0);
    put_int(b, 1, 0);
    put_int(b, 2, s->layer[i].opacity);
    put_ref(b, id + 2);
}

static void put_bitmap_props(Buf* b, int id, int mode)
{
    static const char* names[] = { "blendOp" };
    static const unsigned char types[] = { 4 };
    static const unsigned char prims[] = { 0 };
    static const char* classes[] = { "PaintDotNet.UserBlendOp" };

    put_class(b, 5, id, "PaintDotNet.BitmapLayer+BitmapLayerProperties", 1, names, types, prims, classes);
    put_ref(b, id + 1);
}

static void put_surface(Buf* b, int id, const PdnSpec* s, int i)
{
    static const char* names[] = { "width", "height", "stride", "scan0" };
    static const unsigned char types[] = { 0, 0, 0, 4 };
    static const unsigned char prims[] = { 8, 8, 8, 0 };
    static const char* classes[] = { "", "", "", "PaintDotNet.MemoryBlock" };

    put_class(b, 5, id, "PaintDotNet.Surface", 4, names, types, prims, classes);
    put_int(b, 8, layer_w(s, i));
    put_int(b, 8, layer_h(s, i));
    put_int(b, 8, layer_stride(s, i));
    put_ref(b, id + 6);
}

static void put_layer(Buf* b, int id, const PdnSpec* s, int i)
{
    static const char* names[] = { "properties", "surface", "Layer+isDisposed",
                                   "Layer+width", "Layer+height", "Layer+properties" };
    static const unsigned char types[] = { 4, 4, 0, 0, 0, 4 };
    static const unsigned char prims[] = { 0, 0, 1, 8, 8, 0 };
    static const char* classes[] = { "PaintDotNet.BitmapLayer+BitmapLayerProperties",
                                     "PaintDotNet.Surface", "", "", "",
                                     "PaintDotNet.Layer+LayerProperties" };

    put_class(b, 5, id, "PaintDotNet.BitmapLayer", 6, names, types, prims, classes);
    put_ref(b, id + 4);
    put_ref(b, id + 6);
    put_int(b, 1, 0);
    put_int(b, 8, layer_w(s, i));
    put_int(b, 8, layer_h(s, i));
    put_ref(b, id + 1);

    put_bitmap_props(b, id + 4, blend_mode(s, i));
    put_surface(b, id + 6, s, i);
    put_props(b, id + 1, s, i);
    put_blend_op(b, id + 5, blend_mode(s, i));
    put_blend_mode(b, id + 3, blend_mode(s, i));
    put_metadata(b, id + 7);
    put_block(b, id + 12, layer_length(s, i));
}

static void put_layer_list(Buf* b, int id, const PdnSpec* s)
{
    static const char* names[] = { "parent", "ArrayList+_items", "ArrayList+_size", "ArrayList+_version" };
    static const unsigned char types[] = { 4, 5, 0, 0 };
    static const unsigned char prims[] = { 0, 0, 8, 8 };
    static const char* classes[] = { "PaintDotNet.Document", "", "", "" };

    put_class(b, 5, id, "PaintDotNet.LayerList", 4, names, types, prims, classes);
    put_ref(b, 1);
    put_ref(b, 7);
    put_int(b, 8, s->layers);
    put_int(b, 8, 0);

    put_byte(b, 16);                       /* ArraySingleObject */
    put_u32(b, 7u);
    put_u32(b, (unsigned)s->layers);
    for (int i = 0; i < s->layers; ++i) put_ref(b, 10 + 16 * i);
    for (int i = 0; i < s->layers; ++i) put_layer(b, 10 + 16 * i, s, i);
}

static void put_version(Buf* b, int id)
{
    static const char* names[] = { "_Major", "_Minor", "_Build", "_Revision" };
    static const unsigned char types[] = { 0, 0, 0, 0 };
    static const unsigned char prims[] = { 8, 8, 8, 8 };
    static const char* classes[] = { "", "", "", "" };

    put_class(b, 4, id, "System.Version", 4, names, types, prims, classes);
    put_int(b, 8, 4);
    put_int(b, 8, 105);
    put_int(b, 8, 6913);
    put_int(b, 8, 325);
}

static void put_document(Buf* b, const PdnSpec* s)
{
    static const char* names[] = { "isDisposed", "layers", "width", "height", "savedWith",
                                   "userMetadataItems" };
    static const unsigned char types[] = { 0, 4, 0, 0, 3, 3 };
    static const unsigned char prims[] = { 1, 0, 8, 8, 0, 0 };
    static const char* classes[] = { "", "PaintDotNet.LayerList", "", "", "System.Version",
                                     META_ITEMS_TYPE };

    put_class(b, 5, 1, "PaintDotNet.Document", 6, names, types, prims, classes);
    put_int(b, 1, 0);
    put_ref(b, 3);
    put_int(b, 8, s->w);
    put_int(b, 8, s->h);
    put_ref(b, 4);
    put_ref(b, 5);

    put_layer_list(b, 3, s);
    put_metadata(b, 5);
    put_version(b, 4);
}

static void put_graph(Buf* b, const PdnSpec* s)
{
    put_byte(b, 0);                 /* the header record */
    put_u32(b, 1u);                 /* the root object */
    put_u32(b, 0xFFFFFFFFu);       /* the header id */
    put_u32(b, 1u);                /* major version */
    put_u32(b, 0u);                /* minor version */

    put_byte(b, 12);                /* BinaryLibrary */
    put_u32(b, 2u);
    put_string(b, "PaintDotNet.Data, Version=4.105.6913.325, Culture=neutral, PublicKeyToken=null");

    put_document(b, s);

    put_byte(b, s->bad_record ? 99 : 11);   /* MessageEnd */
}

static bool gzip_bytes(const unsigned char* src, size_t n, unsigned char* out,
                       size_t cap, size_t* out_len)
{
    z_stream z;
    memset(&z, 0, sizeof z);
    if (deflateInit2(&z, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
    z.next_in   = (Bytef*)src;
    z.avail_in  = (uInt)n;
    z.next_out  = out;
    z.avail_out = (uInt)cap;
    int r = deflate(&z, Z_FINISH);
    *out_len = z.total_out;
    deflateEnd(&z);
    return r == Z_STREAM_END;
}

static bool read_file(const char* name, Buf* out)
{
    char* path = fixture_path(name);
    FILE* f = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!f) return false;

    unsigned char block[1024];
    size_t got;
    while ((got = fread(block, 1, sizeof block, f)) > 0) buf_append(out, block, got);
    fclose(f);
    return true;
}

static void put_thumb(Buf* b, const PdnSpec* s)
{
    if (!s->thumb) return;
    if (s->thumb_bad) { buf_append(b, "AAAA", 4); return; }

    require_fixture_pdn_thumb_png();

    Buf png;
    buf_init(&png);
    if (!read_file("pdn_thumb.png", &png)) { buf_free(&png); return; }

    static const char k_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = png.len;
    for (size_t i = 0; i < n; i += 3) {
        unsigned a = (unsigned char)png.data[i];
        unsigned g = (i + 1 < n) ? (unsigned char)png.data[i + 1] : 0;
        unsigned c = (i + 2 < n) ? (unsigned char)png.data[i + 2] : 0;
        put_byte(b, (unsigned char)k_b64[a >> 2]);
        put_byte(b, (unsigned char)k_b64[((a & 3) << 4) | (g >> 4)]);
        if (i + 1 < n) put_byte(b, (unsigned char)k_b64[((g & 15) << 2) | (c >> 6)]);
        if (i + 2 < n) put_byte(b, (unsigned char)k_b64[c & 63]);
    }
    buf_free(&png);
}

static void put_xml(Buf* b, const PdnSpec* s)
{
    Buf xml;
    buf_init(&xml);
    char head[128];
    sprintf(head, "<pdnImage width=\"%d\" height=\"%d\" layers=\"%d\" savedWithVersion=\"4.105.6913.325\">"
                  "<custom><thumb png=\"", s->w, s->h, s->layers);
    buf_append(&xml, head, strlen(head));
    put_thumb(&xml, s);
    buf_append(&xml, "\"/></custom></pdnImage>", strlen("\"/></custom></pdnImage>"));

    unsigned len = (unsigned)(xml.len + (size_t)s->xml_delta);
    put_byte(b, (unsigned char)(len & 0xFF));
    put_byte(b, (unsigned char)((len >> 8) & 0xFF));
    put_byte(b, (unsigned char)((len >> 16) & 0xFF));
    buf_append(b, xml.data, xml.len);
    buf_free(&xml);
}

static void put_surfaces(Buf* b, const PdnSpec* s)
{
    for (int i = 0; i < s->layers; ++i) {
        int stride = layer_stride(s, i);
        long long length = layer_length(s, i);
        int chunk = s->chunk > 0 ? s->chunk : (int)length;
        if (chunk <= 0) continue;

        put_byte(b, (unsigned char)s->format);
        put_be32(b, (unsigned)chunk);

        if (s->bad_index) {
            put_be32(b, (unsigned)(length / chunk + 1));
            put_be32(b, 0u);
        }

        int n = (int)((length + chunk - 1) / chunk);
        unsigned char* raw  = (unsigned char*)malloc((size_t)chunk);
        size_t comp_cap = compressBound((size_t)chunk) + 32;
        unsigned char* comp = (unsigned char*)malloc(comp_cap);
        if (!raw || !comp) { free(raw); free(comp); return; }

        for (int c = 0; c < n; ++c) {
            int index = s->reverse ? (n - 1 - c) : c;
            long long off = (long long)index * chunk;
            size_t want = (chunk < length - off) ? (size_t)chunk : (size_t)(length - off);

            for (size_t k = 0; k < want; ++k)
                raw[k] = surface_byte(s, i, (int)((off + (long long)k) / stride),
                                     (int)((off + (long long)k) % stride));

            size_t csize = 0;
            if (s->format == 0) gzip_bytes(raw, want, comp, comp_cap, &csize);
            else { memcpy(comp, raw, want); csize = want; }

            put_be32(b, (unsigned)index);
            put_be32(b, (unsigned)csize);
            buf_append(b, comp, csize);
        }

        free(raw);
        free(comp);
    }
}

static void build_pdn(Buf* b, const PdnSpec* s)
{
    buf_append(b, s->bad_magic ? (const unsigned char*)"PDN4" : (const unsigned char*)"PDN3", 4);
    put_xml(b, s);
    put_byte(b, 0);
    put_byte(b, 1);
    put_graph(b, s);
    put_surfaces(b, s);
}

static void write_pdn(const PdnSpec* s)
{
    Buf b;
    buf_init(&b);
    build_pdn(&b, s);

    size_t len = b.len;
    if (s->cut > 0 && (size_t)s->cut < len) len = (size_t)s->cut;

    if (!fixture_write_raw(s->name, b.data, len))
        printf("[fixtures] %s: %s\n", s->name, util_last_error());
    buf_free(&b);
}

/* -------------------------------------------------------------- the fixtures */

const PdnSpec PDN_ONE = {
    "pdn_one.pdn", 10, 8, 1,
    { { 500, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    32, 0, false, true, 4, 4, 500, false
};

const PdnSpec PDN_TWO = {
    "pdn_two.pdn", 12, 9, 2,
    { { 501, -1, 255, PDN_NORMAL,   true, false, 0, 0, 0 },
      { 502, -1, 255, PDN_MULTIPLY, true, false, 0, 0, 0 } },
    64, 0, false, false, 0, 0, 0, false
};

/* Fourteen layers, one per blend op. */
const PdnSpec PDN_BLEND = {
    "pdn_blend.pdn", 8, 6, 14,
    { { 510, -1, 255, PDN_NORMAL,      true, false, 0, 0, 0 },
      { 511, -1, 255, PDN_MULTIPLY,    true, false, 0, 0, 0 },
      { 512, -1, 255, PDN_ADDITIVE,    true, false, 0, 0, 0 },
      { 513, -1, 255, PDN_COLOR_BURN,  true, false, 0, 0, 0 },
      { 514, -1, 255, PDN_COLOR_DODGE, true, false, 0, 0, 0 },
      { 515, -1, 255, PDN_REFLECT,     true, false, 0, 0, 0 },
      { 516, -1, 255, PDN_GLOW,        true, false, 0, 0, 0 },
      { 517, -1, 255, PDN_OVERLAY,     true, false, 0, 0, 0 },
      { 518, -1, 255, PDN_DIFFERENCE,  true, false, 0, 0, 0 },
      { 519, -1, 255, PDN_NEGATION,    true, false, 0, 0, 0 },
      { 520, -1, 255, PDN_LIGHTEN,     true, false, 0, 0, 0 },
      { 521, -1, 255, PDN_DARKEN,      true, false, 0, 0, 0 },
      { 522, -1, 255, PDN_SCREEN,      true, false, 0, 0, 0 },
      { 523, -1, 255, PDN_XOR,         true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false
};

/* The blend op named by the layer's blendOp class instead of an enum. */
const PdnSpec PDN_BLENDNAME = {
    "pdn_blendname.pdn", 8, 6, 2,
    { { 524, -1, 255, PDN_NORMAL,   true, false, 0, 0, 0 },
      { 525, -1, 255, PDN_MULTIPLY, true, true,  0, 0, 0 } },
    32, 0, false, false, 0, 0, 0, false
};

const PdnSpec PDN_ALPHA = {
    "pdn_alpha.pdn", 8, 6, 1,
    { { 526, 128, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false
};

const PdnSpec PDN_INVISIBLE = {
    "pdn_invisible.pdn", 8, 6, 2,
    { { 527, -1, 255, PDN_NORMAL, true,  false, 0, 0, 0 },
      { 528, -1, 255, PDN_NORMAL, false, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false
};

const PdnSpec PDN_OPACITY = {
    "pdn_opacity.pdn", 8, 6, 2,
    { { 529, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 },
      { 530, -1, 100, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false
};

const PdnSpec PDN_RAW = {
    "pdn_raw.pdn", 8, 6, 1,
    { { 531, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    8, 1, false, false, 0, 0, 0, false
};

const PdnSpec PDN_ORDER = {
    "pdn_order.pdn", 8, 6, 1,
    { { 532, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    8, 0, true, false, 0, 0, 0, false
};

/* Rows padded to 40 bytes. */
const PdnSpec PDN_STRIDE = {
    "pdn_stride.pdn", 8, 6, 1,
    { { 533, -1, 255, PDN_NORMAL, true, false, 0, 0, 8 } },
    24, 0, false, false, 0, 0, 0, false
};

/* A 6x4 layer under a layer bigger than the document. */
const PdnSpec PDN_CLIP = {
    "pdn_clip.pdn", 10, 8, 2,
    { { 534, -1, 255, PDN_NORMAL, true, false, 6, 4, 0 },
      { 535, -1, 255, PDN_NORMAL, true, false, 12, 10, 0 } },
    32, 0, false, false, 0, 0, 0, false
};

/* chunk 0: the surface is sent as one chunk of its full length. */
const PdnSpec PDN_WHOLE = {
    "pdn_whole.pdn", 10, 8, 1,
    { { 546, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    0, 0, false, false, 0, 0, 0, false
};

/* Three layers: a named one, one whose name member is empty, a named one again. */
const PdnSpec PDN_NAMES = {
    "pdn_names.pdn", 8, 6, 3,
    { { 600, -1, 255, PDN_NORMAL, true,  false, 0, 0, 0, "Bottom" },
      { 601, -1, 255, PDN_NORMAL, true,  false, 0, 0, 0, NULL     },
      { 602, -1, 255, PDN_NORMAL, true,  false, 0, 0, 0, "Top"    } },
    16, 0, false, false, 0, 0, 0, false
};

const PdnSpec PDN_NO_THUMB = {
    "pdn_no_thumb.pdn", 6, 5, 1,
    { { 536, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false
};

/* A preview whose base64 decodes to three bytes. */
const PdnSpec PDN_BAD_THUMB = {
    "pdn_bad_thumb.pdn", 6, 5, 1,
    { { 537, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, true, 0, 0, 0, true
};

const PdnSpec PDN_BAD_MAGIC = {
    "pdn_bad_magic.pdn", 8, 6, 1,
    { { 538, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, true, 0, false, false, false, false, 0
};

const PdnSpec PDN_BAD_XML = {
    "pdn_bad_xml.pdn", 8, 6, 1,
    { { 539, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, false, 10, false, false, false, false, 0
};

const PdnSpec PDN_BAD_FORMAT = {
    "pdn_bad_format.pdn", 8, 6, 1,
    { { 540, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 2, false, false, 0, 0, 0, false
};

const PdnSpec PDN_BAD_INDEX = {
    "pdn_bad_index.pdn", 8, 6, 1,
    { { 541, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, false, 0, true, false, false, false, 0
};

/* A stride of 20 bytes for rows of 8 pixels. */
const PdnSpec PDN_BAD_STRIDE = {
    "pdn_bad_stride.pdn", 8, 6, 1,
    { { 542, -1, 255, PDN_NORMAL, true, false, 0, 0, -12 } },
    16, 0, false, false, 0, 0, 0, false, false, 0, false, true, false, false, 0
};

const PdnSpec PDN_BAD_LENGTH = {
    "pdn_bad_length.pdn", 8, 6, 1,
    { { 543, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, false, 0, false, false, true, false, 0
};

const PdnSpec PDN_BAD_RECORD = {
    "pdn_bad_record.pdn", 8, 6, 1,
    { { 544, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, false, 0, false, false, false, true, 0
};

const PdnSpec PDN_CUT = {
    "pdn_cut.pdn", 8, 6, 1,
    { { 545, -1, 255, PDN_NORMAL, true, false, 0, 0, 0 } },
    16, 0, false, false, 0, 0, 0, false, false, 0, false, false, false, false, 150
};

DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_thumb_png)
{
    fixture_write_png("pdn_thumb.png", 4, 4, 500);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_one)        { write_pdn(&PDN_ONE); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_two)        { write_pdn(&PDN_TWO); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_blend)      { write_pdn(&PDN_BLEND); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_blendname)  { write_pdn(&PDN_BLENDNAME); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_alpha)      { write_pdn(&PDN_ALPHA); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_invisible)  { write_pdn(&PDN_INVISIBLE); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_opacity)    { write_pdn(&PDN_OPACITY); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_raw)        { write_pdn(&PDN_RAW); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_order)      { write_pdn(&PDN_ORDER); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_stride)     { write_pdn(&PDN_STRIDE); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_clip)       { write_pdn(&PDN_CLIP); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_whole)      { write_pdn(&PDN_WHOLE); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_names)      { write_pdn(&PDN_NAMES); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_no_thumb)   { write_pdn(&PDN_NO_THUMB); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_thumb)  { write_pdn(&PDN_BAD_THUMB); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_magic)  { write_pdn(&PDN_BAD_MAGIC); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_xml)    { write_pdn(&PDN_BAD_XML); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_format) { write_pdn(&PDN_BAD_FORMAT); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_index)  { write_pdn(&PDN_BAD_INDEX); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_stride) { write_pdn(&PDN_BAD_STRIDE); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_length) { write_pdn(&PDN_BAD_LENGTH); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_bad_record) { write_pdn(&PDN_BAD_RECORD); }
DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_cut)        { write_pdn(&PDN_CUT); }

DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_as_txt_txt)
{
    require_fixture_pdn_one();
    Buf b; buf_init(&b);
    build_pdn(&b, &PDN_ONE);
    if (!fixture_write_raw("pdn_as_txt.txt", b.data, b.len))
        printf("[fixtures] pdn_as_txt.txt: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_pdn_odd_bin)
{
    require_fixture_pdn_two();
    Buf b; buf_init(&b);
    build_pdn(&b, &PDN_TWO);
    if (!fixture_write_raw("pdn_odd.bin", b.data, b.len))
        printf("[fixtures] pdn_odd.bin: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_not_pdn_pdn)
{
    fixture_write_txt("not_pdn.pdn", "This is a text file, not a Paint.NET picture.\n");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_png_as_pdn)
{
    require_fixture_pdn_thumb_png();
    Buf b; buf_init(&b);
    if (read_file("pdn_thumb.png", &b) &&
        !fixture_write_raw("png_as_pdn.pdn", b.data, b.len))
        printf("[fixtures] png_as_pdn.pdn: %s\n", util_last_error());
    buf_free(&b);
}

/* ------------------------------------------------------------------ oracle */

static int blend_channel(int mode, int a, int b)
{
    if (mode == PDN_XOR) return a ^ b;

    double A = a / 255.0, B = b / 255.0, f;
    switch (mode) {
        case PDN_NORMAL:      return b;
        case PDN_MULTIPLY:    f = A * B; break;
        case PDN_ADDITIVE:    f = A + B; break;
        case PDN_COLOR_BURN:  f = (B == 0.0) ? 0.0 : 1.0 - (1.0 - A) / B; break;
        case PDN_COLOR_DODGE: f = (B == 1.0) ? 1.0 : A / (1.0 - B); break;
        case PDN_REFLECT:     f = (B == 1.0) ? 1.0 : (A * A) / (1.0 - B); break;
        case PDN_GLOW:        f = (A == 1.0) ? 1.0 : (B * B) / (1.0 - A); break;
        case PDN_OVERLAY:     f = (A < 0.5) ? 2.0 * A * B : 1.0 - 2.0 * (1.0 - A) * (1.0 - B); break;
        case PDN_DIFFERENCE:  f = fabs(A - B); break;
        case PDN_NEGATION:    f = 1.0 - fabs(1.0 - A - B); break;
        case PDN_LIGHTEN:     f = (A > B) ? A : B; break;
        case PDN_DARKEN:      f = (A < B) ? A : B; break;
        case PDN_SCREEN:      f = A + B - A * B; break;
        default:              return b;
    }
    if (f < 0.0) f = 0.0;
    if (f > 1.0) f = 1.0;
    return (int)(f * 255.0 + 0.5);
}

pixel_bgra fixture_pdn_pixel(const PdnSpec* s, int x, int y)
{
    app_assert(s != NULL);

    int out[4] = { 0, 0, 0, 0 };

    for (int i = 0; i < s->layers; ++i) {
        if (!s->layer[i].visible || s->layer[i].opacity == 0) continue;
        if (x >= layer_w(s, i) || y >= layer_h(s, i)) continue;

        pixel_bgra src = fixture_expected_pixel(s->layer[i].seed, x, y);
        int src_c[3] = { pixel_bgra_getb(src), pixel_bgra_getg(src), pixel_bgra_getr(src) };
        int sa = (s->layer[i].alpha >= 0) ? s->layer[i].alpha : pixel_bgra_geta(src);

        double a = out[3] / 255.0;
        double b = (sa / 255.0) * (s->layer[i].opacity / 255.0);
        if (b <= 0.0) continue;

        double ka = a - a * b, kb = b - a * b, kf = a * b;
        for (int c = 0; c < 3; ++c) {
            double f = blend_channel(blend_mode(s, i), out[c], src_c[c]);
            double v = ka * out[c] + kb * src_c[c] + kf * f;
            if (v < 0.0) v = 0.0;
            if (v > 255.0) v = 255.0;
            out[c] = (int)(v + 0.5);
        }
        out[3] = (int)((a + b - a * b) * 255.0 + 0.5);
    }

    return pixel_bgra_of(out[0], out[1], out[2], out[3]);
}
