#include "../definc.h"

#include "fixtures_psd.h"
#include "fixtures.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   A PSD/PSB writer with the record layout libopenpsd reads: bounds, channel
   descriptors, then the channel planes of every layer after all records, then
   the flattened composite. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

static void psd_put(Buf* b, const void* p, size_t n) { buf_append(b, p, n); }

static void psd_be16(Buf* b, unsigned int v)
{
    unsigned char d[2] = { (unsigned char)(v >> 8), (unsigned char)v };
    psd_put(b, d, 2);
}

static void psd_be32(Buf* b, unsigned long long v)
{
    unsigned char d[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16),
                           (unsigned char)(v >> 8),  (unsigned char)v };
    psd_put(b, d, 4);
}

static void psd_be64(Buf* b, unsigned long long v)
{
    psd_be32(b, v >> 32);
    psd_be32(b, v & 0xFFFFFFFFull);
}

static void psd_be_i32(Buf* b, long long v) { psd_be32(b, (unsigned long long)(unsigned int)v); }

static void psd_fourcc(Buf* b, const char* key)
{
    char d[4] = { ' ', ' ', ' ', ' ' };
    for (int i = 0; i < 4 && key[i]; ++i) d[i] = key[i];
    psd_put(b, d, 4);
}

/* One extra layer-information block: signature, key, length, padded data. */
static void psd_extra_block(Buf* b, const char* key, const unsigned char* data, size_t len)
{
    psd_fourcc(b, "8BIM");
    psd_fourcc(b, key);
    psd_be32(b, len);
    psd_put(b, data, len);
    if (len & 1u) psd_put(b, "\0", 1);
}

/* The layer's own pixel: transparent outside its bounds. */
pixel_bgra fixture_psd_layer_pixel(const PsdSpec* spec, int index, int x, int y)
{
    app_assert(spec != NULL);
    app_assert(index >= 0 && index < spec->layer_count);

    const PsdLayerSpec* l = &spec->layers[index];
    if (x < l->left || x >= l->right || y < l->top || y >= l->bottom)
        return pixel_bgra_of(0, 0, 0, 0);

    if (l->seed) {
        pixel_bgra px = fixture_expected_pixel(l->seed, x, y);
        return pixel_bgra_of(pixel_bgra_getb(px), pixel_bgra_getg(px), pixel_bgra_getr(px), l->alpha);
    }
    return pixel_bgra_of(l->b, l->g, l->r, l->alpha);
}

static void put_plane(Buf* b, const PsdSpec* spec, int index, int channel)
{
    const PsdLayerSpec* l = &spec->layers[index];

    for (int y = l->top; y < l->bottom; ++y) {
        for (int x = l->left; x < l->right; ++x) {
            pixel_bgra px = fixture_psd_layer_pixel(spec, index, x, y);
            unsigned char v = (channel == 0) ? pixel_bgra_getr(px)
                            : (channel == 1) ? pixel_bgra_getg(px)
                            : (channel == 2) ? pixel_bgra_getb(px)
                                            : pixel_bgra_geta(px);
            psd_put(b, &v, 1);
        }
    }
}

static size_t plane_bytes(const PsdLayerSpec* l)
{
    return (size_t)(l->right - l->left) * (size_t)(l->bottom - l->top);
}

