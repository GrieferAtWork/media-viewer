#include "../definc.h"

#include "fixtures.h"
#include "fixtures_dds.h"

#include <stdio.h>
#include <string.h>

#include "../util.h"
#include "../test_context.h"

/* --------------------------------------------------------------------------
 * fixtures_dds.c - DDS fixtures for the dds reader. doc/decoders/dds.md.
 * -------------------------------------------------------------------------- */

#define DDS_HEADER_BYTES 124

/* name, w, h, bc, bits, rm, gm, bm, am, lum, dx10, dxgi, transparent,
 * seed, alpha, mipmaps, bad_size, bad_flags, bad_pfsize, bad_bits, cut_rows */

const DdsSpec DDS_RGBA      = { "dds_rgba.dds",      16, 12, 0, 32, 0xFFu,     0xFF00u,
                                0xFF0000u,  0xFF000000u, 0, 0, 0, 0, 300, 200, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BGRA      = { "dds_bgra.dds",      8,  8,  0, 32, 0xFF0000u, 0xFF00u,
                                0xFFu,      0xFF000000u, 0, 0, 0, 0, 301, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_RGB24     = { "dds_rgb24.dds",     10, 6,  0, 24, 0xFFu,     0xFF00u,
                                0xFF0000u,  0,           0, 0, 0, 0, 302, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_565       = { "dds_565.dds",       9,  7,  0, 16, 0xF800u,   0x07E0u,
                                0x1Fu,      0,           0, 0, 0, 0, 303, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_4444      = { "dds_4444.dds",      8,  8,  0, 16, 0xFu,      0xF0u,
                                0xF00u,     0xF000u,     0, 0, 0, 0, 304, 128, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_LUM8      = { "dds_lum8.dds",      8,  6,  0, 8,  0xFFu,     0, 0, 0,
                                1, 0, 0, 0, 305, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_LUM16     = { "dds_lum16.dds",     6,  4,  0, 16, 0xFFFFu,   0, 0, 0,
                                1, 0, 0, 0, 306, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_A8        = { "dds_a8.dds",        5,  5,  0, 8,  0, 0, 0, 0xFFu,
                                1, 0, 0, 0, 307, 128, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_R10A2     = { "dds_r10a2.dds",     8,  8,  0, 32, 0x3FFu,    0xFFC00u,
                                0x3FF00000u, 0xC0000000u, 0, 0, 0, 0, 308, 100, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BC1       = { "dds_bc1.dds",       8,  8,  1, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 309, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BC1_TRANS = { "dds_bc1_trans.dds", 8,  8,  1, 0,  0, 0, 0, 0,
                                0, 0, 0, 1, 310, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BC1_RAMP  = { "dds_bc1_ramp.dds",  8,  8,  1, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 311, -1, 0, 0, 0, 0, 0, -1, NULL, 1, 0 };
const DdsSpec DDS_BC1_OPAQUE = { "dds_bc1_opaque.dds", 8, 8, 1, 0, 0, 0, 0, 0,
                                0, 0, 0, 0, 327, -1, 0, 0, 0, 0, 0, -1, NULL, 1, 1 };
const DdsSpec DDS_BC2       = { "dds_bc2.dds",       8,  8,  2, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 311, -1, 0, 0, 0, 0, 0, -1, NULL, 1 };
const DdsSpec DDS_BC3       = { "dds_bc3.dds",       8,  8,  3, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 312, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BC3_RAMP  = { "dds_bc3_ramp.dds",  8,  8,  3, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 313, 210, 0, 0, 0, 0, 0, -1, NULL, 1 };
const DdsSpec DDS_DX10      = { "dds_dx10.dds",      8,  8,  0, 32, 0xFFu,     0xFF00u,
                                0xFF0000u,  0xFF000000u, 0, 1, 28, 0, 313, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_DX10_BC3  = { "dds_dx10_bc3.dds",  8,  8,  3, 0,  0, 0, 0, 0,
                                0, 1, 77, 0, 314, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_BC1_ODD   = { "dds_bc1_odd.dds",   6,  5,  1, 0,  0, 0, 0, 0,
                                0, 0, 0, 0, 315, -1, 0, 0, 0, 0, 0, -1 };
const DdsSpec DDS_MIP       = { "dds_mip.dds",       8,  8,  0, 32, 0xFFu,     0xFF00u,
                                0xFF0000u,  0xFF000000u, 0, 0, 0, 0, 316, -1, 3, 0, 0, 0, 0, -1 };

/* Headers that refuse themselves. */
static const DdsSpec DDS_BAD_SIZE   = { "dds_bad_size.dds",   8, 8, 0, 32, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 317, 255, 0, 125, 0, 0, 0, -1 };
static const DdsSpec DDS_BAD_FLAGS  = { "dds_bad_flags.dds",  8, 8, 0, 32, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 318, 255, 0, 0, 0x00000001u, 0, 0, -1 };
static const DdsSpec DDS_ZERO_SIZE  = { "dds_zero_size.dds",  0, 0, 0, 32, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 319, 255, 0, 0, 0, 0, 0, -1 };
static const DdsSpec DDS_BAD_PFSIZE = { "dds_bad_pfsize.dds", 8, 8, 0, 32, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 320, 255, 0, 0, 0, 20, 0, -1 };
static const DdsSpec DDS_BAD_BITS   = { "dds_bad_bits.dds",   8, 8, 0, 12, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 321, 255, 0, 0, 0, 0, 0, -1 };
static const DdsSpec DDS_BAD_MASKS  = { "dds_bad_masks.dds",  8, 8, 0, 32, 0xF0F0u,  0x0F0Fu,
                                        0xF0F00000u, 0x0F0F0000u, 0, 0, 0, 0, 322, 255, 0, 0, 0, 0, 0, -1 };
static const DdsSpec DDS_BAD_CC     = { "dds_bad_cc.dds",     8, 8, 1, 0,  0, 0, 0, 0,
                                        0, 0, 0, 0, 323, 255, 0, 0, 0, 0, 0, -1, "RGBG" };
static const DdsSpec DDS_BAD_DXGI   = { "dds_bad_dxgi.dds",   8, 8, 3, 0,  0, 0, 0, 0,
                                        0, 1, 98, 0, 324, 255, 0, 0, 0, 0, 0, -1 };
static const DdsSpec DDS_BAD_BC4    = { "dds_bad_bc4.dds",    8, 8, 1, 0,  0, 0, 0, 0,
                                        0, 1, 80, 0, 326, 255, 0, 0, 0, 0, 0, -1 };
static const DdsSpec DDS_CUT        = { "dds_cut.dds",        8, 8, 0, 32, 0xFFu,    0xFF00u,
                                        0xFF0000u, 0xFF000000u, 0, 0, 0, 0, 325, 255, 0, 0, 0, 0, 0, 3 };

int fixture_dds_quant(int value, int bits)
{
    app_assert(bits >= 1 && bits <= 16);

    int maxv = (1 << bits) - 1;
    return fixture_dds_code(value, bits) * 255 / maxv;
}

/* The stored code a `bits`-wide channel holds for an 8-bit value. */
int fixture_dds_code(int value, int bits)
{
    app_assert(bits >= 1 && bits <= 16);

    int maxv = (1 << bits) - 1;
    return (value * maxv + 128) / 255;
}

static int mask_shift(unsigned m)
{
    int s = 0;
    while (m && !(m & 1u)) { ++s; m >>= 1; }
    return s;
}

/* The width of the run of bits a mask names. */
static int mask_bits(unsigned m)
{
    int hi = 0;
    for (unsigned x = m; x; x >>= 1) ++hi;
    return hi - mask_shift(m);
}

static unsigned short pack565(int r, int g, int b)
{
    return (unsigned short)(((r & 0x1F) << 11) | ((g & 0x3F) << 5) | (b & 0x1F));
}

static void unpack565(unsigned short c, int* r, int* g, int* b)
{
    int t = (int)((c >> 11) & 0x1F) * 255 + 16;
    *r = (t / 32 + t) / 32;
    t = (int)((c >> 5) & 0x3F) * 255 + 32;
    *g = (t / 64 + t) / 64;
    t = (int)(c & 0x1F) * 255 + 16;
    *b = (t / 32 + t) / 32;
}

pixel_bgra fixture_dds_pixel(const DdsSpec* s, int x, int y)
{
    app_assert(s != NULL);

    pixel_bgra src_px = fixture_expected_pixel(s->seed, x, y);
    int sr = pixel_bgra_getr(src_px);
    int sg = pixel_bgra_getg(src_px);
    int sb = pixel_bgra_getb(src_px);
    int sa = (s->alpha >= 0) ? s->alpha : pixel_bgra_geta(src_px);

    if (s->bc) {
        pixel_bgra blk_px = fixture_expected_pixel(s->seed, (x / 4) * 4, (y / 4) * 4);
        int br = pixel_bgra_getr(blk_px);
        int bg = pixel_bgra_getg(blk_px);
        int bb = pixel_bgra_getb(blk_px);
        int ba = (s->alpha >= 0) ? s->alpha : pixel_bgra_geta(blk_px);

        if (s->transparent) return 0;

        unsigned short c0 = pack565(fixture_dds_code(br, 5),
                                   fixture_dds_code(bg, 6),
                                   fixture_dds_code(bb, 5));
        unsigned short c1 = s->opaque ? 0u
                    : (s->transparent || s->ramp) ? 0xFFFFu : c0;

        int r0, g0, b0, r1, g1, b1;
        unpack565(c0, &r0, &g0, &b0);
        unpack565(c1, &r1, &g1, &b1);

        int idx = (s->bc == 1 && s->ramp) ? x % 4 : 0;

        if (idx == 0) {
            sr = r0; sg = g0; sb = b0;
        } else if (idx == 1) {
            sr = r1; sg = g1; sb = b1;
        } else if (s->bc == 1 && c0 <= c1) {
            if (idx == 3) return 0;
            sr = (r0 + r1) / 2;
            sg = (g0 + g1) / 2;
            sb = (b0 + b1) / 2;
        } else if (idx == 2) {
            sr = (2 * r0 + r1) / 3;
            sg = (2 * g0 + g1) / 3;
            sb = (2 * b0 + b1) / 3;
        } else {
            sr = (r0 + 2 * r1) / 3;
            sg = (g0 + 2 * g1) / 3;
            sb = (b0 + 2 * b1) / 3;
        }

        if (s->bc == 2)      sa = fixture_dds_quant(s->ramp ? 255 - 60 * (x % 4) : sa, 4);
        else if (s->bc == 3) {
            int code = x % 4;
            sa = s->ramp ? (code == 0 ? ba : (code == 1 ? 0 : (int)(((8 - code) * ba) / 7)))
                         : ba;
        }
        else                 sa = 255;

        return pixel_bgra_of(sb, sg, sr, sa);
    }

    if (s->lum) {
        unsigned m = s->rm ? s->rm : (s->gm ? s->gm : (s->bm ? s->bm : s->am));
        int v = fixture_dds_quant((m == s->am) ? sa : sr, mask_bits(m));
        int a = s->am ? fixture_dds_quant(sa, mask_bits(s->am)) : 255;
        return pixel_bgra_of(v, v, v, a);
    }

    return pixel_bgra_of(fixture_dds_quant(sb, mask_bits(s->bm)),
                         fixture_dds_quant(sg, mask_bits(s->gm)),
                         fixture_dds_quant(sr, mask_bits(s->rm)),
                         s->am ? fixture_dds_quant(sa, mask_bits(s->am)) : 255);
}

static void put_le32(Buf* b, unsigned v)
{
    unsigned char t[4] = { (unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF),
                           (unsigned char)((v >> 16) & 0xFF), (unsigned char)((v >> 24) & 0xFF) };
    buf_append(b, t, sizeof t);
}

static void put_le16(Buf* b, unsigned v)
{
    unsigned char t[2] = { (unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF) };
    buf_append(b, t, sizeof t);
}

static unsigned pixel_bytes(const DdsSpec* s)
{
    if (s->bc == 1) return 8;
    if (s->bc)      return 16;
    return (unsigned)s->bits / 8u;
}

static unsigned level_bytes(const DdsSpec* s)
{
    int rows = s->bc ? (s->h + 3) / 4 : s->h;
    int cols = s->bc ? (s->w + 3) / 4 : s->w;
    return (unsigned)rows * (unsigned)cols * pixel_bytes(s);
}

/* "DDS ", the 124-byte header, and the 20-byte DX10 extension when asked for. */
static void put_dds_header(Buf* b, const DdsSpec* s)
{
    unsigned flags = 0x1u | 0x2u | 0x4u | 0x1000u;
    if (s->mipmaps > 1) flags |= 0x20000u;

    unsigned pf;
    if (s->bc || s->dx10) pf = 0x4u;
    else pf = (s->lum ? 0x20000u : 0x40u) | (s->am ? 0x1u : 0u);

    buf_append(b, (const unsigned char*)"DDS ", 4);
    put_le32(b, (unsigned)(s->bad_size ? s->bad_size : DDS_HEADER_BYTES));
    put_le32(b, s->bad_flags ? s->bad_flags : flags);
    put_le32(b, (unsigned)s->h);
    put_le32(b, (unsigned)s->w);
    put_le32(b, level_bytes(s));
    put_le32(b, 1u);
    put_le32(b, (unsigned)(s->mipmaps > 1 ? s->mipmaps : 0));
    for (int i = 0; i < 11; ++i) put_le32(b, 0u);

    put_le32(b, (unsigned)(s->bad_pfsize ? s->bad_pfsize : 32));
    put_le32(b, pf);

    if (s->bc || s->dx10) {
        const char* cc = s->fourcc ? s->fourcc
                     : (s->dx10 ? "DX10"
                     : (s->bc == 2 ? "DXT3" : (s->bc == 3 ? "DXT5" : "DXT1")));
        buf_append(b, (const unsigned char*)cc, 4);
    } else {
        buf_append(b, (const unsigned char*)"    ", 4);
    }

    put_le32(b, (unsigned)(s->bad_bits ? s->bad_bits : s->bits));
    put_le32(b, s->rm);
    put_le32(b, s->gm);
    put_le32(b, s->bm);
    put_le32(b, s->am);

    for (int i = 0; i < 5; ++i) put_le32(b, 0u);

    if (s->dx10) {
        put_le32(b, s->dxgi);
        put_le32(b, 3u);
        put_le32(b, 0u);
        put_le32(b, 1u);
        put_le32(b, 0u);
    }
}

static void put_pixel(Buf* b, const DdsSpec* s, int x, int y)
{
    pixel_bgra src_px = fixture_expected_pixel(s->seed, x, y);
    int sr = pixel_bgra_getr(src_px);
    int sg = pixel_bgra_getg(src_px);
    int sb = pixel_bgra_getb(src_px);
    int sa = (s->alpha >= 0) ? s->alpha : pixel_bgra_geta(src_px);

    int r = sr, g = sg, bl = sb;
    if (s->lum) {
        unsigned m = s->rm ? s->rm : (s->gm ? s->gm : (s->bm ? s->bm : s->am));
        r = g = bl = (m == s->am) ? sa : sr;
    }

    unsigned v = 0;
    if (s->rm) v |= (unsigned)((r * ((1 << mask_bits(s->rm)) - 1) + 128) / 255) << mask_shift(s->rm);
    if (s->gm) v |= (unsigned)((g * ((1 << mask_bits(s->gm)) - 1) + 128) / 255) << mask_shift(s->gm);
    if (s->bm) v |= (unsigned)((bl * ((1 << mask_bits(s->bm)) - 1) + 128) / 255) << mask_shift(s->bm);
    if (s->am) v |= (unsigned)((sa * ((1 << mask_bits(s->am)) - 1) + 128) / 255) << mask_shift(s->am);

    int bytes = s->bits / 8;
    for (int i = 0; i < bytes; ++i) {
        unsigned char byte = (unsigned char)((v >> (i * 8)) & 0xFF);
        buf_append(b, &byte, 1);
    }
}

static void put_block(Buf* b, const DdsSpec* s, int bx, int by)
{
    pixel_bgra block = fixture_dds_pixel(s, bx * 4, by * 4);
    int r = pixel_bgra_getr(block), g = pixel_bgra_getg(block);
    int bl = pixel_bgra_getb(block), a = pixel_bgra_geta(block);

    if (s->bc == 2) {
        unsigned char alpha[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        for (int t = 0; t < 16; ++t) {
            int px = bx * 4 + t % 4, py = by * 4 + t / 4;
            unsigned nibble = (unsigned)fixture_dds_code(
                pixel_bgra_geta(fixture_dds_pixel(s, px, py)), 4);
            alpha[t / 2] |= (unsigned char)((t & 1) ? (nibble << 4) : nibble);
        }
        buf_append(b, alpha, sizeof alpha);
    } else if (s->bc == 3) {
        unsigned char head[2] = { (unsigned char)a, (unsigned char)(s->ramp ? 0 : a) };
        unsigned long long codes = 0;
        for (int t = 0; t < 16; ++t) {
            unsigned code = s->ramp ? (unsigned)(t % 4) : 0u;
            codes |= (unsigned long long)code << (t * 3);
        }
        unsigned char idx[6];
        for (int i = 0; i < 6; ++i) idx[i] = (unsigned char)((codes >> (i * 8)) & 0xFF);
        buf_append(b, head, sizeof head);
        buf_append(b, idx, sizeof idx);
    }

    unsigned short c0 = pack565(fixture_dds_code(r, 5),
                                fixture_dds_code(g, 6),
                                fixture_dds_code(bl, 5));

    put_le16(b, c0);
    put_le16(b, s->opaque ? 0u : ((s->transparent || s->ramp) ? 0xFFFFu : c0));

    unsigned idxbits = 0;
    for (int t = 0; t < 16; ++t) {
        unsigned idx = s->transparent ? 3u
                   : (s->ramp && s->bc == 1) ? (unsigned)(t % 4)
                   : 0u;
        idxbits |= idx << (t * 2);
    }
    put_le32(b, idxbits);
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

static void build_dds(Buf* b, const DdsSpec* s)
{
    put_dds_header(b, s);

    if (s->bc) {
        int rows = (s->h + 3) / 4;
        int cols = (s->w + 3) / 4;
        for (int by = 0; by < rows; ++by)
            for (int bx = 0; bx < cols; ++bx)
                put_block(b, s, bx, by);
        return;
    }

    int rows = s->cut_rows >= 0 ? s->cut_rows : s->h;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < s->w; ++x)
            put_pixel(b, s, x, y);

    for (int m = 1; m < s->mipmaps; ++m) {
        int mw = s->w >> m, mh = s->h >> m;
        if (mw < 1 || mh < 1) break;
        for (int i = 0; i < mw * mh * (s->bits / 8); ++i) {
            unsigned char byte = 0x40;
            buf_append(b, &byte, 1);
        }
    }
}

DEFINE_REQUIRE_FIXTURE(require_fixture_dds_rgba)         { Buf b; buf_init(&b); build_dds(&b, &DDS_RGBA);      if (!write_buf("dds_rgba.dds", &b)) printf("[fixtures] dds_rgba.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bgra)        { Buf b; buf_init(&b); build_dds(&b, &DDS_BGRA);      if (!write_buf("dds_bgra.dds", &b)) printf("[fixtures] dds_bgra.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_rgb24)       { Buf b; buf_init(&b); build_dds(&b, &DDS_RGB24);     if (!write_buf("dds_rgb24.dds", &b)) printf("[fixtures] dds_rgb24.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_565)         { Buf b; buf_init(&b); build_dds(&b, &DDS_565);       if (!write_buf("dds_565.dds", &b)) printf("[fixtures] dds_565.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_4444)        { Buf b; buf_init(&b); build_dds(&b, &DDS_4444);      if (!write_buf("dds_4444.dds", &b)) printf("[fixtures] dds_4444.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_lum8)        { Buf b; buf_init(&b); build_dds(&b, &DDS_LUM8);      if (!write_buf("dds_lum8.dds", &b)) printf("[fixtures] dds_lum8.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_lum16)       { Buf b; buf_init(&b); build_dds(&b, &DDS_LUM16);     if (!write_buf("dds_lum16.dds", &b)) printf("[fixtures] dds_lum16.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_a8)          { Buf b; buf_init(&b); build_dds(&b, &DDS_A8);        if (!write_buf("dds_a8.dds", &b)) printf("[fixtures] dds_a8.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_r10a2)       { Buf b; buf_init(&b); build_dds(&b, &DDS_R10A2);     if (!write_buf("dds_r10a2.dds", &b)) printf("[fixtures] dds_r10a2.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc1)         { Buf b; buf_init(&b); build_dds(&b, &DDS_BC1);       if (!write_buf("dds_bc1.dds", &b)) printf("[fixtures] dds_bc1.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc1_trans)   { Buf b; buf_init(&b); build_dds(&b, &DDS_BC1_TRANS); if (!write_buf("dds_bc1_trans.dds", &b)) printf("[fixtures] dds_bc1_trans.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc1_ramp)    { Buf b; buf_init(&b); build_dds(&b, &DDS_BC1_RAMP);  if (!write_buf("dds_bc1_ramp.dds", &b)) printf("[fixtures] dds_bc1_ramp.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc1_opaque)  { Buf b; buf_init(&b); build_dds(&b, &DDS_BC1_OPAQUE); if (!write_buf("dds_bc1_opaque.dds", &b)) printf("[fixtures] dds_bc1_opaque.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc2)         { Buf b; buf_init(&b); build_dds(&b, &DDS_BC2);       if (!write_buf("dds_bc2.dds", &b)) printf("[fixtures] dds_bc2.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc3)         { Buf b; buf_init(&b); build_dds(&b, &DDS_BC3);       if (!write_buf("dds_bc3.dds", &b)) printf("[fixtures] dds_bc3.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc3_ramp)    { Buf b; buf_init(&b); build_dds(&b, &DDS_BC3_RAMP);  if (!write_buf("dds_bc3_ramp.dds", &b)) printf("[fixtures] dds_bc3_ramp.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_dx10)        { Buf b; buf_init(&b); build_dds(&b, &DDS_DX10);      if (!write_buf("dds_dx10.dds", &b)) printf("[fixtures] dds_dx10.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_dx10_bc3)    { Buf b; buf_init(&b); build_dds(&b, &DDS_DX10_BC3);  if (!write_buf("dds_dx10_bc3.dds", &b)) printf("[fixtures] dds_dx10_bc3.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bc1_odd)     { Buf b; buf_init(&b); build_dds(&b, &DDS_BC1_ODD);   if (!write_buf("dds_bc1_odd.dds", &b)) printf("[fixtures] dds_bc1_odd.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_mip)         { Buf b; buf_init(&b); build_dds(&b, &DDS_MIP);       if (!write_buf("dds_mip.dds", &b)) printf("[fixtures] dds_mip.dds: %s\n", util_last_error()); buf_free(&b); }

DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_size)    { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_SIZE);  if (!write_buf("dds_bad_size.dds", &b)) printf("[fixtures] dds_bad_size.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_flags)   { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_FLAGS); if (!write_buf("dds_bad_flags.dds", &b)) printf("[fixtures] dds_bad_flags.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_zero_size)   { Buf b; buf_init(&b); build_dds(&b, &DDS_ZERO_SIZE); if (!write_buf("dds_zero_size.dds", &b)) printf("[fixtures] dds_zero_size.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_pfsize)  { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_PFSIZE); if (!write_buf("dds_bad_pfsize.dds", &b)) printf("[fixtures] dds_bad_pfsize.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_bits)    { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_BITS);  if (!write_buf("dds_bad_bits.dds", &b)) printf("[fixtures] dds_bad_bits.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_masks)   { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_MASKS); if (!write_buf("dds_bad_masks.dds", &b)) printf("[fixtures] dds_bad_masks.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_cc)      { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_CC);    if (!write_buf("dds_bad_cc.dds", &b)) printf("[fixtures] dds_bad_cc.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_dxgi)    { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_DXGI);  if (!write_buf("dds_bad_dxgi.dds", &b)) printf("[fixtures] dds_bad_dxgi.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_bad_bc4)     { Buf b; buf_init(&b); build_dds(&b, &DDS_BAD_BC4);   if (!write_buf("dds_bad_bc4.dds", &b)) printf("[fixtures] dds_bad_bc4.dds: %s\n", util_last_error()); buf_free(&b); }
DEFINE_REQUIRE_FIXTURE(require_fixture_dds_cut)         { Buf b; buf_init(&b); build_dds(&b, &DDS_CUT);       if (!write_buf("dds_cut.dds", &b)) printf("[fixtures] dds_cut.dds: %s\n", util_last_error()); buf_free(&b); }

DEFINE_REQUIRE_FIXTURE(require_fixture_dds_short)
{
    Buf b; buf_init(&b);
    build_dds(&b, &DDS_RGBA);
    /* Keep only the magic and 56 bytes of the header. */
    unsigned char head[60];
    memcpy(head, b.data, sizeof head);
    buf_free(&b);
    if (!fixture_write_raw("dds_short.dds", head, sizeof head))
        printf("[fixtures] dds_short.dds: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_dds_odd_bin)
{
    require_fixture_dds_rgba();
    Buf b; buf_init(&b);
    build_dds(&b, &DDS_RGBA);
    if (!write_buf("dds_odd.bin", &b)) printf("[fixtures] dds_odd.bin: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_dds_as_txt_txt)
{
    require_fixture_dds_bc3();
    Buf b; buf_init(&b);
    build_dds(&b, &DDS_BC3);
    if (!write_buf("dds_as_txt.txt", &b)) printf("[fixtures] dds_as_txt.txt: %s\n", util_last_error());
    buf_free(&b);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_png_as_dds)
{
    require_fixture_truncated_png();
    char* path = fixture_path("truncated.png");
    FILE* f = file_open_read(app_config(test_app()), path);
    free(path);
    if (!f) {
        printf("[fixtures] png_as_dds.dds: could not read truncated.png\n");
        return;
    }
    Buf b; buf_init(&b);
    unsigned char block[1024];
    size_t got;
    while ((got = fread(block, 1, sizeof block, f)) > 0) buf_append(&b, block, got);
    fclose(f);
    if (!write_buf("png_as_dds.dds", &b)) printf("[fixtures] png_as_dds.dds: %s\n", util_last_error());
    buf_free(&b);
}
