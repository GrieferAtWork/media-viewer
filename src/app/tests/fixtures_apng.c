#include "../definc.h"
//

#include "fixtures_apng.h"
#include "fixtures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"
#include "../test_context.h"
#include "../../external/libpng/include/png.h"
#include "../../external/zlib/include/zlib.h"

/* --------------------------------------------------------------------------
 * APNG fixtures: valid ones from libpng's APNG writer, malformed ones assembled
 * chunk by chunk. The palette has four levels per channel, so a frame's pixels
 * are exact values the assertions compute rather than read back.
 * -------------------------------------------------------------------------- */

static const int g_levels[4] = { 0, 85, 170, 255 };

void fixture_apng_color(int index, int* r, int* g, int* b)
{
    int t = index % 64;
    *r = g_levels[t / 16];
    *g = g_levels[(t / 4) % 4];
    *b = g_levels[t % 4];
}

pixel_bgra fixture_apng_composite(int blend, pixel_bgra dst, pixel_bgra src)
{
    if (blend == PNG_BLEND_OP_SOURCE)
        return src;

    int sa = pixel_bgra_geta(src);
    if (sa == 255)
        return pixel_bgra_of(pixel_bgra_getb(src), pixel_bgra_getg(src),
                             pixel_bgra_getr(src), 255);

    int a  = sa;
    int b  = pixel_bgra_geta(dst);
    int out_alpha = a + b * (255 - a) / 255;
    if (out_alpha <= 0) return 0;

    int db = pixel_bgra_getb(dst), dg = pixel_bgra_getg(dst), dr = pixel_bgra_getr(dst);
    int sb = pixel_bgra_getb(src), sg = pixel_bgra_getg(src), sr = pixel_bgra_getr(src);

    return pixel_bgra_of((sb * a + db * b * (255 - a) / 255 + out_alpha / 2) / out_alpha,
                        (sg * a + dg * b * (255 - a) / 255 + out_alpha / 2) / out_alpha,
                        (sr * a + dr * b * (255 - a) / 255 + out_alpha / 2) / out_alpha,
                        out_alpha);
}


/* ------------------------------------------------------------- valid APNG files */

static void frame_pixels(const ApngFrameSpec* f, unsigned char* px)
{
    for (int y = 0; y < f->h; ++y) {
        int r, g, b;
        fixture_apng_color(f->index, &r, &g, &b);
        for (int x = 0; x < f->w; ++x) {
            unsigned char* p = px + ((size_t)y * f->w + x) * 4;
            p[0] = (unsigned char)r;
            p[1] = (unsigned char)g;
            p[2] = (unsigned char)b;
            p[3] = (unsigned char)f->alpha;
        }
    }
}

bool fixture_write_apng(const char* name, int w, int h, int plays,
                        const ApngFrameSpec* frames, int count, bool hidden_first)
{
    if (w <= 0 || h <= 0 || count <= 0) return false;

    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    free(path);
    if (!fp) return false;

    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return false; }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return false;
    }

    png_init_io(png, fp);

    int interlaced = frames[0].interlaced ? PNG_INTERLACE_ADAM7 : PNG_INTERLACE_NONE;
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8, PNG_COLOR_TYPE_RGBA,
                 interlaced, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    /* png_set_IHDR resets the frame count, so acTL has to come after it. */
    png_set_acTL(png, info, (png_uint_32)count, (png_uint_32)(plays < 0 ? 0 : plays));
    if (hidden_first) png_set_first_frame_is_hidden(png, info, 1);
    png_write_info(png, info);

    if (interlaced) png_set_interlace_handling(png);

    for (int i = 0; i < count; ++i) {
        const ApngFrameSpec* f = &frames[i];
        unsigned char* px = (unsigned char*)malloc((size_t)f->w * f->h * 4);
        png_bytep* rows = (png_bytep*)malloc((size_t)f->h * sizeof(png_bytep));
        if (!px || !rows) {
            free(px); free(rows);
            png_destroy_write_struct(&png, &info);
            fclose(fp);
            return false;
        }
        frame_pixels(f, px);
        for (int y = 0; y < f->h; ++y)
            rows[y] = (png_bytep)(px + (size_t)y * f->w * 4);

        png_write_frame_head(png, info, rows, (png_uint_32)f->w, (png_uint_32)f->h,
                             (png_uint_32)f->x, (png_uint_32)f->y,
                             (png_uint_16)f->delay_ms, 1000,
                             (png_byte)f->dispose, (png_byte)f->blend);
        for (int pass = 0; pass < (interlaced ? 7 : 1); ++pass)
            png_write_rows(png, rows, (png_uint_32)f->h);
        png_write_frame_tail(png, info);

        free(px);
        free(rows);
    }

    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return true;
}

