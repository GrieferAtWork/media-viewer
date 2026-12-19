#include "definc.h"

#include "image.h"

#include <stdlib.h>
#include <string.h>
#include <emmintrin.h>     /* SSE2: baseline on every x86-64 target */

#include "util.h"

#ifndef WITHOUT_TESTS
#include "test_context.h"
#endif // !WITHOUT_TESTS

/* --------------------------------------------------------------------------
   A decoded still image is one heap buffer of pixel_bgra pixels, sized from the
   media - the layout GDI reads a 32-bit DIB with, so compositing needs no
   channel shuffle. The counters track the pixel buffers an Image owns, booked
   on the app the image belongs to.
   -------------------------------------------------------------------------- */

#ifndef WITHOUT_TESTS
static void image_account_hold(Image* im, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    app_assert(im->_app != NULL);
    InterlockedIncrement64(&im->_app->image_live_buffers);
    InterlockedAdd64((LONGLONG*)&im->_app->image_live_bytes,
                     (LONGLONG)((size_t)w * (size_t)h * 4));
}

static void image_account_release(Image* im, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    app_assert(im->_app != NULL);
    InterlockedDecrement64(&im->_app->image_live_buffers);
    InterlockedAdd64((LONGLONG*)&im->_app->image_live_bytes,
                     -(LONGLONG)((size_t)w * (size_t)h * 4));
}
#else // !WITHOUT_TESTS
#define image_account_hold(im, w, h)    ((void)0)
#define image_account_release(im, w, h) ((void)0)
#endif // WITHOUT_TESTS

void image_init(Image* im, Application* app)
{
    app_assert(im != NULL);
    app_assert(app != NULL);
    im->w = im->h = 0;
    im->bgra = NULL;
    im->_alpha = ALPHA_UNKNOWN;
    (void)app;
#ifndef WITHOUT_TESTS
    im->_app = app;
#endif // !WITHOUT_TESTS
}

/* Release the pixels the image holds; the image goes on living and can be
   filled again. */
void image_clear(Image* im)
{
    app_assert(im != NULL);
    if (im->bgra) {
        image_account_release(im, im->w, im->h);
        free(im->bgra);
    }
    im->bgra = NULL;
    im->w = im->h = 0;
    im->_alpha = ALPHA_UNKNOWN;
}

/* Last call on this instance: the struct ends up filled with garbage. */
void image_fini(Image* im)
{
    app_assert(im != NULL);
    image_clear(im);
    DBG_memset(im, sizeof(Image));
}

bool image_is_valid(const Image* im)
{
    app_assert(im != NULL);
    return im->w > 0 && im->h > 0 && im->bgra != NULL;
}

size_t image_byte_count(const Image* im)
{
    app_assert(im != NULL);
    if (im->w <= 0 || im->h <= 0) return 0;
    return (size_t)im->w * (size_t)im->h * 4;
}

/* The red and blue channels of every pixel trade places; green and alpha stay
   put. */
void pixels_to_bgra(pixel_bgra* px, size_t count)
{
    if (!px || count == 0) return;

    const __m128i swap = _mm_set1_epi32(0x00FF00FF);   /* the two bytes to trade */
    const __m128i rest = _mm_set1_epi32(0xFF00FF00);   /* green and alpha */

    size_t i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128i p = _mm_loadu_si128((const __m128i*)(px + i));
        __m128i traded = _mm_or_si128(_mm_slli_epi32(_mm_and_si128(p, swap), 16),
                                      _mm_srli_epi32(_mm_and_si128(p, swap), 16));
        _mm_storeu_si128((__m128i*)(px + i), _mm_or_si128(_mm_and_si128(p, rest), traded));
    }

    for (; i < count; ++i)
        px[i] = pixel_bgra_of(pixel_bgra_getr(px[i]), pixel_bgra_getg(px[i]),
                              pixel_bgra_getb(px[i]), pixel_bgra_geta(px[i]));
}

