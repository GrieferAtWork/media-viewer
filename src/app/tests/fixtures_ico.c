#include "../definc.h"
//

#include "fixtures_ico.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
    | bytes | contents                                        |
    |-------|-----------------------------------------------|
    | 0..5  | 00 00, 01 00 (icon), image count               |
    | 6..   | 16 bytes per image: w, h, colours, planes,
              length, offset                                 |
    | then  | one image per record, in record order          |

   An entry is a bare BITMAPINFOHEADER (height counts the mask rows) or a whole
   PNG. Pixels come from fixture_expected_pixel; alpha from fixture_alpha_at:
   the channel for 32-bit and PNG entries, the AND mask (bit 1 transparent) for
   the rest.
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

pixel_bgra fixture_ico_pixel(unsigned int seed, int x, int y, int bpp, bool mask)
{
    int px = x, py = y;
    /* An indexed entry stores its column as the palette index; its rows repeat. */
    if (bpp == 8)      { px = x & 0xFF; py = 0; }
    else if (bpp == 4) { px = x & 15;   py = 0; }
    else if (bpp == 1) { px = x & 1;    py = 0; }

    pixel_bgra want = fixture_expected_pixel(seed, px, py);
    int r = pixel_bgra_getr(want);
    int g = pixel_bgra_getg(want);
    int b = pixel_bgra_getb(want);

    if (bpp == 16) {
        r = ((r >> 3) * 255) / 31;
        g = ((g >> 3) * 255) / 31;
        b = ((b >> 3) * 255) / 31;
    }

    int a = (bpp == 32 || bpp == 0) ? (int)fixture_alpha_at(seed, x, y)
                                    : (mask && transparent_at(seed, x, y)) ? 0 : 255;
    return pixel_bgra_of(b, g, r, a);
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
            pixel_bgra want = fixture_expected_pixel(seed, i, 0);
            b[40 + i * 4 + 0] = pixel_bgra_getb(want);
            b[40 + i * 4 + 1] = pixel_bgra_getg(want);
            b[40 + i * 4 + 2] = pixel_bgra_getr(want);
        }
    }

    size_t at = 40 + pal;
    for (int y = 0; y < h; ++y) {
        int row = h - 1 - y;                            /* bottom-up storage */
        unsigned char* p = b + at + (size_t)bmp_row_stride(w, bpp) * (size_t)row;

        for (int x = 0; x < w; ++x) {
            pixel_bgra want = fixture_expected_pixel(seed, x, y);
            int r = pixel_bgra_getr(want);
            int g = pixel_bgra_getg(want);
            int bl = pixel_bgra_getb(want);

            switch (bpp) {
                case 32:
                    p[x * 4 + 0] = pixel_bgra_getb(want);
                    p[x * 4 + 1] = pixel_bgra_getg(want);
                    p[x * 4 + 2] = pixel_bgra_getr(want);
                    p[x * 4 + 3] = (unsigned char)fixture_alpha_at(seed, x, y);
                    break;
                case 24:
                    p[x * 3 + 0] = pixel_bgra_getb(want);
                    p[x * 3 + 1] = pixel_bgra_getg(want);
                    p[x * 3 + 2] = pixel_bgra_getr(want);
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
                case 1:
                    if (x & 1) p[x / 8] |= (unsigned char)(1u << (7 - (x % 8)));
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

/* The whole file: a 6-byte header, one record per image, then one body per
   record. A type-2 (cursor) record keeps the hotspot in its planes and bit-count
   bytes. */
static unsigned char* build_directory(int type, int hotspot_x, int hotspot_y,
                                      const IcoFrameSpec* frames, int count,
                                      size_t* out_len)
{
    if (count <= 0 || !frames) return NULL;

    unsigned char** body = (unsigned char**)calloc((size_t)count, sizeof(unsigned char*));
    size_t* len = (size_t*)calloc((size_t)count, sizeof(size_t));
    if (!body || !len) { free(body); free(len); return NULL; }

    for (int i = 0; i < count; ++i) {
        const IcoFrameSpec* f = &frames[i];
        if (f->bpp == 0) body[i] = build_png(f->w, f->h, f->seed, &len[i]);
        else             body[i] = build_bmp(entry_dim(f->w), entry_dim(f->h), f->bpp,
                                            f->mask, f->rows, f->comp, f->seed, &len[i]);
        if (!body[i]) { free(body); free(len); return NULL; }
    }

    size_t total = 6 + (size_t)count * 16;
    for (int i = 0; i < count; ++i) total += len[i];

    unsigned char* file = (unsigned char*)calloc(total, 1);
    if (!file) { free(body); free(len); return NULL; }

    file[2] = (unsigned char)(type & 0xFF);
    put16(file + 4, (unsigned)count);

    long long at = 6 + 16 * count;
    for (int i = 0; i < count; ++i) {
        const IcoFrameSpec* f = &frames[i];
        unsigned char* rec = file + 6 + (size_t)i * 16;
        rec[0]  = (unsigned char)(f->w == 256 ? 0 : f->w);
        rec[1]  = (unsigned char)(f->h == 256 ? 0 : f->h);
        rec[2]  = (unsigned char)(f->bpp <= 8 ? (1 << f->bpp) : 0);
        rec[3]  = 1;
        if (type == 2) { rec[3] = (unsigned char)(hotspot_x & 0xFF); rec[4] = (unsigned char)(hotspot_y & 0xFF); }
        put32(rec + 8,  (unsigned)len[i]);
        put32(rec + 12, (unsigned)(f->offset >= 0 ? f->offset : at));
        at += (long long)len[i];
    }

    /* Copy the bodies into their places. */
    size_t pos = 6 + (size_t)count * 16;
    for (int i = 0; i < count; ++i) {
        const IcoFrameSpec* f = &frames[i];
        size_t where = (size_t)(f->offset >= 0 ? (long long)f->offset : (long long)pos);
        if (where + len[i] > total) where = total > len[i] ? total - len[i] : 0;
        memcpy(file + where, body[i], len[i]);
        pos += len[i];
    }

    for (int i = 0; i < count; ++i) free(body[i]);
    free(body);
    free(len);
    *out_len = total;
    return file;
}

bool fixture_write_ico(const char* name, const IcoFrameSpec* frames, int count)
{
    size_t len = 0;
    unsigned char* file = build_directory(1, 0, 0, frames, count, &len);
    if (!file) return false;
    bool ok = fixture_write_raw(name, file, len);
    free(file);
    return ok;
}

/* A cursor: type 2, with the hotspot in the record's planes and bit-count bytes. */
bool fixture_write_cur(const char* name, const IcoFrameSpec* frames, int count,
                       int hotspot_x, int hotspot_y)
{
    size_t len = 0;
    unsigned char* file = build_directory(2, hotspot_x, hotspot_y, frames, count, &len);
    if (!file) return false;
    bool ok = fixture_write_raw(name, file, len);
    free(file);
    return ok;
}

/* One CUR resource as a heap bytes: the shape an ANI frame chunk holds. */
bool fixture_cur_blob(const IcoFrameSpec* frame, int type,
                      unsigned char** out, size_t* out_len)
{
    app_assert(out != NULL);
    app_assert(out_len != NULL);
    unsigned char* file = build_directory(type, 0, 0, frame, 1, out_len);
    if (!file) return false;
    *out = file;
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

static const IcoFrameSpec ico_three[] = {
    { 16, 16, 32, 1, true,  0, 0, -1 },   /* alpha in the channel and a mask */
    {  8,  8, 24, 2, true,  0, 0, -1 },   /* alpha from the mask */
    { 32, 32, 16, 3, false, 0, 0, -1 }    /* no mask at all */
};
static const IcoFrameSpec ico_one[]      = { { 24, 24, 32, 4, false, 0, 0, -1 } };
static const IcoFrameSpec ico_pngs[]     = { { 10, 10, 0, 5, false, 0, 0, -1 },
                                             { 20, 20, 0, 6, false, 0, 0, -1 } };
static const IcoFrameSpec ico_big[]      = { { 0, 0, 8, 7, true, 0, 0, -1 } };  /* 256x256 */
static const IcoFrameSpec ico_rle[]      = { { 8, 8, 32, 1, false, 0, 1, -1 } };
static const IcoFrameSpec ico_past_end[] = { { 8, 8, 32, 1, false, 0, 0, 100000 } };
static const IcoFrameSpec ico_rows[]     = { { 6, 6, 24, 1, true, 18, 0, -1 } };

/* Cursors: type 2, with the hotspot in the record's planes and bit-count
   bytes. */
static const IcoFrameSpec cur_three[] = {
    { 16, 16, 32, 1, true,  0, 0, -1 },
    {  8,  8, 24, 2, true,  0, 0, -1 },
    { 24, 24, 32, 3, false, 0, 0, -1 }
};
static const IcoFrameSpec cur_pngs[]  = { { 10, 10, 0, 5, false, 0, 0, -1 },
                                          { 20, 20, 0, 6, false, 0, 0, -1 } };
static const IcoFrameSpec cur_far[]   = { { 8, 8, 32, 1, false, 0, 0, 100000 } };
static const IcoFrameSpec cur_mono[]  = { { 32, 32, 1, 7, true, 0, 0, -1 } };

DEFINE_REQUIRE_FIXTURE(require_fixture_icon3_ico)
{
    fixture_write_ico("icon3.ico", ico_three, 3);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon1_ico)
{
    fixture_write_ico("icon1.ico", ico_one, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_iconpng_ico)
{
    fixture_write_ico("iconpng.ico", ico_pngs, 2);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon256_ico)
{
    fixture_write_ico("icon256.ico", ico_big, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_type0_ico)
{
    fixture_write_ico_header("icon_type0.ico", 0, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_empty_ico)
{
    fixture_write_ico_header("icon_empty.ico", 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_dir_cut_ico)
{
    /* Three records promised, two written. */
    static const unsigned char cut_dir[] = {
        0x00, 0x00, 0x01, 0x00, 0x03, 0x00,
        0x10, 0x10, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00,
        0x08, 0x08, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x26, 0x00, 0x00, 0x00
    };
    fixture_write_raw("icon_dir_cut.ico", cut_dir, sizeof cut_dir);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_rle_ico)
{
    fixture_write_ico("icon_rle.ico", ico_rle, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_far_ico)
{
    fixture_write_ico("icon_far.ico", ico_past_end, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_icon_rows_ico)
{
    fixture_write_ico("icon_rows.ico", ico_rows, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_arrow_cur)
{
    fixture_write_cur("cursor_arrow.cur", cur_three, 3, 12, 12);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_png_cur)
{
    fixture_write_cur("cursor_png.cur", cur_pngs, 2, 4, 5);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_far_cur)
{
    fixture_write_cur("cursor_far.cur", cur_far, 1, 3, 7);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_mono_cur)
{
    fixture_write_cur("cursor_mono.cur", cur_mono, 1, 5, 5);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_empty_cur)
{
    fixture_write_ico_header("cursor_empty.cur", 2, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_cursor_ico)
{
    /* A cursor head cut short: the extension decides, the header is incomplete. */
    static const unsigned char cursor[] = {
        0x00, 0x00, 0x02, 0x00, 0x01, 0x00, 0x10, 0x10, 0x00, 0x00,
        0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x16, 0x00, 0x00, 0x00
    };
    fixture_write_raw("cursor.ico", cursor, sizeof cursor);
}
