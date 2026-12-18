#include "../definc.h"
//

#include "fixtures.h"
#include "fixtures_gif.h"
#include "fixtures_apng.h"
#include "fixtures_svg.h"
#include "fixtures_ico.h"
#include "fixtures_ani.h"
#include "fixtures_video.h"
#include "fixtures_webp.h"
#include "fixtures_raw.h"
#include "fixtures_pcx.h"
#include "fixtures_tiff.h"
#include "fixtures_lerc.h"
#include "fixtures_jbig.h"
#include "fixtures_j2k.h"
#include "fixtures_jxl.h"
#include "fixtures_ff.h"
#include "fixtures_jxr.h"
#include "fixtures_avif.h"
#include "fixtures_wbmp.h"
#include "fixtures_rast.h"
#include "fixtures_sgi.h"
#include "test_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <setjmp.h>

#include "../util.h"

/* Declarations only: dec_stb.c carries the STB_IMAGE_IMPLEMENTATION and
   util.c carries the stb_image_write implementation. */
#include "../../external/stb/stb_image.h"
#include "../../external/stb/stb_image_write.h"

/* libpng is linked into the executable, and it is the only writer that can
   emit the PNG shapes the decoder tests need (grayscale, 16-bit, alpha). */
#include "../../external/libpng/include/png.h"

/* libjpeg is linked statically as well, so a fixture can be written in the
   component layouts stb's JPEG writer cannot produce: one channel and four. */
#include "../../external/libjpeg-turbo/include/jpeglib.h"

/* The seed-driven pixel function: writers and assertions both use it, so a
   fixture's expected pixels can be computed without reading the file. */
void fixture_expected_pixel(unsigned int seed, int x, int y,
                            int* r, int* g, int* b, int* a)
{
    unsigned int rr = (unsigned int)(x * 31 + y * 17 + seed)      & 0xFFu;
    unsigned int gg = (unsigned int)(x * 7  + y * 11 + seed * 3u) & 0xFFu;
    unsigned int bb = (unsigned int)(x * 13 + y * 5  + seed * 5u) & 0xFFu;

    /* Keep values away from pure black so "not all black" probes are meaningful. */
    if (rr < 16) rr = 16 + (rr * 3) % 64;
    if (gg < 16) gg = 16 + (gg * 5) % 64;
    if (bb < 16) bb = 16 + (bb * 7) % 64;

    *r = (int)rr; *g = (int)gg; *b = (int)bb; *a = 255;
}

/* The gray a grayscale fixture stores for (x,y): the luminance of the seeded
   colour at that coordinate. */
unsigned int fixture_gray_at(unsigned int seed, int x, int y)
{
    int r, g, b, a;
    fixture_expected_pixel(seed, x, y, &r, &g, &b, &a);
    return (unsigned int)((r * 299 + g * 587 + b * 114) / 1000);
}

/* Fills `px` with w*h pixels of `channels` bytes each: 1 = gray, 3 = RGB,
   4 = RGBA. `block` > 1 quantises the coordinate to its block cell, which is
   how the JPEG fixtures are built. */
static void fill_pixels(int w, int h, int channels, int block,
                        unsigned char* px, unsigned int seed)
{
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int bx = x / block, by = y / block;
            unsigned char* p = px + ((size_t)y * (size_t)w + (size_t)x) * (size_t)channels;
            if (channels == 1) {
                p[0] = (unsigned char)fixture_gray_at(seed, bx, by);
                continue;
            }
            int r, g, b, a;
            fixture_expected_pixel(seed, bx, by, &r, &g, &b, &a);
            p[0] = (unsigned char)r; p[1] = (unsigned char)g; p[2] = (unsigned char)b;
            if (channels == 4) p[3] = (unsigned char)a;
        }
}

char* fixture_path(const char* name)
{
    return heap_join_path(selftest_media_dir(), name);
}

bool fixture_write_png(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgba = heap_alloc((size_t)w * h * 4);
    if (!rgba) return false;
    fill_pixels(w, h, 4, 1, rgba, seed);

    char* path = fixture_path(name);
    bool ok = test_write_png_rgba(path, w, h, rgba);
    free(path);
    free(rgba);
    return ok;
}

bool fixture_write_bmp(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgb = heap_alloc((size_t)w * h * 3);
    if (!rgb) return false;
    fill_pixels(w, h, 3, 1, rgb, seed);

    char* path = fixture_path(name);
    bool ok = test_write_bmp_rgb(path, w, h, rgb) != 0;
    free(path);
    free(rgb);
    return ok;
}

bool fixture_write_jpg(const char* name, int w, int h, unsigned int seed, int quality)
{
    unsigned char* rgb = heap_alloc((size_t)w * h * 3);
    if (!rgb) return false;
    fill_pixels(w, h, 3, 1, rgb, seed);

    char* path = fixture_path(name);
    bool ok = test_write_jpg_rgb(path, w, h, rgb, quality) != 0;
    free(path);
    free(rgb);
    return ok;
}

/* P6 binary PPM */
bool fixture_write_ppm(const char* name, int w, int h, unsigned int seed)
{
    if (w <= 0 || h <= 0) return false;

    unsigned char* rgb = heap_alloc((size_t)w * h * 3);
    if (!rgb) return false;
    fill_pixels(w, h, 3, 1, rgb, seed);

    Buf b; buf_init(&b);
    char hdr[64];
    int n = _snprintf(hdr, sizeof(hdr), "P6\n%d %d\n255\n", w, h);
    buf_reserve(&b, (size_t)n + (size_t)w * h * 3);
    buf_append(&b, hdr, (size_t)n);
    buf_append(&b, rgb, (size_t)w * h * 3);

    char* path = fixture_path(name);
    bool ok = heap_write_file(path, b.data, b.len);
    buf_free(&b);
    free(path);
    free(rgb);
    return ok;
}

