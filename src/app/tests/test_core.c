#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "../test_context.h"
#include "fixtures.h"
#include "../util.h"
#include "../image.h"
#include "../window.h"
#include "../render.h"
#include "../config.h"
#include "../input.h"
#include "../media.h"
#include "../loaderthread.h"
#include "../posstore.h"
#include "../media_overlay.h"
#include "../split.h"
#include "../transform.h"
#include "../vieworder.h"
#include "../anim.h"
#include "../stubs.h"
#include "../touchpad_motion.h"

#include "test_phase0_harness.h"
#include "test_phase1_config.h"
#include "test_phase2_shell.h"
#include "test_phase3_formats.h"
#include "test_phase4_decoders.h"
#include "test_phase5_asyncload.h"
#include "test_phase6_zoompan.h"
#include "test_phase7_controls.h"
#include "test_phase8_anim.h"
#include "test_phase9_svg.h"
#include "test_phase10_vieworder.h"
#include "test_phase11_split.h"
#include "test_phase12_watchreload.h"
#include "test_phase13_video.h"
#include "test_phase14_rename.h"
#include "test_phase15_settings.h"
#include "test_phase40_session.h"
#include "test_phase41_psd.h"
#include "test_phase42_gpu.h"
#include "test_phase42_pan.h"
#include "test_phase42_input.h"
#include "test_phase42_video.h"
#include "test_phase16_preload.h"
#include "test_phase17_cursors.h"
#include "test_phase18_fallback.h"
#include "test_phase19_webp.h"
#include "test_phase20_raw.h"
#include "test_phase21_pcx.h"
#include "test_phase22_tiff.h"
#include "test_phase23_jbig.h"
#include "test_phase24_lerc.h"
#include "test_phase25_j2k.h"
#include "test_phase26_jxl.h"
#include "test_phase27_ff.h"
#include "test_phase28_jxr.h"
#include "test_phase29_avif.h"
#include "test_phase30_wbmp.h"
#include "test_phase31_rast.h"
#include "test_phase32_sgi.h"
#include "test_phase33_dds.h"
#include "test_phase34_pdn.h"
#include "test_phase35_layers.h"
#include "test_phase36_layer_list.h"
#include "test_phase37_jxl_layers.h"
#include "test_phase38_psd.h"
#include "test_phase39_layer_memory.h"

#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <ole2.h>

#include "../ui_bar.h"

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
   band switches it on. */
void test_bar_on(Window* win)
{
    app_assert(win != NULL);
    config_set(window_config(win), "control-bar-visibility", "always");
}

/* --------------------------------------------------------------------------
   Fake windows. Every attempt runs with the app's mock window table; a test
   registered with a *_REAL_* macro runs against system windows instead.
   doc/win-wrappers.md.
   -------------------------------------------------------------------------- */


/* --------------------------------------------------------------------------
   The suite is fixed at build time: every phase file exports its own table of
   tests, terminated by a NULL entry. This lists them in run order.
   -------------------------------------------------------------------------- */

static const struct { int phase; const Test* tests; } g_tables[] = {
    { 0, phase0_tests },
    { 0, phase0_util_tests },
    { 0, phase0_pixel_tests },
    { 1, phase1_tests },
    { 1, phase1_window_tests },
    { 2, phase2_tests },
    { 2, phase2_bar_tests },
    { 2, phase2_bar_position_tests },
    { 2, phase2_drop_tests },
    { 3, phase3_tests },
    { 4, phase4_tests },
    { 4, phase4_5_tests },
    { 5, phase5_tests },
    { 5, phase5_overlay_tests },
    { 6, phase6_tests },
    { 6, phase6_render_tests },
    { 6, phase6_refine_tests },
    { 7, phase7_tests },
    { 7, phase7_input_tests },
    { 7, phase7_touchpad_tests },
    { 7, phase7_menu_tests },
    { 7, phase7_icon_tests },
    { 7, phase7_binding_tests },
    { 7, phase7_about_tests },
    { 7, phase7_zoom_tests },
    { 8, phase8_play_tests },
    { 8, phase8_gif_tests },
    { 8, phase8_apng_tests },
    { 8, phase8_ico_tests },
    { 9, phase9_svg_tests },
    { 10, phase10_tests },
    { 11, phase11_tests },
    { 11, phase11_split_tests },
    { 11, phase11_backdrop_tests },
    { 12, phase12_watch_tests },
    { 12, phase12_reference_tests },
    { 12, phase12_trash_tests },
    { 12, phase12_reload_tests },
    { 13, phase13_video_tests },
    { 13, phase13_controls_tests },
    { 13, phase13_position_tests },
    { 14, phase14_dialog_tests },
    { 14, phase14_pair_tests },
    //{ 15, phase15_settings_tests }, // Disabled for now; take too long
    //{ 15, phase15_input_tests }, // ditto
    //{ 15, phase15_scroll_tests }, // ditto
    //{ 15, phase15_layout_tests }, // ditto
    //{ 15, phase15_edit_tests }, // ditto
    { 16, phase16_preload_tests },
    { 16, phase16_cache_tests },
    { 17, phase17_cursor_tests },
    { 18, phase18_fallback_tests },
    { 19, phase19_webp_tests },
    { 20, phase20_raw_tests },
    { 21, phase21_pcx_tests },
    { 22, phase22_tiff_tests },
    { 23, phase23_jbig_tests },
    { 24, phase24_lerc_tests },
    { 25, phase25_j2k_tests },
    { 26, phase26_jxl_tests },
    { 27, phase27_ff_tests },
    { 28, phase28_jxr_tests },
    { 29, phase29_avif_tests },
    { 30, phase30_wbmp_tests },
    { 31, phase31_rast_tests },
    { 32, phase32_sgi_tests },
    { 33, phase33_dds_tests },
    { 34, phase34_pdn_tests },
    { 35, phase35_layer_tests },
    { 36, phase36_layer_list_tests },
    { 37, phase37_jxl_layer_tests },
    { 38, phase38_psd_tests },
    { 39, phase39_layer_memory_tests },
    { 40, phase40_session_tests },
    { 41, phase41_psd_tests },
    { 42, phase42_gpu_tests },
    { 42, phase42_pan_tests },
    { 42, phase42_input_tests },
    { 42, phase42_video_tests },
};