bool fixture_write_psd_spec(const char* name, const PsdSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0) return false;

    Buf info; buf_init(&info);

    psd_be16(&info, (unsigned int)spec->layer_count);

    /* Records run bottom-up: the first one is the bottom layer. */
    for (int r = 0; r < spec->layer_count; ++r) {
        const PsdLayerSpec* l = &spec->layers[spec->layer_count - 1 - r];

        psd_be_i32(&info, l->top);
        psd_be_i32(&info, l->left);
        psd_be_i32(&info, l->bottom);
        psd_be_i32(&info, l->right);

        int channels = (l->group || l->group_close) ? 0 : (l->alpha < 255 ? 4 : 3);
        psd_be16(&info, (unsigned int)channels);

        for (int ch = 0; ch < channels; ++ch) {
            psd_be16(&info, (unsigned short)(ch == 3 ? -1 : ch));   /* 3 = transparency */
            if (spec->psb) psd_be64(&info, plane_bytes(l) + 2ull);
            else           psd_be32(&info, plane_bytes(l) + 2ull);
        }

        psd_fourcc(&info, "8BIM");
        psd_fourcc(&info, l->blend ? l->blend : "norm");
        psd_put(&info, &l->opacity, 1);
        psd_put(&info, "\0", 1);                     /* clipping */
        unsigned char flags = l->visible ? 0x00u : 0x02u;
        psd_put(&info, &flags, 1);
        psd_put(&info, "\0", 1);                     /* filler */

        size_t extra_start = info.len;
        psd_be32(&info, 0);                          /* extra data length, fixed below */
        psd_be32(&info, 0);                          /* layer mask: none */
        psd_be32(&info, 0);                          /* blending ranges: none */

        if (l->name) {
            /* The legacy name is a Pascal string padded to a multiple of 4. */
            size_t chars = strlen(l->name);
            if (chars > 255) chars = 255;

            unsigned char padded[256 + 4];
            size_t total = 1 + chars;
            if (total % 4u) total += 4u - (total % 4u);

            padded[0] = (unsigned char)chars;
            for (size_t i = 0; i < chars; ++i) padded[1 + i] = (unsigned char)l->name[i];
            for (size_t i = chars + 1; i < total; ++i) padded[i] = 0;

            psd_put(&info, padded, total);

            unsigned char payload[4 + 255 * 2];
            payload[0] = (unsigned char)(chars >> 24);
            payload[1] = (unsigned char)(chars >> 16);
            payload[2] = (unsigned char)(chars >> 8);
            payload[3] = (unsigned char)chars;
            for (size_t i = 0; i < chars; ++i) {
                payload[4 + i * 2] = 0;
                payload[5 + i * 2] = (unsigned char)l->name[i];
            }
            psd_extra_block(&info, "luni", payload, 4 + chars * 2);
        }

        if (l->group) {
            unsigned char payload[4] = { 0, 0, 0, 1 };   /* open folder */
            psd_extra_block(&info, "lsct", payload, 4);
        }
        if (l->group_close) {
            unsigned char payload[4] = { 0, 0, 0, 3 };   /* group end */
            psd_extra_block(&info, "lsct", payload, 4);
        }

        /* Patch the extra length written before the blocks. */
        unsigned long long extra = info.len - extra_start - 4ull;
        info.data[extra_start]     = (unsigned char)(extra >> 24);
        info.data[extra_start + 1] = (unsigned char)(extra >> 16);
        info.data[extra_start + 2] = (unsigned char)(extra >> 8);
        info.data[extra_start + 3] = (unsigned char)extra;
    }

    /* Channel planes follow the records, in the same order. */
    for (int r = 0; r < spec->layer_count; ++r) {
        int i = spec->layer_count - 1 - r;
        const PsdLayerSpec* l = &spec->layers[i];
        int channels = (l->group || l->group_close) ? 0 : (l->alpha < 255 ? 4 : 3);
        for (int ch = 0; ch < channels; ++ch) {
            psd_be16(&info, 0);          /* uncompressed */
            put_plane(&info, spec, i, ch);
        }
    }

    Buf file; buf_init(&file);

    psd_fourcc(&file, "8BPS");
    psd_be16(&file, spec->psb ? 2u : 1u);
    psd_put(&file, "\0\0\0\0\0\0", 6);
    psd_be16(&file, 3);                  /* RGB */
    psd_be32(&file, (unsigned int)spec->h);
    psd_be32(&file, (unsigned int)spec->w);
    psd_be16(&file, 8);
    psd_be16(&file, 3);
    psd_be32(&file, 0);                  /* colour mode data */
    psd_be32(&file, 0);                  /* image resources */

    unsigned long long section = info.len + (spec->psb ? 8ull : 4ull) + 4ull;
    if (spec->psb) psd_be64(&file, section);
    else           psd_be32(&file, section);

    if (spec->psb) psd_be64(&file, info.len);
    else           psd_be32(&file, info.len);
    psd_put(&file, info.data, info.len);
    psd_be32(&file, 0);                  /* global layer mask */

    if (spec->preview_seed) {
        psd_be16(&file, 0);
        for (int ch = 0; ch < 3; ++ch)
            for (int y = 0; y < spec->h; ++y)
                for (int x = 0; x < spec->w; ++x) {
                    pixel_bgra px = fixture_expected_pixel(spec->preview_seed, x, y);
                    unsigned char v = (ch == 0) ? pixel_bgra_getr(px)
                                    : (ch == 1) ? pixel_bgra_getg(px)
                                                : pixel_bgra_getb(px);
                    psd_put(&file, &v, 1);
                }
    }

    buf_free(&info);

    char* path = fixture_path(name);
    bool ok = heap_write_file(path, file.data, file.len);
    buf_free(&file);
    if (!ok) util_set_error("could not write PSD fixture %s", path_basename(path));
    free(path);
    return ok;
}