static bool any_alpha(const pixel_bgra* px, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (pixel_bgra_geta(px[i]) < 255) return true;
    return false;
}

bool image_set(Image* im, int w, int h, pixel_bgra* bgra, alpha_state alpha)
{
    app_assert(im != NULL);

    if (w <= 0 || h <= 0 || !bgra) {
        free(bgra);
        image_clear(im);
        util_set_error("decoder produced an image of %dx%d", w, h);
        return false;
    }

    image_clear(im);
    im->w = w;
    im->h = h;
    im->bgra = bgra;
    im->_alpha = alpha;
    image_account_hold(im, w, h);
    return true;
}

bool image_alloc(Image* im, int w, int h, alpha_state alpha)
{
    app_assert(im != NULL);
    if (w <= 0 || h <= 0) {
        util_set_error("cannot allocate an image of %dx%d", w, h);
        return false;
    }

    pixel_bgra* px = (pixel_bgra*)heap_alloc_zero((size_t)w * (size_t)h * sizeof(pixel_bgra));
    if (!px) {
        util_set_error("out of memory for a %dx%d image", w, h);
        return false;
    }
    return image_set(im, w, h, px, alpha);
}

bool image_reuse(Image* im, int w, int h, alpha_state alpha)
{
    app_assert(im != NULL);
    if (image_is_valid(im) && im->w == w && im->h == h) {   /* same size: keep the buffer */
        im->_alpha = alpha;
        return true;
    }
    return image_alloc(im, w, h, alpha);
}

bool image_copy(Image* dst, const Image* src)
{
    app_assert(dst != NULL);
    if (!image_is_valid(src)) {
        image_clear(dst);
        util_set_error("the source image is empty");
        return false;
    }
    if (!image_reuse(dst, src->w, src->h, src->_alpha)) return false;
    memcpy(dst->bgra, src->bgra, image_byte_count(src));
    return true;
}

void image_take(Image* dst, Image* src)
{
    app_assert(dst != NULL);
    app_assert(src != NULL);
    app_assert(dst != src);

    alpha_state alpha = src->_alpha;
    image_clear(dst);
    dst->w    = src->w;
    dst->h    = src->h;
    dst->bgra = src->bgra;
    dst->_alpha = alpha;
    src->bgra = NULL;
    src->w   = src->h = 0;
    src->_alpha = ALPHA_UNKNOWN;
}

void image_set_alpha(Image* im, alpha_state alpha)
{
    app_assert(im != NULL);
    im->_alpha = alpha;
}

bool image_has_alpha(const Image* im)
{
    app_assert(im != NULL);
    if (!image_is_valid(im)) return false;

    if (im->_alpha == ALPHA_UNKNOWN) {
        /* The scan caches its answer in the image: the caller only holds a
           const view of an object that is itself not const. */
        Image* mut  = (Image*)im;
        alpha_state found = any_alpha(mut->bgra, (size_t)mut->w * (size_t)mut->h)
                            ? ALPHA_YES : ALPHA_NO;
        InterlockedCompareExchange((LONG*)&mut->_alpha, (LONG)found, (LONG)ALPHA_UNKNOWN);
    }
    return im->_alpha == ALPHA_YES;
}

#ifndef WITHOUT_TESTS
bool test_image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a)
{
    if (!image_is_valid(im) || x < 0 || y < 0 || x >= im->w || y >= im->h) return false;

    pixel_bgra px = im->bgra[(size_t)y * (size_t)im->w + (size_t)x];
    if (r) *r = pixel_bgra_getr(px);
    if (g) *g = pixel_bgra_getg(px);
    if (b) *b = pixel_bgra_getb(px);
    if (a) *a = pixel_bgra_geta(px);
    return true;
}

long long test_image_live_buffers(void) { return test_app()->image_live_buffers; }
size_t    test_image_live_bytes(void)   { return test_app()->image_live_bytes; }
#endif // !WITHOUT_TESTS
