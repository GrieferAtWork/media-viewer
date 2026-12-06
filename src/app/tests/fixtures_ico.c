#include "../definc.h"
//

#include "fixtures_ico.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
    | bytes    | contents                                        |
    |----------|-----------------------------------------------|
    | 0..5     | 00 00, 01 00 (icon), image count               |
    | 6..      | 16 bytes per image: w, h, colours, planes,
                 length, offset                                 |
    | then     | one image per record, in record order          |

   An entry is either a bare BITMAPINFOHEADER - whose height counts the mask
   rows - or a whole PNG. Pixels come from fixture_expected_pixel; the alpha
   comes from fixture_alpha_at: the channel for 32-bit and PNG entries, the
   AND mask (bit 1 is transparent) for the others.
   -------------------------------------------------------------------------- */

static void put16(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
}

static void put32(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
    p[2] = (unsigned char)((v >> 16) & 0xFFu);
    p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static int bmp_row_stride(int w, int bpp) { return ((w * bpp + 31) / 32) * 4; }
static size_t bmp_mask_stride(int w)      { return ((size_t)w + 31) / 32 * 4; }

/* The directory writes 0 for 256; the image itself is built at full size. */
static int entry_dim(int v) { return v == 0 ? 256 : v; }

static bool transparent_at(unsigned int seed, int x, int y)
{
    return fixture_alpha_at(seed, x, y) < 128u;
}

void fixture_ico_pixel(unsigned int seed, int x, int y, int bpp, bool mask,
                       int* r, int* g, int* b, int* a)
{
    int px = x, py = y;
    /* An indexed entry stores its column as the palette index; its rows repeat. */
    if (bpp == 8)      { px = x & 0xFF; py = 0; }
    else if (bpp == 4) { px = x & 15;   py = 0; }

    int er, eg, eb, ea;
    fixture_expected_pixel(seed, px, py, &er, &eg, &eb, &ea);

    if (bpp == 16) {
        er = ((er >> 3) * 255) / 31;
        eg = ((eg >> 3) * 255) / 31;
        eb = ((eb >> 3) * 255) / 31;
    }

    *r = er; *g = eg; *b = eb;
    if (bpp == 32 || bpp == 0) *a = (int)fixture_alpha_at(seed, x, y);
    else                       *a = (mask && transparent_at(seed, x, y)) ? 0 : 255;
}

/* The bytes of a BMP entry, palette and AND mask included. */
static unsigned char* build_bmp(int w, int h, int bpp, bool mask,
                                int rows, int comp, unsigned int seed, size_t* out_len)
{
    size_t pal     = bpp <= 8 ? (size_t)(1 << bpp) * 4 : 0;
    size_t pixels  = (size_t)bmp_row_stride(w, bpp) * (size_t)h;
    size_t masklen = mask ? bmp_mask_stride(w) * (size_t)h : 0;
    size_t len     = 40 + pal + pixels + masklen;

    unsigned char* b = (unsigned char*)calloc(len, 1);
    if (!b) return NULL;

    put32(b + 0,  40);
    put32(b + 4,  (unsigned)w);
    put32(b + 8,  (unsigned)(rows ? rows : (mask ? 2 * h : h)));
    put16(b + 12, 1);
    put16(b + 14, (unsigned)bpp);
    put32(b + 16, (unsigned)comp);
    put32(b + 20, (unsigned)pixels);
    if (bpp <= 8) put32(b + 32, (unsigned)(1 << bpp));

    /* An indexed entry's palette holds the seeded colour of its index. */
    if (bpp <= 8) {
        for (int i = 0; i < (1 << bpp); ++i) {
            int r, g, bl, a;
            fixture_expected_pixel(seed, i, 0, &r, &g, &bl, &a);
            b[40 + i * 4 + 0] = (unsigned char)bl;
            b[40 + i * 4 + 1] = (unsigned char)g;
            b[40 + i * 4 + 2] = (unsigned char)r;
        }
    }

    size_t at = 40 + pal;
    for (int y = 0; y < h; ++y) {
        int row = h - 1 - y;                            /* bottom-up storage */
        unsigned char* p = b + at + (size_t)bmp_row_stride(w, bpp) * (size_t)row;

        for (int x = 0; x < w; ++x) {
            int r, g, bl, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &bl, &a);

            switch (bpp) {
                case 32:
                    p[x * 4 + 0] = (unsigned char)bl;
                    p[x * 4 + 1] = (unsigned char)g;
                    p[x * 4 + 2] = (unsigned char)r;
                    p[x * 4 + 3] = (unsigned char)fixture_alpha_at(seed, x, y);
                    break;
                case 24:
                    p[x * 3 + 0] = (unsigned char)bl;
                    p[x * 3 + 1] = (unsigned char)g;
                    p[x * 3 + 2] = (unsigned char)r;
                    break;
                case 16: {
                    unsigned v = (unsigned)(((r >> 3) << 10) | ((g >> 3) << 5) | (bl >> 3));
                    p[x * 2 + 0] = (unsigned char)(v & 0xFFu);
                    p[x * 2 + 1] = (unsigned char)(v >> 8);
                    break;
                }
                case 8:
                    p[x] = (unsigned char)(x & 0xFF);
                    break;
                default:   /* 4-bit: the even column is the high nibble */
                    p[x / 2] = (unsigned char)((x & 1) ? (p[x / 2] | (x & 15))
                                                       : ((x & 15) << 4));
                    break;
            }

            if (mask && transparent_at(seed, x, y))
                b[at + pixels + bmp_mask_stride(w) * (size_t)row + x / 8] |=
                    (unsigned char)(1u << (7 - (x % 8)));
        }
    }

    *out_len = len;
    return b;
}