/* P5 binary PGM */
bool fixture_write_pgm(const char* name, int w, int h, unsigned int seed)
{
    Buf b; buf_init(&b);
    char hdr[64];
    int n = _snprintf(hdr, sizeof(hdr), "P5\n%d %d\n255\n", w, h);
    buf_append(&b, hdr, (size_t)n);

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            unsigned char gray = (unsigned char)fixture_gray_at(seed, x, y);
            buf_append(&b, &gray, 1);
        }

    char* path = fixture_path(name);
    bool ok = heap_write_file(path, b.data, b.len);
    buf_free(&b);
    free(path);
    return ok;
}

/* TGA fixtures use stb_image_write's RLE writer, which stb_image reads back. */
bool fixture_write_tga(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgba = heap_alloc((size_t)w * h * 4);
    if (!rgba) {
        util_set_error("fixture_write_tga: out of memory for %dx%d", w, h);
        return false;
    }

    fill_pixels(w, h, 4, 1, rgba, seed);

    char* path = fixture_path(name);
    bool ok = stbi_write_tga(path, w, h, 4, rgba) != 0;
    if (!ok) util_set_error("stbi_write_tga failed for %s", path_basename(path));
    free(path);
    free(rgba);
    return ok;
}

/* libpng write helper: `data` is w*h*channels*(bit_depth/8) bytes, row-major,
   top row first, in PNG's own big-endian sample order. */
static bool write_png_libpng(const char* path, int w, int h, int color_type,
                            int bit_depth, const unsigned char* data)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        util_set_error("libpng could not create a write struct for %s", path_basename(path));
        return false;
    }

    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, NULL);
        util_set_error("libpng could not create the PNG info struct for %s", path_basename(path));
        return false;
    }

    FILE* f = fopen(path, "wb");
    if (!f) {
        png_destroy_write_struct(&png, &info);
        util_set_error("could not write %s", path_basename(path));
        return false;
    }

    if (setjmp(png_jmpbuf(png))) {
        fclose(f);
        png_destroy_write_struct(&png, &info);
        util_set_error("libpng failed to write %s", path_basename(path));
        return false;
    }

    png_init_io(png, f);
    png_set_IHDR(png, info, (png_uint_32)w, (png_uint_32)h, bit_depth, color_type,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);

    /* png_write_png only re-emits IDAT that already exists in the info struct;
       a fresh image is written row by row after the header. */
    int channels = 1;
    if (color_type == PNG_COLOR_TYPE_GRAY_ALPHA) channels = 2;
    else if (color_type == PNG_COLOR_TYPE_RGB)   channels = 3;
    else if (color_type == PNG_COLOR_TYPE_RGBA)  channels = 4;

    size_t row_bytes = ((size_t)w * (size_t)channels * (size_t)bit_depth + 7) / 8;

    png_write_info(png, info);
    for (int y = 0; y < h; ++y)
        png_write_row(png, (png_bytep)(data + (size_t)y * row_bytes));
    png_write_end(png, NULL);

    fclose(f);
    png_destroy_write_struct(&png, &info);
    return true;
}

bool fixture_write_png_gray(const char* name, int w, int h, unsigned int seed)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* px = heap_alloc((size_t)w * h);
    if (!px) return false;
    fill_pixels(w, h, 1, 1, px, seed);

    char* path = fixture_path(name);
    bool ok = write_png_libpng(path, w, h, PNG_COLOR_TYPE_GRAY, 8, px);
    free(path);
    free(px);
    return ok;
}

/* RGBA with an alpha channel that varies per pixel: (x*5 + y*3 + seed*11) & 0xFF. */
unsigned int fixture_alpha_at(unsigned int seed, int x, int y)
{
    return (unsigned int)(x * 5 + y * 3 + seed * 11u) & 0xFFu;
}

bool fixture_write_png_alpha(const char* name, int w, int h, unsigned int seed)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* px = heap_alloc((size_t)w * h * 4);
    if (!px) return false;

    fill_pixels(w, h, 4, 1, px, seed);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            px[((size_t)y * w + x) * 4 + 3] = (unsigned char)fixture_alpha_at(seed, x, y);

    char* path = fixture_path(name);
    bool ok = test_write_png_rgba(path, w, h, px);
    free(path);
    free(px);
    return ok;
}

/* An RGBA image with alpha 0 everywhere: the media background is what shows
   through it, which is how the checkerboard is probed. The RGB samples are the
   seeded colours, so a decoder that premultiplies wrongly is visible. */
bool fixture_write_png_clear(const char* name, int w, int h)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* px = heap_alloc((size_t)w * h * 4);
    if (!px) return false;

    fill_pixels(w, h, 4, 1, px, 1);
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4) px[i] = 0;

    char* path = fixture_path(name);
    bool ok = test_write_png_rgba(path, w, h, px);
    free(path);
    free(px);
    return ok;
}

/* 16-bit samples are written in PNG's big-endian order; rounding
   (sample + 128) / 256 differs from the low byte. */
unsigned int fixture_png16_sample(unsigned int seed, int x, int y, int channel)
{
    unsigned int v = (unsigned int)(x * 31 + y * 17 + seed * (unsigned int)(channel + 1)) & 0xFFu;
    v %= 127u;
    return (v << 8) | 0xFFu;
}

