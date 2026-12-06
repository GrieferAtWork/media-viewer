#include "mini_image.h"

#include <stdlib.h>
#include <string.h>

void image_init(Image* im)
{
    if (!im) return;
    im->w = 0;
    im->h = 0;
    im->rgba = NULL;
}

void image_free(Image* im)
{
    if (!im) return;
    free(im->rgba);
    im->rgba = NULL;
    im->w = 0;
    im->h = 0;
}

bool image_has_pixels(const Image* im)
{
    return im && im->rgba && im->w > 0 && im->h > 0;
}

size_t image_byte_count(const Image* im)
{
    if (!im) return 0;
    return (size_t)im->w * (size_t)im->h * 4u;
}

bool image_set(Image* im, int w, int h, unsigned char* rgba)
{
    if (!im) { free(rgba); return false; }
    if (w <= 0 || h <= 0 || !rgba) {
        free(rgba);
        image_free(im);
        return false;
    }
    im->w = w;
    im->h = h;
    im->rgba = rgba;
    return true;
}

bool image_reuse(Image* im, int w, int h)
{
    if (!im || w <= 0 || h <= 0) { image_free(im); return false; }
    if (im->rgba && im->w == w && im->h == h) return true;

    image_free(im);
    size_t n = (size_t)w * (size_t)h * 4u;
    im->rgba = (unsigned char*)malloc(n);
    if (!im->rgba) return false;
    memset(im->rgba, 0, n);
    im->w = w;
    im->h = h;
    return true;
}

bool image_copy(Image* dst, const Image* src)
{
    if (!dst || !image_has_pixels(src)) { image_free(dst); return false; }
    if (!image_reuse(dst, src->w, src->h)) return false;
    memcpy(dst->rgba, src->rgba, image_byte_count(src));
    return true;
}

bool image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!image_has_pixels(im) || x < 0 || y < 0 || x >= im->w || y >= im->h) return false;
    const unsigned char* p = im->rgba + (size_t)((size_t)y * (size_t)im->w + (size_t)x) * 4u;
    if (r) *r = p[0];
    if (g) *g = p[1];
    if (b) *b = p[2];
    if (a) *a = p[3];
    return true;
}
