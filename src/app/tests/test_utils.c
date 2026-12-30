#include "../definc.h"
#include "../application_windows.h"
//

#include "test_utils.h"
#include "../util.h"
#include "../window.h"
#include "../config.h"
#include "../posstore.h"
#include <stdlib.h>

/* The control band and the display area of a window's client area. */
void test_client_areas(Window* win, BarAreas* areas)
{
    app_assert(win != NULL);
    app_assert(areas != NULL);
    int w = 0, h = 0;
    window_get_client_size(win, &w, &h);
    ui_bar_composite_band(window_bar(win), w, h, areas);
}

int test_band_top(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return (areas.band.bottom > areas.band.top) ? areas.band.top : -1;
}

int test_band_left(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return (areas.band.right > areas.band.left) ? areas.band.left : -1;
}

int test_band_height(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return areas.band.bottom - areas.band.top;
}

int test_band_width(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    return areas.band.right - areas.band.left;
}

void test_composite_band(Window* win)
{
    BarAreas areas;
    test_client_areas(win, &areas);
}

/* The harness pins `control-bar-visibility` to `never`; a test that needs the
 * band switches it on. */
void test_bar_on(Window* win)
{
    app_assert(win != NULL);
    config_set(window_config(win), "control-bar-visibility", "always");
}

void test_record_failure(const char* message)
{
    TestContext* ctx = test_context();
    if (ctx->probe_depth > 0) {
        ctx->probe_failures++;         /* expected: a probe deliberately fails */
        return;
    }

    ctx->failure_count++;
    test_context_printf("  FAIL  %-8s %s\n", ctx->current_id, message);
    if (test_fast_fail_enabled()) {
        _test_subsystem_output_lock(); /* Keep locked so no-one can print */
        test_context_flush(ctx);
        printf("HALT (--fast-fail enabled): subsequent tests are skipped.\n");
        fflush(stdout);
        ExitProcess(1);
    }
}


void _test_start_failure(const char* pred, const char* file, int line)
{
    TestContext* ctx = test_context();
    ctx->failure_pred   = pred;
    ctx->failure_file   = file;
    ctx->failure_line   = line;
    ctx->failure_thread = GetCurrentThreadId();
}

void _test_commit_failure(const char* fmt, ...)
{
    TestContext* ctx = test_context();
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    test_record_failure(msg ? msg : "(could not format the failure message)");
    free(msg);
    ctx->failure_pred = NULL;
    ctx->failure_file = NULL;
    ctx->failure_line = 0;
}

static void mark_colour(pixel_bgra* px, int w, int h, int x, int y, color_bgr colour)
{
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    pixel_bgra_wr(px + (size_t)y * (size_t)w + (size_t)x, color_bgr_aspixel(colour, 255));
}

static const color_bgr outline_colour = color_bgr_of(0, 0, 255);   /* red */
static const color_bgr marker_colour  = color_bgr_of(0, 255, 255); /* yellow */

/* Write a PNG of the picture with the compared region outlined in red and the
 * offending pixel filled yellow, so a failing pixel assertion is debuggable
 * without eyeballing the GUI. The first failure of a test instance writes
 * `fail-<id>-<thread id>.png`; later ones of the same instance get a `-<n>`
 * suffix. The thread id is in the name because the same test can run on several
 * worker threads at once (`--times`). */
static char* failure_image_name(const char* id, int n)
{
    unsigned long thread = (unsigned long)GetCurrentThreadId();
    if (n) return heap_format("fail-%s-%lu-%d.png", id, thread, n);
    return heap_format("fail-%s-%lu.png", id, thread);
}

char* test_review_image_path(const char* id)
{
    char* name = failure_image_name(id, 0);
    char* path = name ? heap_join_path(selftest_dir(), name) : NULL;
    free(name);
    return path;
}