static int test_total(void)
{
    int n = 0;
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test) ++n;
    return n;
}

static void record_failure(const char* message)
{
    TestContext* ctx = test_context();
    if (ctx->probe_depth > 0) {
        ctx->probe_failures++;         /* expected: a probe deliberately fails */
        return;
    }

    ctx->failure_count++;
    test_context_printf("  FAIL  %-8s %s\n", ctx->current_id, message);
    fflush(stdout);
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

    record_failure(msg ? msg : "(could not format the failure message)");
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
   offending pixel filled yellow, so a failing pixel assertion is debuggable
   without eyeballing the GUI. The first failure of a test writes
   `fail-<id>.png`; later ones of the same test get a `-<n>` suffix. */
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
    char* name = n ? heap_format("fail-%s-%d.png", id, n) : heap_format("fail-%s.png", id);
    char* path = name ? heap_join_path(selftest_dir(), name) : NULL;
    if (path) test_write_png_rgba(path, f->w, f->h, (const unsigned char*)copy);
    free(name);
    free(path);
    free(copy);
}

/* Write a coverage mask (one byte per cell, 0 = empty, 255 = fully covered) as a
   grey picture, so glyph coverage failures are reviewable the same way pixels
   are. Two masks go side by side, separated by a black column. */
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
        record_failure("no frame to compare against");
        return false;
    }

    if (x1 < x0 || y1 < y0 || x0 < 0 || y0 < 0 || x1 >= a->w || y1 >= a->h) {
        char* what = heap_format_v(format, ap);
        char* msg = heap_format("%s: region (%d,%d)-(%d,%d) is outside the "
                                "%dx%d captured frame",
                                what ? what : "the pixel check",
                                x0, y0, x1, y1, a->w, a->h);
        record_failure(msg);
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
            record_failure(msg);
            free(msg);
            free(what);
            return false;
        }
    }

    return true;
}

/* Compare the region (x0,y0)-(x1,y1) of `a` with the equally sized region of
   `b` that starts at (bx0,by0); `b == NULL` compares against the solid colour
   `want`. The first pixel whose channels differ by more than `tolerance` is
   reported and written to the failure image. `check_alpha` says whether the
   alpha channel takes part in the comparison. */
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
            if (channels_close(check_alpha ? got : pixel_bgra_witha(got, 255),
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
            record_failure(msg);
            free(msg);
            free(what);

            test_failure_image(a, x0, y0, x1, y1, x, y);
            return;
        }
    }
}

/* Every assertion below takes the message as a format: the arguments are only
   consumed when the check fails. */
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
   alpha in the texel while the composite flattens it to opaque. */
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
   a difference. The region is dumped without a marked pixel. */
static void expect_region_differs_v(const Frame* a, int x0, int y0, int x1, int y1,
                                    const Frame* b, int bx0, int by0,
                                    const char* format, va_list ap)
{
    if (!regions_comparable(a, x0, y0, x1, y1, b, bx0, by0, format, ap)) return;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            pixel_bgra got = test_frame_px(a, x, y);
            pixel_bgra ref = test_frame_px(b, bx0 + x - x0, by0 + y - y0);
            if (!channels_close(got, ref, 0)) return;
        }
    }

    char* what = heap_format_v(format, ap);
    char* msg = heap_format("%s: region (%d,%d)-(%d,%d) is pixel-for-pixel the same "
                            "as the region starting at (%d,%d)",
                            what ? what : "the pixel check",
                            x0, y0, x1, y1, bx0, by0);
    record_failure(msg);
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
    return channels_close(pixel_bgra_witha(a, 255), pixel_bgra_witha(b, 255), tolerance);
}

/* At least `min` pixels of the region must differ in RGB from `base`: a face that
   paints nothing fails and is dumped for review. */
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
    record_failure(msg);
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
   that is missing, or ink that should be gone, is dumped for review. */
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
    record_failure(msg);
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
            record_failure(msg);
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
            record_failure(msg);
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
            record_failure(msg);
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
   charged to the running test: the clock reads as if it stood still while frozen. */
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
}

long long test_elapsed_ms(void)     { return live_elapsed_ms(); }
bool       test_budget_tripped(void) { return live_elapsed_ms() > TEST_BUDGET_MS; }

