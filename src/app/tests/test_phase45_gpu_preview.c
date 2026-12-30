#include "../application_windows.h"
#include "../definc.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase16_helpers.h"
#include "test_phase42_helpers.h"
#include "test_phase45_gpu_preview.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../config.h"
#include "../gpu.h"
#include "../image.h"
#include "../input.h"
#include "../media.h"
#include "../pannav.h"
#include "../render.h"
#include "../split.h"
#include "../textview.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 45: a pan preview drawn by the media pane's device. The pane stays up
 * for the whole previewing pan and the neighbour the pan stands beside is drawn
 * in the same frame as the media, nearest-sampled, exactly as the CPU paints it.
 * doc/pannav.md, doc/gpu.md.
 *
 * A 600x400 window with a 200x200 still puts the media at (200,100)..(400,300):
 * a pan of `d` device pixels left moves it to (200-d,100)..(400-d,300).
 * -------------------------------------------------------------------------- */

/* A still of a known size written for this test; the caller frees the path. */
static char* still_size(const char* name, int w, int h, unsigned int seed)
{
    char* priv = test_private_name(name);
    fixture_write_png(priv, w, h, seed);
    free(priv);
    return test_private_path(name);
}

static void repaint(Window* win)
{
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* Hold the left button on the middle of the media and slide it (dx,dy) device
 * pixels in ten steps, the app's clock advancing one per step. */
#define DRAG_STEP_MS 10

static void drag_left_button_xy(Window* win, int dx, int dy)
{
    int mx0, my0, mx1, my1;
    ui_invalidate(window_render(win));
    test_input_pump(win);
    test_media_display_rect(render_media(window_render(win)), &mx0, &my0, &mx1, &my1);
    int cx = (mx0 + mx1) / 2;
    int cy = (my0 + my1) / 2;

    test_ui_mouse_down(win, cx, cy);
    for (int step = 1; step <= 10; ++step) {
        test_app_advance_tick(test_app(), DRAG_STEP_MS);
        test_ui_mouse_move(win, cx + dx * step / 10, cy + dy * step / 10);
        test_input_pump(win);
    }
}

static void drag_left_button(Window* win, int dx) { drag_left_button_xy(win, dx, 0); }

static void release_left_button(Window* win)
{
    test_ui_mouse_up(win, test_input_cursor_x(win), test_input_cursor_y(win));
    test_input_pump(win);
}

/* A window whose pane is drawn by the device, panning with the mouse over three
 * stills with the middle one on screen. The caller frees the paths. */
static bool device_three_stills_dims(Window* win, char** a, char** b, char** c,
                                     int seed_a, int seed_b, int seed_c,
                                     int aw, int ah, int bw, int bh, int cw, int ch)
{
    gpu_on(win);
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    counts(1, 1, 2);
    *a = still_size("p45_a.png", aw, ah, (unsigned)seed_a);
    *b = still_size("p45_b.png", bw, bh, (unsigned)seed_b);
    *c = still_size("p45_c.png", cw, ch, (unsigned)seed_c);
    const char* order[3] = { *a, *b, *c };
    return show_order(win, order, 3, *b);
}

static bool device_three_stills(Window* win, char** a, char** b, char** c,
                                int seed_a, int seed_b, int seed_c, int wa, int wb, int wc)
{
    return device_three_stills_dims(win, a, b, c, seed_a, seed_b, seed_c,
                                    wa, wa, wb, wb, wc, wc);
}

/* The strip the preview stands on, in client coordinates; false without one. */
static bool preview_strip(Window* win, RECT* rect, RECT* shown)
{
    return test_pannav_rects(window_pannav(win), rect, shown, NULL, NULL, NULL);
}

/* -------------------------------------------------------------- T45.1 */

/* A pan that previews a neighbour never puts the pane out of the way: the device
 * keeps drawing the media, and the frame it presents carries the preview. */
static void t45_1_the_pane_stays_up_for_a_previewing_pan(Window* win)
{
    char *a, *b, *c;
    expect(device_three_stills(win, &a, &b, &c, 451, 452, 453, 200, 200, 200),
           "the first unit never came up");

    long long before = test_gpu_present_count(pane_of(win));
    drag_left_button(win, -250);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the previewing pan put the pane's device aside");
    expect(test_gpu_is_visible(gpu), "the pane window is hidden while the pan previews a neighbour");
    expect(test_pannav_active(window_pannav(win)), "the held left button is not an active pan");
    expect(test_gpu_has_preview(gpu), "the queued frame carries no preview");

    expect_pane_on_the_display_area(win, "the pane moved away from the display area during the pan");

    expect(test_gpu_present_count(gpu) > before, "the previewing pan presented no frame");

    release_left_button(win);
    repaint(win);
    expect(!test_gpu_has_preview(pane_of(win)), "the frame still carries the preview after the pan ended");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T45.2 */

/* The device's picture of the whole display area during a pan is the one the CPU
 * composite paints for the same pan: the media, the neighbour beside it, and the
 * background between them. */
static void t45_2_the_device_preview_matches_the_cpus(Window* win)
{
    char *a, *b, *c;
    expect(device_three_stills(win, &a, &b, &c, 454, 455, 456, 200, 200, 200),
           "the first unit never came up");

    drag_left_button(win, -250);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the pan showed no preview");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0,
           "the pane drew %dx%d of the display area %d,%d..%d,%d", w, h, ax0, ay0, ax1, ay1);

    /* The same pan, with the device put aside: the CPU paints media and neighbour. */
    gpu_off(win);
    repaint(win);
    Frame* cpu = test_frame_capture(win, window_render(win));
    expect(cpu != NULL, "the screen could not be captured: %s", util_last_error());

    Frame device = frame_view(dev, w, h);
    if (dev && cpu)
        expect_region_like_rgb(&device, 0, 0, w - 1, h - 1,
                               cpu, ax0, ay0, 2, "the device drew a different picture than the CPU");

    free(dev);
    test_frame_free(cpu);
    gpu_on(win);
    repaint(win);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T45.3 */

/* Every pixel of the strip is the texel the nearest kernel puts at its position in
 * the neighbour's view: the strip's grid is the preview's rect, not the pane's. */
static void t45_3_the_strip_is_the_neighbour_sampled_nearest(Window* win)
{
    char *a, *b, *c;
    /* The neighbour is 100x100: fitted to the pane it stands on, its grid is wider
     * than its picture, so the strip samples it more than once per texel. */
    expect(device_three_stills(win, &a, &b, &c, 457, 458, 459, 200, 200, 100),
           "the first unit never came up");

    drag_left_button(win, -250);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the pan showed no preview");

    int gw = rect.right - rect.left, gh = rect.bottom - rect.top;
    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0, "the pane drew nothing");
    if (!dev) { free(a); free(b); free(c); return; }

    int rw = shown.right - shown.left, rh = shown.bottom - shown.top;
    pixel_bgra* want = (pixel_bgra*)calloc((size_t)rw * (size_t)rh, sizeof(pixel_bgra));
    expect(want != NULL, "out of memory for the expected texels");
    for (int y = 0; y < rh; ++y) {
        int sy = nearest_index(y + shown.top - rect.top, 100, gh);
        for (int x = 0; x < rw; ++x)
            want[(size_t)y * (size_t)rw + (size_t)x] =
                fixture_expected_pixel(459, nearest_index(x + shown.left - rect.left, 100, gw), sy);
    }

    Frame d = frame_view(dev, w, h);
    Frame e = { rw, rh, want };
    expect_region_like_rgb(&d, shown.left - ax0, shown.top - ay0,
                           shown.right - ax0 - 1, shown.bottom - ay0 - 1,
                           &e, 0, 0, 1, "the strip holds the wrong texels of the neighbour");

    free(want);
    free(dev);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T45.4 */

/* A neighbour with transparent pixels shows the media background through them,
 * with the checker phase the display area's top-left gives that position. */
static void t45_4_a_transparent_preview_keeps_the_checker_phase(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(device_three_stills(win, &a, &b, &c, 461, 462, 463, 200, 200, 200),
           "the first unit never came up");
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");

    char* clear = test_private_name("p45_clear.png");
    expect(fixture_write_png_clear(clear, 200, 200), "the transparent neighbour could not be written");
    free(clear);
    char* neighbour = test_private_path("p45_clear.png");

    const char* order[3] = { a, b, neighbour };
    expect(show_order(win, order, 3, b), "the neighbour never came up");

    drag_left_button(win, -250);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the transparent neighbour never decoded");
    repaint(win);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the pan showed no preview");

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL, "the pane drew nothing");
    expect_backdrop_is_the_checker(win, dev, w, h, ax0, ay0,
                                   shown.left, shown.top, shown.right, shown.bottom,
                                   "the transparent preview moved the checkerboard");

    free(dev);
    free(neighbour);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T45.5 */

/* A neighbour that has no picture of its own yet is lettered with its name by the
 * device, over the display background of the strip it stands on. */
static void t45_5_the_device_letters_a_pictureless_neighbour(Window* win)
{
    char *a, *b;
    gpu_on(win);
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    counts(1, 1, 2);
    a = still_size("p45_here.png", 200, 200, 471);
    b = still_size("p45_ahead.png", 200, 200, 472);
    expect(test_write_raw("p45_broken.png", "NNNN", 4), "the unreadable file could not be written");
    char* broken = test_private_path("p45_broken.png");

    const char* order[3] = { broken, a, b };
    expect(show_order(win, order, 3, a), "the first unit never came up");

    drag_left_button(win, 400);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the unreadable neighbour never finished loading");
    repaint(win);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the pan showed no preview");
    expect(!media_has_pixels(preview), "the unreadable neighbour produced a picture");

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL && test_gpu_has_preview(gpu), "the device drew no name plane");

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL, "the pane drew nothing");

    pixel_bgra bg = dev_pixel(dev, w, shown.left, shown.top, shown.left, shown.bottom - 1);
    int ink = 0, left = shown.right, right = shown.left;
    for (int y = shown.top; y < shown.bottom; ++y) {
        for (int x = shown.left; x < shown.right; ++x) {
            pixel_bgra p = dev_pixel(dev, w, shown.left, shown.top, x, y);
            if (abs(pixel_bgra_getr(p) - pixel_bgra_getr(bg)) <= 30 &&
                abs(pixel_bgra_getg(p) - pixel_bgra_getg(bg)) <= 30 &&
                abs(pixel_bgra_getb(p) - pixel_bgra_getb(bg)) <= 30) continue;
            ++ink;
            if (x < left) left = x;
            if (x > right) right = x;
        }
    }

    expect(ink > 0, "the strip the name plane stands on carries no ink");
    expect(right - left > 10, "the name spans only %d..%d", left, right);

    free(dev);
    free(a); free(b); free(broken);
}