void test_failure_image(const Frame* f, int x0, int y0, int x1, int y1,
                        int bad_x, int bad_y)
{
    if (!f || f->w <= 0 || f->h <= 0 || !f->bgra) return;

    size_t count = (size_t)f->w * (size_t)f->h;
    pixel_bgra* copy = (pixel_bgra*)malloc(count * sizeof(pixel_bgra));
    if (!copy) return;

    memcpy(copy, f->bgra, count * sizeof(pixel_bgra));

    for (int x = x0; x <= x1; ++x) {
        mark_colour(copy, f->w, f->h, x, y0, outline_colour);
        mark_colour(copy, f->w, f->h, x, y1, outline_colour);
    }
    for (int y = y0; y <= y1; ++y) {
        mark_colour(copy, f->w, f->h, x0, y, outline_colour);
        mark_colour(copy, f->w, f->h, x1, y, outline_colour);
    }
    mark_colour(copy, f->w, f->h, bad_x, bad_y, marker_colour);

    /* The copy is a BGRA raster; PNG wants RGBA. */
    pixels_to_bgra(copy, count);

    TestContext* ctx = test_context();
    const char* id = ctx->current_id;
    if (!id || !*id) id = "unknown";

    int n = ctx->failure_images++;
    char* name = failure_image_name(id, n);
    char* path = name ? heap_join_path(selftest_dir(), name) : NULL;
    if (path) test_write_png_rgba(path, f->w, f->h, (const unsigned char*)copy);
    free(name);
    free(path);
    free(copy);
}

/* Write a coverage mask (one byte per cell, 0 = empty, 255 = fully covered) as a
 * grey picture, so glyph coverage failures are reviewable the same way pixels
 * are. Two masks go side by side, separated by a black column. */
void test_failure_mask(const unsigned char* first, int w, int h,
                       const unsigned char* second, int w2, int h2)
{
    int total_w = w + (second ? 1 + w2 : 0);
    int total_h = h > h2 ? h : h2;
    if (total_w <= 0 || total_h <= 0) return;

    pixel_bgra* px = (pixel_bgra*)malloc((size_t)total_w * (size_t)total_h * sizeof(pixel_bgra));
    if (!px) return;

    for (int y = 0; y < total_h; ++y) {
        for (int x = 0; x < total_w; ++x) {
            pixel_bgra v = pixel_bgra_of(0, 0, 0, 255);
            if (x < w && y < h) {
                int c = first[(size_t)y * (size_t)w + (size_t)x];
                v = pixel_bgra_of(c, c, c, 255);
            } else if (second && x > w && y < h2) {
                int c = second[(size_t)y * (size_t)w2 + (size_t)(x - w - 1)];
                v = pixel_bgra_of(c, c, c, 255);
            }
            px[(size_t)y * (size_t)total_w + (size_t)x] = v;
        }
    }

    Frame f = test_frame_view(px, total_w, total_h);
    test_failure_image(&f, 0, 0, w - 1, h - 1, -1, -1);
    free(px);
}

/* Both regions must exist; records the reason and returns false when they do not. */
static bool regions_comparable(const Frame* a, int x0, int y0, int x1, int y1,
                               const Frame* b, int bx0, int by0,
                               const char* format, va_list ap)
{
    if (!a) {
        test_record_failure("no frame to compare against");
        return false;
    }

    if (x1 < x0 || y1 < y0 || x0 < 0 || y0 < 0 || x1 >= a->w || y1 >= a->h) {
        char* what = heap_format_v(format, ap);
        char* msg = heap_format("%s: region (%d,%d)-(%d,%d) is outside the "
                                "%dx%d captured frame",
                                what ? what : "the pixel check",
                                x0, y0, x1, y1, a->w, a->h);
        test_record_failure(msg);
        free(msg);
        free(what);
        return false;
    }

    if (b) {
        int b_x1 = bx0 + (x1 - x0), b_y1 = by0 + (y1 - y0);
        if (bx0 < 0 || by0 < 0 || b_x1 >= b->w || b_y1 >= b->h) {
            char* what = heap_format_v(format, ap);
            char* msg = heap_format("%s: the compared region starts at (%d,%d) of "
                                    "a %dx%d picture, which is too small for it",
                                    what ? what : "the pixel check", bx0, by0, b->w, b->h);
            test_record_failure(msg);
            free(msg);
            free(what);
            return false;
        }
    }

    return true;
}

/* Compare the region (x0,y0)-(x1,y1) of `a` with the equally sized region of
 * `b` that starts at (bx0,by0); `b == NULL` compares against the solid colour
 * `want`. The first pixel whose channels differ by more than `tolerance` is
 * reported and written to the failure image. `check_alpha` says whether the
 * alpha channel takes part in the comparison. */