/* The bytes of a PNG entry: a fixture PNG of the same seed, embedded whole. */
static unsigned char* build_png(int w, int h, unsigned int seed, size_t* out_len)
{
    if (!fixture_write_png_alpha("iconpng_entry.png", w, h, seed)) return NULL;

    char* path = fixture_path("iconpng_entry.png");
    char* data = heap_read_file(path, out_len);
    free(path);
    return (unsigned char*)data;
}

bool fixture_write_ico(const char* name, const IcoFrameSpec* frames, int count)
{
    if (count <= 0 || !frames) return false;

    unsigned char** body = (unsigned char**)calloc((size_t)count, sizeof(unsigned char*));
    size_t* len = (size_t*)calloc((size_t)count, sizeof(size_t));
    if (!body || !len) { free(body); free(len); return false; }

    for (int i = 0; i < count; ++i) {
        const IcoFrameSpec* f = &frames[i];
        if (f->bpp == 0) body[i] = build_png(f->w, f->h, f->seed, &len[i]);
        else             body[i] = build_bmp(entry_dim(f->w), entry_dim(f->h), f->bpp,
                                            f->mask, f->rows, f->comp, f->seed, &len[i]);
        if (!body[i]) { free(body); free(len); return false; }
    }

    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    if (!fp) { free(path); free(body); free(len); return false; }

    unsigned char head[6] = { 0, 0, 1, 0, 0, 0 };
    put16(head + 4, (unsigned)count);
    fwrite(head, 1, sizeof head, fp);

    long long at = 6 + 16 * count;
    for (int i = 0; i < count; ++i) {
        const IcoFrameSpec* f = &frames[i];
        unsigned char rec[16];
        memset(rec, 0, sizeof rec);
        rec[0]  = (unsigned char)(f->w == 256 ? 0 : f->w);
        rec[1]  = (unsigned char)(f->h == 256 ? 0 : f->h);
        rec[2]  = (unsigned char)(f->bpp <= 8 ? (1 << f->bpp) : 0);
        rec[3]  = 1;
        put32(rec + 8,  (unsigned)len[i]);
        put32(rec + 12, (unsigned)(f->offset >= 0 ? f->offset : at));
        fwrite(rec, 1, sizeof rec, fp);
        at += (long long)len[i];
    }

    for (int i = 0; i < count; ++i) fwrite(body[i], 1, len[i], fp);

    fclose(fp);
    free(path);
    for (int i = 0; i < count; ++i) free(body[i]);
    free(body);
    free(len);
    return true;
}

bool fixture_write_ico_header(const char* name, int type, int count)
{
    size_t len = 6 + (size_t)count * 16;
    unsigned char* b = (unsigned char*)calloc(len, 1);
    if (!b) return false;

    b[2] = (unsigned char)(type & 0xFF);
    put16(b + 4, (unsigned)count);

    bool ok = fixture_write_raw(name, b, len);
    free(b);
    return ok;
}

void fixtures_prepare_ico(void)
{
    static const IcoFrameSpec three[] = {
        { 16, 16, 32, 1, true,  0, 0, -1 },   /* alpha in the channel and a mask  */
        {  8,  8, 24, 2, true,  0, 0, -1 },   /* alpha from the mask              */
        { 32, 32, 16, 3, false, 0, 0, -1 }    /* no mask at all                   */
    };
    static const IcoFrameSpec one[]      = { { 24, 24, 32, 4, false, 0, 0, -1 } };
    static const IcoFrameSpec pngs[]     = { { 10, 10, 0, 5, false, 0, 0, -1 },
                                             { 20, 20, 0, 6, false, 0, 0, -1 } };
    static const IcoFrameSpec big[]      = { { 0, 0, 8, 7, true, 0, 0, -1 } };  /* 256x256 */
    static const IcoFrameSpec rle[]      = { { 8, 8, 32, 1, false, 0, 1, -1 } };
    static const IcoFrameSpec past_end[] = { { 8, 8, 32, 1, false, 0, 0, 100000 } };
    static const IcoFrameSpec rows[]     = { { 6, 6, 24, 1, true, 18, 0, -1 } };

    fixture_write_ico("icon3.ico",   three, 3);
    fixture_write_ico("icon1.ico",   one,   1);
    fixture_write_ico("iconpng.ico", pngs,  2);
    fixture_write_ico("icon256.ico", big,   1);

    fixture_write_ico_header("icon_type0.ico", 0, 1);
    fixture_write_ico_header("icon_empty.ico", 1, 0);

    /* Three records promised, two written. */
    static const unsigned char cut_dir[] = {
        0x00, 0x00, 0x01, 0x00, 0x03, 0x00,
        0x10, 0x10, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00,
        0x08, 0x08, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x26, 0x00, 0x00, 0x00
    };
    fixture_write_raw("icon_dir_cut.ico", cut_dir, sizeof cut_dir);

    fixture_write_ico("icon_rle.ico",   rle,  1);
    fixture_write_ico("icon_far.ico",   past_end, 1);
    fixture_write_ico("icon_rows.ico",  rows, 1);

    /* A cursor: type 2, recognisable as a family this viewer does not read. */
    static const unsigned char cursor[] = {
        0x00, 0x00, 0x02, 0x00, 0x01, 0x00, 0x10, 0x10, 0x00, 0x00,
        0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00
    };
    fixture_write_raw("cursor.ico", cursor, sizeof cursor);
}
