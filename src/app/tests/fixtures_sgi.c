#include "../definc.h"

#include "fixtures.h"
#include "fixtures_sgi.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"

/* --------------------------------------------------------------------------
   fixtures_sgi.c - SGI fixtures for the sgi reader. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

#define SGI_HEADER_BYTES 512
#define SGI_MAXRUN       127

const SgiSpec SGI_GRAY       = { "sgi_gray.sgi",        24, 16, 1, 1, 0, 3, 200, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RGB        = { "sgi_rgb.sgi",         20, 12, 3, 1, 0, 3, 201, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RGBA       = { "sgi_rgba.sgi",        16, 10, 4, 1, 0, 3, 202, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RGB16      = { "sgi_rgb16.sgi",       12,  8, 3, 2, 0, 3, 203, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RGBA16     = { "sgi_rgba16.sgi",      12,  8, 4, 2, 0, 3, 204, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_GRAY   = { "sgi_rle_gray.sgi",    24, 16, 1, 1, 1, 3, 200, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_RGB    = { "sgi_rle_rgb.sgi",     20, 12, 3, 1, 1, 3, 201, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_RGBA   = { "sgi_rle_rgba.sgi",    16, 10, 4, 1, 1, 3, 202, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_RGB16  = { "sgi_rle_rgb16.sgi",   12,  8, 3, 2, 1, 3, 203, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_RGBA16 = { "sgi_rle_rgba16.sgi",  12,  8, 4, 2, 1, 3, 204, -1, -1, 0, 0,   0, -1 };
const SgiSpec SGI_DIM1       = { "sgi_dim1.sgi",         5,  1, 1, 1, 0, 1, 205, 120, -1, 0, 0,   0, -1 };
const SgiSpec SGI_DIM2       = { "sgi_dim2.sgi",         8,  4, 1, 1, 0, 2, 206,  90, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_MAXRUN = { "sgi_rle_maxrun.sgi", 127,  1, 1, 1, 1, 3, 207,  90, -1, 0, 0,   0, -1 };
const SgiSpec SGI_RLE_TERM8  = { "sgi_rle_term8.sgi",    6,  2, 3, 1, 1, 3, 208, 150, 255, 0, 0, 128, -1 };
const SgiSpec SGI_RLE_TERM16 = { "sgi_rle_term16.sgi",   6,  2, 3, 2, 1, 3, 209, 150, 255, 0, 0, 128, -1 };
const SgiSpec SGI_RLE_UNSORT = { "sgi_rle_unsort.sgi",  10,  4, 3, 2, 1, 3, 210, 200, -1, 1, 1,   0,  3 };

/* The samples sgi_scale16.sgi stores, bottom scanline first. */
static const unsigned int g_scale16[6] = { 65535u, 32767u, 257u, 256u, 128u, 0u };

int fixture_sgi_scaled(unsigned int sample)
{
    return (int)(sample / 257u);
}

/* The sample plane `plane` stores at display pixel (x,y). */
static int sgi_color_sample(const SgiSpec* s, int plane, int x, int y)
{
    if (s->flat >= 0) return s->flat;

    int r, g, b, a;
    fixture_expected_pixel(s->seed, x, y, &r, &g, &b, &a);
    if (s->planes == 1) return r;           /* one plane: red stands for gray */
    return plane == 0 ? r : (plane == 1 ? g : b);
}

static int sgi_alpha_sample(const SgiSpec* s, int x, int y)
{
    if (s->planes < 4) return 255;
    if (s->alpha >= 0) return s->alpha;
    return (int)fixture_alpha_at(s->seed, x, y);
}

void fixture_sgi_pixel(const SgiSpec* s, int x, int y, int* r, int* g, int* b, int* a)
{
    app_assert(s != NULL);
    app_assert(r != NULL); app_assert(g != NULL);
    app_assert(b != NULL); app_assert(a != NULL);

    *r = sgi_color_sample(s, 0, x, y);
    *g = s->planes >= 2 ? sgi_color_sample(s, 1, x, y) : *r;
    *b = s->planes >= 3 ? sgi_color_sample(s, 2, x, y) : *r;
    *a = sgi_alpha_sample(s, x, y);
}

