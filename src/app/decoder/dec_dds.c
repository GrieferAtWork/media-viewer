#include "../definc.h"

#include "dec_dds.h"

#include <string.h>
#include <limits.h>

#include "../util.h"
#include "../image.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   DirectDraw Surface (DDS): the four bytes "DDS ", a 124-byte header, then the
   pixels of the top level, row by row. An uncompressed pixel format carries the
   bit masks of its channels: each channel is the contiguous run of bits its mask
   names, scaled to 8 bits. "DXT1".."DXT5" and a "DX10" fourcc whose dxgi code is
   BC1, BC2 or BC3 are block compressed: 4x4 texels per block, the blocks of a
   row packed one after another, the last row and column clipped to the image.
   The first level of a mipmap chain, volume or texture array is the picture.
   doc/decoders/dds.md.
   -------------------------------------------------------------------------- */

#define DDS_MAGIC            "DDS "
#define DDS_HEADER_BYTES     124
#define DDS_DX10_BYTES       20
#define DDS_BLOCK_SIDE       4

/* pixel format flags */
#define DDPF_ALPHAPIXELS   0x00000001u
#define DDPF_ALPHA         0x00000002u
#define DDPF_FOURCC        0x00000004u
#define DDPF_RGB           0x00000040u
#define DDPF_LUMINANCE     0x00020000u

/* DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT */
#define DDS_FLAGS_REQUIRED 0x00001007u

typedef struct DdsPix {
    int                bytes;   /* bytes per pixel: 1, 2, 4 or 8; 0 for a block format */
    unsigned long long rm, gm, bm, am;  /* channel masks: one contiguous run of bits each */
    int                bc;      /* 0: uncompressed, 1: BC1, 2: BC2, 3: BC3 */
    int                block;   /* bytes per 4x4 block of a block-compressed format */
    int                lum;     /* one channel: its value is luminance */
    int                flt;     /* 0: integer samples; 16 or 32: each channel is a float of that width */
} DdsPix;

typedef struct DdsCtx {
    ByteSource     src;        /* [owned] the handle the probe opened */
    Application*   app;        /* [1..1] [const] the app its Images are booked on */
    bool           streaming;  /* LoaderOptions.stream_frames */
    int            w, h;       /* the dimensions the header declared */
    DdsPix         pix;        /* [const] the decoded pixel format */
    Image          frame0;     /* [owned] the picture, kept until handed over */
    bool           decoded;    /* frame0 holds the picture */
} DdsCtx;

static unsigned le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static int mask_shift(unsigned long long m)
{
    int s = 0;
    while (((m >> s) & 1ULL) == 0) ++s;
    return s;
}

static int mask_width(unsigned long long m)
{
    int hi = 0;
    for (unsigned long long x = m; x; x >>= 1) ++hi;
    return hi - mask_shift(m);   /* the run of set bits the mask names */
}

/* A channel mask is a single run of bits that fits in the pixel. */
static bool mask_valid(unsigned long long m, int bits)
{
    if (!m) return true;
    int shift = mask_shift(m);
    int width = mask_width(m);
    if (shift + width > bits || width > 32) return false;
    return (m >> shift) == ((1ULL << width) - 1ULL);
}

static double half_to_double(unsigned short h)
{
    int sign = (h & 0x8000) ? -1 : 1;
    int exp  = (h >> 10) & 0x3F;
    int mant = h & 0x3FF;

    if (exp == 0)    return (double)sign * (double)mant / 65536.0;
    if (exp == 0x3F) return (double)sign * 1e300;
    return (double)sign * (double)(mant + 1024) / 1024.0 * (double)(1 << (exp - 15));
}

static int float_byte(double v)
{
    if (v <= 0.0) return 0;
    if (v >= 1.0) return 255;
    return (int)(v * 255.0 + 0.5);
}

