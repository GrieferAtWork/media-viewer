#include "../definc.h"

#include "fixtures_psd.h"
#include "fixtures.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   A PSD/PSB writer with the record layout libopenpsd reads: bounds, channel
   descriptors, then the channel planes of every record, then the flattened
   composite. Layer masks, vector masks, clipping, blending ranges, group
   opacity, solid-colour records and an embedded thumbnail are written as the
   file format describes them. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

#define PSD_PATH_RECORD 26

/* clipped, fill, mask, mask rect, mask default, mask disabled, mask inverted,
   vector mask, vector rect, vector inverted, blending ranges, range pair. */
#define PSD_TAIL(clipped, mask, mrect, vmask, vrect, ranges) \
    clipped, false, mask, mrect, false, false, vmask, vrect, false, ranges, 0, 0, 0, 0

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

static void psd_be_float32(Buf* b, float v)
{
    union { float f; unsigned int u; } cvt;
    cvt.f = v;
    psd_be32(b, cvt.u);
}

static void psd_be_float(Buf* b, double v)
{
    union { double d; unsigned long long u; } cvt;
    cvt.d = v;
    psd_be32(b, (unsigned long long)(cvt.u >> 32));
    psd_be32(b, (unsigned long long)(cvt.u & 0xFFFFFFFFull));
}

static void psd_fourcc(Buf* b, const char* key)
{
    char d[4] = { ' ', ' ', ' ', ' ' };
    for (int i = 0; i < 4 && key[i]; ++i) d[i] = key[i];
    psd_put(b, d, 4);
}

/* A Pascal string padded so its total size is a multiple of `pad`. */
static void psd_pascal(Buf* b, const char* s, size_t pad)
{
    size_t chars = s ? strlen(s) : 0;
    if (chars > 255) chars = 255;

    size_t total = 1 + chars;
    if (pad && total % pad) total += pad - (total % pad);

    unsigned char padded[256 + 8];
    padded[0] = (unsigned char)chars;
    for (size_t i = 0; i < chars; ++i) padded[1 + i] = (unsigned char)s[i];
    for (size_t i = chars + 1; i < total; ++i) padded[i] = 0;

    psd_put(b, padded, total);
}

static void psd_extra_block(Buf* b, const char* key, const unsigned char* data, size_t len)
{
    psd_fourcc(b, "8BIM");
    psd_fourcc(b, key);
    psd_be32(b, len);
    psd_put(b, data, len);
    if (len & 1u) psd_put(b, "\0", 1);
}

static int psd_mode_of(const PsdSpec* spec)  { return spec->mode ? spec->mode : PSD_MODE_RGB; }
static int psd_depth_of(const PsdSpec* spec) { return spec->depth ? spec->depth : 8; }

/* Colour channels of a mode; bitmap, grayscale and indexed have one. */
static int psd_mode_channels(int mode)
{
    switch (mode) {
        case PSD_MODE_CMYK:  return 4;
        case PSD_MODE_RGB:   return 3;
        case PSD_MODE_LAB:   return 3;
        case PSD_MODE_MULTI: return 3;
        default:             return 1;
    }
}

/* Channel descriptors of a record: colour planes, the transparency plane and
   the mask plane. */
static int psd_record_channels(const PsdSpec* spec, const PsdLayerSpec* l)
{
    if (l->group || l->group_close || l->fill) return 0;

    int n = psd_mode_channels(psd_mode_of(spec));
    if (l->alpha < 255 && psd_depth_of(spec) != 1) ++n;
    if (l->mask) ++n;
    return n;
}

/* The logical 0..255 value of one channel of a record at (x,y). */
static int psd_channel_value(const PsdSpec* spec, int index, int channel, int x, int y)
{
    const PsdLayerSpec* l = &spec->layers[index];
    int mode = psd_mode_of(spec);
    int colour = psd_mode_channels(mode);

    if (channel == colour) return (int)l->alpha;   /* transparency */

    pixel_bgra px = fixture_psd_layer_pixel(spec, index, x, y);
    int r = pixel_bgra_getr(px), g = pixel_bgra_getg(px), b = pixel_bgra_getb(px);

    switch (mode) {
        case PSD_MODE_GRAY:   return psd_depth_of(spec) == 1 ? (r >= 128 ? 255 : 0) : r;
        case PSD_MODE_INDEXED:return r;
        case PSD_MODE_CMYK:   return channel == 0 ? 255 - r
                                 : (channel == 1 ? 255 - g
                                 : (channel == 2 ? 255 - b : 0));
        case PSD_MODE_LAB:    return channel == 0 ? r : 128;         /* L, a, b */
        default:              return channel == 0 ? r : (channel == 1 ? g : b);
    }
}

static void psd_put_sample(Buf* b, int value, int depth)
{
    if (depth == 16)      psd_be16(b, (unsigned)(value * 257));
    else if (depth == 32) psd_be_float32(b, (float)value / 255.0f);
    else { unsigned char v = (unsigned char)value; psd_put(b, &v, 1); }
}

