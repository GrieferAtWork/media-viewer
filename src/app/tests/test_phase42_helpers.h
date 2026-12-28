#include "../application_windows.h"
#ifndef APP_TESTS_TEST_PHASE42_HELPERS_H
#define APP_TESTS_TEST_PHASE42_HELPERS_H

#include "test_core.h"
#include "fixtures.h"

#include "../config.h"
#include "../gpu.h"
#include "../image.h"
#include "../media.h"
#include "../render.h"
#include "../scale.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Shared phase-42 helpers: the pane of a window, its client rect, the pixels
 * the device last drew, and the comparison of those pixels with the CPU
 * composite's own picture of the same view. doc/gpu.md.
 * -------------------------------------------------------------------------- */

static GpuRenderer* pane_of(Window* win) { return render_gpu_visible(window_render(win)); }

static void gpu_on(Window* win)
{
    window_app(win)->gpu_test_enabled = true;   /* gpu_create takes a device for these tests only */
    config_set(window_config(win), "image-gpu-rendering",     "d3d11");
    config_set(window_config(win), "animation-gpu-rendering", "d3d11");
    config_set(window_config(win), "video-gpu-rendering",     "d3d11");
}

static void gpu_off(Window* win)
{
    test_config_gpu_off(window_config(win));
}

/* Repaint and drain the queue so the pane has drawn its frame. */
static void pane_redraw(Window* win)
{
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* The media rect the composite just used, in the window's client coordinates. */
static void media_rect(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    test_media_display_rect(render_media(window_render(win)), x0, y0, x1, y1);
}

/* Where the pane window actually sits, in the window's client coordinates. */
static void pane_client_rect(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    GpuRenderer* gpu = pane_of(win);
    *x0 = *y0 = *x1 = *y1 = 0;
    if (!gpu) return;
    RECT screen;
    gle_warnif(!app_GetWindowRect(test_app(), gpu_window(gpu), &screen));
    POINT a = { screen.left, screen.top }, b = { screen.right, screen.bottom };
    gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &a));
    gle_warnif(!app_ScreenToClient(test_app(), window_handle(win), &b));
    *x0 = a.x; *y0 = a.y; *x1 = b.x; *y1 = b.y;
}

/* The display area: the region of the client the media pane window covers. */
static void display_area(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    *x0 = areas.display.left;  *y0 = areas.display.top;
    *x1 = areas.display.right; *y1 = areas.display.bottom;
}

/* The pixels the device last drew, sized to the display area. Caller frees. */
static pixel_bgra* device_pixels(Window* win, int* w, int* h)
{
    GpuRenderer* gpu = pane_of(win);
    *w = *h = 0;
    if (!gpu) return NULL;
    /* The pane is presented by render_commit, the call the window's paint
     * handler makes; the harness reads the scene buffer without going through it. */
    render_commit(window_render(win));
    return test_gpu_read_pixels(gpu, w, h);
}

/* One pixel of a device capture taken at the origin (ax0, ay0). */
static pixel_bgra dev_pixel(const pixel_bgra* dev, int w, int ax0, int ay0, int x, int y)
{
    return dev[(size_t)(y - ay0) * (size_t)w + (size_t)(x - ax0)];
}

/* A Frame over pixels the caller owns: the review image of a device capture is
 * the picture the pane drew, not the CPU composite. */
static Frame frame_view(const pixel_bgra* px, int w, int h)
{
    Frame f;
    f.w    = w;
    f.h    = h;
    f.bgra = (pixel_bgra*)px;
    return f;
}

/* The pixels the device drew compared with the same rect of a captured frame.
 * `dev` covers the display area starting at (ax0, ay0). The message is a format. */
static void expect_device_matches_frame(const Frame* screen, int ax0, int ay0,
                                        const pixel_bgra* dev, int w, int h,
                                        int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    if (!dev || w <= 0 || h <= 0) { expect(false, "%s: the device drew no pixels", what); free(what); return; }

    Frame d = frame_view(dev, w, h);
    Frame s = { screen->w, screen->h, screen->bgra };
    expect_region_like_rgb(&d, 0, 0, w - 1, h - 1, &s, ax0, ay0, tolerance, "%s", what);
    free(what);
}