/* The 8-bit value of the channel a mask selects. */
static int dds_channel(unsigned long long pixel, unsigned long long mask, int flt)
{
    app_assert(mask == 0 || mask_valid(mask, 64));

    if (!mask) return 0;

    int shift = mask_shift(mask);
    int width = mask_width(mask);
    unsigned long long raw = (pixel >> shift) & ((1ULL << width) - 1ULL);

    if (flt == 16) return float_byte(half_to_double((unsigned short)raw));
    if (flt == 32) {
        unsigned int bits = (unsigned int)raw;
        float f;
        memcpy(&f, &bits, sizeof f);
        return float_byte((double)f);
    }

    if (width == 8) return (int)raw;
    return (int)(raw * 255ULL / ((1ULL << width) - 1ULL));
}

static void dds_pixel(const unsigned char* p, const DdsPix* pix,
                      int* r, int* g, int* b, int* a)
{
    app_assert(p != NULL);
    app_assert(pix != NULL);

    unsigned long long v = 0;
    for (int i = 0; i < pix->bytes; ++i) v |= (unsigned long long)p[i] << (i * 8);

    if (pix->lum) {
        unsigned long long m = pix->rm ? pix->rm
                        : (pix->gm ? pix->gm
                        : (pix->bm ? pix->bm : pix->am));
        *r = *g = *b = dds_channel(v, m, pix->flt);
    } else {
        *r = dds_channel(v, pix->rm, pix->flt);
        *g = dds_channel(v, pix->gm, pix->flt);
        *b = dds_channel(v, pix->bm, pix->flt);
    }

    *a = pix->am ? dds_channel(v, pix->am, pix->flt) : 255;
}

/* A 5-bit or 6-bit block colour channel spread to 8 bits. */
static int chan5(int raw)
{
    int t = raw * 255 + 16;
    return (t / 32 + t) / 32;
}

static int chan6(int raw)
{
    int t = raw * 255 + 32;
    return (t / 64 + t) / 64;
}

/* The colour of one texel of a BC1/BC2/BC3 block: the 8 bytes at `col` hold two
   16-bit 5:6:5 colours and the 16 2-bit indices follow them. The two colours are
   spread to 8 bits before the indices 2 and 3 are interpolated, so each channel
   is averaged on its own. BC1 writes index 3 as transparent when colour 0 is not
   greater than colour 1. */
static void bc_color(const unsigned char* col, int bc, int idx, int* r, int* g, int* b)
{
    app_assert(col != NULL);

    unsigned short c0 = (unsigned short)(col[0] | (col[1] << 8));
    unsigned short c1 = (unsigned short)(col[2] | (col[3] << 8));

    int r0 = chan5((int)(c0 >> 11));
    int g0 = chan6((int)((c0 >> 5) & 0x3F));
    int b0 = chan5((int)(c0 & 0x1F));
    int r1 = chan5((int)(c1 >> 11));
    int g1 = chan6((int)((c1 >> 5) & 0x3F));
    int b1 = chan5((int)(c1 & 0x1F));

    if (idx == 0) {
        *r = r0; *g = g0; *b = b0;
    } else if (idx == 1) {
        *r = r1; *g = g1; *b = b1;
    } else if (bc == 1 && c0 <= c1) {
        if (idx == 3) { *r = 0; *g = 0; *b = 0; return; }
        *r = (r0 + r1) / 2;
        *g = (g0 + g1) / 2;
        *b = (b0 + b1) / 2;
    } else if (idx == 2) {
        *r = (2 * r0 + r1) / 3;
        *g = (2 * g0 + g1) / 3;
        *b = (2 * b0 + b1) / 3;
    } else {
        *r = (r0 + 2 * r1) / 3;
        *g = (g0 + 2 * g1) / 3;
        *b = (b0 + 2 * b1) / 3;
    }
}

static int bc2_alpha(const unsigned char* blk, int texel)
{
    app_assert(blk != NULL);
    int nibble = (texel & 1) ? (blk[texel / 2] >> 4) : (blk[texel / 2] & 0xF);
    return nibble * 17;
}