/* Pure predicate, so the budget rule itself is verifiable without burning
   wall-clock time. */
bool test_budget_would_trip(long long ms) { return ms > TEST_BUDGET_MS; }

/* The attempt after which a slow test is no longer re-run and is failed. */
bool test_budget_is_last_attempt(int attempt) { return attempt >= TEST_BUDGET_ATTEMPTS; }

int test_failure_count(void) { return test_context()->failure_count; }

/* ---------------------------------------------------------------- private files
   Every file a test creates, rewrites or deletes sits in a directory named
   after the test and the thread that runs it, so no test ever touches a fixture
   another test is reading or watching.
   -------------------------------------------------------------- */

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
    config_set_path(cfg, path);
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
   Every UI test builds and tears down a scene the same way, both times running
   ui_invalidate() so the composite is current before a frame is captured.
   test_run_all pins the zoom to 100%, so a screen pixel equals the media pixel
   under it.
*/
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
   pixels whatever the display DPI is. */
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
   Caller frees the string. */
char* test_posstore_path(void)
{
    return test_private_path("positions.db");
}

/* Every integration window gets its own database file, so a remembered position
   can never come from another test - the file is only opened once something is
   actually written to it. */
static void test_posstore_pin(Window* win)
{
    app_assert(win != NULL);

    PosStore* store = window_posstore(win);
    if (!store) return;

    char* path = test_posstore_path();
    if (!path || !test_posstore_set_path(store, path))
        expect(false, "the position store could not be moved to its own file");
    free(path);
}

static void run_test(TestContext* ctx, const Test *test)
{
    switch (test->kind) {
        case TEST_KIND_UNIT:
            test->fn();
            break;

        case TEST_KIND_INTEGRATION: {
            Window* win = window_create(test_context_app(ctx), NULL);
            if (!win) {
                expect(false, "the test window could not be created");
                return;
            }
            test_posstore_pin(win);
            ((void(*)(Window*))test->fn)(win);
            window_destroy(win);
            break;
        }

        default:
            expect(false, "Unknown test kind %d", (int)test->kind);
            break;
    }
}


/* One attempt at a test: reset the shared state, run it, measure it. An attempt
   that runs past the budget is discarded - its assertions are rolled back, so
   the next attempt decides on its own. Returns false when it was too slow. */
static bool test_attempt(const Test *test, long long *elapsed_out, bool force_real_windows)
{
    TestContext* ctx = test_context();
    test_context_reset(ctx); /* Also resets config to defaults */
    /* Windows are stand-ins from the app's mock table, unless `--real-windows` was
       given or the test is registered with a *_REAL_* macro. doc/win-wrappers.md. */
    test_context_app(ctx)->fake_windows = !(force_real_windows || test->real_windows);
    Config* cfg = app_config(test_context_app(ctx));
    config_set(cfg, "default-zoom-image",     "100");
    config_set(cfg, "default-zoom-animation", "100");
    config_set(cfg, "default-zoom-video",     "100");
    config_set(cfg, "video-hardware-decode",  "none");
    /* The media pane is composed by the CPU in every test but the ones that turn
       the GPU path on themselves. */
    test_config_gpu_off(cfg);
    /* The bar takes client area from the media: tests that measure the display area
       from the client size set the visibility themselves. */
    config_set(cfg, "control-bar-visibility", "never");
    test_config_set_int(cfg, "preload-prev-count", 0);
    test_config_set_int(cfg, "preload-next-count", 0);
    test_config_set_int(cfg, "preload-threads", 0);
    /* No test touches the position database unless it asks for it. */
    config_set(cfg, "remember-video-position", "false");
    config_set(cfg, "remember-text-position",  "false");
    config_set(cfg, "remember-layer-visibility", "false");
    config_set(cfg, "preserve-access-time", "false");
    /* Every test starts from a lone file: the ones that walk a folder set their
       own fallback order. */
    config_set(cfg, "view-order-fallback", "none");

    int failures_before = ctx->failure_count;
    gle_warnif(!QueryPerformanceCounter(&ctx->test_start));

    run_test(ctx, test);

    long long elapsed = live_elapsed_ms();
    *elapsed_out = elapsed;

    if (elapsed > TEST_BUDGET_MS) {
        ctx->failure_count = failures_before;
        return false;
    }
    return true;
}

/* Filter helpers: an empty list matches everything. */
static bool int_in_list(const int* list, int count, int value)
{
    for (int i = 0; i < count; ++i) if (list[i] == value) return true;
    return false;
}

static bool string_in_list(const char** list, int count, const char* value)
{
    for (int i = 0; i < count; ++i) if (strcmp(list[i], value) == 0) return true;
    return false;
}