/* The picture the pane shows against the one the CPU composite paints for the
 * same view: the device is put aside for the reference capture. Both sides are
 * refined to completion first, so the comparison is of finished pictures. */
static void expect_device_like_cpu(Window* win, int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    Render* r = window_render(win);

    gpu_off(win);
    ui_invalidate(r);
    test_input_pump(win);
    Frame* cpu = test_frame_capture(win, r);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    gpu_on(win);
    ui_invalidate(r);
    test_input_pump(win);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(w == ax1 - ax0 && h == ay1 - ay0, "%s: the pane is %dx%d of a %dx%d display area",
           what, w, h, ax1 - ax0, ay1 - ay0);
    expect_device_matches_frame(cpu, ax0, ay0, dev, w, h, tolerance, "%s", what);

    free(dev);
    free(what);
    test_frame_free(cpu);
}

/* The pane window covers the display area exactly: same place, same size. */
static void expect_pane_on_the_display_area(Window* win, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "%s: the window has no media pane", what);
    if (!gpu) { free(what); return; }

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);
    expect(px0 == ax0 && py0 == ay0 && px1 == ax1 && py1 == ay1,
           "%s: the pane sits at %d,%d..%d,%d of the display area %d,%d..%d,%d",
           what, px0, py0, px1, py1, ax0, ay0, ax1, ay1);
    free(what);
}

/* Every pixel a transparent media leaves inside the media rect must be the
 * backdrop tile that the screen position falls in: the checker does not move.
 * `dev` is a capture of the display area at (ax0, ay0). */
static void expect_backdrop_is_the_checker(Window* win, const pixel_bgra* dev,
                                           int dev_w, int dev_h, int ax0, int ay0,
                                           int x0, int y0, int x1, int y1,
                                           const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    const Config* cfg = window_config(win);
    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    if (!dev || dev_w <= 0 || dev_h <= 0) { expect(false, "%s: the device drew no pixels", what); free(what); return; }
    if (x0 < ax0) x0 = ax0;
    if (y0 < ay0) y0 = ay0;
    if (x1 > ax0 + dev_w) x1 = ax0 + dev_w;
    if (y1 > ay0 + dev_h) y1 = ay0 + dev_h;
    if (x1 <= x0 || y1 <= y0) { expect(false, "%s: the media rect is empty", what); free(what); return; }

    int rw = x1 - x0, rh = y1 - y0;
    pixel_bgra* want = (pixel_bgra*)calloc((size_t)rw * (size_t)rh, sizeof(pixel_bgra));
    if (!want) { expect(false, "%s: out of memory for the expected backdrop", what); free(what); return; }
    for (int y = 0; y < rh; ++y)
        for (int x = 0; x < rw; ++x)
            want[(size_t)y * (size_t)rw + (size_t)x] =
                color_bgr_aspixel(test_media_bg_colour(&bg, x0 + x, y0 + y), 255);

    Frame d = frame_view(dev, dev_w, dev_h);
    Frame e = { rw, rh, want };
    expect_region_like_rgb(&d, x0 - ax0, y0 - ay0, x1 - ax0 - 1, y1 - ay0 - 1,
                           &e, 0, 0, 0, "%s", what);
    free(want);
    free(what);
}

/* The pane's picture against the CPU composite's picture of the same area, for a
 * pane that is only part of the display area. The device is put aside for the
 * reference capture. */
static void expect_pane_like_cpu(Window* win, int tolerance, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    Render* r = window_render(win);

    gpu_off(win);
    ui_invalidate(r);
    test_input_pump(win);
    Frame* cpu = test_frame_capture(win, r);

    gpu_on(win);
    ui_invalidate(r);
    test_input_pump(win);

    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(cpu != NULL && dev != NULL && w == px1 - px0 && h == py1 - py0,
           "%s: the pane drew %dx%d of its %dx%d area", what, w, h, px1 - px0, py1 - py0);
    if (cpu && dev && w > 0 && h > 0) {
        Frame d = frame_view(dev, w, h);
        expect_region_like_rgb(&d, 0, 0, w - 1, h - 1, cpu, px0, py0, tolerance, "%s", what);
    }

    free(dev);
    test_frame_free(cpu);
    free(what);
}