static int bc3_alpha(const unsigned char* blk, int texel)
{
    app_assert(blk != NULL);

    unsigned long long bits = 0;
    for (int i = 0; i < 6; ++i) bits |= (unsigned long long)blk[2 + i] << (i * 8);
    int code = (int)((bits >> (texel * 3)) & 7ULL);

    unsigned a0 = blk[0], a1 = blk[1];

    if (code == 0) return (int)a0;
    if (code == 1) return (int)a1;
    if (a0 > a1)   return (int)(((8 - code) * a0 + (unsigned)(code - 1) * a1) / 7);
    if (code == 6) return 0;
    if (code == 7) return 255;
    return (int)(((6 - code) * a0 + (unsigned)(code - 1) * a1) / 5);
}

/* BC1, BC2, BC3, the formats the fourcc codes and the DX10 header name. */
static bool bc_of_code(int code, int* bc, int* block)
{
    if (code >= 70 && code <= 72) { *bc = 1; *block = 8;  return true; }
    if (code >= 73 && code <= 75) { *bc = 2; *block = 16; return true; }
    if (code >= 76 && code <= 78) { *bc = 3; *block = 16; return true; }
    return false;
}

static const char* bc_name(int code)
{
    if (code >= 70 && code <= 84) return "BC1..BC3";
    return NULL;
}

/* The DX10 extended header's dxgi code turned into a pixel format. false with
   the reason in the thread's last error. */
static bool dxgi_pix(unsigned code, DdsPix* pix)
{
    app_assert(pix != NULL);
    memset(pix, 0, sizeof(*pix));

    int bc, block;
    if (bc_of_code((int)code, &bc, &block)) {
        pix->bc    = bc;
        pix->block = block;
        return true;
    }

    pix->bytes = 1;
    switch (code) {
        case 27: case 28: case 29: case 30: case 31: case 32:   /* R8G8B8A8 */
            pix->bytes = 4; pix->rm = 0xFFULL; pix->gm = 0xFF00ULL;
            pix->bm = 0xFF0000ULL; pix->am = 0xFF000000ULL; return true;
        case 33: case 34: case 35: case 36: case 37: case 38:   /* R16G16 */
            pix->bytes = 4; pix->rm = 0xFFFFULL; pix->gm = 0xFFFF0000ULL;
            pix->lum = 0;
            if (code == 34) pix->flt = 16;
            return true;
        case 40: case 41:                                       /* D32_FLOAT, R32_FLOAT */
            pix->bytes = 4; pix->rm = 0xFFFFFFFFULL; pix->lum = 1; pix->flt = 32;
            return true;
        case 48: case 49: case 50: case 51: case 52:            /* R8G8 */
            pix->bytes = 2; pix->rm = 0xFFULL; pix->gm = 0xFF00ULL; return true;
        case 53: case 54: case 55: case 56: case 57: case 58: case 59: /* R16 */
            pix->bytes = 2; pix->rm = 0xFFFFULL; pix->lum = 1;
            if (code == 54) pix->flt = 16;
            return true;
        case 60: case 61: case 62: case 63: case 64:            /* R8 */
            pix->bytes = 1; pix->rm = 0xFFULL; pix->lum = 1; return true;
        case 65:                                               /* A8 */
            pix->bytes = 1; pix->am = 0xFFULL; pix->lum = 1; return true;
        case 85:                                               /* B5G6R5 */
            pix->bytes = 2; pix->rm = 0xF800ULL; pix->gm = 0x07E0ULL; pix->bm = 0x1FULL;
            return true;
        case 86:                                               /* B5G5R5A1 */
            pix->bytes = 2; pix->rm = 0x1FULL; pix->gm = 0x3E0ULL;
            pix->bm = 0x7C00ULL; pix->am = 0x8000ULL; return true;
        case 87: case 90: case 91:                             /* B8G8R8A8 */
            pix->bytes = 4; pix->rm = 0xFF0000ULL; pix->gm = 0xFF00ULL;
            pix->bm = 0xFFULL; pix->am = 0xFF000000ULL; return true;
        case 88: case 92: case 93:                             /* B8G8R8X8 */
            pix->bytes = 4; pix->rm = 0xFF0000ULL; pix->gm = 0xFF00ULL; pix->bm = 0xFFULL;
            return true;
        case 115:                                              /* B4G4R4A4 */
            pix->bytes = 2; pix->rm = 0xFULL; pix->gm = 0xF0ULL;
            pix->bm = 0xF00ULL; pix->am = 0xF000ULL; return true;
        default:
            break;
    }

    util_set_error("the dds dxgi format %u is not decoded%s", code,
                   bc_name((int)code) ? " (only BC1..BC3 of the BCn family are read)" : "");
    return false;
}