void test_run_one(const Test* test, bool force_real_windows)
{
    TestContext* ctx = test_context_init(test->id);
    long long ms[TEST_BUDGET_ATTEMPTS] = {0};
    int attempts = 0;
    bool inside_budget = false;

    /* A test that runs past its budget is re-run (up to
       TEST_BUDGET_ATTEMPTS times in total) and only failed if every
       attempt is slow. */
    for (int attempt = 1; attempt <= TEST_BUDGET_ATTEMPTS; ++attempt) {
        /* A clean slate: every system's state, then the documented defaults.
           The zoom pin keeps the composite 1:1, so pixel probes can compare a
           screen pixel with a media pixel directly; the zoom and pan tests set
           their own mode. */
        if (!test_attempt(test, &ms[attempts], force_real_windows)) {
            if (!test_budget_is_last_attempt(attempt)) {
                test_context_printf("WARN  %-8s %-42s attempt %d/%d ran past the budget "
                                    "(%lld ms > %d ms): re-running\n",
                                    test->id, test->name, attempt, TEST_BUDGET_ATTEMPTS,
                                    ms[attempts], TEST_BUDGET_MS);
                fflush(stdout);
            }
        } else {
            inside_budget = true;
        }
        attempts++;
        if (inside_budget) break;
    }

    if (!inside_budget) {
        char* why = heap_format("budget exceeded on all %d attempts: "
                                "%lld ms, %lld ms, %lld ms (limit %d ms)",
                                attempts, ms[0], ms[1], ms[2], TEST_BUDGET_MS);
        record_failure(why);
        free(why);
    }

    test_track_increment_run();
    if (ctx->failure_count == 0) {
        if (attempts > 1) {
            test_track_increment_rerun();
            long long slowest = 0;
            for (int i = 0; i < attempts - 1; ++i)
                if (ms[i] > slowest) slowest = ms[i];

            test_context_printf("WARN  %-8s %-42s passed on attempt %d/%d: %d earlier "
                                "attempt(s) ran past the budget (slowest %lld ms > %d ms)\n",
                                test->id, test->name, attempts, TEST_BUDGET_ATTEMPTS,
                                attempts - 1, slowest, TEST_BUDGET_MS);
            test_context_printf("      Re-running a slow test is allowed and does not "
                                "count as a failure, but it should be avoided: fix the "
                                "test so it fits the budget.\n");
            fflush(stdout);
        }
        if (test_verbose_logging())
            test_context_printf("PASS %-8s %-42s (%lld ms)\n",
                                test->id, test->name, ms[attempts - 1]);
        test_track_increment_pass();
    } else {
        test_track_increment_failures(ctx->failure_count);
    }
    test_context_flush(ctx);
    test_context_fini(ctx);
}

/* ---------------------------------------------------------------- the test pool
   The filtered tests sit in one list; every worker takes the next pending test,
   runs it, then takes the next one. `last_take` is the stall anchor: the hand-out
   happens right after a test finished, so the join gives up 20 s after the last
   test finished, not 20 s after the list ran out.
   ---------------------------------------------------------------- */

#define TEST_JOIN_TIMEOUT_MS  15000  /* no test handed out for this long: stalled */
#define TEST_STALL_EXIT_CODE  7

typedef struct TestPool {
    const Test** tests;          /* [owned] [1..1] [0..count] the filtered tests */
    int count;                   /* tests in `tests` */
    int next;                    /* index of the next test to hand out */
    char* running;               /* [owned] [1..1] [0..count] non-zero while it runs */
    int running_count;           /* tests in progress right now */
    int solo_running;            /* > 0 while a solo test is in progress */
    int worker_count;            /* threads feeding the pool */
    bool force_real_windows;     /* every test of this run uses system windows */
    CRITICAL_SECTION lock;       /* [lock] next, running, running_count, last_take */
    LARGE_INTEGER last_take;     /* QPC reading of the most recent hand-out */
    HANDLE drain;                /* [owned] [1..1] set while no test is running */
} TestPool;

static void test_pool_init(TestPool* pool, const Test** tests, int count, int workers,
                           bool force_real_windows)
{
    app_assert(pool != NULL);
    memset(pool, 0, sizeof(*pool));
    pool->tests        = tests;
    pool->count        = count;
    pool->worker_count = workers;
    pool->force_real_windows = force_real_windows;
    pool->running      = calloc((size_t)count, sizeof(char));
    pool->drain        = CreateEvent(NULL, TRUE, TRUE, NULL);
    app_assert(pool->drain != NULL);
    InitializeCriticalSection(&pool->lock);
    gle_warnif(!QueryPerformanceCounter(&pool->last_take));
}

static void test_pool_fini(TestPool* pool)
{
    DeleteCriticalSection(&pool->lock);
    if (pool->drain) CloseHandle(pool->drain);
    free(pool->running);
    free(pool->tests);
}

/* The next pending test, or -1 when the list is exhausted. Handing one out is
   what resets the stall timer. A solo test - one that counts a process-wide
   resource - is handed out only when the pool is empty, and nothing is handed
   out while it runs, so the workers waiting for it are blocked on `drain`. */
static int test_pool_take(TestPool* pool)
{
    for (;;) {
        EnterCriticalSection(&pool->lock);
        if (pool->next >= pool->count) {
            LeaveCriticalSection(&pool->lock);
            return -1;
        }
        bool solo_next = pool->tests[pool->next]->solo;
        if (pool->solo_running || (solo_next && pool->running_count > 0)) {
            LeaveCriticalSection(&pool->lock);
            WaitForSingleObject(pool->drain, INFINITE);
            continue;
        }
        int idx = pool->next++;
        pool->running[idx]    = 1;
        pool->running_count++;
        if (pool->tests[idx]->solo) pool->solo_running = 1;
        ResetEvent(pool->drain);
        gle_warnif(!QueryPerformanceCounter(&pool->last_take));
        LeaveCriticalSection(&pool->lock);
        return idx;
    }
}