/* No texel of the media rect the device drew may be transparent or the backdrop
 * colour that screen position falls in. Fails on the first one and writes the
 * pane's picture with the rect and the texel marked. */
static void expect_no_backdrop_texels(Window* win, const pixel_bgra* dev, int dev_w, int dev_h,
                                      int ax0, int ay0, int x0, int y0, int x1, int y1,
                                      const MediaBg* bg, const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    if (!dev || dev_w <= 0 || dev_h <= 0) { expect(false, "%s: the device drew no pixels", what); free(what); return; }

    if (x0 < ax0) x0 = ax0;
    if (y0 < ay0) y0 = ay0;
    if (x1 > ax0 + dev_w) x1 = ax0 + dev_w;
    if (y1 > ay0 + dev_h) y1 = ay0 + dev_h;
    if (x1 <= x0 || y1 <= y0) { expect(false, "%s: the media rect is empty", what); free(what); return; }

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            pixel_bgra p    = dev_pixel(dev, dev_w, ax0, ay0, x, y);
            pixel_bgra tile = color_bgr_aspixel(test_media_bg_colour(bg, x, y), 255);
            pixel_bgra body = pixel_bgra_of(pixel_bgra_getb(p), pixel_bgra_getg(p),
                                           pixel_bgra_getr(p), 0);
            if (pixel_bgra_geta(p) >= 255 && body != tile) continue;

            expect(false, "%s: texel (%d,%d) is %d,%d,%d,%d; the backdrop there is %d,%d,%d",
                   what, x, y, pixel_bgra_getr(p), pixel_bgra_getg(p),
                   pixel_bgra_getb(p), pixel_bgra_geta(p),
                   pixel_bgra_getr(tile), pixel_bgra_getg(tile), pixel_bgra_getb(tile));
            Frame d = frame_view(dev, dev_w, dev_h);
            test_failure_image(&d, x0 - ax0, y0 - ay0, x1 - ax0 - 1, y1 - ay0 - 1,
                               x - ax0, y - ay0);
            free(what);
            return;
        }
    }

    free(what);
}

/* The source index the nearest kernel puts at screen column `d` of a view of
 * `dw` cells made from `sw` source pixels. */
static int nearest_index(int d, int sw, int dw)
{
    int s = (int)(((2LL * d + 1) * sw) / (2LL * dw));
    if (s < 0) s = 0;
    if (s >= sw) s = sw - 1;
    return s;
}

/* Every texel the pane drew inside the media rect is the media pixel the
 * nearest-sample mapping puts at that screen position: the view is neither
 * stretched nor shifted. */
static void expect_device_is_the_media_texels(Window* win, unsigned int seed,
                                              int sw, int sh, int tolerance,
                                              const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    char* what = heap_format_v(format, ap);
    va_end(ap);

    MediaRect view = test_display_rect(win);
    int x0, y0, x1, y1;
    media_rect(win, &x0, &y0, &x1, &y1);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "%s: the pane drew %dx%d of the display area %d,%d..%d,%d",
           what, w, h, ax0, ay0, ax1, ay1);
    if (!dev || w <= 0 || h <= 0) { free(dev); free(what); return; }

    int rw = x1 - x0, rh = y1 - y0;
    pixel_bgra* want = (pixel_bgra*)calloc((size_t)rw * (size_t)rh, sizeof(pixel_bgra));
    if (!want) { expect(false, "%s: out of memory for the expected texels", what); free(dev); free(what); return; }
    for (int y = 0; y < rh; ++y) {
        int sy = nearest_index(y0 + y - view.y0, sh, view.dh);
        for (int x = 0; x < rw; ++x)
            want[(size_t)y * (size_t)rw + (size_t)x] =
                fixture_expected_pixel(seed, nearest_index(x0 + x - view.x0, sw, view.dw), sy);
    }

    Frame d = frame_view(dev, w, h);
    Frame e = { rw, rh, want };
    expect_region_like_rgb(&d, x0 - ax0, y0 - ay0, x1 - ax0 - 1, y1 - ay0 - 1,
                           &e, 0, 0, tolerance, "%s", what);

    free(want);
    free(dev);
    free(what);
}

#endif /* APP_TESTS_TEST_PHASE42_HELPERS_H */