/* The header: geometry plus the pixel format. `head` holds the magic and the
   124-byte header; the DX10 extension is read from the stream. */
static bool dds_head_parse(ByteSource* src, const unsigned char* head, size_t head_len,
                           DdsPix* pix, int* w, int* h)
{
    app_assert(src != NULL);
    app_assert(head != NULL);
    app_assert(pix != NULL);
    app_assert(w != NULL);
    app_assert(h != NULL);

    const unsigned char* hd = head + 4;

    if (head_len < 4 + DDS_HEADER_BYTES) {
        util_set_error("the dds header is shorter than %u bytes", (unsigned)DDS_HEADER_BYTES);
        return false;
    }

    if (le32(hd) != DDS_HEADER_BYTES) {
        util_set_error("the dds header declares a size of %u; 124 is expected", le32(hd));
        return false;
    }

    unsigned flags = le32(hd + 4);
    if ((flags & DDS_FLAGS_REQUIRED) != DDS_FLAGS_REQUIRED) {
        util_set_error("the dds header flags are %u; caps, height, width and pixel "
                       "format (1, 2, 4 and 4096) are required", flags);
        return false;
    }

    unsigned height = le32(hd + 8);
    unsigned width  = le32(hd + 12);
    if (width == 0 || height == 0 || width > (unsigned)INT_MAX || height > (unsigned)INT_MAX) {
        util_set_error("the dds image is %ux%u", width, height);
        return false;
    }
    *w = (int)width;
    *h = (int)height;

    /* The pixel format starts at header offset 72: size, flags, fourcc, bit
       count, then the four channel masks. */
    if (le32(hd + 72) != 32) {
        util_set_error("the dds pixel format declares a size of %u; 32 is expected",
                       le32(hd + 72));
        return false;
    }

    unsigned pf   = le32(hd + 76);
    int    bits   = (int)le32(hd + 84);
    unsigned rm   = le32(hd + 88);
    unsigned gm   = le32(hd + 92);
    unsigned bm   = le32(hd + 96);
    unsigned am   = le32(hd + 100);

    memset(pix, 0, sizeof(*pix));

    if (pf & DDPF_FOURCC) {
        const unsigned char* cc = hd + 80;

        if (memcmp(cc, "DX10", 4) == 0) {
            unsigned char dx10[DDS_DX10_BYTES];
            if (source_read(src, dx10, sizeof dx10) < sizeof dx10) {
                util_set_error("the dds file has no DX10 header after its %u-byte header",
                               (unsigned)(4 + DDS_HEADER_BYTES));
                return false;
            }
            return dxgi_pix(le32(dx10), pix);
        }

        if (memcmp(cc, "DXT1", 4) == 0)      { pix->bc = 1; pix->block = 8;  return true; }
        if (memcmp(cc, "DXT2", 4) == 0 || memcmp(cc, "DXT3", 4) == 0)
                                            { pix->bc = 2; pix->block = 16; return true; }
        if (memcmp(cc, "DXT4", 4) == 0 || memcmp(cc, "DXT5", 4) == 0)
                                            { pix->bc = 3; pix->block = 16; return true; }

        util_set_error("the dds fourcc '%c%c%c%c' is not decoded",
                       cc[0], cc[1], cc[2], cc[3]);
        return false;
    }

    if (bits == 0 || bits % 8 != 0 || bits > 64) {
        util_set_error("the dds pixel format has %u bits per pixel; 8, 16, 24, 32 and 64 are read",
                       bits);
        return false;
    }

    if (!(pf & (DDPF_RGB | DDPF_LUMINANCE | DDPF_ALPHA))) {
        util_set_error("the dds pixel format flags are %u; rgb, luminance and alpha "
                       "formats (64, 131072 and 2) are read", pf);
        return false;
    }

    if (!mask_valid(rm, bits) || !mask_valid(gm, bits) ||
        !mask_valid(bm, bits) || !mask_valid(am, bits)) {
        util_set_error("the dds pixel format masks %08x %08x %08x %08x do not fit %u bits "
                       "as one run each", rm, gm, bm, am, bits);
        return false;
    }

    pix->bytes = bits / 8;
    pix->rm    = rm;
    pix->gm    = gm;
    pix->bm    = bm;
    pix->am    = (pf & (DDPF_ALPHAPIXELS | DDPF_ALPHA)) ? am : 0;
    pix->lum   = (pf & DDPF_LUMINANCE) ||
                 (!(pf & DDPF_RGB) && !pix->rm && !pix->gm && !pix->bm && pix->am);

    if (!pix->rm && !pix->gm && !pix->bm && !pix->am) {
        util_set_error("the dds pixel format names no channel");
        return false;
    }

    return true;
}