static void expect_region_against(const Frame* a, int x0, int y0, int x1, int y1,
                                  const Frame* b, int bx0, int by0,
                                  pixel_bgra want, int tolerance,
                                  bool check_alpha, const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, b, bx0, by0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            pixel_bgra ref = b ? test_frame_px(b, bx0 + x - x0, by0 + y - y0) : want;
            if (test_channels_close(check_alpha ? got : pixel_bgra_witha(got, 255),
                              check_alpha ? ref : pixel_bgra_witha(ref, 255),
                              tolerance)) continue;

            char* what = heap_format_v(format, ap);
            char* msg = heap_format("%s: region (%d,%d)-(%d,%d) expected %d,%d,%d,%d "
                                    "but got %d,%d,%d,%d at (%d,%d)",
                                    what ? what : "the pixel check", x0, y0, x1, y1,
                                    pixel_bgra_getr(ref), pixel_bgra_getg(ref),
                                    pixel_bgra_getb(ref), pixel_bgra_geta(ref),
                                    pixel_bgra_getr(got), pixel_bgra_getg(got),
                                    pixel_bgra_getb(got), pixel_bgra_geta(got),
                                    x, y);
            test_record_failure(msg);
            free(msg);
            free(what);

            test_failure_image(a, x0, y0, x1, y1, x, y);
            return;
        }
    }
}

/* Every assertion below takes the message as a format: the arguments are only
 * consumed when the check fails. */
void expect_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                      pixel_bgra want, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_against(f, x0, y0, x1, y1, NULL, 0, 0, want, 0, true, format, ap);
    va_end(ap);
}

void expect_region_close(const Frame* f, int x0, int y0, int x1, int y1,
                         pixel_bgra want, int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_against(f, x0, y0, x1, y1, NULL, 0, 0, want, tolerance, true, format, ap);
    va_end(ap);
}

void expect_region_like(const Frame* a, int x0, int y0, int x1, int y1,
                        const Frame* b, int bx0, int by0,
                        int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_against(a, x0, y0, x1, y1, b, bx0, by0, 0, tolerance, true, format, ap);
    va_end(ap);
}

/* The same with the alpha channel ignored: a device capture keeps the media's
 * alpha in the texel while the composite flattens it to opaque. */
void expect_region_like_rgb(const Frame* a, int x0, int y0, int x1, int y1,
                            const Frame* b, int bx0, int by0,
                            int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_against(a, x0, y0, x1, y1, b, bx0, by0, 0, tolerance, false, format, ap);
    va_end(ap);
}

/* The same against one solid colour, with the alpha channel ignored. */
void expect_region_rgb_is(const Frame* a, int x0, int y0, int x1, int y1,
                          pixel_bgra want, int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_against(a, x0, y0, x1, y1, NULL, 0, 0, want, tolerance, false, format, ap);
    va_end(ap);
}

/* Fail when the two regions are pixel-for-pixel identical: the picture must show
 * a difference. The region is dumped without a marked pixel. */
static void expect_region_differs_v(const Frame* a, int x0, int y0, int x1, int y1,
                                    const Frame* b, int bx0, int by0,
                                    const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, b, bx0, by0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            pixel_bgra ref = test_frame_px(b, bx0 + x - x0, by0 + y - y0);
            if (!test_channels_close(got, ref, 0)) return;
        }
    }

    char* what = heap_format_v(format, ap);
    char* msg = heap_format("%s: region (%d,%d)-(%d,%d) is pixel-for-pixel the same "
                            "as the region starting at (%d,%d)",
                            what ? what : "the pixel check",
                            x0, y0, x1, y1, bx0, by0);
    test_record_failure(msg);
    free(msg);
    free(what);

    test_failure_image(a, x0, y0, x1, y1, -1, -1);
}

void expect_region_differs(const Frame* a, int x0, int y0, int x1, int y1,
                           const Frame* b, int bx0, int by0, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_differs_v(a, x0, y0, x1, y1, b, bx0, by0, format, ap);
    va_end(ap);
}

/* Ink counts ignore alpha: a captured face is judged by its RGB only. */
static bool rgb_close(pixel_bgra a, pixel_bgra b, int tolerance)
{
    return test_channels_close(pixel_bgra_witha(a, 255), pixel_bgra_witha(b, 255), tolerance);
}

/* At least `min` pixels of the region must differ in RGB from `base`: a face that
 * paints nothing fails and is dumped for review. */