static void test_pool_finish(TestPool* pool, int idx)
{
    EnterCriticalSection(&pool->lock);
    pool->running[idx]    = 0;
    pool->running_count--;
    if (pool->tests[idx]->solo) pool->solo_running = 0;
    if (pool->running_count == 0) SetEvent(pool->drain);
    LeaveCriticalSection(&pool->lock);
}

static DWORD WINAPI test_pool_worker(void* arg)
{
    TestPool* pool = (TestPool*)arg;

    /* OLE is per thread: a worker that registers a drop target needs its own
       OleInitialize, the main thread's does not cover it. */
    bool ole = SUCCEEDED(OleInitialize(NULL));
    TRACE_THREAD_CRASHES_BEGIN();
    for (;;) {
        int idx = test_pool_take(pool);
        if (idx < 0) break;
        test_run_one(pool->tests[idx], pool->force_real_windows);
        test_pool_finish(pool, idx);
    }
    TRACE_THREAD_CRASHES_END("test worker thread");
    if (ole) OleUninitialize();
    util_thread_shutdown();   /* this thread's last-error slot */
    return 0;
}

#ifdef _DEBUG
static void dump_thread_stacks(void);
#endif

/* Joins the workers one exit at a time: the wait ends as soon as any worker is
   done, and lasts at most as long as the stall deadline leaves. A hand-out moves
   that deadline, so a run is declared stalled only when no test was handed out for
   TEST_JOIN_TIMEOUT_MS while a worker is still inside one. The stuck tests are
   listed and the run ends with TEST_STALL_EXIT_CODE; tests that were never handed
   out are not part of that list. */
static void test_pool_join(TestPool* pool, HANDLE* workers)
{
    LARGE_INTEGER freq;
    gle_warnif(!QueryPerformanceFrequency(&freq));
    if (freq.QuadPart <= 0) freq.QuadPart = 1;

    int live = pool->worker_count;
    while (live > 0) {
        EnterCriticalSection(&pool->lock);
        LARGE_INTEGER now;
        gle_warnif(!QueryPerformanceCounter(&now));
        long long left_ms = TEST_JOIN_TIMEOUT_MS
                          - (now.QuadPart - pool->last_take.QuadPart) * 1000 / freq.QuadPart;
        if (left_ms <= 0) {
            printf("\ntest workers stalled: no test handed out for %d s, %d test(s) still running\n",
                   TEST_JOIN_TIMEOUT_MS / 1000, pool->running_count);
            for (int i = 0; i < live; ++i)
                SuspendThread(workers[i]);
            for (int i = 0; i < pool->count; ++i)
                if (pool->running[i])
                    printf("  still running: %-8s %-42s\n",
                           pool->tests[i]->id, pool->tests[i]->name);
            printf("Thread dump:\n");
            fflush(stdout);
#ifdef _DEBUG
            dump_thread_stacks();
#endif
            ExitProcess(TEST_STALL_EXIT_CODE);
        }
        LeaveCriticalSection(&pool->lock);

        if (IsDebuggerPresent()) left_ms = INFINITE; /* For when a human is debugging */
        DWORD done = WaitForMultipleObjects(live, workers, FALSE, (DWORD)left_ms);
        gle_warnif(done == WAIT_FAILED);
        if (done >= WAIT_OBJECT_0 && done < WAIT_OBJECT_0 + (DWORD)live) {
            int idx = (int)(done - WAIT_OBJECT_0);   /* the worker that just exited */
            gle_warnif(!CloseHandle(workers[idx]));
            memmove(&workers[idx], &workers[idx + 1],
                    (size_t)(live - idx - 1) * sizeof(HANDLE));   /* keep the live handles contiguous */
            --live;
        }
        /* WAIT_TIMEOUT: the deadline passed; the next pass re-reads it, which a
           late hand-out may have moved. */
    }
}

void test_run_all_impl(const int* phases, int phase_count,
                       const char** only_ids, int only_count, int threads,
                       bool real_windows)
{
    app_assert(threads >= 1);

    /* Collect everything the filter matched: the pool is what the workers pull from. */
    int total = 0;
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test)
            if ((phase_count == 0 || int_in_list(phases, phase_count, g_tables[t].phase)) &&
                (only_count == 0 || string_in_list(only_ids, only_count, test->id)))
                ++total;

    const Test** list = malloc((size_t)total * sizeof(const Test*));
    int n = 0;
    for (int t = 0; t < (int)countof(g_tables); ++t) {
        if (phase_count > 0 && !int_in_list(phases, phase_count, g_tables[t].phase)) continue;
        for (const Test* test = g_tables[t].tests; test->id; ++test) {
            if (only_count > 0 && !string_in_list(only_ids, only_count, test->id)) continue;
            list[n++] = test;
        }
    }
    app_assert(n == total);
    if (n) test_private_clean();

    /* A worker with no test left to take would only sit idle. */
    int workers = threads < n ? threads : n;
    if (workers < 1) workers = 1;

    TestPool pool;
    test_pool_init(&pool, list, n, workers, real_windows);

    HANDLE* handles = malloc((size_t)workers * sizeof(HANDLE));
    for (int i = 0; i < workers; ++i) {
        HANDLE h = CreateThread(NULL, 0, test_pool_worker, &pool, 0, NULL);
        if (!h) {
            char* why = win_error_text(GetLastError());
            printf("test worker %d could not be started (error %s): it runs on the main thread\n",
                   i + 1, why);
            free(why);
            fflush(stdout);
            test_pool_worker(&pool);   /* the remaining tests still get run */
        }
        handles[i] = h;
    }

    test_pool_join(&pool, handles);
    free(handles);
    test_pool_fini(&pool);
}

