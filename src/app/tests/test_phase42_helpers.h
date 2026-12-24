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
   Shared phase-42 helpers: the pane of a window, its client rect, the pixels
   the device last drew, and the comparison of those pixels with the CPU
   composite's own picture of the same view. doc/gpu.md.
   -------------------------------------------------------------------------- */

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
       handler makes; the harness reads the scene buffer without going through it. */
    render_commit(window_render(win));
    return test_gpu_read_pixels(gpu, w, h);
}

/* One pixel of a device capture taken at the origin (ax0, ay0). */
static pixel_bgra dev_pixel(const pixel_bgra* dev, int w, int ax0, int ay0, int x, int y)
{
    return dev[(size_t)(y - ay0) * (size_t)w + (size_t)(x - ax0)];
}

/* The largest per-channel difference between a region of a captured frame and
   the pixels the device drew into the same rect. */
static void expect_region_like(const Frame* f, int x0, int y0,
                               const pixel_bgra* dev, int w, int h,
                               int tolerance, const char* what)
{
    if (!dev) { expect(false, "%s: the device drew no pixels", what); return; }

    int worst = 0, wx = 0, wy = 0;
    pixel_bgra a = 0, b = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            pixel_bgra p = test_frame_px(f, x0 + x, y0 + y);
            pixel_bgra q = dev[y * w + x];
            int d = abs((int)pixel_bgra_getr(p) - (int)pixel_bgra_getr(q));
            int g = abs((int)pixel_bgra_getg(p) - (int)pixel_bgra_getg(q));
            int c = abs((int)pixel_bgra_getb(p) - (int)pixel_bgra_getb(q));
            if (g > d) d = g;
            if (c > d) d = c;
            if (d > worst) { worst = d; wx = x0 + x; wy = y0 + y; a = p; b = q; }
        }
    }

    expect(worst <= tolerance,
           "%s: the largest difference is %d at (%d,%d): screen %d,%d,%d, "
           "device %d,%d,%d", what, worst, wx, wy,
           pixel_bgra_getr(a), pixel_bgra_getg(a), pixel_bgra_getb(a),
           pixel_bgra_getr(b), pixel_bgra_getg(b), pixel_bgra_getb(b));
}

/* The picture the pane shows against the one the CPU composite paints for the
   same view: the device is put aside for the reference capture. Both sides are
   refined to completion first, so the comparison is of finished pictures. */
static void expect_device_like_cpu(Window* win, int tolerance, const char* what)
{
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
    expect_region_like(cpu, ax0, ay0, dev, w, h, tolerance, what);

    free(dev);
    test_frame_free(cpu);
}

/* The pane window covers the display area exactly: same place, same size. */
static void expect_pane_on_the_display_area(Window* win, const char* what)
{
    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "%s: the window has no media pane", what);
    if (!gpu) return;

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);
    int px0, py0, px1, py1;
    pane_client_rect(win, &px0, &py0, &px1, &py1);
    expect(px0 == ax0 && py0 == ay0 && px1 == ax1 && py1 == ay1,
           "%s: the pane sits at %d,%d..%d,%d of the display area %d,%d..%d,%d",
           what, px0, py0, px1, py1, ax0, ay0, ax1, ay1);
}

/* Every pixel a transparent media leaves inside the media rect must be the
   backdrop tile that the screen position falls in: the checker does not move.
   `dev` is a capture of the display area at (ax0, ay0). */
static void expect_backdrop_is_the_checker(Window* win, const pixel_bgra* dev,
                                           int dev_w, int dev_h, int ax0, int ay0,
                                           int x0, int y0, int x1, int y1,
                                           const char* what)
{
    const Config* cfg = window_config(win);
    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    if (x0 < ax0) x0 = ax0;
    if (y0 < ay0) y0 = ay0;
    if (x1 > ax0 + dev_w) x1 = ax0 + dev_w;
    if (y1 > ay0 + dev_h) y1 = ay0 + dev_h;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            pixel_bgra want = color_bgr_aspixel(media_bg_colour(&bg, x, y), 255);
            pixel_bgra got  = dev_pixel(dev, dev_w, ax0, ay0, x, y);
            expect(got == want,
                   "%s: pane pixel (%d,%d) is %d,%d,%d, the backdrop at screen (%d,%d) is %d,%d,%d",
                   what, x, y, pixel_bgra_getr(got), pixel_bgra_getg(got), pixel_bgra_getb(got),
                   x, y,
                   pixel_bgra_getr(want), pixel_bgra_getg(want), pixel_bgra_getb(want));
        }
    }
}

/* Inside the media rect, how many pixels are transparent and how many are one of
   the media background's colours. `dev` is a capture of the display area. */