bool fixture_write_apng_truncated(const char* name, int w, int h, int plays,
                                  const ApngFrameSpec* frames, int count, int drop)
{
    if (!fixture_write_apng(name, w, h, plays, frames, count, false)) return false;

    char* path = fixture_path(name);
    FILE* fp = file_open_read(app_config(test_app()), path);
    if (!fp) { free(path); return false; }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    unsigned char* data = (unsigned char*)malloc((size_t)size);
    size_t kept = 0;
    if (data) {
        if (fread(data, 1, (size_t)size, fp) == (size_t)size)
            kept = (size_t)size > (size_t)drop ? (size_t)size - (size_t)drop : 0;
    }
    fclose(fp);
    free(path);
    if (!data) return false;

    bool ok = fixture_write_raw(name, data, kept);
    free(data);
    return ok;
}

bool fixture_write_png_interlaced(const char* name, int w, int h, int index)
{
    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    free(path);
    if (!fp || w <= 0 || h <= 0) return false;

    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return false; }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return false;
    }

    png_init_io(png, fp);
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, 8, PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_ADAM7, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    png_set_interlace_handling(png);

    unsigned char* px = (unsigned char*)malloc((size_t)w * h * 3);
    png_bytep* rows = (png_bytep*)malloc((size_t)h * sizeof(png_bytep));
    if (!px || !rows) {
        free(px); free(rows);
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return false;
    }
    int r, g, b;
    fixture_apng_color(index, &r, &g, &b);
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        px[i * 3 + 0] = (unsigned char)r;
        px[i * 3 + 1] = (unsigned char)g;
        px[i * 3 + 2] = (unsigned char)b;
    }
    for (int y = 0; y < h; ++y)
        rows[y] = (png_bytep)(px + (size_t)y * w * 3);

    for (int pass = 0; pass < 7; ++pass)
        png_write_rows(png, rows, (png_uint_32)h);

    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    free(px);
    free(rows);
    return true;
}

/* ------------------------------------------------------ hand-built chunk files */