/* The report: the header line and the closing summary are always printed, a
   `FAIL` line always accompanies an assertion failure, a `WARN` line marks a test
   that needed a re-run, and a `PASS` line per test only when `verbose` is set. */
int test_run_all(const int* phases, int phase_count,
                 const char** only_ids, int only_count, int times, int threads,
                 bool real_windows)
{
    app_assert(times >= 1);
    app_assert(threads >= 1);

    printf("self-test suite: %d test(s). Running %d times on %d thread(s)\n",
           test_total(), times, threads);
    fflush(stdout);

    for (int run = 1; run <= times; ++run) {
        if (times > 1) { printf("run %d of %d\n", run, times); fflush(stdout); }

        test_run_all_impl(phases, phase_count, only_ids, only_count, threads, real_windows);
        fflush(stdout);

        /* A failing run, or one where the filter matched nothing, ends the loop. */
        if (test_track_get_failures() > 0 || test_track_get_run() == 0) break;
    }

    printf("\n");
    if (test_track_get_run() == 0) {
        printf("no test matched the filter (phase=");
        for (int i = 0; i < phase_count; ++i) printf(i ? ",%d" : "%d", phases[i]);
        if (phase_count == 0) printf("any");
        printf(", id=");
        for (int i = 0; i < only_count; ++i) printf(i ? ",%s" : "%s", only_ids[i]);
        if (only_count == 0) printf("any");
        printf(")\n");
        return 2;
    }

    if (test_track_get_rerun())
        printf("%d test(s) needed a re-run to stay inside the budget\n", test_track_get_rerun());

    int failures = test_track_get_failures();
    if (failures == 0) {
        printf("ALL TESTS PASSED (%d)\n", test_track_get_run());
        return 0;
    }

    printf("%d assertion(s) failed, %d test(s) passed\n", failures, test_track_get_pass());
    return 1;
}

void test_list(void)
{
    printf("%d test(s):\n", test_total());
    for (int t = 0; t < (int)countof(g_tables); ++t)
        for (const Test* test = g_tables[t].tests; test->id; ++test)
            printf("  %-8s  phase %2d  %s\n", test->id, g_tables[t].phase, test->name);
    fflush(stdout);
}



/* ====================================================================================
      Test/debug runtime helpers (written by a human -- NO UNSOLICITED EDITS)
   ==================================================================================== */

#include <windows.h>
#include <dbghelp.h>

#pragma comment(lib, "dbghelp")

static void safe_print(const char *s)
{
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, (DWORD)lstrlenA(s), &written, NULL);
    OutputDebugStringA(s);
}

/* Minimal unsigned-to-hex for the safe printer */
static void safe_print_x(unsigned long long v)
{
    char buf[24];
    int i = (int)sizeof(buf) - 1;
    buf[i--] = '\0';
    do {
        int nibble = (v % 16);
        buf[i--] = nibble < 10 ? (char)('0' + nibble) : (char)('A' + nibble - 10);
        v /= 16;
    } while (v);
    safe_print(&buf[i + 1]);
}