static void expect_region_ink_v(const Frame* a, int x0, int y0, int x1, int y1,
                                pixel_bgra base, int min, const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, NULL, 0, 0, format, ap)) return;

    int n = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (!rgb_close(test_frame_px(a, x, y), base, 0)) ++n;

    if (n >= min) return;

    char* what = heap_format_v(format, ap);
    char* msg = heap_format("%s: region (%d,%d)-(%d,%d) has only %d inked pixel(s), "
                            "expected at least %d",
                            what ? what : "the pixel check",
                            x0, y0, x1, y1, n, min);
    test_record_failure(msg);
    free(msg);
    free(what);

    test_failure_image(a, x0, y0, x1, y1, -1, -1);
}

void expect_region_ink(const Frame* a, int x0, int y0, int x1, int y1,
                       pixel_bgra base, int min, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_ink_v(a, x0, y0, x1, y1, base, min, format, ap);
    va_end(ap);
}

/* The same, with the region's own top-left pixel as the face colour. */
void expect_region_has_ink(const Frame* a, int x0, int y0, int x1, int y1,
                           int min, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_ink_v(a, x0, y0, x1, y1, test_frame_px(a, x0, y0), min, format, ap);
    va_end(ap);
}

/* The region must hold between `min` and `max` pixels close to `want`: glyph ink
 * that is missing, or ink that should be gone, is dumped for review. */
static void expect_region_colour_count_v(const Frame* a, int x0, int y0, int x1, int y1,
                                         pixel_bgra want, int tolerance,
                                         int min, int max, const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, NULL, 0, 0, format, ap)) return;

    int n = 0, first_x = -1, first_y = -1;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            if (!rgb_close(test_frame_px(a, x, y), want, tolerance)) continue;
            ++n;
            if (first_x < 0) { first_x = x; first_y = y; }
        }

    if (n >= min && n <= max) return;

    char* what = heap_format_v(format, ap);
    char* msg = heap_format("%s: region (%d,%d)-(%d,%d) holds %d pixel(s) like "
                            "%d,%d,%d,%d, expected %d..%d",
                            what ? what : "the pixel check", x0, y0, x1, y1, n,
                            pixel_bgra_getr(want), pixel_bgra_getg(want),
                            pixel_bgra_getb(want), pixel_bgra_geta(want), min, max);
    test_record_failure(msg);
    free(msg);
    free(what);

    test_failure_image(a, x0, y0, x1, y1, first_x, first_y);
}

void expect_region_colour_count(const Frame* a, int x0, int y0, int x1, int y1,
                                pixel_bgra want, int tolerance,
                                int min, int max, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_colour_count_v(a, x0, y0, x1, y1, want, tolerance, min, max, format, ap);
    va_end(ap);
}

/* Every pixel of the region must be exactly one of the two given values. */
static void expect_region_is_one_of_v(const Frame* a, int x0, int y0, int x1, int y1,
                                      pixel_bgra first, pixel_bgra second,
                                      const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, NULL, 0, 0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            if (got == first || got == second) continue;

            char* what = heap_format_v(format, ap);
            char* msg = heap_format("%s: region (%d,%d)-(%d,%d) has pixel %d,%d,%d,%d at "
                                    "(%d,%d), which is neither of the two expected values",
                                    what ? what : "the pixel check", x0, y0, x1, y1,
                                    pixel_bgra_getr(got), pixel_bgra_getg(got),
                                    pixel_bgra_getb(got), pixel_bgra_geta(got), x, y);
            test_record_failure(msg);
            free(msg);
            free(what);

            test_failure_image(a, x0, y0, x1, y1, x, y);
            return;
        }
    }
}

void expect_region_is_one_of(const Frame* a, int x0, int y0, int x1, int y1,
                             pixel_bgra first, pixel_bgra second,
                             const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_is_one_of_v(a, x0, y0, x1, y1, first, second, format, ap);
    va_end(ap);
}

