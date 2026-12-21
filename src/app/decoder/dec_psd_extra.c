#include "../definc.h"

#include "dec_psd_extra.h"

#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   The extra data of a layer record: the mask header, the blending ranges, the
   legacy Pascal name and the tagged blocks of the additional layer
   information. Every block is read with its own bounds check: a record that
   cannot be walked simply yields no mask, no ranges and no fill.
   doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

static unsigned be16u(const unsigned char* p)
{
    return (unsigned)((p[0] << 8) | p[1]);
}

static int be32s(const unsigned char* p)
{
    return (int)(((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
                 ((unsigned)p[2] << 8) | (unsigned)p[3]);
}

static unsigned be32u(const unsigned char* p)
{
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

static double be64d(const unsigned char* p)
{
    union { unsigned long long u; double d; } cvt;
    cvt.u = ((unsigned long long)be32u(p) << 32) | (unsigned long long)be32u(p + 4);
    return cvt.d;
}

static bool mask_header(const unsigned char* d, size_t len, PsdMask* out)
{
    if (len < 20) return false;

    out->top    = be32s(d);
    out->left   = be32s(d + 4);
    out->bottom = be32s(d + 8);
    out->right  = be32s(d + 12);
    out->default_value = d[16];

    unsigned flags = d[17];
    out->relative  = (flags & 0x01u) != 0;
    out->disabled  = (flags & 0x02u) != 0;
    out->inverted  = (flags & 0x04u) != 0;

    size_t pos = 18;

    if (flags & 0x10u) {
        unsigned present = d[pos++];
        if (present & 0x01u) ++pos;                 /* user mask density: 1 byte */
        if (present & 0x02u) pos += 8;              /* user mask feather: double */
        if (present & 0x04u) ++pos;                 /* vector mask density: 1 byte */
        if (present & 0x08u) pos += 8;              /* vector mask feather: double */
    }

    if (len == 20) {
        pos += 2;                                   /* padding */
    } else if (pos + 18 <= len) {
        unsigned real_flags = d[pos];
        out->default_value = d[pos + 1];
        out->top    = be32s(d + pos + 2);
        out->left   = be32s(d + pos + 6);
        out->bottom = be32s(d + pos + 10);
        out->right  = be32s(d + pos + 14);
        out->relative  = (real_flags & 0x01u) != 0;
        out->disabled  = (real_flags & 0x02u) != 0;
        out->inverted  = (real_flags & 0x04u) != 0;
    }

    return true;
}

static void blend_if_read(const unsigned char* d, size_t len, PsdBlendIf* out)
{
    int pairs = (int)(len / 8u);
    if (pairs <= 0) return;

    out->ranges = (int*)heap_alloc_zero((size_t)pairs * 4 * sizeof(int));
    if (!out->ranges) return;

    out->pairs = pairs;
    for (int i = 0; i < pairs; ++i) {
        out->ranges[i * 4 + 0] = (int)be16u(d + i * 8 + 0);
        out->ranges[i * 4 + 1] = (int)be16u(d + i * 8 + 2);
        out->ranges[i * 4 + 2] = (int)be16u(d + i * 8 + 4);
        out->ranges[i * 4 + 3] = (int)be16u(d + i * 8 + 6);
    }
}

/* --------------------------------------------------------------------------
   ActionDescriptor walker: class, property count, then key (Pascal string),
   type and value. Objects, lists and references are descended into, so a
   colour stored deep inside a fill record is still found.
   -------------------------------------------------------------------------- */

typedef struct Desc {
    const unsigned char* d;
    size_t               len;
    size_t               pos;
    const char*          want;   /* the key the walker is looking for */
    double               value;
    bool                 found;
    bool                 ok;
} Desc;

static bool desc_pascal(Desc* r, char* out, size_t cap)
{
    if (r->pos >= r->len) { r->ok = false; return false; }

    /* A key is a length followed by its name; writers also pad short names to
       four bytes. Both spellings are accepted. */
    size_t chars = r->d[r->pos];
    if (chars >= 1 && chars <= 255 && r->pos + 1 + chars <= r->len) {
        size_t total = 1 + chars;
        if (total % 4) total += 4 - (total % 4);
        if (r->pos + total <= r->len) {
            size_t n = chars < cap ? chars : cap - 1;
            memcpy(out, r->d + r->pos + 1, n);
            out[n] = '\0';
            r->pos += total;
            return true;
        }
    }

    if (r->pos + 4 > r->len) { r->ok = false; return false; }
    unsigned n = be32u(r->d + r->pos);
    if (n == 0) { r->ok = false; return false; }
    if (n > 255 || r->pos + 4 + n > r->len) { r->ok = false; return false; }

    size_t take = n < cap ? n : cap - 1;
    memcpy(out, r->d + r->pos + 4, take);
    out[take] = '\0';
    r->pos += 4 + n;
    return true;
}

static bool desc_count(Desc* r, size_t* out)
{
    if (r->pos + 4 > r->len) { r->ok = false; return false; }
    *out = be32u(r->d + r->pos);
    r->pos += 4;
    return true;
}

static void desc_value(Desc* r, const char* key)
{
    if (!r->ok || r->pos + 4 > r->len) { r->ok = false; return; }

    char type[5];
    memcpy(type, r->d + r->pos, 4);
    type[4] = '\0';
    r->pos += 4;

    bool match = (key && key[0] && strcmp(key, r->want) == 0);

    if (strcmp(type, "doub") == 0) {
        if (r->pos + 8 > r->len) { r->ok = false; return; }
        if (match) { r->value = be64d(r->d + r->pos); r->found = true; }
        r->pos += 8;
        return;
    }
    if (strcmp(type, "long") == 0) {
        if (r->pos + 4 > r->len) { r->ok = false; return; }
        if (match) { r->value = (double)be32s(r->d + r->pos); r->found = true; }
        r->pos += 4;
        return;
    }
    if (strcmp(type, "bool") == 0) {
        if (r->pos >= r->len) { r->ok = false; return; }
        if (match) { r->value = r->d[r->pos] ? 1.0 : 0.0; r->found = true; }
        ++r->pos;
        return;
    }
    if (strcmp(type, "UntF") == 0) {
        r->pos += 4;
        if (r->pos + 8 > r->len) { r->ok = false; return; }
        if (match) { r->value = be64d(r->d + r->pos); r->found = true; }
        r->pos += 8;
        return;
    }
    if (strcmp(type, "UntV") == 0) {
        r->pos += 4;
        if (r->pos + 4 > r->len) { r->ok = false; return; }
        if (match) { r->value = (double)be32s(r->d + r->pos); r->found = true; }
        r->pos += 4;
        return;
    }
    if (strcmp(type, "TEXT") == 0 || strcmp(type, "raws") == 0) {
        size_t n;
        if (!desc_count(r, &n)) return;
        if (r->pos + n > r->len) { r->ok = false; return; }
        r->pos += n;
        return;
    }
    if (strcmp(type, "enum") == 0 || strcmp(type, "type") == 0) {
        if (r->pos + 8 > r->len) { r->ok = false; return; }
        r->pos += 8;
        return;
    }
    if (strcmp(type, "Obj ") == 0 || strcmp(type, "GlbO") == 0 || strcmp(type, "ref ") == 0) {
        size_t count;
        if (!desc_count(r, &count)) return;
        for (size_t i = 0; i < count && r->ok; ++i) {
            char child[16];
            if (!desc_pascal(r, child, sizeof child)) return;
            desc_value(r, child);
        }
        return;
    }
    if (strcmp(type, "VlLs") == 0) {
        size_t count;
        if (!desc_count(r, &count)) return;
        for (size_t i = 0; i < count && r->ok; ++i)
            desc_value(r, key);
        return;
    }

    r->ok = false;   /* unknown type: the descriptor cannot be walked further */
}

/* The first value stored under `key` anywhere in the descriptor. */
static bool desc_find(const unsigned char* data, size_t len, const char* key, double* out)
{
    if (len < 8) return false;

    Desc r;
    memset(&r, 0, sizeof r);
    r.d  = data;
    r.len = len;
    r.pos = 4;                                  /* the descriptor's class */
    r.want = key;
    r.ok = true;

    size_t count;
    if (!desc_count(&r, &count)) return false;

    for (size_t i = 0; i < count && r.ok && !r.found; ++i) {
        char child[16];
        if (!desc_pascal(&r, child, sizeof child)) break;
        desc_value(&r, child);
    }

    if (!r.found) return false;
    *out = r.value;
    return true;
}

static bool solid_fill(const unsigned char* data, size_t len, PsdFill* out)
{
    if (len < 8) return false;

    double r = 0, g = 0, b = 0;
    if (desc_find(data, len, "R", &r) &&
        desc_find(data, len, "G", &g) &&
        desc_find(data, len, "B", &b)) {
        out->solid = true;
        out->r = (unsigned char)(r < 0 ? 0 : (r > 255 ? 255 : r));
        out->g = (unsigned char)(g < 0 ? 0 : (g > 255 ? 255 : g));
        out->b = (unsigned char)(b < 0 ? 0 : (b > 255 ? 255 : b));
        return true;
    }

    double c, m, y, k;
    if (desc_find(data, len, "C", &c) && desc_find(data, len, "M", &m) &&
        desc_find(data, len, "Y", &y) && desc_find(data, len, "K", &k)) {
        out->solid = true;
        out->r = (unsigned char)(255 - (c + k));
        out->g = (unsigned char)(255 - (m + k));
        out->b = (unsigned char)(255 - (y + k));
        return true;
    }

    return false;
}

void psd_extra_read(const unsigned char* data, size_t len,
                    PsdMask* mask, PsdBlendIf* ranges, PsdFill* fill,
                    PsdVectorMask* vmask)
{
    app_assert(mask != NULL);
    app_assert(ranges != NULL);
    app_assert(fill != NULL);
    app_assert(vmask != NULL);

    memset(mask, 0, sizeof *mask);
    memset(ranges, 0, sizeof *ranges);
    memset(fill, 0, sizeof *fill);
    memset(vmask, 0, sizeof *vmask);

    if (len < 4) return;

    size_t pos = 4;
    unsigned mask_len = be32u(data);

    if (mask_len > 0 && pos + mask_len <= len) {
        if (mask_header(data + pos, mask_len, mask)) mask->present = true;
        pos += mask_len;
    }

    if (pos + 4 > len) return;
    unsigned blend_len = be32u(data + pos);
    pos += 4;

    if (blend_len > 0 && pos + blend_len <= len) {
        blend_if_read(data + pos, blend_len, ranges);
        pos += blend_len;
    }

    if (pos >= len) return;
    size_t name_len = data[pos];                 /* the legacy Pascal name */
    size_t padded   = ((name_len + 4) / 4) * 4;
    pos += padded;

    while (pos + 12 <= len) {
        unsigned key = be32u(data + pos + 4);
        unsigned block = be32u(data + pos + 8);
        pos += 12;

        if (block > len - pos) break;

        if (key == 0x766D736Bu /* 'vmsk' */ || key == 0x76736D73u /* 'vsms' */) {
            if (block >= 8) {
                unsigned flags = be32u(data + pos + 4);
                vmask->data     = data + pos + 8;
                vmask->len      = block - 8;
                vmask->inverted = (flags & 0x01u) != 0;
                vmask->disabled = (flags & 0x04u) != 0;
            }
        } else if (key == 0x536F436Fu /* 'SoCo' */) {
            if (block >= 4) solid_fill(data + pos + 4, block - 4, fill);
        }

        pos += block + (block & 1u);
    }
}

void psd_blend_if_free(PsdBlendIf* ranges)
{
    if (!ranges) return;
    free(ranges->ranges);
    ranges->ranges = NULL;
    ranges->pairs  = 0;
}

int psd_blend_if_map(const PsdBlendIf* ranges, int channel, int value)
{
    if (!ranges || ranges->pairs <= 1) return value;
    if (channel < 0 || channel >= ranges->pairs - 1) return value;

    const int* pair = ranges->ranges + (channel + 1) * 4;
    int src_low  = pair[0], src_high = pair[1];
    int dst_low  = pair[2], dst_high = pair[3];

    if (src_high <= src_low) return value;

    int v = value < src_low ? src_low : (value > src_high ? src_high : value);
    int mapped = dst_low + (v - src_low) * (dst_high - dst_low) / (src_high - src_low);

    return mapped < 0 ? 0 : (mapped > 255 ? 255 : mapped);
}