static void print_stack(PCONTEXT ctx)
{
    HANDLE process = GetCurrentProcess();
    HANDLE thread  = GetCurrentThread();

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    if (!SymInitialize(process, NULL, TRUE)) {
        safe_print("  (SymInitialize failed - no symbols available)\n");
        return;
    }

    STACKFRAME64 frame;
    ZeroMemory(&frame, sizeof(frame));
    DWORD machine;
#ifdef _WIN64
    machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset    = ctx->Rip;
    frame.AddrFrame.Offset = ctx->Rbp;
    frame.AddrStack.Offset = ctx->Rsp;
#else
    machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset    = ctx->Eip;
    frame.AddrFrame.Offset = ctx->Ebp;
    frame.AddrStack.Offset = ctx->Esp;
#endif
    frame.AddrPC.Mode    = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;

    for (int i = 0; i < 62; i++) {
        if (!StackWalk64(machine, process, thread, &frame, ctx,
                         NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL))
            break;
        DWORD64 pc = frame.AddrPC.Offset;
        if (pc == 0) break;

        char line[512];
        DWORD64 base = SymGetModuleBase64(process, pc);
        char modname[MAX_PATH] = "?";
        if (base != 0 &&
            GetModuleFileNameA((HMODULE)(uintptr_t)base, modname, MAX_PATH) == 0)
            lstrcpyA(modname, "?");

        char symbuf[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *sym = (SYMBOL_INFO *)symbuf;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen   = 255;
        DWORD64 disp64 = 0;
        const char *func = "(no symbol)";
        DWORD64 funcdisp = 0;
        if (SymFromAddr(process, pc, &disp64, sym)) {
            func     = sym->Name;
            funcdisp = disp64;
        }

        IMAGEHLP_LINE64 il;
        ZeroMemory(&il, sizeof(il));
        il.SizeOfStruct = sizeof(il);
        DWORD disp32 = 0;
        if (SymGetLineFromAddr64(process, pc, &disp32, &il))
            _snprintf(line, sizeof(line), "  #%-2d 0x%016llX  %s!%s+0x%llX  (%hs:%lu)\n",
                      i, pc, test_simplify_file(modname), func, funcdisp, test_simplify_file(il.FileName), il.LineNumber);
        else
            _snprintf(line, sizeof(line), "  #%-2d 0x%016llX  %s!%s+0x%llX\n",
                      i, pc, test_simplify_file(modname), func, funcdisp);
        safe_print(line);
    }
    SymCleanup(process);
}

static void _test_report_context(PCONTEXT context)
{
    const TestContext* ctx = test_try_getcontext();
    if (ctx && ctx->failure_pred && ctx->failure_thread == GetCurrentThreadId()) {
        /* In case the assertion failure happened while trying to evaluate the message-
           arguments of an `expect()` -- since evaluation of those arguments is a rarely
           traveled code-path (after all: tests don't usually fail, and even if they do:
           most expect()-expression have never failed), we explicitly include information
           about the context of the failing expect()-call here. That way, even if failure
           messages cannot be constructed, we still print as much information as we have,
           to make debugging as straight-format as possible. */
        printf("  FAIL  %-8s <unable to construct message>\n"
               "%s(%d): while evaluating message arguments of `expect(%s, ...)`:\n",
               ctx->current_id, ctx->failure_file, ctx->failure_line, ctx->failure_pred);
    }
    if (context)
        print_stack(context);
}

/* Windows exception codes named in the crash report. */
static const char* exception_name(DWORD code)
{
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:         return "ACCESS_VIOLATION";
        case EXCEPTION_DATATYPE_MISALIGNMENT:    return "DATATYPE_MISALIGNMENT";
        case EXCEPTION_BREAKPOINT:               return "BREAKPOINT";
        case EXCEPTION_SINGLE_STEP:              return "SINGLE_STEP";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_FLT_DENORMAL_OPERAND:     return "FLT_DENORMAL_OPERAND";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_FLT_INEXACT_RESULT:       return "FLT_INEXACT_RESULT";
        case EXCEPTION_FLT_INVALID_OPERATION:    return "FLT_INVALID_OPERATION";
        case EXCEPTION_FLT_OVERFLOW:             return "FLT_OVERFLOW";
        case EXCEPTION_FLT_STACK_CHECK:          return "FLT_STACK_CHECK";
        case EXCEPTION_FLT_UNDERFLOW:            return "FLT_UNDERFLOW";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW:             return "INT_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION:         return "PRIV_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR:            return "IN_PAGE_ERROR";
        case EXCEPTION_ILLEGAL_INSTRUCTION:      return "ILLEGAL_INSTRUCTION";
        case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "NONCONTINUABLE_EXCEPTION";
        case EXCEPTION_STACK_OVERFLOW:           return "STACK_OVERFLOW";
        case EXCEPTION_INVALID_DISPOSITION:      return "INVALID_DISPOSITION";
        case EXCEPTION_GUARD_PAGE:               return "GUARD_PAGE";
        case EXCEPTION_INVALID_HANDLE:           return "INVALID_HANDLE";
        case CONTROL_C_EXIT:                     return "CONTROL_C_EXIT";
        default:                                 return "UNKNOWN_EXCEPTION";
    }
}

void _test_context_flush_safe(TestContext* ctx)
{
    if (!ctx->_out.len) return;
    (void)WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), ctx->_out.data,
                    (DWORD)ctx->_out.len, NULL, NULL);
    ctx->_out.data[ctx->_out.len] = '\0';
    OutputDebugStringA(ctx->_out.data);
}