/* Every pixel of the region must have alpha 0; its RGB is free. */
static void expect_region_transparent_v(const Frame* a, int x0, int y0, int x1, int y1,
                                        const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, NULL, 0, 0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            if (pixel_bgra_geta(got) == 0) continue;

            char* what = heap_format_v(format, ap);
            char* msg = heap_format("%s: region (%d,%d)-(%d,%d) has an opaque pixel "
                                    "%d,%d,%d,%d at (%d,%d)",
                                    what ? what : "the pixel check", x0, y0, x1, y1,
                                    pixel_bgra_getr(got), pixel_bgra_getg(got),
                                    pixel_bgra_getb(got), pixel_bgra_geta(got), x, y);
            test_record_failure(msg);
            free(msg);
            free(what);

            test_failure_image(a, x0, y0, x1, y1, x, y);
            return;
        }
    }
}

void expect_region_transparent(const Frame* a, int x0, int y0, int x1, int y1,
                               const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_transparent_v(a, x0, y0, x1, y1, format, ap);
    va_end(ap);
}

void expect_image_transparent(const Image* im, int x0, int y0, int x1, int y1,
                              const char* format, ...)
{
    Frame f = { im ? im->w : 0, im ? im->h : 0, im ? im->bgra : NULL };
    va_list ap;
    va_start(ap, format);
    expect_region_transparent_v(&f, x0, y0, x1, y1, format, ap);
    va_end(ap);
}

/* Every pixel of the region must have alpha 255. */
static void expect_region_opaque_v(const Frame* a, int x0, int y0, int x1, int y1,
                                   const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, NULL, 0, 0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            if (pixel_bgra_geta(got) == 255) continue;

            char* what = heap_format_v(format, ap);
            char* msg = heap_format("%s: region (%d,%d)-(%d,%d) has pixel "
                                    "%d,%d,%d,%d with an alpha below 255 at (%d,%d)",
                                    what ? what : "the pixel check", x0, y0, x1, y1,
                                    pixel_bgra_getr(got), pixel_bgra_getg(got),
                                    pixel_bgra_getb(got), pixel_bgra_geta(got), x, y);
            test_record_failure(msg);
            free(msg);
            free(what);

            test_failure_image(a, x0, y0, x1, y1, x, y);
            return;
        }
    }
}

void expect_region_opaque(const Frame* a, int x0, int y0, int x1, int y1,
                          const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    expect_region_opaque_v(a, x0, y0, x1, y1, format, ap);
    va_end(ap);
}

void expect_image_opaque(const Image* im, int x0, int y0, int x1, int y1,
                         const char* format, ...)
{
    Frame f = { im ? im->w : 0, im ? im->h : 0, im ? im->bgra : NULL };
    va_list ap;
    va_start(ap, format);
    expect_region_opaque_v(&f, x0, y0, x1, y1, format, ap);
    va_end(ap);
}

void expect_image_is(const Image* im, int x0, int y0, int x1, int y1,
                     pixel_bgra want, const char* format, ...)
{
    Frame f = { im ? im->w : 0, im ? im->h : 0, im ? im->bgra : NULL };
    va_list ap;
    va_start(ap, format);
    expect_region_against(&f, x0, y0, x1, y1, NULL, 0, 0, want, 0, true, format, ap);
    va_end(ap);
}

void expect_image_close(const Image* im, int x0, int y0, int x1, int y1,
                        pixel_bgra want, int tolerance, const char* format, ...)
{
    Frame f = { im ? im->w : 0, im ? im->h : 0, im ? im->bgra : NULL };
    va_list ap;
    va_start(ap, format);
    expect_region_against(&f, x0, y0, x1, y1, NULL, 0, 0, want, tolerance, true, format, ap);
    va_end(ap);
}

void expect_image_rgb_is(const Image* im, int x0, int y0, int x1, int y1,
                         pixel_bgra want, int tolerance, const char* format, ...)
{
    Frame f = { im ? im->w : 0, im ? im->h : 0, im ? im->bgra : NULL };
    va_list ap;
    va_start(ap, format);
    expect_region_against(&f, x0, y0, x1, y1, NULL, 0, 0, want, tolerance, false, format, ap);
    va_end(ap);
}

void expect_image_like(const Image* im, const pixel_bgra* want, int tolerance,
                       const char* format, ...)
{
    Frame a = test_frame_view(im ? im->bgra : NULL, im ? im->w : 0, im ? im->h : 0);
    Frame b = test_frame_view(want, a.w, a.h);
    va_list ap;
    va_start(ap, format);
    expect_region_against(&a, 0, 0, a.w - 1, a.h - 1, &b, 0, 0, 0, tolerance, true, format, ap);
    va_end(ap);
}