static void put_be16(Buf* b, unsigned v)
{
    unsigned char t[2] = { (unsigned char)(v >> 8), (unsigned char)(v & 0xFF) };
    buf_append(b, t, sizeof t);
}

static void put_be32(Buf* b, unsigned v)
{
    unsigned char t[4] = { (unsigned char)(v >> 24), (unsigned char)((v >> 16) & 0xFF),
                           (unsigned char)((v >> 8) & 0xFF), (unsigned char)(v & 0xFF) };
    buf_append(b, t, sizeof t);
}

static void put_word16(unsigned char* h, size_t at, unsigned v)
{
    h[at]     = (unsigned char)((v >> 8) & 0xFF);
    h[at + 1] = (unsigned char)(v & 0xFF);
}

/* A 512-byte header. `magic` is the big-endian 16-bit magic. */
static void put_header(Buf* b, unsigned magic, int storage, int bpc, int dim,
                       int xsize, int ysize, int zsize, unsigned colormap)
{
    unsigned char h[SGI_HEADER_BYTES];
    memset(h, 0, sizeof h);

    h[0] = (unsigned char)((magic >> 8) & 0xFF);
    h[1] = (unsigned char)(magic & 0xFF);
    h[2] = (unsigned char)storage;
    h[3] = (unsigned char)bpc;
    put_word16(h, 4, (unsigned)dim);
    put_word16(h, 6, (unsigned)xsize);
    put_word16(h, 8, (unsigned)ysize);
    put_word16(h, 10, (unsigned)zsize);
    memcpy(h + 24, "selftest sgi picture", 20);
    h[104] = (unsigned char)((colormap >> 24) & 0xFF);
    h[105] = (unsigned char)((colormap >> 16) & 0xFF);
    h[106] = (unsigned char)((colormap >> 8) & 0xFF);
    h[107] = (unsigned char)(colormap & 0xFF);
    buf_append(b, h, sizeof h);
}

static void put_value(Buf* b, int v, int bpc)
{
    if (bpc == 1) {
        unsigned char t = (unsigned char)v;
        buf_append(b, &t, 1);
    } else {
        put_be16(b, (unsigned)v * 257u);
    }
}

static void put_token(Buf* b, unsigned token, int bpc)
{
    if (bpc == 1) {
        unsigned char t = (unsigned char)token;
        buf_append(b, &t, 1);
    } else {
        put_be16(b, token);
    }
}

/* One scanline as run-length tokens: equal samples become a run, a stretch of
   differing samples a literal run; `term` is the terminator token. */