int _test_exception_filter(const char* thread_name, /*DWORD*/unsigned long code, void *info)
{
    PEXCEPTION_POINTERS ptrs = (PEXCEPTION_POINTERS)info;
    TestContext* ctx = test_try_getcontext();
    _test_subsystem_output_lock(); /* Prevent other test reports. */
    if (ctx)
        _test_context_flush_safe(ctx); /* Print any partial output of failing test */
    _test_report_context(ptrs->ContextRecord);
    /* For access violations, show whether it was a bad read/write and where */
    if (code == EXCEPTION_ACCESS_VIOLATION && ptrs && ptrs->ExceptionRecord &&
        ptrs->ExceptionRecord->NumberParameters >= 2) {
        safe_print(ptrs->ExceptionRecord->ExceptionInformation[0] ? "Attempted to WRITE to address 0x"
                                                                  : "Attempted to READ address 0x");
        safe_print_x((unsigned long long)ptrs->ExceptionRecord->ExceptionInformation[1]);
        safe_print("\n");
    }

    if (stubs_active()) {
        if (!thread_name) { /* Main thread... */
           const char* last_test = ctx ? ctx->current_id : NULL;
           if (last_test && !*last_test) last_test = NULL;
           if (!last_test) last_test = "before first test / after last test";
            printf("self-test aborted at <%s>: exception 0x%08lx (%s)\n",
                   last_test, (unsigned long)code, exception_name(code));
        } else {
            printf("self-test aborted due to crash in thread <%s>: exception 0x%08lx (%s)\n",
                   thread_name, (unsigned long)code, exception_name(code));
        }
        printf("subsequent tests are skipped.\n");
        fflush(stdout);
        if (!IsDebuggerPresent())
            ExitProcess(3);
    } else {
        if (!thread_name) thread_name = "main thread";
        printf("Unhandled exception in thread '%s': exception 0x%08lx (%s)\n",
               thread_name, (unsigned long)code, exception_name(code));
    }

    fflush(stdout);
    if (!IsDebuggerPresent())
        gle_warnif(!app_MessageBoxW(test_app(), NULL, L"Attach debugger", L"Media viewer (CRASH)", MB_OK | MB_ICONERROR));
    _test_subsystem_output_unlock();
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Invariant check (app_assert): prints the failing expression, the source
   location and the test that was running. In self-test mode the run stops
   there; otherwise the message goes to a dialog and the process breaks
   into the debugger. */
__declspec(noreturn) void _app_assert(const char* expr, const char* file, int line, const char* func)
{
    CONTEXT ctx;
    RtlCaptureContext(&ctx);
    const char* last_test = NULL;
    if (stubs_active()) {
        TestContext* ctx = test_try_getcontext();
        const char* last_test = ctx ? ctx->current_id : NULL;
        if (!last_test) last_test = "before first test / after last test / in other thread";
        _test_subsystem_output_lock(); /* Prevent other test reports. */
        if (ctx)
            _test_context_flush_safe(ctx); /* Print any partial output of failing test */
    }
restart:
#define MSG_FMT  "%s(%d): %s: assertion failure%s%s%s: %s\n"
#define MSG_ARGS file, line, func,                  \
                 last_test ? " during test <" : "", \
                 last_test ? last_test : "",        \
                 last_test ? ">" : "", expr
    _test_report_context(&ctx);
    printf(MSG_FMT, MSG_ARGS);
    if (stubs_active()) {
        printf("subsequent tests were skipped\n");
        fflush(stdout);
        if (!IsDebuggerPresent())
            ExitProcess(6);
    }
    if (!IsDebuggerPresent())
        show_messagebox(MSG_FMT, MSG_ARGS);
    __debugbreak(); /* Let a human attach a debugger */
    goto restart; /* Re-print message (now presumably piped to debugger stdout) */
#undef MSG_FMT
#undef MSG_ARGS
}

#ifdef _DEBUG
static void gle_output_string(const char* s)
{
    if (!s) return;
    OutputDebugStringA(s);
    if (stubs_active()) test_context_printf("%s", s);
}

static void gle_output_int(int v)
{
    char buf[128]; // Enough for any sizeof(int)
    sprintf(buf, "%d", v);
    gle_output_string(buf);
}

void _gle_emit_warning(const char* expr, const char* file, int line, const char* func)
{
    DWORD err = GetLastError();
    if (err == 0)
        return; /* Deal with functions that return error-values but don't set errors. */
    if (!stubs_active() && !IsDebuggerPresent())
        return;
    if (stubs_active()) _test_subsystem_output_lock();
    gle_output_string("[warn:");
    const TestContext* ctx = test_try_getcontext();
    if (ctx) {
        gle_output_string(ctx->current_id);
        gle_output_string(":");
    }
    gle_output_string(test_simplify_file(file));
    gle_output_string(":");
    gle_output_int(line);
    if (func) {
        gle_output_string(":");
        gle_output_string(func);
    }
    gle_output_string("]: unexpected error in 'gle_warnif(");
    gle_output_string(expr);
    gle_output_string(")': ");
    char *gle_message = win_error_text(err);
    gle_output_string(gle_message);
    free(gle_message);
    gle_output_string("\n");
    if (stubs_active()) _test_subsystem_output_unlock();
}


#include <tlhelp32.h>

static void dump_thread_stacks(void)
{
    DWORD pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        char* why = win_error_text(GetLastError());
        printf("snapshot failed: %s\n", why);
        fflush(stdout);
        free(why);
        return;
    }

    THREADENTRY32 te;
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != GetCurrentThreadId()) {
                HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
                if (!th) {
                    char* why = win_error_text(GetLastError());
                    printf("  OpenThread(%lu) failed: %s\n", te.th32ThreadID, why);
                    fflush(stdout);
                    free(why);
                } else {
                    printf("Thread %lu (%#lx):\n", te.th32ThreadID, te.th32ThreadID);
                    fflush(stdout);
                    CONTEXT c;
                    memset(&c, 0, sizeof c);
                    c.ContextFlags = CONTEXT_FULL;
                    (void)SuspendThread(th);
                    if (GetThreadContext(th, &c)) {
                        print_stack(&c);
                    } else {
                        char *why = win_error_text(GetLastError());
                        printf("  Unable to query context: %s\n", why);
                        fflush(stdout);
                        free(why);
                    }
                    (void)ResumeThread(th);
                    (void)CloseHandle(th);
                }
            }
            te.dwSize = sizeof te;
        } while (Thread32Next(snap, &te));
    }
    (void)CloseHandle(snap);
}
#endif // _DEBUG