/* The visibility the file gives a layer: its own, and every group around it. */
static bool fixture_psd_file_visible(const PsdSpec* spec, int index)
{
    app_assert(spec != NULL);

    bool* open = (bool*)heap_alloc_zero((size_t)spec->layer_count * sizeof(bool));
    if (!open) return spec->layers[index].visible;

    int depth = 0;
    for (int i = 0; i < index; ++i) {
        const PsdLayerSpec* l = &spec->layers[i];
        if (l->group)              open[depth++] = !l->visible;
        else if (l->group_close && depth > 0) --depth;
    }

    for (int d = 0; d < depth; ++d) {
        if (open[d]) { free(open); return false; }
    }
    free(open);
    return spec->layers[index].visible;
}

/* Position of layer `index` among the pixel layers, in display order. */
static int fixture_psd_layer_index(const PsdSpec* spec, int index)
{
    app_assert(spec != NULL);

    int n = 0;
    for (int i = 0; i < index; ++i) {
        if (!spec->layers[i].group && !spec->layers[i].group_close) ++n;
    }
    return n;
}

/* Normal blending of the visible layers, bottom first. `painted` is in the
   order the pixel layers are reported, group markers included nowhere. */
pixel_bgra fixture_psd_pixel(const PsdSpec* spec, int x, int y, const bool* painted)
{
    app_assert(spec != NULL);

    double ca = 0.0, cr = 0.0, cg = 0.0, cb = 0.0;

    for (int i = spec->layer_count - 1; i >= 0; --i) {
        const PsdLayerSpec* l = &spec->layers[i];
        if (l->group || l->group_close) continue;
        if (painted && !painted[fixture_psd_layer_index(spec, i)]) continue;
        if (!painted && !fixture_psd_file_visible(spec, i)) continue;

        pixel_bgra px = fixture_psd_layer_pixel(spec, i, x, y);
        double b  = (double)l->opacity * (double)pixel_bgra_geta(px) / 255.0 / 255.0;
        if (b <= 0.0) continue;

        double lr = (double)pixel_bgra_getr(px) / 255.0;
        double lg = (double)pixel_bgra_getg(px) / 255.0;
        double lb = (double)pixel_bgra_getb(px) / 255.0;

        cr = ca * (1.0 - b) * cr + b * (1.0 - ca) * lr + ca * b * lr;
        cg = ca * (1.0 - b) * cg + b * (1.0 - ca) * lg + ca * b * lg;
        cb = ca * (1.0 - b) * cb + b * (1.0 - ca) * lb + ca * b * lb;
        ca = ca + b - ca * b;
    }

    return pixel_bgra_of((unsigned char)(cb * 255.0 + 0.5),
                         (unsigned char)(cg * 255.0 + 0.5),
                         (unsigned char)(cr * 255.0 + 0.5),
                         (unsigned char)(ca * 255.0 + 0.5));
}

static const PsdLayerSpec g_flat_layer = {
    0, 0, 8, 8, 5111, 0, 0, 0, 255, 255, NULL, "Background", true, false, false
};

const PsdSpec PSD_FLAT = { 8, 8, &g_flat_layer, 1, false, 0 };