/* One plane of a record: rows of samples, or packed bits when 1 bit deep. */
static void put_plane(Buf* b, const PsdSpec* spec, int index, int channel)
{
    const PsdLayerSpec* l = &spec->layers[index];
    int depth = psd_depth_of(spec);

    if (depth == 1) {
        int bits  = l->right - l->left;
        int bytes = (bits + 7) / 8;

        for (int y = l->top; y < l->bottom; ++y) {
            for (int byte = 0; byte < bytes; ++byte) {
                unsigned char packed = 0;
                for (int i = 0; i < 8; ++i) {
                    int x = l->left + byte * 8 + i;
                    packed = (unsigned char)(packed << 1);
                    if (x < l->right && psd_channel_value(spec, index, channel, x, y) >= 128)
                        packed |= 1u;
                }
                psd_put(b, &packed, 1);
            }
        }
        return;
    }

    for (int y = l->top; y < l->bottom; ++y)
        for (int x = l->left; x < l->right; ++x)
            psd_put_sample(b, psd_channel_value(spec, index, channel, x, y), depth);
}

/* The raster mask plane: 255 inside the mask rectangle, its default outside. */
static void put_mask_plane(Buf* b, const PsdSpec* spec, const PsdLayerSpec* l)
{
    int depth = psd_depth_of(spec);

    for (int y = l->top; y < l->bottom; ++y)
        for (int x = l->left; x < l->right; ++x) {
            bool inside = (x >= l->mask_left && x < l->mask_right &&
                          y >= l->mask_top  && y < l->mask_bottom);
            psd_put_sample(b, inside ? 255 : (int)l->mask_default, depth);
        }
}

static size_t plane_bytes(const PsdLayerSpec* l, int depth)
{
    long long width  = l->right - l->left;
    long long height = l->bottom - l->top;

    if (depth == 1) return (size_t)(((width + 7) / 8) * height);   /* packed rows */
    return (size_t)width * (size_t)height * (size_t)(depth / 8);
}

/* The path of a vector mask: one closed subpath tracing a rectangle. */
static void put_path_rect(Buf* b, int lw, int lh, int x0, int y0, int x1, int y1)
{
    static const char zero[22] = {0};

    psd_be16(b, 6);            /* path fill rule record */
    psd_be16(b, 1);            /* non-zero winding */
    psd_put(b, zero, 22);

    psd_be16(b, 0);            /* closed subpath length record */
    psd_be16(b, 4);            /* four knots */
    psd_put(b, zero, 22);

    const int xs[4] = { x0, x1, x1, x0 };
    const int ys[4] = { y0, y0, y1, y1 };

    for (int i = 0; i < 4; ++i) {
        double ax = (double)xs[i] / (double)lw, ay = (double)ys[i] / (double)lh;
        long long fx = llround(ax * 16777216.0), fy = llround(ay * 16777216.0);

        psd_be16(b, 1);        /* closed, linked knot */
        psd_be32(b, (unsigned long long)fx); psd_be32(b, (unsigned long long)fy);
        psd_be32(b, (unsigned long long)fx); psd_be32(b, (unsigned long long)fy);
        psd_be32(b, (unsigned long long)fx); psd_be32(b, (unsigned long long)fy);
    }
}

static void put_descriptor(Buf* b, unsigned char r, unsigned char g, unsigned char bl)
{
    psd_fourcc(b, "Objc");
    psd_be32(b, 3);
    psd_pascal(b, "R", 4); psd_fourcc(b, "doub"); psd_be_float(b, (float)r);
    psd_pascal(b, "G", 4); psd_fourcc(b, "doub"); psd_be_float(b, (float)g);
    psd_pascal(b, "B", 4); psd_fourcc(b, "doub"); psd_be_float(b, (float)bl);
}

/* ----------------------------------------------------------------- the file */