static void count_media_backdrop(Window* win, const pixel_bgra* dev, int dev_w, int dev_h,
                                 int ax0, int ay0, int x0, int y0, int x1, int y1,
                                 const MediaBg* bg, int* transparent, int* backdrop,
                                 int* first_x, int* first_y)
{
    *transparent = 0; *backdrop = 0; *first_x = 0; *first_y = 0;
    if (!dev || dev_w <= 0 || dev_h <= 0) return;

    if (x0 < ax0) x0 = ax0;
    if (y0 < ay0) y0 = ay0;
    if (x1 > ax0 + dev_w) x1 = ax0 + dev_w;
    if (y1 > ay0 + dev_h) y1 = ay0 + dev_h;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            pixel_bgra p = dev_pixel(dev, dev_w, ax0, ay0, x, y);
            if (pixel_bgra_geta(p) < 255) { ++*transparent; continue; }
            pixel_bgra tile = color_bgr_aspixel(media_bg_colour(bg, x, y), 255);
            pixel_bgra body = pixel_bgra_of(pixel_bgra_getb(p), pixel_bgra_getg(p),
                                           pixel_bgra_getr(p), 0);
            if (body == tile) {
                ++*backdrop;
                if (!*first_x && !*first_y) { *first_x = x; *first_y = y; }
            }
        }
    }
}

/* The source index the nearest kernel puts at screen column `d` of a view of
   `dw` cells made from `sw` source pixels. */
static int nearest_index(int d, int sw, int dw)
{
    int s = (int)(((2LL * d + 1) * sw) / (2LL * dw));
    if (s < 0) s = 0;
    if (s >= sw) s = sw - 1;
    return s;
}

/* Every texel the pane drew inside the media rect is the media pixel the
   nearest-sample mapping puts at that screen position: the view is neither
   stretched nor shifted. */
static void expect_device_is_the_media_texels(Window* win, unsigned int seed,
                                              int sw, int sh, int tolerance,
                                              const char* what)
{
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
    if (!dev || w <= 0 || h <= 0) { free(dev); return; }

    int worst = 0, wx = 0, wy = 0;
    pixel_bgra a = 0, b = 0;
    for (int y = y0; y < y1; ++y) {
        int sy = nearest_index(y - view.y0, sh, view.dh);
        for (int x = x0; x < x1; ++x) {
            pixel_bgra want = fixture_expected_pixel(seed, nearest_index(x - view.x0, sw, view.dw), sy);
            pixel_bgra got  = dev_pixel(dev, w, ax0, ay0, x, y);
            int d = abs((int)pixel_bgra_getr(want) - (int)pixel_bgra_getr(got));
            int e = abs((int)pixel_bgra_getg(want) - (int)pixel_bgra_getg(got));
            if (e > d) d = e;
            e = abs((int)pixel_bgra_getb(want) - (int)pixel_bgra_getb(got));
            if (e > d) d = e;
            if (d > worst) { worst = d; wx = x; wy = y; a = want; b = got; }
        }
    }

    expect(worst <= tolerance,
           "%s: texel (%d,%d) is %d,%d,%d but the media's nearest pixel is %d,%d,%d",
           what, wx, wy, pixel_bgra_getr(b), pixel_bgra_getg(b), pixel_bgra_getb(b),
           pixel_bgra_getr(a), pixel_bgra_getg(a), pixel_bgra_getb(a));
    free(dev);
}

/* No pixel of the media rect the device drew is one of the media background's
   colours. */
static void expect_no_backdrop(Window* win, const pixel_bgra* dev, int dev_w,
                               int ax0, int ay0, int x0, int y0, int x1, int y1,
                               const Config* cfg, const char* what)
{
    if (!dev || dev_w <= 0) { expect(false, "%s: the device drew no pixels", what); return; }

    pixel_bgra base = cfg->media_bg;
    pixel_bgra other = base;
    pixel_channel v;
    v = color_bgr_getb(other); other = color_bgr_withb(other, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getg(other); other = color_bgr_withg(other, v + 64 <= 255 ? v + 64 : v - 64);
    v = color_bgr_getr(other); other = color_bgr_withr(other, v + 64 <= 255 ? v + 64 : v - 64);

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            pixel_bgra p = dev_pixel(dev, dev_w, ax0, ay0, x, y);
            if (pixel_bgra_geta(p) < 255) {
                expect(false, "%s: texel (%d,%d) is transparent (%d,%d,%d,%d) and falls into the media background",
                       what, x, y, pixel_bgra_getr(p), pixel_bgra_getg(p),
                       pixel_bgra_getb(p), pixel_bgra_geta(p));
                return;
            }
            pixel_bgra body = pixel_bgra_of(pixel_bgra_getb(p), pixel_bgra_getg(p),
                                           pixel_bgra_getr(p), 0);
            if (body == base || body == other) {
                expect(false, "%s: texel (%d,%d) is the media background %d,%d,%d",
                       what, x, y, pixel_bgra_getr(p), pixel_bgra_getg(p), pixel_bgra_getb(p));
                return;
            }
        }
    }
}

#endif /* APP_TESTS_TEST_PHASE42_HELPERS_H */
