#include "../definc.h"
//

#include "fixtures.h"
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
pixel_bgra fixture_expected_pixel(unsigned int seed, int x, int y)
{
    unsigned int rr = (unsigned int)(x * 31 + y * 17 + seed)      & 0xFFu;
    unsigned int gg = (unsigned int)(x * 7  + y * 11 + seed * 3u) & 0xFFu;
    unsigned int bb = (unsigned int)(x * 13 + y * 5  + seed * 5u) & 0xFFu;

    /* Keep values away from pure black so "not all black" probes are meaningful. */
    if (rr < 16) rr = 16 + (rr * 3) % 64;
    if (gg < 16) gg = 16 + (gg * 5) % 64;
    if (bb < 16) bb = 16 + (bb * 7) % 64;

    return pixel_bgra_of(bb, gg, rr, 255);
}

/* The gray a grayscale fixture stores for (x,y): the luminance of the seeded
   colour at that coordinate. */
unsigned int fixture_gray_at(unsigned int seed, int x, int y)
{
    pixel_bgra px = fixture_expected_pixel(seed, x, y);
    return (unsigned int)((pixel_bgra_getr(px) * 299 + pixel_bgra_getg(px) * 587 +
                          pixel_bgra_getb(px) * 114) / 1000);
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
            pixel_bgra want = fixture_expected_pixel(seed, bx, by);
            p[0] = pixel_bgra_getr(want); p[1] = pixel_bgra_getg(want); p[2] = pixel_bgra_getb(want);
            if (channels == 4) p[3] = pixel_bgra_geta(want);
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
                pixel_bgra want = fixture_expected_pixel(seed, x, y);
                unsigned char v = (unsigned char)(ch == 0 ? pixel_bgra_getr(want)
                                             : (ch == 1 ? pixel_bgra_getg(want)
                                                       : pixel_bgra_getb(want)));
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
                    pixel_bgra want = fixture_expected_pixel(preview_seed, x, y);
                    unsigned char v = (unsigned char)(ch == 0 ? pixel_bgra_getr(want)
                                                 : (ch == 1 ? pixel_bgra_getg(want)
                                                           : pixel_bgra_getb(want)));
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

/* The INIT_ONCE executor behind DEFINE_REQUIRE_FIXTURE: it runs the writer
   handed to it as parameter exactly once. */
BOOL fixture_once_exec(PINIT_ONCE once, PVOID parameter, PVOID* context)
{
    (void)once;
    (void)context;
    ((void (*)(void))parameter)();
    return TRUE;
}