/* The same for two pictures of any size matching their own frames. */
void expect_images_like(const Image* a, const Image* b, int tolerance,
                        const char* format, ...)
{
    Frame f = test_frame_view(a ? a->bgra : NULL, a ? a->w : 0, a ? a->h : 0);
    Frame g = test_frame_view(b ? b->bgra : NULL, b ? b->w : 0, b ? b->h : 0);
    va_list ap;
    va_start(ap, format);
    expect_region_against(&f, 0, 0, f.w - 1, f.h - 1, &g, 0, 0, 0, tolerance, true, format, ap);
    va_end(ap);
}

void expect_pixels_like(const pixel_bgra* got, const pixel_bgra* want, int w, int h,
                        int tolerance, const char* format, ...)
{
    Frame a = test_frame_view(got, w, h);
    Frame b = test_frame_view(want, w, h);
    va_list ap;
    va_start(ap, format);
    expect_region_against(&a, 0, 0, w - 1, h - 1, &b, 0, 0, 0, tolerance, true, format, ap);
    va_end(ap);
}

void test_probe_begin(void) { TestContext* ctx = test_context(); ctx->probe_depth++; ctx->probe_failures = 0; }
int  test_probe_end(void)   { TestContext* ctx = test_context(); if (ctx->probe_depth > 0) ctx->probe_depth--; return ctx->probe_failures; }

/* Wall-clock time spent inside a budget freeze (test_budget_pause/resume) is not
 * charged to the running test: the clock reads as if it stood still while frozen. */
static long long live_elapsed_ms(void)
{
    TestContext* ctx = test_context();
    LARGE_INTEGER now;
    if (ctx->pause_depth > 0) now = ctx->pause_start;
    else gle_warnif(!QueryPerformanceCounter(&now));

    long long elapsed = (now.QuadPart - ctx->test_start.QuadPart) * 1000 / ctx->qpc_freq.QuadPart;
    elapsed -= ctx->paused_ms;
    return elapsed < 0 ? 0 : elapsed;
}

void test_budget_pause(void)
{
    TestContext* ctx = test_try_getcontext();
    if (!ctx) return;

    LARGE_INTEGER now;
    BOOL ok = QueryPerformanceCounter(&now);
    gle_warnif(!ok);
    if (ctx->pause_depth++ == 0 && ok) ctx->pause_start = now;
}

void test_budget_resume(void)
{
    TestContext* ctx = test_try_getcontext();
    if (!ctx || ctx->pause_depth == 0) return;

    LARGE_INTEGER now;
    BOOL ok = QueryPerformanceCounter(&now);
    gle_warnif(!ok);
    if (ctx->pause_depth == 1 && ok) {
        long long frozen = (now.QuadPart - ctx->pause_start.QuadPart) * 1000 / ctx->qpc_freq.QuadPart;
        if (frozen > 0) ctx->paused_ms += frozen;
    }
    ctx->pause_depth--;
    if (ctx->pause_depth == 0) DBG_memset(&ctx->pause_start, sizeof ctx->pause_start);
}

long long test_elapsed_ms(void)     { return live_elapsed_ms(); }
bool       test_budget_tripped(void) { return live_elapsed_ms() > TEST_BUDGET_MS; }

/* Pure predicate, so the budget rule itself is verifiable without burning
 * wall-clock time. */
bool test_budget_would_trip(long long ms) { return ms > TEST_BUDGET_MS; }

/* The attempt after which a slow test is no longer re-run and is failed. */
bool test_budget_is_last_attempt(int attempt) { return attempt >= TEST_BUDGET_ATTEMPTS; }

int test_failure_count(void) { return test_context()->failure_count; }

/* ---------------------------------------------------------------- private files
 * Every file a test creates, rewrites or deletes sits in a directory named
 * after the test and the thread that runs it, so no test ever touches a fixture
 * another test is reading or watching.
 * -------------------------------------------------------------- */