bool fixture_write_png_16(const char* name, int w, int h, unsigned int seed)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* px = heap_alloc((size_t)w * h * 6);
    if (!px) return false;

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            unsigned char* p = px + ((size_t)y * w + x) * 6;
            for (int ch = 0; ch < 3; ++ch) {
                unsigned int s = fixture_png16_sample(seed, x, y, ch);
                p[ch * 2 + 0] = (unsigned char)(s >> 8);
                p[ch * 2 + 1] = (unsigned char)(s & 0xFFu);
            }
        }

    char* path = fixture_path(name);
    bool ok = write_png_libpng(path, w, h, PNG_COLOR_TYPE_RGB, 16, px);
    free(path);
    free(px);
    return ok;
}

/* Minimal uncompressed (compression 0) PSD: three 8-bit planes, R then G then B. */
static void put_be32(Buf* b, unsigned int v)
{
    unsigned char d[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16),
                           (unsigned char)(v >> 8),  (unsigned char)(v) };
    buf_append(b, d, 4);
}

static void put_be16(Buf* b, unsigned int v)
{
    unsigned char d[2] = { (unsigned char)(v >> 8), (unsigned char)(v) };
    buf_append(b, d, 2);
}

bool fixture_write_psd(const char* name, int w, int h, unsigned int seed,
                      unsigned int preview_seed)
{
    if (w <= 0 || h <= 0) return false;

    Buf b; buf_init(&b);

    buf_append(&b, "8BPS", 4);
    put_be16(&b, 1);            /* version 1 */
    buf_append(&b, "\0\0\0\0\0\0", 6);  /* reserved */
    put_be16(&b, 3);            /* channels: R, G, B */
    put_be32(&b, (unsigned int)h);
    put_be32(&b, (unsigned int)w);
    put_be16(&b, 8);            /* bit depth */
    put_be16(&b, 3);            /* RGB colour mode */
    put_be32(&b, 0);            /* colour-mode data */
    put_be32(&b, 0);            /* image resources */
    put_be32(&b, 0);            /* reserved data */
    put_be16(&b, 0);            /* uncompressed */

    for (int ch = 0; ch < 3; ++ch)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int r, g, bl, a;
                fixture_expected_pixel(seed, x, y, &r, &g, &bl, &a);
                unsigned char v = (unsigned char)(ch == 0 ? r : (ch == 1 ? g : bl));
                buf_append(&b, &v, 1);
            }

    if (preview_seed) {
        /* Photoshop's flattened preview: a length, a compression flag, then one
           plane per channel at the image's own dimensions. */
        long long pixels = (long long)w * h;
        put_be32(&b, (unsigned int)(2 + 3 * pixels));
        put_be16(&b, 0);
        for (int ch = 0; ch < 3; ++ch)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    int r, g, bl, a;
                    fixture_expected_pixel(preview_seed, x, y, &r, &g, &bl, &a);
                    unsigned char v = (unsigned char)(ch == 0 ? r : (ch == 1 ? g : bl));
                    buf_append(&b, &v, 1);
                }
    }

    char* path = fixture_path(name);
    bool ok = heap_write_file(path, b.data, b.len);
    buf_free(&b);
    if (!ok) util_set_error("could not write PSD fixture %s", path_basename(path));
    free(path);
    return ok;
}

bool fixture_write_jpg_blocks(const char* name, int w, int h, unsigned int seed, int quality)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* rgb = heap_alloc((size_t)w * h * 3);
    if (!rgb) return false;
    fill_pixels(w, h, 3, 8, rgb, seed);

    char* path = fixture_path(name);
    bool ok = test_write_jpg_rgb(path, w, h, rgb, quality) != 0;
    free(path);
    free(rgb);
    return ok;
}

/* --------------------------------------------------------------------------
   libjpeg's compressor: emits one- or four-channel JPEGs and can compress into
   memory, so a preview strip can be spliced into an APP1 marker. Samples come in
   the order the file stores them; with `out`, the bytes go there instead of to
   `path`.
   -------------------------------------------------------------------------- */

typedef struct FixJpegErr {
    struct jpeg_error_mgr pub;
    jmp_buf               jump;
} FixJpegErr;

static void fix_jpeg_fail(j_common_ptr cinfo)
{
    FixJpegErr* e = (FixJpegErr*)cinfo->err;
    char text[JMSG_LENGTH_MAX];
    cinfo->err->format_message(cinfo, text);
    util_set_error("libjpeg could not write the fixture: %s", text);
    longjmp(e->jump, 1);
}

static int fix_jpeg_silent(j_common_ptr cinfo, int msg_level)
{
    (void)cinfo;
    (void)msg_level;
    return 1;
}

