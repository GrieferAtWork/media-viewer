#include "definc.h"
//

#include "image.h"

#include <stdlib.h>
#include <string.h>

#include "util.h"

/* --------------------------------------------------------------------------
   A decoded still image is one heap buffer of RGBA pixels, sized from the media.
   The counters track the pixel buffers an Image owns.
   -------------------------------------------------------------------------- */

static volatile long long g_live_buffers = 0;
static volatile size_t    g_live_bytes   = 0;

static void account_hold(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    InterlockedIncrement64(&g_live_buffers);
    InterlockedAdd64((LONGLONG*)&g_live_bytes, (LONGLONG)((size_t)w * (size_t)h * 4));
}

static void account_release(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    InterlockedDecrement64(&g_live_buffers);
    InterlockedAdd64((LONGLONG*)&g_live_bytes, -(LONGLONG)((size_t)w * (size_t)h * 4));
}

void image_init(Image* im)
{
    if (!im) return;
    im->w = im->h = 0;
    im->rgba = NULL;
}

void image_free(Image* im)
{
    if (!im) return;
    if (im->rgba) {
        account_release(im->w, im->h);
        free(im->rgba);
    }
    im->rgba = NULL;
    im->w = im->h = 0;
}

long long image_live_buffers(void) { return g_live_buffers; }
size_t    image_live_bytes(void)   { return g_live_bytes; }

bool image_is_valid(const Image* im)
{
    return im && im->w > 0 && im->h > 0 && im->rgba != NULL;
}

size_t image_byte_count(const Image* im)
{
    if (!im || im->w <= 0 || im->h <= 0) return 0;
    return (size_t)im->w * (size_t)im->h * 4;
}

bool image_set(Image* im, int w, int h, unsigned char* rgba)
{
    if (!im) { free(rgba); return false; }

    if (w <= 0 || h <= 0 || !rgba) {
        free(rgba);
        image_free(im);
        util_set_error("decoder produced an image of %dx%d", w, h);
        return false;
    }

    image_free(im);
    im->w = w;
    im->h = h;
    im->rgba = rgba;
    account_hold(w, h);
    return true;
}

bool image_alloc(Image* im, int w, int h)
{
    if (!im || w <= 0 || h <= 0) return false;

    unsigned char* px = (unsigned char*)heap_alloc_zero((size_t)w * (size_t)h * 4);
    if (!px) {
        util_set_error("out of memory for a %dx%d image", w, h);
        return false;
    }
    return image_set(im, w, h, px);
}

bool image_reuse(Image* im, int w, int h)
{
    if (!im) return false;
    if (image_is_valid(im) && im->w == w && im->h == h) return true;   /* same size: keep the buffer */
    return image_alloc(im, w, h);
}

bool image_copy(Image* dst, const Image* src)
{
    if (!dst) return false;
    if (!image_is_valid(src)) {
        image_free(dst);
        return false;
    }
    if (!image_reuse(dst, src->w, src->h)) return false;
    memcpy(dst->rgba, src->rgba, image_byte_count(src));
    return true;
}

bool image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!image_is_valid(im) || x < 0 || y < 0 || x >= im->w || y >= im->h) return false;

    size_t i = ((size_t)y * (size_t)im->w + (size_t)x) * 4;
    if (r) *r = im->rgba[i + 0];
    if (g) *g = im->rgba[i + 1];
    if (b) *b = im->rgba[i + 2];
    if (a) *a = im->rgba[i + 3];
    return true;
}