/* Delete a directory and everything inside it. */
static void remove_tree(const char* dir)
{
    char*    pattern    = heap_join_path(dir, "*");
    wchar_t* pattern_w  = wide_from_utf8(pattern);
    free(pattern);

    WIN32_FIND_DATAW fd;
    HANDLE it = pattern_w ? FindFirstFileW(pattern_w, &fd) : INVALID_HANDLE_VALUE;
    free(pattern_w);
    if (it == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.cFileName[0] == L'.' &&
            (fd.cFileName[1] == L'\0' || fd.cFileName[1] == L'.')) continue;

        char* name  = heap_dup_w(fd.cFileName);
        char* child = heap_join_path(dir, name);
        free(name);

        wchar_t* child_w = wide_from_utf8(child);
        if (child_w) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                remove_tree(child);
                gle_warnif(!RemoveDirectoryW(child_w));
            } else {
                gle_warnif(!DeleteFileW(child_w));
            }
            free(child_w);
        }
        free(child);
    } while (FindNextFileW(it, &fd));
    FindClose(it);
}

void test_private_clean(void)
{
    char*    pattern    = heap_join_path(selftest_media_dir(), "private-*");
    wchar_t* pattern_w  = wide_from_utf8(pattern);
    free(pattern);

    WIN32_FIND_DATAW fd;
    HANDLE it = pattern_w ? FindFirstFileW(pattern_w, &fd) : INVALID_HANDLE_VALUE;
    free(pattern_w);
    if (it == INVALID_HANDLE_VALUE) return;   /* none left over */

    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char* name  = heap_dup_w(fd.cFileName);
        char* dir   = heap_join_path(selftest_media_dir(), name);
        free(name);
        remove_tree(dir);
        wchar_t* dir_w = wide_from_utf8(dir);
        if (dir_w) {
            gle_warnif(!RemoveDirectoryW(dir_w));
            free(dir_w);
        }
        free(dir);
    } while (FindNextFileW(it, &fd));
    FindClose(it);
}

static char* private_dir_rel(void)
{
    TestContext* ctx = test_try_getcontext();
    const char* id = ctx ? ctx->current_id : NULL;
    if (!id || !*id) id = "shared";
    return heap_format("private-%s-%lu", id, (unsigned long)GetCurrentThreadId());
}

char* test_private_dir(void)
{
    char* rel  = private_dir_rel();
    char* dir  = heap_join_path(selftest_media_dir(), rel);
    free(rel);

    wchar_t* wide = wide_from_utf8(dir);
    if (wide) {
        if (CreateDirectoryW(wide, NULL) == FALSE && GetLastError() != ERROR_ALREADY_EXISTS) {
            char* why = win_error_text(GetLastError());
            util_set_error("the private test directory '%s' could not be created (error %s)",
                           dir, why);
            free(why);
        }
        free(wide);
    }
    return dir;
}

char* test_private_name(const char* name)
{
    char* rel  = private_dir_rel();
    char* out  = heap_join_path(rel, name);
    free(rel);
    free(test_private_dir());   /* the writers need the directory to exist */
    return out;
}

char* test_private_path(const char* name)
{
    char* dir  = test_private_dir();
    char* path = heap_join_path(dir, name);
    free(dir);
    return path;
}

void test_config_here(const char* name)
{
    Config* cfg = app_config(test_app());
    char* path = test_private_path(name);
    test_config_set_path(cfg, path);
    free(path);
}

bool test_private_copy(const char* fixture_name)
{
    char* src  = fixture_path(fixture_name);
    char* dst  = test_private_path(fixture_name);
    wchar_t* src_w = wide_from_utf8(src);
    wchar_t* dst_w = wide_from_utf8(dst);

    bool ok = src_w && dst_w && CopyFileW(src_w, dst_w, FALSE) != FALSE;
    free(src_w);
    free(dst_w);
    free(src);
    free(dst);

    if (!ok) {
        char* why = win_error_text(GetLastError());
        util_set_error("the private copy of '%s' could not be made (error %s)",
                       fixture_name, why);
        free(why);
    }
    return ok;
}

/* Fixture writers aimed at the running test's own file. */
static bool write_private(const char* name,
                          bool (*writer)(const char*, int, int, unsigned int),
                          int w, int h, unsigned int seed)
{
    char* priv = test_private_name(name);
    bool ok = writer(priv, w, h, seed);
    free(priv);
    return ok;
}

