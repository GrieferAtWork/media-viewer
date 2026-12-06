#include "../definc.h"
//

#include "fixtures.h"
#include "test_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../util.h"

#define STB_IMAGE_IMPLEMENTATION
#include "../../external/stb/stb_image.h"

/* Declarations only: util.c carries the stb_image_write implementation. */
#include "../../external/stb/stb_image_write.h"

/* The seed-driven pixel function: writers and assertions both use it, so a
   fixture's expected pixels can be computed without reading the file. */
void fixture_expected_pixel(unsigned int seed, int x, int y,
                            int* r, int* g, int* b, int* a)
{
    unsigned int rr = (unsigned int)(x * 31 + y * 17 + seed)       & 0xFFu;
    unsigned int gg = (unsigned int)(x * 7  + y * 11 + seed * 3u) & 0xFFu;
    unsigned int bb = (unsigned int)(x * 13 + y * 5  + seed * 5u) & 0xFFu;

    /* Keep values away from pure black so "not all black" probes are meaningful. */
    if (rr < 16) rr = 16 + (rr * 3) % 64;
    if (gg < 16) gg = 16 + (gg * 5) % 64;
    if (bb < 16) bb = 16 + (bb * 7) % 64;

    if (r) *r = (int)rr;
    if (g) *g = (int)gg;
    if (b) *b = (int)bb;
    if (a) *a = 255;
}

void fixture_fill_rgba(int w, int h, unsigned char* rgba, unsigned int seed)
{
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int r, g, b, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &b, &a);
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4;
            rgba[i]     = (unsigned char)r;
            rgba[i + 1] = (unsigned char)g;
            rgba[i + 2] = (unsigned char)b;
            rgba[i + 3] = (unsigned char)a;
        }
    }
}

static void fill_rgb(int w, int h, unsigned char* rgb, unsigned int seed)
{
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int r, g, b, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &b, &a);
            size_t i = ((size_t)y * (size_t)w + (size_t)x) * 3;
            rgb[i] = (unsigned char)r; rgb[i + 1] = (unsigned char)g; rgb[i + 2] = (unsigned char)b;
        }
}

char* fixture_path(const char* name)
{
    return heap_join_path(selftest_media_dir(), name);
}

int fixture_write_png(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgba = (unsigned char*)malloc((size_t)w * h * 4);
    if (!rgba) return 0;
    fixture_fill_rgba(w, h, rgba, seed);

    char* path = fixture_path(name);
    int ok = write_png_rgba(path, w, h, rgba);
    free(path);
    free(rgba);
    return ok;
}

int fixture_write_bmp(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgb = (unsigned char*)malloc((size_t)w * h * 3);
    if (!rgb) return 0;
    fill_rgb(w, h, rgb, seed);

    char* path = fixture_path(name);
    int ok = write_bmp_rgb(path, w, h, rgb) != 0;
    free(path);
    free(rgb);
    return ok;
}

int fixture_write_jpg(const char* name, int w, int h, unsigned int seed, int quality)
{
    unsigned char* rgb = (unsigned char*)malloc((size_t)w * h * 3);
    if (!rgb) return 0;
    fill_rgb(w, h, rgb, seed);

    char* path = fixture_path(name);
    int ok = write_jpg_rgb(path, w, h, rgb, quality) != 0;
    free(path);
    free(rgb);
    return ok;
}

/* P6 binary PPM */
int fixture_write_ppm(const char* name, int w, int h, unsigned int seed)
{
    Buf b; buf_init(&b);
    char hdr[64];
    int n = _snprintf(hdr, sizeof(hdr), "P6\n%d %d\n255\n", w, h);
    buf_append(&b, hdr, (size_t)n);

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int r, g, bl, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &bl, &a);
            unsigned char px[3] = { (unsigned char)r, (unsigned char)g, (unsigned char)bl };
            buf_append(&b, px, 3);
        }

    char* path = fixture_path(name);
    int ok = heap_write_file(path, b.data, b.len);
    buf_free(&b);
    free(path);
    return ok;
}

/* P5 binary PGM */
int fixture_write_pgm(const char* name, int w, int h, unsigned int seed)
{
    Buf b; buf_init(&b);
    char hdr[64];
    int n = _snprintf(hdr, sizeof(hdr), "P5\n%d %d\n255\n", w, h);
    buf_append(&b, hdr, (size_t)n);

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int r, g, bl, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &bl, &a);
            unsigned char gray = (unsigned char)((r * 299 + g * 587 + bl * 114) / 1000);
            buf_append(&b, &gray, 1);
        }

    char* path = fixture_path(name);
    int ok = heap_write_file(path, b.data, b.len);
    buf_free(&b);
    free(path);
    return ok;
}

/* stb_image_write has a TGA writer (RLE-compressed, which stb_image can read
   back), so the fixture factory uses it rather than hand-rolling a header. */
int fixture_write_tga(const char* name, int w, int h, unsigned int seed)
{
    unsigned char* rgba = (unsigned char*)malloc((size_t)w * h * 4);
    if (!rgba) {
        util_set_error("fixture_write_tga: out of memory for %dx%d", w, h);
        return 0;
    }

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int r, g, b, a;
            fixture_expected_pixel(seed, x, y, &r, &g, &b, &a);
            unsigned char* px = rgba + ((size_t)y * w + x) * 4;
            px[0] = (unsigned char)r;
            px[1] = (unsigned char)g;
            px[2] = (unsigned char)b;
            px[3] = (unsigned char)a;
        }
    }

    char* path = fixture_path(name);
    int ok = stbi_write_tga(path, w, h, 4, rgba) != 0;
    if (!ok) util_set_error("stbi_write_tga failed for %s", path);
    free(path);
    free(rgba);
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
        util_set_error("could not decode %s: %s", path, stbi_failure_reason());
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
}