static void dds_release(DdsCtx* c)
{
    app_assert(c != NULL);
    source_close(&c->src);
    image_fini(&c->frame0);
    free(c);
}

/* One row of pixels into the raster. Uncompressed: `w` pixels of pix->bytes.
   Block compressed: one row of 4x4 blocks, clipped to the image. */
static bool dds_row(const DdsCtx* c, const unsigned char* row, unsigned char* raster,
                    int row_index, alpha_state* state)
{
    app_assert(c != NULL);
    app_assert(row != NULL);
    app_assert(raster != NULL);
    app_assert(state != NULL);

    if (c->pix.bc == 0) {
        for (int x = 0; x < c->w; ++x) {
            int r, g, b, a;
            dds_pixel(row + (size_t)x * (size_t)c->pix.bytes, &c->pix, &r, &g, &b, &a);

            if (a < 255) *state = ALPHA_YES;

            size_t i = ((size_t)row_index * (size_t)c->w + (size_t)x) * 4;
            raster[i]     = (unsigned char)b;
            raster[i + 1] = (unsigned char)g;
            raster[i + 2] = (unsigned char)r;
            raster[i + 3] = (unsigned char)a;
        }
        return true;
    }

    int cols = (c->w + DDS_BLOCK_SIDE - 1) / DDS_BLOCK_SIDE;
    /* BC1: colours at 0, indices at 4. BC2/BC3: alpha first, then colours at 8
       and indices at 12. */
    int col_off = (c->pix.bc == 1) ? 0 : 8;
    int idx_off = (c->pix.bc == 1) ? 4 : 12;

    for (int bx = 0; bx < cols; ++bx) {
        const unsigned char* blk = row + (size_t)bx * (size_t)c->pix.block;

        for (int dy = 0; dy < DDS_BLOCK_SIDE; ++dy) {
            int y = row_index * DDS_BLOCK_SIDE + dy;
            if (y >= c->h) break;

            for (int dx = 0; dx < DDS_BLOCK_SIDE; ++dx) {
                int x = bx * DDS_BLOCK_SIDE + dx;
                if (x >= c->w) continue;

                int texel = dy * DDS_BLOCK_SIDE + dx;
                int r, g, b, a;
                int idx = (int)((blk[idx_off + texel / 4] >> ((texel % 4) * 2)) & 3ULL);

                bc_color(blk + col_off, c->pix.bc, idx, &r, &g, &b);

                if (c->pix.bc == 2)      a = bc2_alpha(blk, texel);
                else if (c->pix.bc == 3) a = bc3_alpha(blk, texel);
                else                     a = (r | g | b) ? 255 : 0;

                if (a < 255) *state = ALPHA_YES;

                size_t i = ((size_t)y * (size_t)c->w + (size_t)x) * 4;
                raster[i]     = (unsigned char)b;
                raster[i + 1] = (unsigned char)g;
                raster[i + 2] = (unsigned char)r;
                raster[i + 3] = (unsigned char)a;
            }
        }
    }

    return true;
}