static void put_rle_row(Buf* out, const int* vals, int w, int bpc, int term)
{
    int i = 0;
    while (i < w) {
        int run = 1;
        while (i + run < w && vals[i + run] == vals[i]) ++run;

        if (run > 1) {
            while (run > 0) {
                int chunk = run > SGI_MAXRUN ? SGI_MAXRUN : run;
                put_token(out, (unsigned)chunk, bpc);
                put_value(out, vals[i], bpc);
                i += chunk;
                run -= chunk;
            }
        } else {
            int lit = 1;
            while (i + lit < w && vals[i + lit] != vals[i + lit - 1] && lit < SGI_MAXRUN)
                ++lit;
            put_token(out, 0x80u | (unsigned)lit, bpc);
            for (int k = 0; k < lit; ++k) put_value(out, vals[i + k], bpc);
            i += lit;
        }
    }
    put_token(out, (unsigned)term, bpc);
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

/* The samples of plane `z`, scanline `y` (0 = the bottom row) into `vals`. */
static void fill_row(const SgiSpec* s, int z, int y, int* vals)
{
    for (int x = 0; x < s->w; ++x)
        vals[x] = (z == 3) ? sgi_alpha_sample(s, x, y) : sgi_color_sample(s, z, x, y);
}

/* A whole picture: the header, then the plain planes or the tables and the
   run-length blocks. */
static void put_picture(Buf* b, const SgiSpec* s)
{
    int rows  = s->planes * s->h;
    int ysize = s->dim == 1 ? 7 : s->h;

    put_header(b, 0x01DA, s->storage, s->bpc, s->dim, s->w, ysize, s->planes, 0);

    if (s->storage == 0) {
        for (int z = 0; z < s->planes; ++z)
            for (int y = s->h - 1; y >= 0; --y)
                for (int x = 0; x < s->w; ++x)
                    put_value(b, (z == 3) ? sgi_alpha_sample(s, x, y)
                                         : sgi_color_sample(s, z, x, y), s->bpc);
        return;
    }

    Buf* blocks = (Buf*)heap_alloc_zero((size_t)rows * sizeof(Buf));
    unsigned long long* offs = (unsigned long long*)heap_alloc_zero((size_t)rows * sizeof(unsigned long long));
    unsigned long long* lens = (unsigned long long*)heap_alloc_zero((size_t)rows * sizeof(unsigned long long));
    int* vals = (int*)heap_alloc_zero((size_t)s->w * sizeof(int));
    if (!blocks || !offs || !lens || !vals) {
        free(blocks); free(offs); free(lens); free(vals);
        return;
    }

    for (int z = 0; z < s->planes; ++z) {
        for (int sl = 0; sl < s->h; ++sl) {          /* scanline 0 is the bottom row */
            int index = sl + z * s->h;
            buf_init(&blocks[index]);
            fill_row(s, z, s->h - 1 - sl, vals);
            put_rle_row(&blocks[index], vals, s->w, s->bpc, s->term);
        }
    }

    unsigned long long data_at = (unsigned long long)SGI_HEADER_BYTES + 8ull * (unsigned long long)rows;

    /* Offsets follow the order the blocks are written in, not the table order. */
    unsigned long long written = 0;
    for (int z = s->reversed ? s->planes - 1 : 0;
         z != (s->reversed ? -1 : s->planes);
         z += s->reversed ? -1 : 1) {
        for (int y = s->reversed ? s->h - 1 : 0;
             y != (s->reversed ? -1 : s->h);
             y += s->reversed ? -1 : 1) {
            int index = y + z * s->h;
            offs[index] = data_at + written;
            lens[index] = blocks[index].len;
            written += blocks[index].len + (unsigned long long)s->gap;
        }
    }

    /* One entry may point at the bytes of an earlier block: the same samples,
       read from an offset the table order does not lead to. */
    if (s->overlap >= 0 && s->overlap < rows) {
        offs[s->overlap] = offs[0];
        lens[s->overlap] = lens[0];
    }

    for (int r = 0; r < rows; ++r) put_be32(b, (unsigned)offs[r]);
    for (int r = 0; r < rows; ++r) put_be32(b, (unsigned)lens[r]);

    for (int z = s->reversed ? s->planes - 1 : 0;
         z != (s->reversed ? -1 : s->planes);
         z += s->reversed ? -1 : 1) {
        for (int y = s->reversed ? s->h - 1 : 0;
             y != (s->reversed ? -1 : s->h);
             y += s->reversed ? -1 : 1) {
            int index = y + z * s->h;
            buf_append(b, blocks[index].data, blocks[index].len);
            for (int g = 0; g < s->gap; ++g) {
                static const unsigned char junk = 0xBB;
                buf_append(b, &junk, 1);
            }
        }
    }

    for (int r = 0; r < rows; ++r) buf_free(&blocks[r]);
    free(blocks); free(offs); free(lens); free(vals);
}

/* A picture whose run-length tables point at one hand-written block. */
static void put_hand_rle(const char* name, int w, int h, int planes, int bpc,
                         unsigned long long offset, unsigned long long length,
                         const unsigned char* block, size_t block_len)
{
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, 1, bpc, 3, w, h, planes, 0);

    int rows = planes * h;
    for (int r = 0; r < rows; ++r) put_be32(&b, (unsigned)offset);
    for (int r = 0; r < rows; ++r) put_be32(&b, (unsigned)length);

    buf_append(&b, block, block_len);
    write_buf(name, &b);
    buf_free(&b);
}

static void write_sgi_picture(const SgiSpec* spec)
{
    Buf b;
    buf_init(&b);
    put_picture(&b, spec);
    if (!write_buf(spec->name, &b))
        printf("[fixtures] %s: %s\n", spec->name, util_last_error());
    buf_free(&b);
}