static bool write_jpg_libjpeg(const char* path, int w, int h, int comps,
                             const unsigned char* samples, int quality, Buf* out)
{
    struct jpeg_compress_struct cinfo;
    FixJpegErr err;
    FILE* f = NULL;
    unsigned char* mem = NULL;
    unsigned long mem_len = 0;

    cinfo.err = jpeg_std_error(&err.pub);
    err.pub.error_exit   = fix_jpeg_fail;
    err.pub.emit_message = fix_jpeg_silent;

    /* The guard is armed before the first library call, so a failure inside
       the compressor lands here with the compressor and the handle closed. */
    if (setjmp(err.jump)) {
        jpeg_destroy_compress(&cinfo);
        if (f) fclose(f);
        return false;
    }
    jpeg_create_compress(&cinfo);

    if (out) {
        jpeg_mem_dest(&cinfo, &mem, &mem_len);
    } else {
        f = fopen(path, "wb");
        if (!f) {
            util_set_error("could not open %s for writing", path_basename(path));
            jpeg_destroy_compress(&cinfo);
            return false;
        }
        jpeg_stdio_dest(&cinfo, f);
    }

    cinfo.image_width      = (JDIMENSION)w;
    cinfo.image_height     = (JDIMENSION)h;
    cinfo.input_components = comps;
    cinfo.in_color_space   = (comps == 1) ? JCS_GRAYSCALE
                             : (comps == 4) ? JCS_CMYK : JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);

    /* A CMYK file announces its ink convention with an Adobe APP14 marker. */
    cinfo.write_Adobe_marker = (comps == 4) ? TRUE : FALSE;

    /* Sampling every component at every sample keeps each 8x8 block
       independent, so the fixture's flat blocks survive the round trip. */
    if (comps == 3)
        for (int comp = 0; comp < cinfo.num_components; ++comp) {
            cinfo.comp_info[comp].h_samp_factor = 1;
            cinfo.comp_info[comp].v_samp_factor = 1;
        }

    jpeg_start_compress(&cinfo, TRUE);
    for (int y = 0; y < h; ++y) {
        JSAMPROW row = (JSAMPROW)(samples + (size_t)y * (size_t)w * (size_t)comps);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    if (f) fclose(f);

    if (out) {
        if (!mem) return false;
        buf_append(out, mem, (size_t)mem_len);
        free(mem);
    }
    return true;
}

bool fixture_write_jpg_gray_blocks(const char* name, int w, int h,
                                  unsigned int seed, int quality)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* gray = heap_alloc((size_t)w * (size_t)h);
    if (!gray) return false;
    fill_pixels(w, h, 1, 8, gray, seed);

    char* path = fixture_path(name);
    bool ok = write_jpg_libjpeg(path, w, h, 1, gray, quality, NULL);
    free(path);
    free(gray);
    return ok;
}

/* Samples for the CMYK fixture's 8x8 block at (bx,by). Adobe stores ink inverted
   (0 = full coverage), so a sample is the ink-free part of its primary and the
   key sample never reaches 255. */
void fixture_cmyk_block(unsigned int seed, int bx, int by, unsigned char s[4])
{
    unsigned int v = ((unsigned int)bx * 61u + (unsigned int)by * 37u + seed) & 0xFFu;
    s[0] = (unsigned char)(255u - v);
    s[1] = (unsigned char)((v * 3u) & 0xFFu);
    s[2] = (unsigned char)((v * 5u) & 0xFFu);
    s[3] = (unsigned char)(128u + (v & 0x7Fu));
}

/* The RGB those samples produce: each primary is its ink-free value scaled by
   the key sample. */
void fixture_cmyk_pixel(unsigned int seed, int x, int y,
                        int* r, int* g, int* b)
{
    unsigned char s[4];
    fixture_cmyk_block(seed, x / 8, y / 8, s);
    *r = (int)(((unsigned int)s[0] * (unsigned int)s[3]) / 255u);
    *g = (int)(((unsigned int)s[1] * (unsigned int)s[3]) / 255u);
    *b = (int)(((unsigned int)s[2] * (unsigned int)s[3]) / 255u);
}

bool fixture_write_jpg_cmyk_blocks(const char* name, int w, int h,
                                  unsigned int seed, int quality)
{
    if (w <= 0 || h <= 0) return false;
    unsigned char* cmyk = heap_alloc((size_t)w * (size_t)h * 4);
    if (!cmyk) return false;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            unsigned char* p = cmyk + ((size_t)y * (size_t)w + (size_t)x) * 4;
            fixture_cmyk_block(seed, x / 8, y / 8, p);
        }
    }

    char* path = fixture_path(name);
    bool ok = write_jpg_libjpeg(path, w, h, 4, cmyk, quality, NULL);
    free(path);
    free(cmyk);
    return ok;
}

/* ---------------------------------------------------------------- an embedded preview

   The thumbnail and main picture are assembled into one file: SOI, an APP1
   marker holding a TIFF whose IFD points at the thumbnail strip, then the main
   JPEG. */

static void put_le16(Buf* b, unsigned int v)
{
    unsigned char d[2] = { (unsigned char)(v & 0xff), (unsigned char)((v >> 8) & 0xff) };
    buf_append(b, d, 2);
}

static void put_le32(Buf* b, unsigned int v)
{
    unsigned char d[4] = { (unsigned char)(v & 0xff), (unsigned char)((v >> 8) & 0xff),
                           (unsigned char)((v >> 16) & 0xff), (unsigned char)((v >> 24) & 0xff) };
    buf_append(b, d, 4);
}

static void put_ifd_entry(Buf* b, unsigned int tag, unsigned int value)
{
    put_le16(b, tag);
    put_le16(b, 4);        /* LONG */
    put_le32(b, 1);        /* one value */
    put_le32(b, value);
}