static LoadStatus dds_decode(DdsCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    app_assert(c != NULL);
    app_assert(c->w > 0 && c->h > 0);

    int rows = c->pix.bc ? (c->h + DDS_BLOCK_SIDE - 1) / DDS_BLOCK_SIDE : c->h;
    int cols = c->pix.bc ? (c->w + DDS_BLOCK_SIDE - 1) / DDS_BLOCK_SIDE : c->w;
    size_t row_bytes = c->pix.bc ? (size_t)cols * (size_t)c->pix.block
                                 : (size_t)c->w * (size_t)c->pix.bytes;

    unsigned char* row = (unsigned char*)heap_alloc(row_bytes);
    if (!row) {
        util_set_error("out of memory for a dds row of %u bytes", (unsigned)row_bytes);
        return LOAD_ERROR;
    }

    unsigned char* raster = (unsigned char*)heap_alloc((size_t)c->w * (size_t)c->h * 4);
    if (!raster) {
        free(row);
        util_set_error("out of memory for the dds image %dx%d", c->w, c->h);
        return LOAD_ERROR;
    }

    alpha_state state = ALPHA_NO;
    int rows_read = 0;

    for (int r = 0; r < rows; ++r) {
        if (cancel && cancel(cancel_cookie)) {
            free(row);
            free(raster);
            return LOAD_CANCELLED;
        }
        if (source_read(&c->src, row, row_bytes) < row_bytes) {
            free(row);
            free(raster);
            if (c->pix.bc) {
                util_set_error("the dds picture ends after %d of its %d block rows",
                               rows_read, rows);
            } else {
                util_set_error("the dds picture ends after %d of its %d rows",
                               rows_read, rows);
            }
            return LOAD_ERROR;
        }
        ++rows_read;
        dds_row(c, row, raster, r, &state);
    }

    free(row);

    if (!image_set(&c->frame0, c->w, c->h, raster, state)) return LOAD_ERROR;
    return LOAD_OK;
}

LoadStatus dec_dds_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    memset(info, 0, sizeof(*info));

    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }

    DdsCtx* c = (DdsCtx*)heap_alloc_zero(sizeof(DdsCtx));
    if (!c) {
        util_set_error("out of memory for the dds context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts ? opts->stream_frames : true;
    image_init(&c->frame0, c->app);

    if (cancel && cancel(cancel_cookie)) { dds_release(c); return LOAD_CANCELLED; }

    unsigned char head[4 + DDS_HEADER_BYTES];
    if (source_read(&c->src, head, sizeof head) < sizeof head) {
        util_set_error("the dds header is shorter than %u bytes",
                       (unsigned)(4 + DDS_HEADER_BYTES));
        dds_release(c);
        return LOAD_ERROR;
    }

    if (memcmp(head, DDS_MAGIC, sizeof(DDS_MAGIC) - 1) != 0) {
        util_set_error("the dds magic \"DDS \" is missing");
        dds_release(c);
        return LOAD_ERROR;
    }

    if (!dds_head_parse(&c->src, head, sizeof head, &c->pix, &c->w, &c->h)) {
        dds_release(c);
        return LOAD_ERROR;
    }

    LoadStatus st = dds_decode(c, cancel, cancel_cookie);
    if (st != LOAD_OK) { dds_release(c); return st; }
    c->decoded = true;

    info->width    = c->w;
    info->height   = c->h;
    info->frames   = 1;
    info->loops    = 1;
    info->can_seek = c->src.seekable;

    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_dds_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    DdsCtx* c = (DdsCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    app_assert(c->decoded);

    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first dds frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = FRAME_DELAY_FOREVER;
    }
    return LOAD_OK;
}

void dec_dds_close(LoaderCtx* ctx_)
{
    dds_release((DdsCtx*)ctx_);
}