static void put32(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void put16(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static void write_chunk(FILE* fp, const char* type, const unsigned char* data, size_t len)
{
    unsigned char head[4];
    put32(head, (unsigned int)len);
    fwrite(head, 1, 4, fp);
    fwrite(type, 1, 4, fp);
    if (len) fwrite(data, 1, len, fp);

    unsigned int crc = crc32(0, (const unsigned char*)type, 4);
    if (len) crc = crc32(crc, data, (uInt)len);
    unsigned char tail[4];
    put32(tail, crc);
    fwrite(tail, 1, 4, fp);
}

/* Two frames: frame 0 is fine, frame 1's fcTL carries the broken values. The
 * file opens and the first frame decodes; walking to frame 1 is where libpng
 * rejects it. */
bool fixture_write_apng_bad_fcTL(const char* name, int w, int h,
                                 int fw, int fh, int fx, int fy, int dispose)
{
    char* path = fixture_path(name);
    FILE* fp = fopen(path, "wb");
    free(path);
    if (!fp || w <= 0 || h <= 0) return false;

    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, fp);

    unsigned char ihdr[13];
    put32(ihdr, (unsigned)w);
    put32(ihdr + 4, (unsigned)h);
    ihdr[8] = 8;    /* bit depth */
    ihdr[9] = 6;    /* RGBA */
    ihdr[10] = 0;   /* interlace */
    ihdr[11] = 0;
    ihdr[12] = 0;
    write_chunk(fp, "IHDR", ihdr, sizeof ihdr);

    unsigned char actl[8];
    put32(actl, 2);
    put32(actl + 4, 0);
    write_chunk(fp, "acTL", actl, sizeof actl);

    unsigned char fctl[26];
    memset(fctl, 0, sizeof fctl);
    put32(fctl, 0);                /* sequence number */
    put32(fctl + 4, (unsigned)w);
    put32(fctl + 8, (unsigned)h);
    put16(fctl + 20, 100);         /* delay_num */
    put16(fctl + 22, 1000);        /* delay_den */
    write_chunk(fp, "fcTL", fctl, sizeof fctl);

    unsigned char* raw = (unsigned char*)malloc((size_t)h * (w * 4 + 1));
    if (!raw) { fclose(fp); return false; }
    for (int y = 0; y < h; ++y) {
        unsigned char* row = raw + (size_t)y * (w * 4 + 1);
        row[0] = 0;
        for (int x = 0; x < w; ++x) {
            int r, g, b;
            fixture_apng_color(1, &r, &g, &b);
            row[1 + x * 4 + 0] = (unsigned char)r;
            row[1 + x * 4 + 1] = (unsigned char)g;
            row[1 + x * 4 + 2] = (unsigned char)b;
            row[1 + x * 4 + 3] = 255;
        }
    }
    size_t raw_len = (size_t)h * (w * 4 + 1);
    uLongf packed_len = compressBound((uLong)raw_len);
    unsigned char* packed = (unsigned char*)malloc(packed_len);
    if (!packed) { free(raw); fclose(fp); return false; }
    if (compress(packed, &packed_len, raw, (uLong)raw_len) != Z_OK) {
        free(raw); free(packed); fclose(fp); return false;
    }
    write_chunk(fp, "IDAT", packed, (size_t)packed_len);
    free(raw);
    free(packed);

    memset(fctl, 0, sizeof fctl);
    put32(fctl, 1);                /* sequence number */
    put32(fctl + 4, (unsigned)fw);
    put32(fctl + 8, (unsigned)fh);
    put32(fctl + 12, (unsigned)fx);
    put32(fctl + 16, (unsigned)fy);
    put16(fctl + 20, 100);
    put16(fctl + 22, 1000);
    fctl[24] = (unsigned char)dispose;
    fctl[25] = 0;                  /* blend_op */
    write_chunk(fp, "fcTL", fctl, sizeof fctl);

    write_chunk(fp, "IEND", NULL, 0);
    fclose(fp);
    return true;
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng4_png)
{
    /* Four full frames, forever: geometry, frame count and delays. */
    static const ApngFrameSpec four[] = {
        { 0, 0, 8, 8,  1, 255, 100, 0, 0, 0 },
        { 0, 0, 8, 8, 17, 255, 200, 0, 0, 0 },
        { 0, 0, 8, 8, 33, 255, 300, 0, 0, 0 },
        { 0, 0, 8, 8, 51, 255, 400, 0, 0, 0 },
    };
    fixture_write_apng("apng4.png", 8, 8, 0, four, 4, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_once_png)
{
    static const ApngFrameSpec once[] = {
        { 0, 0, 6, 6, 1, 255, 50, 0, 0, 0 },
        { 0, 0, 6, 6, 2, 255, 75, 0, 0, 0 },
    };
    fixture_write_apng("apng_once.png", 6, 6, 1, once, 2, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_loop3_png)
{
    static const ApngFrameSpec loop3[] = {
        { 0, 0, 6, 6, 3, 255, 40, 0, 0, 0 },
        { 0, 0, 6, 6, 4, 255, 40, 0, 0, 0 },
        { 0, 0, 6, 6, 5, 255, 40, 0, 0, 0 },
    };
    fixture_write_apng("apng_loop3.png", 6, 6, 3, loop3, 3, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_one_png)
{
    /* acTL with a single frame is still a still image. */
    static const ApngFrameSpec one[] = {
        { 0, 0, 6, 6, 6, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_one.png", 6, 6, 0, one, 1, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_partial_png)
{
    /* Frames that cover only part of the canvas. */
    static const ApngFrameSpec partial[] = {
        { 0, 0, 16, 12, 1, 255, 100, 0, 0, 0 },
        { 4, 2,  8,  8, 17, 255, 100, 0, 0, 0 },
        { 10, 6, 4,  4, 33, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_partial.png", 16, 12, 0, partial, 3, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_dispose1_png)
{
    /* Dispose 1: the frame's rectangle is cleared before the next frame. */
    static const ApngFrameSpec dispose1[] = {
        { 0, 0, 16, 12, 1,  255, 100, 0, 0, 0 },
        { 4, 2,  8,  8, 17, 255, 100, 1, 0, 0 },
        { 10, 6, 4,  4, 33, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_dispose1.png", 16, 12, 0, dispose1, 3, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_dispose2_png)
{
    /* Dispose 2: the canvas comes back as it was before the frame. */
    static const ApngFrameSpec dispose2[] = {
        { 0, 0, 16, 12, 1,  255, 100, 0, 0, 0 },
        { 4, 2,  8,  8, 17, 255, 100, 2, 0, 0 },
        { 0, 0,  4,  4, 33, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_dispose2.png", 16, 12, 0, dispose2, 3, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_blend_png)
{
    /* Blend 1 composites the frame's alpha onto the canvas. */
    static const ApngFrameSpec blend[] = {
        { 0, 0, 8, 8,  1, 200, 100, 0, 0, 0 },
        { 2, 2, 4, 4, 63, 128, 100, 0, 1, 0 },
    };
    fixture_write_apng("apng_blend.png", 8, 8, 0, blend, 2, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_hole_png)
{
    /* Blend 0 with an alpha-zero frame leaves a transparent hole. */
    static const ApngFrameSpec hole[] = {
        { 0, 0, 8, 8,  63, 255, 100, 0, 0, 0 },
        { 2, 2, 4, 4,  17, 0,   100, 0, 0, 0 },
    };
    fixture_write_apng("apng_hole.png", 8, 8, 0, hole, 2, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_interlaced_png)
{
    static const ApngFrameSpec interlaced[] = {
        { 0, 0, 8, 8,  1, 255, 120, 0, 0, 1 },
        { 0, 0, 8, 8, 17, 255, 120, 0, 0, 1 },
    };
    fixture_write_apng("apng_interlaced.png", 8, 8, 0, interlaced, 2, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_hidden_png)
{
    /* The leading IDAT carries no fcTL: it is the hidden background frame,
     * which is painted but never delivered. */
    static const ApngFrameSpec hidden[] = {
        { 0, 0, 8, 8,  1, 255, 0,   0, 0, 0 },
        { 0, 0, 8, 8, 17, 255, 200, 0, 0, 0 },
        { 2, 2, 4, 4, 41, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_hidden.png", 8, 8, 0, hidden, 3, true);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_still_dispose_png)
{
    /* One frame with an fcTL: dispose "previous" still touches the disposal
     * buffer even though there is no canvas to build up. */
    static const ApngFrameSpec still_dispose[] = {
        { 0, 0, 6, 6, 41, 255, 0, 2, 0, 0 }
    };
    fixture_write_apng("apng_still_dispose.png", 6, 6, 1, still_dispose, 1, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_cut_png)
{
    /* Frame data that ends before the frame does. */
    static const ApngFrameSpec four[] = {
        { 0, 0, 8, 8,  1, 255, 100, 0, 0, 0 },
        { 0, 0, 8, 8, 17, 255, 200, 0, 0, 0 },
        { 0, 0, 8, 8, 33, 255, 300, 0, 0, 0 },
        { 0, 0, 8, 8, 51, 255, 400, 0, 0, 0 },
    };
    fixture_write_apng_truncated("apng_cut.png", 8, 8, 0, four, 4, 40);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_bad_size_png)
{
    fixture_write_apng_bad_fcTL("apng_bad_size.png",    8, 8, 0, 8, 0, 0, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_bad_offset_png)
{
    fixture_write_apng_bad_fcTL("apng_bad_offset.png",  8, 8, 8, 8, 4, 0, 0);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_bad_dispose_png)
{
    fixture_write_apng_bad_fcTL("apng_bad_dispose.png", 8, 8, 8, 8, 0, 0, 5);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_apng_big_png)
{
    /* Two large frames: a cancellation lands in the middle of one. */
    static const ApngFrameSpec big[] = {
        { 0, 0, 256, 256, 1,  255, 100, 0, 0, 0 },
        { 0, 0, 256, 256, 17, 255, 100, 0, 0, 0 },
    };
    fixture_write_apng("apng_big.png", 256, 256, 0, big, 2, false);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_png_interlaced_png)
{
    /* An Adam7 still: no acTL at all. */
    fixture_write_png_interlaced("png_interlaced.png", 8, 8, 41);
}
