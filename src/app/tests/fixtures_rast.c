#include "../definc.h"

#include "fixtures.h"
#include "fixtures_rast.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_rast.c - Sun Raster fixtures for the sun raster reader.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

const RastSpec RAST_MONO    = { "rast_mono.ras",    24, 16,  1, 1, 0,   0, 140, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_4BIT    = { "rast_4bit.ras",    13,  7,  4, 1, 0,   0, 141, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_8BIT    = { "rast_8bit.ras",    10,  8,  8, 1, 0,   0, 142, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_MAP_RGB = { "rast_map_rgb.ras", 12,  9,  8, 1, 1, 768, 143, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_MAP_RAW = { "rast_map_raw.ras", 12,  9,  4, 1, 2,  16, 144, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_MAP_1   = { "rast_map_1bit.ras", 8,  6,  1, 1, 1,   6, 145, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_MAP_LONG= { "rast_map_long.ras", 8,  6,  1, 1, 1, 768, 146, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_RGB24   = { "rast_rgb24.ras",   16, 12, 24, 3, 0,   0, 147, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_BGR24   = { "rast_bgr24.ras",   16, 12, 24, 1, 0,   0, 147, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_RGBA    = { "rast_rgba.ras",     8,  6, 32, 3, 0,   0, 148, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_BGRA    = { "rast_bgra32.ras",   8,  6, 32, 1, 0,   0, 149, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_MAP24   = { "rast_map24.ras",    6,  5, 24, 1, 1,   6, 150, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_RLE8    = { "rast_rle8.ras",     9,  4,  8, 2, 0,   0, 151, 200, -1, 0, 4, -1, 0 };
const RastSpec RAST_RLE1    = { "rast_rle1.ras",    24, 16,  1, 2, 0,   0, 152, 0,  -1, 0, 0, -1, 0 };
const RastSpec RAST_RLE4    = { "rast_rle4.ras",    13,  7,  4, 2, 0,   0, 153, 15, -1, 0, 0, -1, 0 };
const RastSpec RAST_RLE24   = { "rast_rle24.ras",    6,  4, 24, 3, 0,   0, 154, 200, -1, 0, 0, -1, 0 };
const RastSpec RAST_RLE32   = { "rast_rle32.ras",    6,  4, 32, 2, 0,   0, 155, 100, -1, 0, 0, -1, 0 };
const RastSpec RAST_RLELONG = { "rast_rle_long.ras", 20, 16, 8, 2, 0,   0, 158, 200, -1, 0, 0, -1, 0 };
const RastSpec RAST_ALPHA0  = { "rast_alpha0.ras",   6,  4, 32, 3, 0,   0, 159, -1, -1, 0, 0, 0,  0 };
const RastSpec RAST_ALPHA_DIFF = { "rast_alpha_diff.ras", 6, 4, 32, 3, 0, 0, 160, -1, -1, 0, 0, -1, 3 };
const RastSpec RAST_ALPHA_FLAT = { "rast_alpha_flat.ras", 6, 4, 32, 3, 0, 0, 161, 100, -1, 0, 0, -1, 3 };
const RastSpec RAST_WRONGLEN= { "rast_wronglen.ras", 10, 8,  8, 1, 0,   0, 156, -1,  0,  0, 0, -1, 0 };
const RastSpec RAST_BIGLEN  = { "rast_biglen.ras",   10, 8,  8, 1, 0,   0, 157, -1, 99999, 0, 0, -1, 0 };

const RastSpec RAST_FIRST   = { "rast_first.ras",   24, 16,  1, 1, 0,   0, 140, -1, -1, 0, 0, -1, 0 };
const RastSpec RAST_SECOND  = { "rast_second.ras",  10,  8,  8, 1, 0,   0, 142, -1, -1, 0, 0, -1, 0 };

size_t fixture_rast_row_bytes(int w, int depth)
{
    long long bits = (long long)w * (long long)depth;
    return (size_t)(((bits + 15) / 16) * 2);
}

/* The index or component the picture stores at (x,y). A flat picture stores
   `flat` everywhere except its first pixel, which stores 128 - the escape
   value - so the run-length fixtures exercise the literal escape. */
unsigned int fixture_rast_index(const RastSpec* s, int x, int y)
{
    app_assert(s != NULL);

    if (s->flat >= 0) {
        if (x == 0 && y == 0) {
            if (s->depth == 1) return 1u;
            if (s->depth == 4) return 15u;
            return 128u;
        }
        return (unsigned int)s->flat;
    }

    unsigned int gray = fixture_gray_at(s->seed, x, y);
    if (s->depth == 1) return gray >= 128u ? 1u : 0u;
    if (s->depth == 4) return gray >> 4;
    return gray;
}

/* The alpha byte a 32-bit picture stores at (x,y). */
static int fixture_rast_alpha(const RastSpec* s, int x, int y)
{
    if (s->alpha_flat >= 0) return s->alpha_flat;
    if (s->alpha_clear > 0)
        return ((size_t)y * (size_t)s->w + (size_t)x) >=
               (size_t)s->w * (size_t)s->h - (size_t)s->alpha_clear ? 0 : 255;
    return (int)fixture_alpha_at(s->seed, x, y);
}

/* The colour the decoded picture shows at (x,y). */
void fixture_rast_pixel(const RastSpec* s, int x, int y,
                        int* r, int* g, int* b, int* a)
{
    app_assert(s != NULL);
    app_assert(r != NULL); app_assert(g != NULL); app_assert(b != NULL); app_assert(a != NULL);

    *a = 255;

    if (s->depth >= 24) {
        if (s->flat >= 0) {
            int v = (int)((s->depth == 1 || s->depth == 4) ? (unsigned int)s->flat
                                                          : fixture_rast_index(s, x, y));
            *r = *g = *b = v;
        } else {
            fixture_expected_pixel(s->seed, x, y, r, g, b, a);
        }

        /* A 32-bit picture is drawn opaque when every alpha byte is the same or
           when the pixels the alpha hides differ in colour; otherwise the stored
           alpha shows. */
        if (s->depth == 32) {
            bool opaque = (s->alpha_flat >= 0) || (s->alpha_clear > 0 && s->flat < 0);
            *a = opaque ? 255 : fixture_rast_alpha(s, x, y);
        }
        return;
    }

    unsigned int idx = fixture_rast_index(s, x, y);

    if (s->map_len == 0) {
        int v;
        if (s->depth == 1)      v = idx ? 0 : 255;
        else if (s->depth == 4) v = (int)(idx * 17);
        else                    v = (int)idx;
        *r = *g = *b = v;
        return;
    }

    unsigned int entries = (s->map_type == 1) ? (unsigned)(s->map_len / 3) : (unsigned)s->map_len;
    if (idx >= entries) idx = entries - 1;

    if (s->map_type == 1) {
        int sr, sg, sb, sa;
        fixture_expected_pixel(s->seed, (int)idx, 0, &sr, &sg, &sb, &sa);
        *r = sr; *g = sg; *b = sb;
    } else {
        int v = (int)fixture_gray_at(s->seed, (int)idx, 0);
        *r = *g = *b = v;
    }
}

static void put_be32(Buf* b, unsigned int v)
{
    unsigned char p[4] = {
        (unsigned char)(v >> 24), (unsigned char)(v >> 16),
        (unsigned char)(v >> 8),  (unsigned char)v
    };
    buf_append(b, p, sizeof p);
}

/* A big-endian raster header. `magic` is the four magic bytes. */
static void put_header(Buf* b, int w, int h, int depth, int length,
                       int type, int map_type, int map_len, unsigned int magic)
{
    put_be32(b, magic);
    put_be32(b, (unsigned)w);
    put_be32(b, (unsigned)h);
    put_be32(b, (unsigned)depth);
    put_be32(b, (unsigned)length);
    put_be32(b, (unsigned)type);
    put_be32(b, (unsigned)map_type);
    put_be32(b, (unsigned)map_len);
}

static void put_map(Buf* b, const RastSpec* s)
{
    if (s->map_type == 1) {
        int plane = s->map_len / 3;
        for (int c = 0; c < 3; ++c) {
            for (int i = 0; i < plane; ++i) {
                int r, g, bl, a;
                fixture_expected_pixel(s->seed, i, 0, &r, &g, &bl, &a);
                unsigned char v = (unsigned char)((c == 0) ? r : (c == 1) ? g : bl);
                buf_append(b, &v, 1);
            }
        }
    } else if (s->map_type == 2) {
        for (int i = 0; i < s->map_len; ++i) {
            unsigned char v = (unsigned char)fixture_gray_at(s->seed, i, 0);
            buf_append(b, &v, 1);
        }
    }
}

/* The picture's rows, padding bytes included, into `px`. */
static void fill_pixels(const RastSpec* s, unsigned char* px)
{
    for (int y = 0; y < s->h; ++y) {
        unsigned char* row = px + (size_t)y * fixture_rast_row_bytes(s->w, s->depth);
        for (size_t i = 0; i < fixture_rast_row_bytes(s->w, s->depth); ++i)
            row[i] = (unsigned char)(s->flat >= 0 ? s->flat : 0);

        if (s->depth == 24 || s->depth == 32) {
            for (int x = 0; x < s->w; ++x) {
                unsigned char* p = row + (size_t)x * (size_t)s->depth / 8;
                int r, g, bl, a;
                fixture_expected_pixel(s->seed, x, y, &r, &g, &bl, &a);
                if (s->flat >= 0) {
                    unsigned int v = fixture_rast_index(s, x, y);
                    r = g = bl = (int)v;
                }
                if (s->depth == 32) *p++ = (unsigned char)fixture_rast_alpha(s, x, y);
                if (s->type == 3) { *p++ = (unsigned char)r; *p++ = (unsigned char)g; *p++ = (unsigned char)bl; }
                else              { *p++ = (unsigned char)bl; *p++ = (unsigned char)g; *p++ = (unsigned char)r; }
            }
        } else {
            for (int x = 0; x < s->w; ++x) {
                unsigned int idx = fixture_rast_index(s, x, y);
                if (s->depth == 8) {
                    row[x] = (unsigned char)idx;
                    continue;
                }
                size_t bit = (size_t)x * (size_t)s->depth;
                for (int i = 0; i < s->depth; ++i) {
                    if ((idx >> (s->depth - 1 - i)) & 1u)
                        row[(bit + i) >> 3] |= (unsigned char)(1u << (7 - ((bit + i) & 7)));
                }
            }
        }
    }
}

/* Sun's run-length encoding: a run of two or more equal bytes is
   `128 (length - 1) value`; a lone 128 is `128 0`; any other lone byte is
   written as itself. */
static void put_rle(Buf* b, const unsigned char* src, size_t n)
{
    size_t i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && src[i + run] == src[i]) ++run;
        unsigned char v = src[i];

        while (run > 0) {
            size_t chunk = run > 256 ? 256 : run;
            if (chunk == 1) {
                if (v == 128) {
                    static const unsigned char esc[2] = { 128, 0 };
                    buf_append(b, esc, sizeof esc);
                } else {
                    buf_append(b, &v, 1);
                }
            } else {
                unsigned char esc = 128, count = (unsigned char)(chunk - 1);
                buf_append(b, &esc, 1);
                buf_append(b, &count, 1);
                buf_append(b, &v, 1);
            }
            i += chunk;
            run -= chunk;
        }
    }
}

/* One picture: header, map, pixel data. */
static void put_picture(Buf* b, const RastSpec* s)
{
    size_t pixel_bytes = fixture_rast_row_bytes(s->w, s->depth) * (size_t)s->h;
    unsigned char* px = (unsigned char*)heap_alloc_zero(pixel_bytes ? pixel_bytes : 1);
    if (!px) return;
    fill_pixels(s, px);

    Buf data;
    buf_init(&data);
    if (s->type == 2) put_rle(&data, px, pixel_bytes);
    else              buf_append(&data, px, pixel_bytes);
    free(px);

    int length = (s->length_field >= 0) ? s->length_field : (int)data.len;
    put_header(b, s->w, s->h, s->depth, length, s->type, s->map_type, s->map_len, 0x59A66A95u);
    put_map(b, s);
    buf_append(b, data.data, data.len);
    buf_free(&data);
}

static bool write_buf(const char* name, Buf* b)
{
    size_t n = b->len;
    char* bytes = buf_take(b);
    if (!bytes) {
        util_set_error("out of memory for %s", name);
        return false;
    }
    bool ok = fixture_write_raw(name, bytes, n);
    free(bytes);
    return ok;
}

/* The same bytes under another name. */
static bool copy_fixture(const char* name, const char* source, size_t cut_at)
{
    char* path = fixture_path(source);
    FILE* f = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!f) {
        util_set_error("could not read %s", source);
        return false;
    }

    Buf b;
    buf_init(&b);
    unsigned char block[1024];
    size_t got;
    while ((got = fread(block, 1, sizeof block, f)) > 0) {
        size_t take = got;
        if (cut_at && b.len + take > cut_at) take = cut_at - b.len;
        if (take) buf_append(&b, block, take);
        if (cut_at && b.len >= cut_at) break;
    }
    fclose(f);

    return write_buf(name, &b);
}

void fixtures_prepare_rast(void)
{
    static const RastSpec* specs[] = {
        &RAST_MONO, &RAST_4BIT, &RAST_8BIT, &RAST_MAP_RGB, &RAST_MAP_RAW,
        &RAST_MAP_1, &RAST_MAP_LONG, &RAST_RGB24, &RAST_BGR24, &RAST_RGBA,
        &RAST_BGRA, &RAST_MAP24, &RAST_RLE8, &RAST_RLE1, &RAST_RLE4,
        &RAST_RLE24, &RAST_RLE32, &RAST_RLELONG, &RAST_ALPHA0,
        &RAST_ALPHA_DIFF, &RAST_ALPHA_FLAT, &RAST_WRONGLEN, &RAST_BIGLEN
    };

    for (size_t i = 0; i < countof(specs); ++i) {
        Buf b;
        buf_init(&b);
        put_picture(&b, specs[i]);
        for (int i2 = 0; i2 < specs[i]->trail_bytes; ++i2) {
            static const unsigned char junk[4] = { 'S', 'P', 'A', 'C' };
            buf_append(&b, junk, 1);
        }
        if (!write_buf(specs[i]->name, &b))
            printf("[fixtures] %s: %s\n", specs[i]->name, util_last_error());
    }

    /* Two pictures in one file, with junk between them. */
    {
        Buf b;
        buf_init(&b);
        put_picture(&b, &RAST_FIRST);
        buf_append(&b, "GAP", 3);
        put_picture(&b, &RAST_SECOND);
        if (!write_buf("rast_two.ras", &b))
            printf("[fixtures] rast_two.ras: %s\n", util_last_error());
    }

    /* Headers that refuse themselves. */
    static const struct { const char* name; unsigned w, h, depth, type, map_type, map_len; } bad[] = {
        { "rast_zero_w.ras",     0,  8,  8, 1, 0,  0 },
        { "rast_zero_h.ras",    10,  0,  8, 1, 0,  0 },
        { "rast_bad_depth.ras", 10,  8, 16, 1, 0,  0 },
        { "rast_bad_type.ras",  10,  8,  8, 7, 0,  0 },
        { "rast_bad_maplen.ras",10,  8,  8, 1, 1,  7 },
        { "rast_map_big.ras",   10,  8,  8, 1, 1, 771 },
        { "rast_map_no_type.ras",10, 8,  8, 1, 0, 12 },
        { "rast_huge_field.ras",0x80000001, 8, 8, 1, 0, 0 },
    };
    for (size_t i = 0; i < countof(bad); ++i) {
        Buf b;
        buf_init(&b);
        put_header(&b, bad[i].w, bad[i].h, bad[i].depth, 0, bad[i].type, bad[i].map_type, bad[i].map_len, 0x59A66A95u);
        if (!write_buf(bad[i].name, &b))
            printf("[fixtures] %s: %s\n", bad[i].name, util_last_error());
    }

    /* Types the format names but the reader does not decode. */
    static const int unsupported[] = { 4, 5, 65535 };
    for (size_t i = 0; i < countof(unsupported); ++i) {
        Buf b;
        buf_init(&b);
        put_header(&b, 10, 8, 8, 80, unsupported[i], 0, 0, 0x59A66A95u);
        unsigned char px[80];
        for (int k = 0; k < 80; ++k) px[k] = (unsigned char)(k * 7 + 11);
        buf_append(&b, px, sizeof px);
        char* name = heap_format("rast_type%d.ras", unsupported[i]);
        if (!write_buf(name, &b))
            printf("[fixtures] %s: %s\n", name, util_last_error());
        free(name);
    }

    /* A little-endian head: the magic read the other way round. */
    {
        Buf b;
        buf_init(&b);
        put_header(&b, 10, 8, 8, 80, 1, 0, 0, 0x956AA659u);
        unsigned char px[80];
        for (int k = 0; k < 80; ++k) px[k] = (unsigned char)(k * 3 + 5);
        buf_append(&b, px, sizeof px);
        if (!write_buf("rast_le.ras", &b))
            printf("[fixtures] rast_le.ras: %s\n", util_last_error());
    }

    /* A head shorter than the header, a picture cut mid-pixel-data, and a
       run-length stream cut in the middle of a run. */
    if (!copy_fixture("rast_truncated.ras", "rast_mono.ras", 20))
        printf("[fixtures] rast_truncated.ras: %s\n", util_last_error());
    if (!copy_fixture("rast_cut.ras", "rast_mono.ras", 32 + 4 * 3))
        printf("[fixtures] rast_cut.ras: %s\n", util_last_error());
    if (!copy_fixture("rast_rle_cut.ras", "rast_rle8.ras", 32 + 4))
        printf("[fixtures] rast_rle_cut.ras: %s\n", util_last_error());

    /* The same bytes under names that say something else. */
    if (!copy_fixture("rast_odd.bin", "rast_mono.ras", 0))
        printf("[fixtures] rast_odd.bin: %s\n", util_last_error());
    if (!copy_fixture("rast_as_txt.txt", "rast_8bit.ras", 0))
        printf("[fixtures] rast_as_txt.txt: %s\n", util_last_error());
    if (!copy_fixture("png_as_rast.ras", "truncated.png", 0))
        printf("[fixtures] png_as_rast.ras: %s\n", util_last_error());
    {
        Buf b;
        buf_init(&b);
        static const unsigned char junk[8] = { 0x41, 0x42, 0x43, 0x44, 0x00, 0x00, 0x01, 0x02 };
        buf_append(&b, junk, sizeof junk);
        if (!write_buf("not_rast.ras", &b))
            printf("[fixtures] not_rast.ras: %s\n", util_last_error());
    }
}