bool fixture_write_psd_spec(const char* name, const PsdSpec* spec)
{
    app_assert(spec != NULL);
    if (spec->w <= 0 || spec->h <= 0) return false;

    int depth = psd_depth_of(spec);

    Buf info; buf_init(&info);

    psd_be16(&info, (unsigned int)spec->layer_count);

    /* Records run bottom-up: the first one is the bottom layer. */
    for (int r = 0; r < spec->layer_count; ++r) {
        const PsdLayerSpec* l = &spec->layers[spec->layer_count - 1 - r];

        psd_be_i32(&info, l->top);
        psd_be_i32(&info, l->left);
        psd_be_i32(&info, l->bottom);
        psd_be_i32(&info, l->right);

        int channels = psd_record_channels(spec, l);
        psd_be16(&info, (unsigned int)channels);

        int colour = psd_mode_channels(psd_mode_of(spec));
        for (int ch = 0; ch < channels; ++ch) {
            int id = (ch < colour) ? ch : (l->mask && ch == colour) ? -2 : -1;
            psd_be16(&info, (unsigned short)id);

            size_t bytes = (id == -2) ? plane_bytes(l, depth) + 2ull
                                      : plane_bytes(l, depth) + 2ull;
            if (spec->psb) psd_be64(&info, bytes);
            else           psd_be32(&info, bytes);
        }

        psd_fourcc(&info, "8BIM");
        psd_fourcc(&info, l->blend ? l->blend : "norm");
        psd_put(&info, &l->opacity, 1);
        unsigned char clipping = l->clipped ? 1u : 0u;
        psd_put(&info, &clipping, 1);
        unsigned char flags = l->visible ? 0x00u : 0x02u;
        psd_put(&info, &flags, 1);
        psd_put(&info, "\0", 1);                     /* filler */

        size_t extra_start = info.len;
        psd_be32(&info, 0);                          /* extra data length, fixed below */

        if (l->mask) {
            psd_be32(&info, 20);                     /* the mask header */
            psd_be_i32(&info, l->mask_top);
            psd_be_i32(&info, l->mask_left);
            psd_be_i32(&info, l->mask_bottom);
            psd_be_i32(&info, l->mask_right);
            psd_put(&info, &l->mask_default, 1);
            unsigned char mflags = 0;
            if (l->mask_disabled) mflags |= 0x02u;
            if (l->mask_inverted) mflags |= 0x04u;
            psd_put(&info, &mflags, 1);
            psd_put(&info, "\0\0", 2);               /* padding */
        } else {
            psd_be32(&info, 0);
        }

        if (l->blend_if) {
            psd_be32(&info, 32);                     /* four source/destination pairs */
            psd_be16(&info, 0); psd_be16(&info, 255); psd_be16(&info, 0); psd_be16(&info, 255);
            psd_be16(&info, l->bl_src_low);  psd_be16(&info, l->bl_src_high);
            psd_be16(&info, l->bl_dst_low);  psd_be16(&info, l->bl_dst_high);
            psd_be16(&info, 0); psd_be16(&info, 255); psd_be16(&info, 0); psd_be16(&info, 255);
            psd_be16(&info, 0); psd_be16(&info, 255); psd_be16(&info, 0); psd_be16(&info, 255);
        } else {
            psd_be32(&info, 0);
        }

        if (l->name) {
            psd_pascal(&info, l->name, 4);

            size_t chars = strlen(l->name);
            if (chars > 255) chars = 255;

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
            unsigned char payload[4] = { 0, 0, 0, 1 };    /* open group */
            psd_extra_block(&info, "lsct", payload, 4);
        }
        if (l->group_close) {
            unsigned char payload[4] = { 0, 0, 0, 3 };    /* group end */
            psd_extra_block(&info, "lsct", payload, 4);
        }

        if (l->vmask) {
            unsigned char header[8] = { 0, 0, 0, 3, 0, 0, 0, 0 };
            if (l->vm_inverted) header[7] = 1;

            psd_fourcc(&info, "8BIM");
            psd_fourcc(&info, "vmsk");
            psd_be32(&info, 8 + 6 * PSD_PATH_RECORD);   /* two records plus four knots */
            psd_put(&info, header, 8);
            put_path_rect(&info, l->right - l->left, l->bottom - l->top,
                          l->vm_left, l->vm_top, l->vm_right, l->vm_bottom);
        }

        if (l->fill) {
            Buf desc; buf_init(&desc);
            psd_be32(&desc, 16);
            put_descriptor(&desc, l->r, l->g, l->b);
            psd_extra_block(&info, "SoCo", desc.data, desc.len);
            buf_free(&desc);
        }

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
        int channels = psd_record_channels(spec, l);
        int colour = psd_mode_channels(psd_mode_of(spec));

        for (int ch = 0; ch < channels; ++ch) {
            psd_be16(&info, 0);          /* uncompressed */
            if (ch == colour && l->mask) put_mask_plane(&info, spec, l);
            else                         put_plane(&info, spec, i, ch);
        }
    }

    Buf resources; buf_init(&resources);

    if (spec->thumb_seed) {
        int tw = spec->w / 2, th = spec->h / 2;
        if (tw < 1) tw = 1;
        if (th < 1) th = 1;
        int widthbytes = (tw * 3 + 3) / 4 * 4;

        Buf thumb; buf_init(&thumb);
        psd_be32(&thumb, 0);                              /* kRawRGB */
        psd_be32(&thumb, (unsigned)tw);
        psd_be32(&thumb, (unsigned)th);
        psd_be32(&thumb, (unsigned)widthbytes);
        psd_be32(&thumb, (unsigned)(widthbytes * th));
        psd_be32(&thumb, (unsigned)(widthbytes * th));
        psd_be16(&thumb, 24);
        psd_be16(&thumb, 1);

        for (int y = 0; y < th; ++y) {
            for (int x = 0; x < tw; ++x) {
                pixel_bgra px = fixture_expected_pixel(spec->thumb_seed, x, y);
                unsigned char v = (unsigned char)pixel_bgra_getr(px); psd_put(&thumb, &v, 1);
                v = (unsigned char)pixel_bgra_getg(px); psd_put(&thumb, &v, 1);
                v = (unsigned char)pixel_bgra_getb(px); psd_put(&thumb, &v, 1);
            }
            for (int x = tw * 3; x < widthbytes; ++x) psd_put(&thumb, "\0", 1);
        }

        psd_fourcc(&resources, "8BIM");
        psd_be16(&resources, 1036);
        psd_put(&resources, "\0\0", 2);                   /* no name */
        psd_be32(&resources, thumb.len);
        psd_put(&resources, thumb.data, thumb.len);
        buf_free(&thumb);
    }

    Buf file; buf_init(&file);

    psd_fourcc(&file, "8BPS");
    psd_be16(&file, spec->psb ? 2u : 1u);
    psd_put(&file, "\0\0\0\0\0\0", 6);
    psd_be16(&file, (unsigned int)psd_mode_channels(psd_mode_of(spec)));
    psd_be32(&file, (unsigned int)spec->h);
    psd_be32(&file, (unsigned int)spec->w);
    psd_be16(&file, (unsigned int)depth);
    psd_be16(&file, (unsigned int)psd_mode_of(spec));

    if (psd_mode_of(spec) == PSD_MODE_INDEXED) {
        psd_be32(&file, 768);
        for (int i = 0; i < 256; ++i) { unsigned char v = (unsigned char)i;         psd_put(&file, &v, 1); }
        for (int i = 0; i < 256; ++i) { unsigned char v = (unsigned char)(255 - i); psd_put(&file, &v, 1); }
        for (int i = 0; i < 256; ++i) { unsigned char v = 128;                      psd_put(&file, &v, 1); }
    } else {
        psd_be32(&file, 0);                              /* colour mode data */
    }

    psd_be32(&file, resources.len);
    if (resources.len) psd_put(&file, resources.data, resources.len);
    buf_free(&resources);

    unsigned long long section = info.len + (spec->psb ? 8ull : 4ull) + 4ull;
    if (spec->psb) psd_be64(&file, section);
    else           psd_be32(&file, section);

    if (spec->psb) psd_be64(&file, info.len);
    else           psd_be32(&file, info.len);
    psd_put(&file, info.data, info.len);
    psd_be32(&file, 0);                                  /* global layer mask */

    if (spec->preview_seed) {
        psd_be16(&file, 0);
        for (int ch = 0; ch < 3; ++ch)
            for (int y = 0; y < spec->h; ++y)
                for (int x = 0; x < spec->w; ++x) {
                    pixel_bgra px = fixture_expected_pixel(spec->preview_seed, x, y);
                    unsigned char v = (unsigned char)((ch == 0) ? pixel_bgra_getr(px)
                                        : (ch == 1) ? pixel_bgra_getg(px)
                                                    : pixel_bgra_getb(px));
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

/* ----------------------------------------------------------------- the model */

/* One layer's own pixel at (x,y): transparent outside its bounds. */
pixel_bgra fixture_psd_layer_pixel(const PsdSpec* spec, int index, int x, int y)
{
    app_assert(spec != NULL);
    app_assert(index >= 0 && index < spec->layer_count);

    const PsdLayerSpec* l = &spec->layers[index];
    if (x < l->left || x >= l->right || y < l->top || y >= l->bottom)
        return pixel_bgra_of(0, 0, 0, 0);

    int r, g, b;
    if (l->seed) {
        pixel_bgra px = fixture_expected_pixel(l->seed, x, y);
        r = pixel_bgra_getr(px); g = pixel_bgra_getg(px); b = pixel_bgra_getb(px);
    } else {
        r = l->r; g = l->g; b = l->b;
    }

    switch (psd_mode_of(spec)) {
        case PSD_MODE_GRAY:   r = g = b = r; break;
        case PSD_MODE_INDEXED:g = 255 - r; b = 128; break;
        case PSD_MODE_LAB:    r = g = b = r; break;
        default:              break;
    }

    return pixel_bgra_of(b, g, r, l->alpha);
}

/* The groups enclosing a layer: records run bottom to top, so the array (which
   is top first) is read backwards. `opacity` is the layer's own times that of
   every group around it; `hidden` is true when one of those groups is hidden. */
static void fixture_psd_groups(const PsdSpec* spec, int index,
                               int* opacity, bool* hidden)
{
    app_assert(spec != NULL);
    app_assert(opacity != NULL);
    app_assert(hidden != NULL);

    typedef struct PsdGroupSpec { int opacity; bool hidden; } PsdGroupSpec;

    PsdGroupSpec* stack = (PsdGroupSpec*)heap_alloc_zero((size_t)spec->layer_count * sizeof(PsdGroupSpec));
    int depth = 0;

    *opacity = spec->layers[index].opacity;
    *hidden  = false;

    if (stack) {
        for (int i = spec->layer_count - 1; i > index; --i) {
            const PsdLayerSpec* l = &spec->layers[i];
            if (l->group) {
                stack[depth].opacity = l->opacity;
                stack[depth].hidden  = !l->visible;
                ++depth;
            } else if (l->group_close && depth > 0) {
                --depth;
            }
        }
        for (int d = 0; d < depth; ++d) {
            if (stack[d].hidden) *hidden = true;
            *opacity = (int)lroundf((float)*opacity * (float)stack[d].opacity / 255.0f);
        }
        free(stack);
    }
}

/* The visibility the file gives a layer: its own, and every group around it. */
static bool fixture_psd_file_visible(const PsdSpec* spec, int index)
{
    int opacity = 255;
    bool hidden = false;
    fixture_psd_groups(spec, index, &opacity, &hidden);
    return spec->layers[index].visible && !hidden;
}

/* The opacity a layer carries: its own times that of every group around it. */
static int fixture_psd_opacity(const PsdSpec* spec, int index)
{
    int opacity = 255;
    bool hidden = false;
    fixture_psd_groups(spec, index, &opacity, &hidden);
    return opacity;
}

/* Position of layer `index` among the pixel layers, in display order. */
static int fixture_psd_layer_index(const PsdSpec* spec, int index)
{
    int n = 0;
    for (int i = 0; i < index; ++i)
        if (!spec->layers[i].group && !spec->layers[i].group_close) ++n;
    return n;
}

static int psd_range_map(unsigned short src_low, unsigned short src_high,
                         unsigned short dst_low, unsigned short dst_high, int value)
{
    if (src_high <= src_low) return value;

    int v = value < (int)src_low ? (int)src_low
                                 : (value > (int)src_high ? (int)src_high : value);
    int mapped = (int)dst_low + (v - (int)src_low) * ((int)dst_high - (int)dst_low)
                                 / ((int)src_high - (int)src_low);
    return mapped < 0 ? 0 : (mapped > 255 ? 255 : mapped);
}

/* The picture the visible layers compose to at (x,y). */
pixel_bgra fixture_psd_pixel(const PsdSpec* spec, int x, int y, const bool* painted)
{
    app_assert(spec != NULL);

    double ca = 0.0, cr = 0.0, cg = 0.0, cb = 0.0;
    int coverage = 0;

    for (int i = spec->layer_count - 1; i >= 0; --i) {
        const PsdLayerSpec* l = &spec->layers[i];
        if (l->group || l->group_close) continue;
        if (painted && !painted[fixture_psd_layer_index(spec, i)]) continue;
        if (!painted && !fixture_psd_file_visible(spec, i)) continue;

        pixel_bgra px = fixture_psd_layer_pixel(spec, i, x, y);
        int a = pixel_bgra_geta(px);
        if (a == 0) continue;

        int r = pixel_bgra_getr(px), g = pixel_bgra_getg(px), b = pixel_bgra_getb(px);
        if (l->blend_if) r = psd_range_map(l->bl_src_low, l->bl_src_high,
                                          l->bl_dst_low, l->bl_dst_high, r);

        a = (int)lroundf((float)a * (float)fixture_psd_opacity(spec, i) / 255.0f);

        if (l->mask && !l->mask_disabled) {
            bool inside = (x >= l->mask_left && x < l->mask_right &&
                          y >= l->mask_top  && y < l->mask_bottom);
            int mv = inside ? 255 : (int)l->mask_default;
            if (l->mask_inverted) mv = 255 - mv;
            a = (int)lroundf((float)a * (float)mv / 255.0f);
        }

        if (l->vmask) {
            bool inside = (x - l->left >= l->vm_left && x - l->left < l->vm_right &&
                          y - l->top  >= l->vm_top  && y - l->top  < l->vm_bottom);
            int mv = inside ? 255 : 0;
            if (l->vm_inverted) mv = 255 - mv;
            a = (int)lroundf((float)a * (float)mv / 255.0f);
        }

        if (l->clipped) a = (int)lroundf((float)a * (float)coverage / 255.0f);
        if (a <= 0) continue;
        if (a > coverage) coverage = a;

        double bl = (double)a / 255.0;
        double lr = (double)r / 255.0;
        double lg = (double)g / 255.0;
        double lb = (double)b / 255.0;

        cr = ca * (1.0 - bl) * cr + bl * (1.0 - ca) * lr + ca * bl * lr;
        cg = ca * (1.0 - bl) * cg + bl * (1.0 - ca) * lg + ca * bl * lg;
        cb = ca * (1.0 - bl) * cb + bl * (1.0 - ca) * lb + ca * bl * lb;
        ca = ca + bl - ca * bl;
    }

    return pixel_bgra_of((unsigned char)(cb * 255.0 + 0.5),
                         (unsigned char)(cg * 255.0 + 0.5),
                         (unsigned char)(cr * 255.0 + 0.5),
                         (unsigned char)(ca * 255.0 + 0.5));
}

/* ----------------------------------------------------------------- fixtures */

#define TAIL(clipped, fill, mask, ml, mt, mr, mb, mdef, mdis, minv,                \
            vmask, vl, vt, vr, vb, vinv, blendif, sl, sh, dl, dh)                  \
    clipped, fill, mask, ml, mt, mr, mb, mdef, mdis, minv,                         \
    vmask, vl, vt, vr, vb, vinv, blendif, sl, sh, dl, dh

#define NOEXTRA      TAIL(false, false, false, 0, 0, 0, 0, 0, false, false,        \
                          false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)
#define MASKED(ml,mt,mr,mb,mdef)   TAIL(false, false, true, ml, mt, mr, mb, mdef,  \
                          false, false, false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)