bool test_write_png (const char* name, int w, int h, unsigned int seed) { return write_private(name, fixture_write_png,  w, h, seed); }
bool test_write_bmp (const char* name, int w, int h, unsigned int seed) { return write_private(name, fixture_write_bmp,  w, h, seed); }
bool test_write_ppm (const char* name, int w, int h, unsigned int seed) { return write_private(name, fixture_write_ppm,  w, h, seed); }
bool test_write_pgm (const char* name, int w, int h, unsigned int seed) { return write_private(name, fixture_write_pgm,  w, h, seed); }
bool test_write_tga (const char* name, int w, int h, unsigned int seed) { return write_private(name, fixture_write_tga,  w, h, seed); }

bool test_write_raw(const char* name, const void* data, size_t len)
{
    char* priv = test_private_name(name);
    bool ok = fixture_write_raw(priv, data, len);
    free(priv);
    return ok;
}

bool test_write_txt(const char* name, const char* utf8_text)
{
    char* priv = test_private_name(name);
    bool ok = fixture_write_txt(priv, utf8_text);
    free(priv);
    return ok;
}

/* ---------------------------------------------------------------- scene helpers
 * Every UI test builds and tears down a scene the same way, both times running
 * ui_invalidate() so the composite is current before a frame is captured.
 * test_run_all pins the zoom to 100%, so a screen pixel equals the media pixel
 * under it. */
static Frame* scene_capture(Window* win, int w, int h, int logical)
{
    if (logical) test_window_set_size_logical(win, w, h);
    else         window_set_size(win, w, h);
    render_set_status_text(window_render(win), NULL);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    return test_frame_capture(win, window_render(win));
}

Frame* test_open_scene(Window* win, int w, int h) { return scene_capture(win, w, h, 0); }

Frame* test_scene(Window* win, const char* fixture, int w, int h)
{
    char* path = fixture_path(fixture);
    test_render_load(window_render(win), path);
    free(path);
    return scene_capture(win, w, h, 0);
}

/* The size is logical, so band and control geometry can be asserted in logical
 * pixels whatever the display DPI is. */
Frame* test_scene_logical(Window* win, const char* fixture, int logical_w, int logical_h)
{
    char* path = fixture_path(fixture);
    test_render_load(window_render(win), path);
    free(path);
    return scene_capture(win, logical_w, logical_h, 1);
}

void test_press(Window* win, Command cmd, int times)
{
    for (int i = 0; i < times; ++i) input_execute_command(win, cmd);
}

MediaRect test_display_rect(Window* win)
{
    MediaRect r;
    memset(&r, 0, sizeof(r));
    Media* item = render_media(window_render(win));
    if (item) transform_rect(media_view(item), &r);
    return r;
}

void test_reset_view_zoom(Media* item)
{
    Config* cfg = app_config(test_app());
    if (!item) return;
    transform_reset(media_view(item),
                    config_default_zoom(cfg, media_kind(item), media_is_animated(item)));
}

bool test_control_shown(HWND h)
{
    if (!h) return false;
    return (app_GetWindowLongPtrW(test_app(), h, GWL_STYLE) & WS_VISIBLE) != 0;
}

/* The title-bar text as UTF-8; the caller frees it. */
char* test_window_title(Window* win)
{
    wchar_t buf[256];
    if (!window_handle(win)) return heap_strdup("");
    gle_warnif(!app_GetWindowTextW(test_app(), window_handle(win), buf, (int)countof(buf)));
    char* utf8 = heap_dup_w(buf);
    return utf8 ? utf8 : heap_strdup("");
}

int test_ink_extent(const Frame* f, int y0, int y1, int* left, int* right)
{
    const Config* cfg = app_config(test_app());
    if (!f || y0 < 0 || y1 > f->h || y0 >= y1) return -1;
    int n = 0;
    *left = f->w;
    *right = -1;
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < f->w; ++x) {
            pixel_bgra px = test_frame_px(f, x, y);
            if (pixel_bgra_ascolor(px) == cfg->display_bg)
                continue;
            ++n;
            if (x < *left) *left = x;
            if (x > *right) *right = x;
        }
    return n;
}

/* The switches every position write goes through: on for the running test only. */
void test_posstore_on(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "remember-video-position", "true");
    config_set(cfg, "remember-text-position",  "true");
    config_set(cfg, "remember-layer-visibility", "true");
}

/* One database per test thread, in that test's private directory: doc/harness.md.
 * Caller frees the string. */
char* test_posstore_path(void)
{
    return test_private_path("positions.db");
}
