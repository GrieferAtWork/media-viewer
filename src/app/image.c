#include "definc.h"
//

#include "image.h"

#include <stdarg.h>
#include <string.h>
#include "util.h"

/* --------------------------------------------------------------------------
   A decoded still image is one heap buffer of RGBA pixels. Size comes from the
   media, never from a constant: an 8000x2000 file allocates exactly what it
   needs and nothing else.
   -------------------------------------------------------------------------- */

void image_init(Image* im)
{
    if (!im) return;
    im->w = im->h = im->channels = 0;
    im->rgba = NULL;
    im->source_error = NULL;
}

void image_free(Image* im)
{
    if (!im) return;
    free(im->rgba);
    im->rgba = NULL;
    im->w = im->h = im->channels = 0;
    error_clear(&im->source_error);
}

int image_is_valid(const Image* im)
{
    return im && im->w > 0 && im->h > 0 && im->channels == 4 && im->rgba != NULL;
}

size_t image_byte_count(const Image* im)
{
    if (!im || im->w <= 0 || im->h <= 0 || im->channels <= 0) return 0;
    return (size_t)im->w * (size_t)im->h * (size_t)im->channels;
}

int image_set(Image* im, int w, int h, unsigned char* rgba)
{
    if (!im) { free(rgba); return 0; }

    if (w <= 0 || h <= 0 || !rgba) {
        free(rgba);
        image_free(im);
        util_set_error("decoder produced an image of %dx%d", w, h);
        return 0;
    }

    im->w = w;
    im->h = h;
    im->channels = 4;          /* a decoder that cannot deliver 4 bytes per
                                pixel expands them before calling this */
    im->rgba = rgba;
    error_clear(&im->source_error);
    return 1;
}

int image_alloc(Image* im, int w, int h)
{
    if (!im || w <= 0 || h <= 0) return 0;

    unsigned char* px = (unsigned char*)heap_alloc_zero((size_t)w * (size_t)h * 4);
    if (!px) {
        util_set_error("out of memory for a %dx%d image", w, h);
        return 0;
    }
    return image_set(im, w, h, px);
}

int image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!image_is_valid(im) || x < 0 || y < 0 || x >= im->w || y >= im->h) return 0;

    size_t i = ((size_t)y * (size_t)im->w + (size_t)x) * 4;
    if (r) *r = im->rgba[i + 0];
    if (g) *g = im->rgba[i + 1];
    if (b) *b = im->rgba[i + 2];
    if (a) *a = im->rgba[i + 3];
    return 1;
}

void image_note_error(Image* im, const char* fmt, ...)
{
    if (!im) return;

    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    error_clear(&im->source_error);
    im->source_error = msg;
}