static const PsdLayerSpec g_preview_layers[] = {
    { 0, 0, 16, 12, 7777, 0, 0, 0, 255, 255, NULL, "Background", true, false, false }
};
const PsdSpec PSD_FLAT_PREVIEW = { 16, 12, g_preview_layers, 1, false, 4242 };

static const PsdLayerSpec g_stack_layers[] = {
    { 0, 0, 20, 15, 101,  240,  40,  40, 255, 255, NULL, "Top",    true,  false, false },
    { 4, 3, 12, 16, 0,    30, 180, 140, 255, 255, NULL, "Right",  true,  false, false },
    { 0, 0, 20, 15, 0,    0,   0,   0,  255, 255, NULL, "Group",  true,  true,  false },
    { 2, 2, 10, 14, 0,    90,  90, 220, 255, 255, NULL, "Hidden", false, false, false },
    { 0, 0, 20, 15, 0,    0,   0,   0,  255, 255, NULL, "",       true,  false, true  },
    { 0, 0, 20, 15, 0,    200, 120,  80, 255, 255, NULL, "Bottom", true,  false, false }
};
const PsdSpec PSD_STACK = { 20, 15, g_stack_layers, 6, false, 3131 };

static const PsdLayerSpec g_group_layers[] = {
    { 0, 0, 24, 18, 0,    240, 40,  40, 255, 255, NULL, "Top",    true,  false, false },
    { 0, 0, 24, 18, 0,    0,   0,   0,  255, 255, NULL, "Wrap",   true,  true,  false },
    { 2, 2, 10, 14, 0,    90,  90, 220, 255, 255, NULL, "Gift",   true,  false, false },
    { 0, 0, 24, 18, 0,    0,   0,   0,  255, 255, NULL, "Off",    false, true,  false },
    { 4, 4, 12, 16, 0,    30, 180, 140, 255, 255, NULL, "Inside", true,  false, false },
    { 0, 0, 24, 18, 0,    0,   0,   0,  255, 255, NULL, "",       true,  false, true  },
    { 0, 0, 24, 18, 0,    0,   0,   0,  255, 255, NULL, "",       true,  false, true  },
    { 0, 0, 24, 18, 0,    200, 120,  80, 255, 255, NULL, "Base",   true,  false, false }
};
const PsdSpec PSD_GROUPS = { 24, 18, g_group_layers, 8, false, 5151 };

static const PsdLayerSpec g_alpha_layers[] = {
    { 0, 0, 12, 10, 0,  250, 100,  20, 128, 255, NULL, "Translucent", true, false, false },
    { 0, 0, 12, 10, 0,  20,  20,  20, 255, 255, NULL, "Base",        true, false, false }
};
const PsdSpec PSD_ALPHA = { 12, 10, g_alpha_layers, 2, false, 0 };

static const PsdLayerSpec g_psb_layers[] = {
    { 0,  0, 40, 30, 0,  10, 200, 30, 255, 255, NULL, "Upper",  true, false, false },
    { 10, 5, 20, 30, 0,  200, 10, 10, 255, 255, NULL, "Lower",  true, false, false }
};
const PsdSpec PSD_PSB = { 40, 30, g_psb_layers, 2, true, 9090 };

const PsdSpec PSD_NO_LAYER = { 6, 6, NULL, 0, false, 6161 };

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_flat_psd)
{
    fixture_write_psd_spec("psd_flat.psd", &PSD_FLAT);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_preview_psd)
{
    fixture_write_psd_spec("psd_preview.psd", &PSD_FLAT_PREVIEW);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_stack_psd)
{
    fixture_write_psd_spec("psd_stack.psd", &PSD_STACK);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_groups_psd)
{
    fixture_write_psd_spec("psd_groups.psd", &PSD_GROUPS);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_alpha_psd)
{
    fixture_write_psd_spec("psd_alpha.psd", &PSD_ALPHA);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_psb_psb)
{
    fixture_write_psd_spec("psd_psb.psb", &PSD_PSB);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_nolayer_psd)
{
    fixture_write_psd_spec("psd_nolayer.psd", &PSD_NO_LAYER);
}