bool fixture_write_jpg_preview(const char* name, int w, int h, unsigned int seed,
                              int quality, int tw, int th, unsigned int tseed)
{
    if (w <= 0 || h <= 0 || tw <= 0 || th <= 0) return false;

    unsigned char* rgb_main  = heap_alloc((size_t)w * (size_t)h * 3);
    unsigned char* rgb_thumb = heap_alloc((size_t)tw * (size_t)th * 3);
    if (!rgb_main || !rgb_thumb) { free(rgb_main); free(rgb_thumb); return false; }

    fill_pixels(w, h, 3, 8, rgb_main,  seed);
    fill_pixels(tw, th, 3, 8, rgb_thumb, tseed);

    Buf main;  buf_init(&main);
    Buf thumb; buf_init(&thumb);
    Buf out;   buf_init(&out);

    bool ok = false;
    if (write_jpg_libjpeg(NULL, w, h, 3, rgb_main,  quality, &main) &&
        write_jpg_libjpeg(NULL, tw, th, 3, rgb_thumb, 100,   &thumb) && main.len > 2) {
        /* A marker's length word counts itself, so the payload is the value minus
           two. The IFD body is 2 + 5*12 bytes plus the 4-byte "next IFD" field,
           putting the strip at TIFF offset 74 - the StripOffsets value. */
        buf_append(&out, main.data, 2);          /* SOI */
        buf_append(&out, "\377\341", 2);        /* APP1 */
        put_be16(&out, (unsigned int)(2 + 6 + 8 + 2 + 5 * 12 + 4 + thumb.len));
        buf_append(&out, "Exif\0\0", 6);
        buf_append(&out, "II", 2);              /* little-endian TIFF */
        put_le16(&out, 42);
        put_le32(&out, 8);                      /* IFD0 right after the header */
        put_le16(&out, 5);
        put_ifd_entry(&out, 0x0100, (unsigned int)tw);
        put_ifd_entry(&out, 0x0101, (unsigned int)th);
        put_ifd_entry(&out, 0x0103, 6);         /* JPEG compression */
        put_ifd_entry(&out, 0x0111, 74);        /* strip offset */
        put_ifd_entry(&out, 0x0117, (unsigned int)thumb.len);
        put_le32(&out, 0);                      /* no second IFD */
        buf_append(&out, thumb.data, thumb.len);
        buf_append(&out, main.data + 2, main.len - 2);
    }

    if (out.len) {
        char* path = fixture_path(name);
        ok = heap_write_file(path, out.data, out.len);
        if (!ok) util_set_error("could not write the preview fixture %s", path_basename(path));
        free(path);
    }

    free(rgb_main);
    free(rgb_thumb);
    buf_free(&main);
    buf_free(&thumb);
    buf_free(&out);
    return ok;
}

/* Exact bytes - the media-type tests need files whose contents are known
   verbatim: truncated headers, a PNG under a .txt name, tiny text files. */
bool fixture_write_raw(const char* name, const void* data, size_t len)
{
    char* path = fixture_path(name);
    bool ok = heap_write_file(path, data, len);
    if (!ok) util_set_error("fixture_write_raw failed for %s: %s", path_basename(path), util_last_error());
    free(path);
    return ok;
}

/* Same bytes, but the write shares read access: the fixture can be replaced
   while a decoder still has the file open. */
bool fixture_replace_open(const char* name, const void* data, size_t len)
{
    char* path = fixture_path(name);
    wchar_t* wide = wide_from_utf8(path);
    HANDLE h = wide ? CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : NULL;
    free(wide);

    if (!h) {
        char* why = win_error_text(GetLastError());
        util_set_error("fixture_replace_open failed for %s (error %s)",
                       path_basename(path), why);
        free(why);
        free(path);
        return false;
    }

    bool ok = true;
    const unsigned char* p = (const unsigned char*)data;
    size_t remaining = len;
    while (remaining > 0) {
        DWORD chunk = remaining > 65536 ? 65536 : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, NULL) || written != chunk) {
            ok = 0;
            break;
        }
        p += chunk;
        remaining -= chunk;
    }
    gle_warnif(!CloseHandle(h));
    if (!ok) util_set_error("fixture_replace_open wrote too little to %s", path_basename(path));
    free(path);
    return ok;
}

bool fixture_write_txt(const char* name, const char* utf8_text)
{
    return fixture_write_raw(name, utf8_text, strlen(utf8_text));
}

/* Text written in a chosen encoding, so the pane's decoding is asserted
   against bytes the test knows exactly. `count` is the number of code units,
   which lets the text contain NULs. */
bool fixture_write_txt_utf16(const char* name, const wchar_t* wide, size_t count,
                             bool big_endian)
{
    unsigned char* out = (unsigned char*)heap_alloc(count * 2);
    if (!out) return false;

    size_t p = 0;
    for (size_t i = 0; i < count; ++i) {
        unsigned short u = (unsigned short)wide[i];
        if (big_endian) { out[p++] = (unsigned char)(u >> 8); out[p++] = (unsigned char)u; }
        else            { out[p++] = (unsigned char)u;        out[p++] = (unsigned char)(u >> 8); }
    }

    bool ok = fixture_write_raw(name, out, p);
    free(out);
    return ok;
}

bool fixture_write_txt_utf32(const char* name, const wchar_t* wide, size_t count,
                             bool big_endian)
{
    unsigned char* out = (unsigned char*)heap_alloc(count * 4);
    if (!out) return false;

    size_t p = 0;
    for (size_t i = 0; i < count; ++i) {
        unsigned int cp = (unsigned int)wide[i];
        if (cp >= 0xD800u && cp <= 0xDFFFu && i + 1 < count) {   /* a surrogate pair */
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (unsigned)(wide[i + 1] - 0xDC00u);
            ++i;
        }
        if (big_endian) {
            out[p++] = (unsigned char)(cp >> 24);
            out[p++] = (unsigned char)(cp >> 16);
            out[p++] = (unsigned char)(cp >> 8);
            out[p++] = (unsigned char)cp;
        } else {
            out[p++] = (unsigned char)cp;
            out[p++] = (unsigned char)(cp >> 8);
            out[p++] = (unsigned char)(cp >> 16);
            out[p++] = (unsigned char)(cp >> 24);
        }
    }

    bool ok = fixture_write_raw(name, out, p);
    free(out);
    return ok;
}