/* Headers that refuse themselves. */
static void write_sgi_bad_header(const char* name, int storage, int bpc, int dim,
                                 int x, int y, int z, unsigned cmap)
{
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, storage, bpc, dim, x, y, z, cmap);
    if (!write_buf(name, &b))
        printf("[fixtures] %s: %s\n", name, util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_gray_sgi)     { write_sgi_picture(&SGI_GRAY); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rgb_sgi)      { write_sgi_picture(&SGI_RGB); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rgba_sgi)     { write_sgi_picture(&SGI_RGBA); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rgb16_sgi)    { write_sgi_picture(&SGI_RGB16); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rgba16_sgi)   { write_sgi_picture(&SGI_RGBA16); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_gray_sgi) { write_sgi_picture(&SGI_RLE_GRAY); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_rgb_sgi)  { write_sgi_picture(&SGI_RLE_RGB); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_rgba_sgi) { write_sgi_picture(&SGI_RLE_RGBA); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_rgb16_sgi){ write_sgi_picture(&SGI_RLE_RGB16); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_rgba16_sgi){ write_sgi_picture(&SGI_RLE_RGBA16); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_dim1_sgi)     { write_sgi_picture(&SGI_DIM1); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_dim2_sgi)     { write_sgi_picture(&SGI_DIM2); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_maxrun_sgi){ write_sgi_picture(&SGI_RLE_MAXRUN); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_term8_sgi){ write_sgi_picture(&SGI_RLE_TERM8); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_term16_sgi){ write_sgi_picture(&SGI_RLE_TERM16); }
DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_unsort_sgi){ write_sgi_picture(&SGI_RLE_UNSORT); }

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_scale16_sgi)
{
    /* 2-byte samples chosen so the division by 257 shows: 65535 -> 255,
       32767 -> 127, 257 -> 1, 256 -> 0, 128 -> 0, 0 -> 0. */
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, 0, 2, 3, 3, 2, 1, 0);
    for (int i = 0; i < 6; ++i) put_be16(&b, g_scale16[i]);
    if (!write_buf("sgi_scale16.sgi", &b))
        printf("[fixtures] sgi_scale16.sgi: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_bad_storage_sgi)
{
    write_sgi_bad_header("sgi_bad_storage.sgi", 2, 1, 3, 4, 4, 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_bad_bpc_sgi)
{
    write_sgi_bad_header("sgi_bad_bpc.sgi", 0, 4, 3, 4, 4, 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_bad_dim_sgi)
{
    write_sgi_bad_header("sgi_bad_dim.sgi", 0, 1, 4, 4, 4, 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_cmap1_sgi)
{
    write_sgi_bad_header("sgi_cmap1.sgi", 0, 1, 3, 4, 4, 1, 1);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_cmap2_sgi)
{
    write_sgi_bad_header("sgi_cmap2.sgi", 0, 1, 3, 4, 4, 1, 2);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_cmap3_sgi)
{
    write_sgi_bad_header("sgi_cmap3.sgi", 0, 1, 3, 4, 4, 1, 3);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_zsize2_sgi)
{
    write_sgi_bad_header("sgi_zsize2.sgi", 0, 1, 3, 4, 4, 2, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_zsize5_sgi)
{
    write_sgi_bad_header("sgi_zsize5.sgi", 0, 1, 3, 4, 4, 5, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_zsize_dim2_sgi)
{
    write_sgi_bad_header("sgi_zsize_dim2.sgi", 0, 1, 2, 4, 4, 3, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_zero_width_sgi)
{
    write_sgi_bad_header("sgi_zero_width.sgi", 0, 1, 3, 0, 4, 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_zero_height_sgi)
{
    write_sgi_bad_header("sgi_zero_height.sgi", 0, 1, 3, 4, 0, 1, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_truncated_sgi)
{
    /* A head shorter than the header: 300 bytes of sgi_gray.sgi. */
    require_fixture_sgi_gray_sgi();
    if (!copy_fixture("sgi_truncated.sgi", "sgi_gray.sgi", 300))
        printf("[fixtures] sgi_truncated.sgi: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_le_sgi)
{
    /* The magic read little endian. */
    Buf b;
    buf_init(&b);
    put_header(&b, 0xDA01, 0, 1, 3, 4, 4, 1, 0);
    if (!write_buf("sgi_le.sgi", &b))
        printf("[fixtures] sgi_le.sgi: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_cut_sgi)
{
    /* Plain pixel data cut after three of eight scanlines. */
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, 0, 1, 3, 10, 8, 1, 0);
    for (int i = 0; i < 3 * 10; ++i) {
        static const unsigned char v = 120;
        buf_append(&b, &v, 1);
    }
    if (!write_buf("sgi_cut.sgi", &b))
        printf("[fixtures] sgi_cut.sgi: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_tables_sgi)
{
    /* A picture whose tables need 8 bytes but whose file stops at 516. */
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, 1, 1, 3, 2, 1, 1, 0);
    static const unsigned char two[4] = { 0x02, 0x04, 0x01, 0x01 };
    buf_append(&b, two, sizeof two);
    if (!write_buf("sgi_rle_tables.sgi", &b))
        printf("[fixtures] sgi_rle_tables.sgi: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_extra_sgi)
{
    /* A row finished by a run of 6, followed by bytes that carry nothing. */
    static const unsigned char blk[5] = { 0x06, 100, 0x03, 20, 0x00 };
    put_hand_rle("sgi_rle_extra.sgi", 6, 1, 1, 1, 520, 5, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_short_sgi)
{
    /* One row of six samples ending with a terminator after four of them. */
    static const unsigned char blk[3] = { 0x04, 100, 0x00 };
    put_hand_rle("sgi_rle_short.sgi", 6, 1, 1, 1, 520, 3, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_over_sgi)
{
    /* A run that counts more samples than the row has. */
    static const unsigned char blk[3] = { 0x05, 90, 0x00 };
    put_hand_rle("sgi_rle_over.sgi", 4, 1, 1, 1, 520, 3, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_cut_sgi)
{
    /* A literal run whose samples are not all inside the block. */
    static const unsigned char blk[3] = { 0x83, 10, 20 };
    put_hand_rle("sgi_rle_cut.sgi", 6, 1, 1, 1, 520, 3, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_lowoffset_sgi)
{
    /* An offset below the first compressed byte. */
    static const unsigned char blk[3] = { 0x02, 120, 0x00 };
    put_hand_rle("sgi_rle_lowoffset.sgi", 2, 1, 1, 1, 500, 3, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_pastend_sgi)
{
    /* An offset past the end of the file. */
    static const unsigned char blk[3] = { 0x02, 120, 0x00 };
    put_hand_rle("sgi_rle_pastend.sgi", 2, 1, 1, 1, 100000, 3, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_rle_biglen_sgi)
{
    /* A length above 4 * width + 10. */
    static const unsigned char blk[3] = { 0x02, 120, 0x00 };
    put_hand_rle("sgi_rle_biglen.sgi", 2, 1, 1, 1, 520, 4 * 2 + 11, blk, sizeof blk);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_huge_sgi)
{
    /* A header declaring more pixel data than a 32-bit count can hold. */
    Buf b;
    buf_init(&b);
    put_header(&b, 0x01DA, 0, 2, 3, 65535, 65535, 4, 0);
    if (!write_buf("sgi_huge.sgi", &b))
        printf("[fixtures] sgi_huge.sgi: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_odd_bin)
{
    /* The same bytes under names that say something else. */
    require_fixture_sgi_rgb_sgi();
    if (!copy_fixture("sgi_odd.bin", "sgi_rgb.sgi", 0))
        printf("[fixtures] sgi_odd.bin: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_sgi_as_txt_txt)
{
    require_fixture_sgi_rgb16_sgi();
    if (!copy_fixture("sgi_as_txt.txt", "sgi_rgb16.sgi", 0))
        printf("[fixtures] sgi_as_txt.txt: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_png_as_sgi_sgi)
{
    require_fixture_truncated_png();
    if (!copy_fixture("png_as_sgi.sgi", "truncated.png", 0))
        printf("[fixtures] png_as_sgi.sgi: %s\n", util_last_error());
}