#define VMASK(vl,vt,vr,vb,vinv)    TAIL(false, false, false, 0, 0, 0, 0, 0, false, \
                          false, true, vl, vt, vr, vb, vinv, false, 0, 0, 0, 0)
#define CLIPPED      TAIL(true, false, false, 0, 0, 0, 0, 0, false, false,         \
                          false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)
#define SOLID        TAIL(false, true, false, 0, 0, 0, 0, 0, false, false,         \
                          false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)
#define RANGES(sl,sh,dl,dh)        TAIL(false, false, false, 0, 0, 0, 0, 0, false, \
                          false, false, 0, 0, 0, 0, false, true, sl, sh, dl, dh)

#define L(left, top, right, bottom, seed, r, g, b, alpha, opacity, blend, name,    \
          visible, group, close, tail)                                             \
    { left, top, right, bottom, seed, r, g, b, alpha, opacity, blend, name,        \
      visible, group, close, tail }

static const PsdLayerSpec g_flat =
    L(0, 0, 8, 8, 5111, 0, 0, 0, 255, 255, NULL, "Background", true, false, false, NOEXTRA);
const PsdSpec PSD_FLAT = { 8, 8, &g_flat, 1, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_preview[] = {
    L(0, 0, 16, 12, 7777, 0, 0, 0, 255, 255, NULL, "Background", true, false, false, NOEXTRA)
};
const PsdSpec PSD_FLAT_PREVIEW = { 16, 12, g_preview, 1, false, 4242, 0, 0, 0 };

static const PsdLayerSpec g_stack[] = {
    L(0, 0, 20, 15, 101, 240, 40, 40, 255, 255, NULL, "Top",    true, false, false, NOEXTRA),
    L(4, 3, 12, 16, 0, 30, 180, 140, 255, 255, NULL, "Right",   true, false, false, NOEXTRA),
    L(0, 0, 20, 15, 0, 0, 0, 0, 255, 255, NULL, "",             true, false, true,  NOEXTRA),
    L(2, 2, 10, 14, 0, 90, 90, 220, 255, 255, NULL, "Hidden",   false, false, false, NOEXTRA),
    L(0, 0, 20, 15, 0, 0, 0, 0, 255, 255, NULL, "Group",        true, true,  false, NOEXTRA),
    L(0, 0, 20, 15, 0, 200, 120, 80, 255, 255, NULL, "Bottom",  true, false, false, NOEXTRA)
};
const PsdSpec PSD_STACK = { 20, 15, g_stack, 6, false, 3131, 0, 0, 0 };

static const PsdLayerSpec g_groups[] = {
    L(0, 0, 24, 18, 0, 240, 40, 40, 255, 255, NULL, "Top",     true, false, false, NOEXTRA),
    L(0, 0, 24, 18, 0, 0, 0, 0, 255, 255, NULL, "",            true, false, true,  NOEXTRA),
    L(2, 2, 10, 14, 0, 90, 90, 220, 255, 255, NULL, "Gift",    true, false, false, NOEXTRA),
    L(0, 0, 24, 18, 0, 0, 0, 0, 255, 255, NULL, "",            true, false, true,  NOEXTRA),
    L(4, 4, 12, 16, 0, 30, 180, 140, 255, 255, NULL, "Inside", true, false, false, NOEXTRA),
    L(0, 0, 24, 18, 0, 0, 0, 0, 255, 255, NULL, "Off",         false, true, false, NOEXTRA),
    L(0, 0, 24, 18, 0, 0, 0, 0, 255, 255, NULL, "Wrap",        true, true,  false, NOEXTRA),
    L(0, 0, 24, 18, 0, 200, 120, 80, 255, 255, NULL, "Base",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_GROUPS = { 24, 18, g_groups, 8, false, 5151, 0, 0, 0 };

static const PsdLayerSpec g_alpha[] = {
    L(0, 0, 12, 10, 0, 250, 100, 20, 128, 255, NULL, "Translucent", true, false, false, NOEXTRA),
    L(0, 0, 12, 10, 0, 20, 20, 20, 255, 255, NULL, "Base",         true, false, false, NOEXTRA)
};
const PsdSpec PSD_ALPHA = { 12, 10, g_alpha, 2, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_psb[] = {
    L(0,  0, 40, 30, 0, 10, 200, 30, 255, 255, NULL, "Upper", true, false, false, NOEXTRA),
    L(10, 5, 20, 30, 0, 200, 10, 10, 255, 255, NULL, "Lower", true, false, false, NOEXTRA)
};
const PsdSpec PSD_PSB = { 40, 30, g_psb, 2, true, 9090, 0, 0, 0 };

const PsdSpec PSD_NO_LAYER = { 6, 6, NULL, 0, false, 6161, 0, 0, 0 };

/* A half mask, an inverted mask and a disabled mask over a green base. */
static const PsdLayerSpec g_mask[] = {
    L(0, 0, 6, 10, 0, 255, 0, 0, 255, 255, NULL, "Half",     true, false, false, MASKED(0, 0, 3, 10, 0)),
    L(6, 0, 12, 10, 0, 0, 0, 255, 255, 255, NULL, "Inverted", true, false, false,
      TAIL(false, false, true, 6, 0, 9, 10, 0, false, true, false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)),
    L(12, 0, 18, 10, 0, 255, 255, 0, 255, 255, NULL, "Disabled", true, false, false,
      TAIL(false, false, true, 12, 0, 15, 10, 0, true, false, false, 0, 0, 0, 0, false, false, 0, 0, 0, 0)),
    L(0, 0, 18, 10, 0, 0, 255, 0, 255, 255, NULL, "Base",    true, false, false, NOEXTRA)
};
const PsdSpec PSD_MASK = { 18, 10, g_mask, 4, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_vmask[] = {
    L(0, 0, 5, 10, 0, 255, 0, 0, 255, 255, NULL, "CutOut",  true, false, false, VMASK(0, 0, 3, 10, true)),
    L(5, 0, 10, 10, 0, 0, 0, 255, 255, 255, NULL, "Inside", true, false, false, VMASK(2, 3, 5, 8, false)),
    L(0, 0, 10, 10, 0, 0, 255, 0, 255, 255, NULL, "Base",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_VMASK = { 10, 10, g_vmask, 3, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_clip[] = {
    L(3, 0, 9, 10, 0, 0, 0, 255, 255, 255, NULL, "Clipped", true, false, false, CLIPPED),
    L(0, 0, 5, 10, 0, 255, 0, 0, 255, 255, NULL, "Base",    true, false, false, NOEXTRA),
    L(0, 0, 10, 10, 0, 0, 0, 0, 255, 255, NULL, "Orphan",  true, false, false, CLIPPED)
};
const PsdSpec PSD_CLIP = { 10, 10, g_clip, 3, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_blendif[] = {
    L(0, 0, 10, 8, 0, 100, 0, 0, 255, 255, NULL, "Remapped", true, false, false, RANGES(0, 125, 200, 250)),
    L(0, 0, 10, 8, 0, 255, 255, 255, 255, 255, NULL, "Base",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_BLENDIF = { 10, 8, g_blendif, 2, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_gopacity[] = {
    L(0, 0, 2, 8, 0, 0, 255, 0, 255, 255, NULL, "Outside", true, false, false, NOEXTRA),
    L(0, 0, 10, 8, 0, 0, 0, 0, 255, 255, NULL, "",        true, false, true,  NOEXTRA),
    L(0, 0, 10, 8, 0, 0, 0, 0, 255, 255, NULL, "Inside",  true, false, false, NOEXTRA),
    L(0, 0, 10, 8, 0, 0, 0, 0, 255, 128, NULL, "Group",   true, true,  false, NOEXTRA),
    L(0, 0, 10, 8, 0, 255, 255, 255, 255, 255, NULL, "White", true, false, false, NOEXTRA)
};
const PsdSpec PSD_GROPACITY = { 10, 8, g_gopacity, 5, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_fill[] = {
    L(0, 0, 12, 10, 0, 10, 20, 30, 255, 255, NULL, "Solid", true, false, false, SOLID),
    L(0, 0, 12, 10, 0, 200, 100, 50, 255, 255, NULL, "Base", true, false, false, NOEXTRA)
};
const PsdSpec PSD_FILL = { 12, 10, g_fill, 2, false, 0, 0, 0, 0 };

static const PsdLayerSpec g_gray[] = {
    L(0, 0, 6, 6, 0, 120, 120, 120, 255, 255, NULL, "Gray", true, false, false, NOEXTRA),
    L(0, 0, 3, 6, 0, 40, 40, 40, 255, 255, NULL, "Dark",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_GRAY = { 6, 6, g_gray, 2, false, 0, PSD_MODE_GRAY, 8, 0 };

static const PsdLayerSpec g_bitmap[] = {
    L(0, 0, 8, 6, 0, 255, 255, 255, 255, 255, NULL, "White", true, false, false, NOEXTRA),
    L(0, 0, 4, 6, 0, 0, 0, 0, 255, 255, NULL, "Black",     true, false, false, NOEXTRA)
};
const PsdSpec PSD_BITMAP = { 8, 6, g_bitmap, 2, false, 0, PSD_MODE_GRAY, 1, 0 };

static const PsdLayerSpec g_indexed[] = {
    L(0, 0, 6, 6, 0, 7, 0, 0, 255, 255, NULL, "Palette", true, false, false, NOEXTRA),
    L(0, 0, 3, 6, 0, 200, 0, 0, 255, 255, NULL, "Other", true, false, false, NOEXTRA)
};
const PsdSpec PSD_INDEXED = { 6, 6, g_indexed, 2, false, 0, PSD_MODE_INDEXED, 8, 0 };

static const PsdLayerSpec g_cmyk[] = {
    L(0, 0, 6, 6, 0, 30, 90, 150, 255, 255, NULL, "CMYK",  true, false, false, NOEXTRA),
    L(0, 0, 3, 6, 0, 0, 0, 0, 255, 255, NULL, "Black",    true, false, false, NOEXTRA)
};
const PsdSpec PSD_CMYK = { 6, 6, g_cmyk, 2, false, 0, PSD_MODE_CMYK, 8, 0 };

static const PsdLayerSpec g_lab[] = {
    L(0, 0, 6, 6, 0, 255, 128, 128, 255, 255, NULL, "White", true, false, false, NOEXTRA),
    L(0, 0, 3, 6, 0, 0, 128, 128, 255, 255, NULL, "Black",  true, false, false, NOEXTRA)
};
const PsdSpec PSD_LAB = { 6, 6, g_lab, 2, false, 0, PSD_MODE_LAB, 8, 0 };

static const PsdLayerSpec g_multi[] = {
    L(0, 0, 6, 6, 0, 40, 90, 140, 255, 255, NULL, "Channels", true, false, false, NOEXTRA),
    L(0, 0, 3, 6, 0, 250, 10, 10, 255, 255, NULL, "Extra",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_MULTI = { 6, 6, g_multi, 2, false, 0, PSD_MODE_MULTI, 8, 0 };

static const PsdLayerSpec g_depth16[] = {
    L(0, 0, 6, 6, 0, 128, 64, 200, 255, 255, NULL, "Wide",  true, false, false, NOEXTRA),
    L(0, 0, 6, 6, 0, 30, 100, 20, 128, 255, NULL, "Alpha",  true, false, false, NOEXTRA)
};
const PsdSpec PSD_DEPTH16 = { 6, 6, g_depth16, 2, false, 0, PSD_MODE_RGB, 16, 0 };

static const PsdLayerSpec g_depth32[] = {
    L(0, 0, 6, 6, 0, 210, 70, 30, 255, 255, NULL, "Float",  true, false, false, NOEXTRA),
    L(0, 0, 6, 6, 0, 0, 0, 0, 255, 255, NULL, "Black",      true, false, false, NOEXTRA)
};
const PsdSpec PSD_DEPTH32 = { 6, 6, g_depth32, 2, false, 0, PSD_MODE_RGB, 32, 0 };

const PsdSpec PSD_THUMB = { 10, 8, NULL, 0, false, 0, 0, 0, 4321 };

static const PsdLayerSpec g_psb_mask[] = {
    L(0, 0, 40, 30, 0, 255, 0, 0, 255, 255, NULL, "Masked",  true, false, false, MASKED(0, 0, 20, 30, 0)),
    L(0, 0, 40, 30, 0, 0, 180, 90, 255, 255, NULL, "Base",   true, false, false, NOEXTRA)
};
const PsdSpec PSD_PSB_MASK = { 40, 30, g_psb_mask, 2, true, 0, 0, 0, 0 };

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

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_mask_psd)
{
    fixture_write_psd_spec("psd_mask.psd", &PSD_MASK);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_vmask_psd)
{
    fixture_write_psd_spec("psd_vmask.psd", &PSD_VMASK);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_clip_psd)
{
    fixture_write_psd_spec("psd_clip.psd", &PSD_CLIP);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_blendif_psd)
{
    fixture_write_psd_spec("psd_blendif.psd", &PSD_BLENDIF);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_gopacity_psd)
{
    fixture_write_psd_spec("psd_gopacity.psd", &PSD_GROPACITY);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_fill_psd)
{
    fixture_write_psd_spec("psd_fill.psd", &PSD_FILL);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_gray_psd)
{
    fixture_write_psd_spec("psd_gray.psd", &PSD_GRAY);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_bitmap_psd)
{
    fixture_write_psd_spec("psd_bitmap.psd", &PSD_BITMAP);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_indexed_psd)
{
    fixture_write_psd_spec("psd_indexed.psd", &PSD_INDEXED);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_cmyk_psd)
{
    fixture_write_psd_spec("psd_cmyk.psd", &PSD_CMYK);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_lab_psd)
{
    fixture_write_psd_spec("psd_lab.psd", &PSD_LAB);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_multi_psd)
{
    fixture_write_psd_spec("psd_multi.psd", &PSD_MULTI);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_depth16_psd)
{
    fixture_write_psd_spec("psd_depth16.psd", &PSD_DEPTH16);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_depth32_psd)
{
    fixture_write_psd_spec("psd_depth32.psd", &PSD_DEPTH32);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_thumb_psd)
{
    fixture_write_psd_spec("psd_thumb.psd", &PSD_THUMB);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_psd_psb_mask_psb)
{
    fixture_write_psd_spec("psd_psb_mask.psb", &PSD_PSB_MASK);
}