bool fixture_write_txt_cp1252(const char* name, const wchar_t* wide, size_t count)
{
    int n = WideCharToMultiByte(1252, 0, wide, (int)count, NULL, 0, NULL, NULL);
    if (n <= 0) return false;

    char* out = heap_alloc((size_t)n);
    if (!out) return false;
    bool ok = WideCharToMultiByte(1252, 0, wide, (int)count, out, n, NULL, NULL) > 0;
    if (ok) ok = fixture_write_raw(name, out, (size_t)n);
    free(out);
    return ok;
}

bool fixture_write_svg(const char* name, int w, int h)
{
    if (w <= 0 || h <= 0) return false;
    char* body = heap_format("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                             "width=\"%d\" height=\"%d\">"
                             "<rect width=\"100%%\" height=\"100%%\" fill=\"#123456\"/>"
                             "</svg>\n", w, h);
    if (!body) return false;
    bool ok = fixture_write_raw(name, body, strlen(body));
    free(body);
    return ok;
}

unsigned char* fixture_decode_rgba(const char* path, int* w, int* h)
{
    size_t len = 0;
    char* data = heap_read_file(path, &len);
    if (!data) return NULL;

    int channels = 0;
    unsigned char* rgba = stbi_load_from_memory((const stbi_uc*)data, (int)len,
                                               w, h, &channels, 4);
    free(data);

    if (!rgba) {
        util_set_error("could not decode %s: %s", path_basename(path), stbi_failure_reason());
        return NULL;
    }
    return rgba;
}