/* -------------------------------------------------------------- T45.6 */

/* The preview's picture is copied to the device once: passes that keep the same
 * neighbour standing there upload nothing new. */
static void t45_6_the_preview_picture_is_uploaded_once(Window* win)
{
    char *a, *b, *c;
    expect(device_three_stills(win, &a, &b, &c, 481, 482, 483, 200, 200, 200),
           "the first unit never came up");

    drag_left_button(win, -250);

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the window has no pane device");
    int uploads = test_gpu_upload_count(gpu);

    repaint(win);
    repaint(win);
    expect(test_gpu_upload_count(gpu) == uploads,
           "the passes that kept the neighbour standing there uploaded %d pictures",
           test_gpu_upload_count(gpu) - uploads);

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T45.7 */

/* A text neighbour is previewed by its Scintilla pane: the device draws no picture
 * for it, the media pane stays up, and the text pane stands above the media pane so
 * that its strip is on screen. */
static void t45_7_a_text_neighbour_stands_on_its_own_pane(Window* win)
{
    char *a, *b;
    gpu_on(win);
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    counts(1, 1, 2);
    a = still_size("p45_pic.png", 200, 200, 491);
    b = still_size("p45_other.png", 200, 200, 492);
    expect(test_write_txt("p45_note.txt", "the neighbour that is only text"),
           "the text neighbour could not be written");
    char* neighbour = test_private_path("p45_note.txt");

    const char* order[3] = { neighbour, a, b };
    expect(show_order(win, order, 3, a), "the first unit never came up");

    drag_left_button(win, 400);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(media_kind(preview) == KIND_TEXT, "the text neighbour is not a text item");
    expect(test_media_wait_loaded(preview, 2000), "the text neighbour never opened");
    repaint(win);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the text neighbour has no strip");

    GpuRenderer* gpu = pane_of(win);
    expect(gpu != NULL, "the media stopped being drawn by the device for a text preview");
    expect(test_gpu_is_visible(gpu), "the pane went out of the way for a text neighbour");
    expect(!test_gpu_has_preview(gpu), "the device drew a picture for a neighbour that is a pane");

    HWND pane = test_textview_handle(media_textview(preview));
    expect(pane != NULL, "the text preview has no pane window");

    /* Children are enumerated from the top of the z order down: the preview pane
     * has to come before the media pane window for its strip to be on screen. */
    int place_gpu = -1, place_preview = -1, place = 0;
    for (HWND child = app_GetWindow(test_app(), window_handle(win), GW_CHILD); child;
         child = app_GetWindow(test_app(), child, GW_HWNDNEXT)) {
        if (child == gpu_window(gpu)) place_gpu = place;
        if (child == pane)            place_preview = place;
        ++place;
    }
    expect(place_gpu >= 0 && place_preview >= 0 && place_preview < place_gpu,
          "the text preview pane sits at z %d, the media pane at z %d",
          place_preview, place_gpu);

    free(a); free(b); free(neighbour);
}

/* -------------------------------------------------------------- T45.8 */

/* A neighbour whose own pixels are not square is sampled with the grid its
 * default-zoom view gives it, not stretched to the strip or the display area. */
static void t45_8_a_preview_keeps_its_default_zoom_aspect(Window* win)
{
    char *a, *b, *c;
    expect(device_three_stills_dims(win, &a, &b, &c, 484, 485, 486,
                                   200, 200, 200, 200, 100, 50),
           "the first unit never came up");

    drag_left_button(win, -250);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the neighbour never decoded");
    repaint(win);

    RECT rect, shown;
    expect(preview_strip(win, &rect, &shown), "the pan showed no preview");

    int gw = rect.right - rect.left;
    int gh = rect.bottom - rect.top;
    expect(gw == 100 && gh == 50, "the preview grid is %dx%d instead of 100x50",
           gw, gh);

    int ax0, ay0, ax1, ay1;
    display_area(win, &ax0, &ay0, &ax1, &ay1);

    int w = 0, h = 0;
    pixel_bgra* dev = device_pixels(win, &w, &h);
    expect(dev != NULL && w == ax1 - ax0 && h == ay1 - ay0, "the pane drew nothing");
    if (!dev) { free(a); free(b); free(c); return; }

    int rw = shown.right - shown.left, rh = shown.bottom - shown.top;
    pixel_bgra* want = (pixel_bgra*)calloc((size_t)rw * (size_t)rh, sizeof(pixel_bgra));
    expect(want != NULL, "out of memory for the expected texels");
    for (int y = 0; y < rh; ++y) {
        int sy = nearest_index(y + shown.top - rect.top, 50, gh);
        for (int x = 0; x < rw; ++x)
            want[(size_t)y * (size_t)rw + (size_t)x] =
                fixture_expected_pixel(486,
                                       nearest_index(x + shown.left - rect.left, 100, gw),
                                       sy);
    }

    Frame d = frame_view(dev, w, h);
    Frame e = { rw, rh, want };
    expect_region_like_rgb(&d, shown.left - ax0, shown.top - ay0,
                           shown.right - ax0 - 1, shown.bottom - ay0 - 1,
                           &e, 0, 0, 1, "the strip stretched a non-square preview");

    free(want);
    free(dev);
    free(a); free(b); free(c);
}

const Test phase45_gpu_preview_tests[] = {
    REAL_INTEGRATION_TEST("T45.1", "the pane stays up for a previewing pan",            t45_1_the_pane_stays_up_for_a_previewing_pan),
    REAL_INTEGRATION_TEST("T45.2", "the device draws the same preview as the CPU",      t45_2_the_device_preview_matches_the_cpus),
    REAL_INTEGRATION_TEST("T45.3", "the strip holds the neighbour sampled nearest",     t45_3_the_strip_is_the_neighbour_sampled_nearest),
    REAL_INTEGRATION_TEST("T45.4", "a transparent preview keeps the checkerboard's phase", t45_4_a_transparent_preview_keeps_the_checker_phase),
    REAL_INTEGRATION_TEST("T45.5", "the device letters a pictureless neighbour",        t45_5_the_device_letters_a_pictureless_neighbour),
    REAL_INTEGRATION_TEST("T45.6", "the preview's picture is uploaded once",            t45_6_the_preview_picture_is_uploaded_once),
    REAL_INTEGRATION_TEST("T45.7", "a text neighbour stands on its own pane",           t45_7_a_text_neighbour_stands_on_its_own_pane),
    REAL_INTEGRATION_TEST("T45.8", "a preview keeps its default zoom aspect",           t45_8_a_preview_keeps_its_default_zoom_aspect),
    TEST_TABLE_END,
};