void fixtures_prepare(void)
{
    fixture_write_png("seed8.png",  8, 8, 1);
    fixture_write_bmp("seed8.bmp",  8, 8, 1);
    fixture_write_jpg("seed8.jpg",  8, 8, 1, 90);
    fixture_write_ppm("seed8.ppm",  8, 8, 1);
    fixture_write_pgm("seed8.pgm",  8, 8, 1);
    fixture_write_tga("seed8.tga",  8, 8, 1);
    fixture_write_png("seed64.png", 64, 64, 7);

    /* Phase 4 decoder fixtures: one per still format, in the shape each
       decoder has to handle (flat JPEG blocks, grayscale, alpha, 16-bit). */
    /* Quality 100 gives unit quantization tables and no chroma subsampling, so
       a flat 8x8 block survives the DCT and the YCbCr round trip exactly. */
    fixture_write_jpg_blocks("blocks32.jpg", 32, 32, 2, 100);
    /* Component counts stb's JPEG writer cannot produce: one channel and four.
       Flat 8x8 blocks at quality 100 keep the loss small: each sample comes
       back within one unit. */
    fixture_write_jpg_gray_blocks("gray_blocks32.jpg", 32, 32, 2, 100);
    fixture_write_jpg_cmyk_blocks("cmyk_blocks32.jpg", 32, 32, 2, 100);
    /* Decoded, handed over, then replaced by a truncated copy of itself inside
       the test that uses it: the re-decode reads a file whose scan is cut off. */
    fixture_write_jpg_blocks("handover.jpg", 32, 32, 2, 100);
    /* A JPEG large enough that a decode spans several row blocks and several
       buffer refills: cancellation has something to stop in the middle of. */
    fixture_write_jpg("seed256.jpg", 256, 256, 9, 80);
    fixture_write_png_gray("gray8.png",  8, 8, 1);
    fixture_write_png_alpha("alpha8.png", 8, 8, 4);
    fixture_write_png_16("sample16.png", 8, 8, 5);
    fixture_write_psd("sample.psd", 12, 9, 6, 0);
    fixture_write_png("dot.png", 1, 1, 3);

    /* Phase 5 fixtures: a picture that carries a preview of itself, a PSD with
       a flattened preview plane, and a small PNG whose decode cannot reach the
       ten milliseconds the overlay needs. */
    fixture_write_jpg_preview("exif_preview_4x.jpg", 800, 800, 3, 100, 200, 200, 6);
    /* The preview is exactly a quarter the side of the picture, so its pixels can
       be read off the screen one by one at 25% zoom. */
    fixture_write_jpg_preview("exif_preview.jpg", 1200, 900, 4, 100, 32, 32, 9);
    fixture_write_psd("preview.psd", 1200, 900, 7, 12);
    fixture_write_png("seed16.png", 16, 16, 11);

    /* Phase 6 fixtures: a media whose Fit/Fill zoom in a square window is a
       whole number, and a fully transparent one through which only the media
       background is visible. */
    fixture_write_ppm("media100x50.ppm", 100, 50, 13);
    fixture_write_ppm("media1200x600.ppm", 1200, 600, 9);
    fixture_write_png_clear("clear8.png", 8, 8);

    /* A PPM whose header is complete and whose pixel data is absent: the
       geometry is readable, the decode is not. */
    fixture_write_raw("header_only.ppm", "P6\n8 8\n255\n", 10);

    /* A PNG cut in the middle of its image data: libpng's own message is what
       the error view must show. */
    {
        char* p = fixture_path("seed64.png");
        size_t len = 0;
        char* data = heap_read_file(p, &len);
        if (data && len > 40) fixture_write_raw("truncated.png", data, 40);
        free(data);
        free(p);
    }

    /* A JPEG with a complete header and a scan cut short after its first
       markers: the geometry reads, the pixel data does not. */
    {
        char* p = fixture_path("blocks32.jpg");
        size_t len = 0;
        char* data = heap_read_file(p, &len);
        size_t sos = 0;
        if (data) {
            for (size_t i = 0; i + 1 < len; ++i) {
                if ((unsigned char)data[i] == 0xFF &&
                    (unsigned char)data[i + 1] == 0xDA) { sos = i; break; }
            }
            if (sos && sos + 20 < len) fixture_write_raw("truncated.jpg", data, sos + 20);
            if (len > 60) fixture_write_raw("header_only.jpg", data, 60);
        }
        free(data);
        free(p);
    }

    /* Phase 3 fixtures: contents known verbatim, so the media-type probe can
       be asserted against them without any decoding. */
    fixture_write_svg("square.svg", 12, 9);
    fixture_write_txt("notes.txt",  "line one\nline two\r\nline three\n");

    /* Text-pane fixtures: the same three lines in every encoding the pane
       reads, and one CP1252 file whose é and curly quotes are not UTF-8. */
    fixture_write_txt("text_lf.txt",    "one\ntwo\nthree\n");
    fixture_write_txt("text_crlf.txt",  "one\r\ntwo\r\nthree\r\n");
    fixture_write_txt("text_cr.txt",    "one\rtwo\rthree\r");
    fixture_write_txt_utf16("text_utf16le.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), false);
    fixture_write_txt_utf16("text_utf16be.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), true);
    fixture_write_txt_utf32("text_utf32le.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), false);
    fixture_write_txt_utf32("text_utf32be.txt", L"one\ntwo\nthree\n", wcslen(L"one\ntwo\nthree\n"), true);
    fixture_write_txt_cp1252("text_cp1252.txt", L"caf\u00e9 \u201ctwo\u201d \u20ac\u2019\n",
                             wcslen(L"caf\u00e9 \u201ctwo\u201d \u20ac\u2019\n"));
    fixture_write_raw("text_utf8bom.txt", "\xEF\xBB\xBFone\ntwo\nthree\n", 17);

    /* NUL bytes belong to the text: the document is its length, not a
       terminator. */
    fixture_write_txt_utf16("text_utf16le_nul.txt", L"a\0b\n", 4, false);
    fixture_write_raw("text_utf8_nul.txt", "a\0b\n", 4);

    /* Valid UTF-8 beside a byte that is not: the whole file is read as CP1252. */
    fixture_write_raw("mixed_utf8.txt", "caf\xC3\xA9 \xE9\xFF\n", 9);

    /* Split-screen fixtures: a media file and the .txt of the same name. */
    fixture_write_png("pair.png", 120, 90, 31);
    fixture_write_txt("pair.txt", "the first line\nthe second line\n");
    fixture_write_png("PairCaps.PNG", 60, 40, 32);
    fixture_write_txt("paircaps.txt", "names match whatever the case\n");
    fixture_write_png("lonely.png", 24, 20, 33);
    fixture_write_txt("other.txt", "a different name\n");

    /* A video with its description beside it. */
    fixture_write_txt("video_av.txt", "the moving picture's description\n");

    /* A description the pattern matches by extension: a Markdown file. */
    fixture_write_png("mdpair.png", 40, 30, 36);
    fixture_write_txt("mdpair.md", "# heading\nbody\n");

    /* Shapes bigger than the media area, for the auto-positioned separator:
       3:4 and 4:1. */
    fixture_write_png("tallpair.png", 900, 1200, 37);
    fixture_write_txt("tallpair.txt", "a tall media and its description\n");
    fixture_write_png("widepair.png", 1200, 300, 38);
    fixture_write_txt("widepair.txt", "a wide media and its description\n");

    /* A media decode the self-test can hold in flight, with its description
        beside it: the pair is split while the media is still being read. */
    fixture_write_txt("media1200x600.txt", "the description beside the picture\n");

    /* A line long enough to wrap and a document long enough to scroll. */
    {
        char line[700];
        int n = 0;
        for (int i = 0; i < 100; ++i) n += sprintf(line + n, "word%d ", i);
        line[n] = '\n';
        line[n + 1] = 0;
        fixture_write_png("wrappair.png", 48, 32, 34);
        fixture_write_txt("wrappair.txt", line);
    }
    {
        static char many[4096];
        int n = 0;
        for (int i = 1; i <= 200; ++i) n += sprintf(many + n, "line %d\n", i);
        fixture_write_png("scrollpair.png", 60, 40, 35);
        fixture_write_txt("scrollpair.txt", many);
    }

    static const unsigned char png_head[16] = {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R'
    };
    static const unsigned char gif_head[13] = {
        'G', 'I', 'F', '8', '9', 'a', 0x04, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00
    };
    static const unsigned char avi_head[16] = {
        'R', 'I', 'F', 'F', 0x20, 0x00, 0x00, 0x00, 'A', 'V', 'I', ' ',
        0x00, 0x00, 0x00, 0x00
    };
    static const unsigned char mp4_head[16] = {
        0x00, 0x00, 0x00, 0x10, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm',
        0x00, 0x00, 0x00, 0x01
    };
    /* A real EBML header: tag 1A 45 DF A3, its 4-byte size, the DocType tag
       42 82 and its 8-byte "matroska" value. */
    static const unsigned char mkv_head[16] = {
        0x1A, 0x45, 0xDF, 0xA3, 0x84, 0x42, 0x82, 0x84,
        'm',  'a',  't',  'r',  'o',  's',  'k',  'a'
    };
    static const unsigned char flv_head[16] = {
        'F', 'L', 'V', 0x01, 0x00, 0x00, 0x00, 0x40,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };

    fixture_write_raw("png_named_as_txt.txt", png_head, sizeof(png_head));
    fixture_write_raw("clip.mp4",  mp4_head, sizeof(mp4_head));
    fixture_write_raw("clip.mkv",  mkv_head, sizeof(mkv_head));
    fixture_write_raw("clip.avi",  avi_head, sizeof(avi_head));
    fixture_write_raw("clip.flv",  flv_head, sizeof(flv_head));

    /* No recognizable container bytes at all: only the extension identifies it,
       which exercises the fallback path on a real file. */
    static const unsigned char mov_stub[4] = { 0x00, 0x00, 0x00, 0x01 };
    fixture_write_raw("extension_only.mov", mov_stub, sizeof(mov_stub));

    /* Deliberately broken or truncated files. */
    fixture_write_raw("empty.png",  NULL, 0);
    fixture_write_raw("truncated_bmp.bmp", "BMx", 3);
    fixture_write_raw("truncated_gif.gif", gif_head, 6);
    fixture_write_raw("one_byte.ppm", "P", 1);

    /* Deterministic "random" bytes: a high-byte/low-byte pattern with NULs on
       both parities, so no rule - not even the text heuristic - matches it. */
    {
        unsigned char rnd[64];
        unsigned int s = 0x9E3779B9u;
        for (int i = 0; i < 64; ++i) {
            s = s * 1103515245u + 12345u;
            rnd[i] = (unsigned char)((s >> 16) & 0xFFu);
            if ((i % 7) == 0) rnd[i] = 0x00;
            if (rnd[i] == 0x01 || rnd[i] == 0x07) rnd[i] = 0x01; /* control byte */
        }
        fixture_write_raw("mystery.dat", rnd, sizeof(rnd));
    }

    /* GIF fixtures for the gif decoder (fixtures_gif.c). */
    fixtures_prepare_gif();

    /* APNG fixtures for the animated PNG decoder (fixtures_apng.c). */
    fixtures_prepare_apng();

    /* SVG fixtures for the nanosvg handler (fixtures_svg.c). */
    fixtures_prepare_svg();

    /* Icon fixtures for the .ico handler (fixtures_ico.c). */
    fixtures_prepare_ico();

    /* Animated cursor fixtures for the .ani handler (fixtures_ani.c). */
    fixtures_prepare_ani();

    /* Video fixtures written by ffmpeg.exe (fixtures_video.c). */
    fixtures_prepare_video();

    /* WebP fixtures for the libwebp decoder (fixtures_webp.c). */
    fixtures_prepare_webp();

    /* Camera raw fixtures for the LibRaw decoder (fixtures_raw.c): a banded
       raw plane with a bitmap preview, one without a preview, and one whose
       raw strip is cut short. */
    fixture_write_dng("raw_bands.dng", 64, 48, 4, 16, 12, 301);
    fixture_write_dng("raw_plain.dng", 32, 24, 2, 0, 0, 0);
    fixture_write_dng_short("raw_short.dng", 32, 32, 2);

    /* PCX fixtures for the PCX decoder (fixtures_pcx.c). */
    fixtures_prepare_pcx();

    /* TIFF fixtures for the libtiff decoder (fixtures_tiff.c). */
    fixtures_prepare_tiff();

    /* JBIG fixtures for the libjbig decoder (fixtures_jbig.c). */
    fixtures_prepare_jbig();

    /* Lerc fixtures for the liblerc decoder (fixtures_lerc.c). */
    fixtures_prepare_lerc();

    /* JPEG 2000 fixtures for the libopenjpeg decoder (fixtures_j2k.c): the
       reversible DWT keeps the seeded pixels exact. */
    fixtures_prepare_j2k();

    /* JPEG XL fixtures for the libjxl decoder (fixtures_jxl.c): they are
       encoded losslessly, so the seeded pixels are exact. */
    fixtures_prepare_jxl();

    /* Farbfeld fixtures for the farbfeld reader (fixtures_ff.c): the pixel
       samples are written by hand. */
    fixtures_prepare_ff();

    /* JPEG XR fixtures for the libjxr reader (fixtures_jxr.c): they are encoded
       by the vendored libjxr encoder with all subbands kept. */
    fixtures_prepare_jxr();

    /* AVIF fixtures for the libavif reader (fixtures_avif.c): ffmpeg.exe encodes
       them with libaom-av1 at crf 0, so a decoded block sample is within
       AVIF_TOLERANCE of the value the fixture declares. */
    fixtures_prepare_avif();

    /* WBMP fixtures for the wbmp reader (fixtures_wbmp.c): the bitmap bits are
       written by hand. */
    fixtures_prepare_wbmp();

    /* Sun Raster fixtures for the sun raster reader (fixtures_rast.c): header,
       map and pixels are written by hand. */
    fixtures_prepare_rast();

    /* SGI fixtures for the sgi reader (fixtures_sgi.c): the header, the planes
       and the run-length blocks are written by hand. */
    fixtures_prepare_sgi();
}
