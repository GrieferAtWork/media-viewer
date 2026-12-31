#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase16_helpers.h"
#include "test_phase44_pannav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../config.h"
#include "../application.h"
#include "../image.h"
#include "../input.h"
#include "../media.h"
#include "../mock_windows.h"
#include "../pannav.h"
#include "../render.h"
#include "../scale.h"
#include "../split.h"
#include "../split_cache.h"
#include "../textview.h"
#include "../touchpad_motion.h"
#include "../touchscreen.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../util.h"
#include "../vieworder.h"
#include "../window.h"

/* --------------------------------------------------------------------------
 * Phase 44: a pan that takes the media out of its pane shows the view-order
 * neighbour beside it, and a pan that ends with more neighbour than media on
 * screen steps onto that neighbour. doc/pannav.md.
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

/* Repaint and read back the rect the media covers on screen. */
static void media_on_screen(Window* win, int* x0, int* y0, int* x1, int* y1)
{
    ui_invalidate(window_render(win));
    test_input_pump(win);
    test_media_display_rect(render_media(window_render(win)), x0, y0, x1, y1);
}

/* The part of the preview on screen; false when no preview is shown. */
static bool preview_rect(Window* win, RECT* shown, long long* shown_area,
                         RECT* gap, bool* crossed)
{
    return test_pannav_rects(window_pannav(win), NULL, shown, gap, shown_area, crossed);
}

/* The strip of display background between the media and the neighbour: 0 wide when
 * the media is at least as wide as the display area. */
static int gap_width(Window* win)
{
    RECT gap;
    if (!preview_rect(win, NULL, NULL, &gap, NULL)) return 0;
    return gap.right - gap.left;
}

/* The media's displayed width, straight from its view. */
static int media_displayed_w(Window* win)
{
    MediaRect mr;
    transform_rect(media_view(render_media(window_render(win))), &mr);
    return mr.dw;
}

/* Hold the left button on the middle of the media and slide it (dx,dy) device
 * pixels in ten steps. The press starts on the media, never on the separator.
 * The clock the app reads advances `DRAG_STEP_MS` per step: every step of the drag
 * stands at its own millisecond. */
#define DRAG_STEP_MS 10

static void drag_left_button_xy(Window* win, int dx, int dy)
{
    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);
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

/* Let go of the held button where the pointer stands. */
static void release_left_button(Window* win)
{
    test_ui_mouse_up(win, test_input_cursor_x(win), test_input_cursor_y(win));
    test_input_pump(win);
}

/* An order of three 200x200 stills with the middle one on screen. */
static bool three_stills(Window* win, char** a, char** b, char** c)
{
    counts(1, 1, 2);
    *a = still_size("p44_a.png", 200, 200, 401);
    *b = still_size("p44_b.png", 200, 200, 402);
    *c = still_size("p44_c.png", 200, 200, 403);
    const char* order[3] = { *a, *b, *c };
    return show_order(win, order, 3, *b);
}

/* Put the media back in the middle of its pane: the pan a coast left behind is
 * out of the way. */
static void centre_media(Window* win)
{
    Media* item = render_media(window_render(win));
    expect(item != NULL, "there is no media on screen to centre");
    transform_reset(media_view(item), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* -------------------------------------------------------------- T44.1 */

/* Each gate decides for its own device, following its config key. */
static void t44_1_the_three_device_gates(void)
{
    Config* cfg = app_config(test_app());

    expect(cfg->pan_navigate_touchscreen, "pan-navigate-touchscreen is off by default");
    expect(!cfg->pan_navigate_mouse,      "pan-navigate-mouse is on by default");
    expect(cfg->pan_navigate_touchpad,    "pan-navigate-touchpad is off by default");

    expect(cfg->pan_coast_touchscreen, "pan-coast-touchscreen is off by default");
    expect(cfg->pan_coast_mouse,       "pan-coast-mouse is off by default");
    expect(cfg->pan_coast_touchpad,    "pan-coast-touchpad is off by default");

    expect(pannav_enabled(cfg, PAN_DEVICE_TOUCHSCREEN), "the touchscreen gate does not follow its config");
    expect(!pannav_enabled(cfg, PAN_DEVICE_MOUSE),      "the mouse gate does not follow its config");
    expect(pannav_enabled(cfg, PAN_DEVICE_TOUCHPAD),    "the touchpad gate does not follow its config");

    expect(pannav_coast_enabled(cfg, PAN_DEVICE_TOUCHSCREEN), "the touchscreen coast gate does not follow its config");
    expect(pannav_coast_enabled(cfg, PAN_DEVICE_MOUSE),       "the mouse coast gate does not follow its config");
    expect(pannav_coast_enabled(cfg, PAN_DEVICE_TOUCHPAD),    "the touchpad coast gate does not follow its config");

    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    expect(pannav_enabled(cfg, PAN_DEVICE_MOUSE), "turning the mouse gate on left the mouse out");

    test_config_set_bool(cfg, "pan-navigate-touchscreen", false);
    expect(!pannav_enabled(cfg, PAN_DEVICE_TOUCHSCREEN), "turning the touchscreen gate off left it in");

    test_config_set_bool(cfg, "pan-coast-mouse", false);
    expect(!pannav_coast_enabled(cfg, PAN_DEVICE_MOUSE), "turning the mouse coast gate off left it in");

    /* The two gates stand on their own: a device can coast while it does not navigate. */
    test_config_set_bool(cfg, "pan-navigate-touchscreen", false);
    test_config_set_bool(cfg, "pan-coast-touchscreen", true);
    expect(!pannav_enabled(cfg, PAN_DEVICE_TOUCHSCREEN),      "the touchscreen navigated with its gate closed");
    expect(pannav_coast_enabled(cfg, PAN_DEVICE_TOUCHSCREEN), "the touchscreen stopped coasting when only its navigation gate closed");

    test_config_set_bool(cfg, "pan-navigate-touchpad", true);
    test_config_set_bool(cfg, "pan-coast-touchpad", false);
    expect(pannav_enabled(cfg, PAN_DEVICE_TOUCHPAD),          "the pad stopped navigating when its coast gate closed");
    expect(!pannav_coast_enabled(cfg, PAN_DEVICE_TOUCHPAD),   "the pad coasted with its coast gate closed");
}

/* -------------------------------------------------------------- T44.2 */

/* With both mouse gates closed a drag pans the media, shows no preview, and the
 * release steps nowhere. */
static void t44_2_a_disabled_device_only_pans(Window* win)
{
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    config_set(window_config(win), "pan-beyond-edges", "always");
    test_config_set_bool(window_config(win), "pan-coast-mouse", false);

    int bx0, by0, bx1, by1;
    media_on_screen(win, &bx0, &by0, &bx1, &by1);
    Media* before = render_media(window_render(win));

    drag_left_button(win, -250);

    expect(!test_pannav_active(window_pannav(win)),
           "a mouse drag counted as a navigating pan with the mouse gate closed");
    expect(test_pannav_preview_media(window_pannav(win)) == NULL, "a closed gate showed a preview");

    int x0, y0, x1, y1;
    media_on_screen(win, &x0, &y0, &x1, &y1);
    expect(x1 == bx1 - 250, "the closed-gate drag left the media ending at %d instead of %d",
           x1, bx1 - 250);
    expect(x0 == 0 && y0 == by0, "the media that left the pane is not clipped to it: %d,%d", x0, y0);

    release_left_button(win);

    expect(render_media(window_render(win)) == before, "a closed-gate release navigated");
    media_on_screen(win, &x0, &y0, &x1, &y1);
    expect(x1 == bx1 - 250, "a closed-gate release moved the media back to %d", x1);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.3 */

/* A drag with the gate open stands the neighbour beside the media: on the side the
 * media moved away from, inside the display area, never under the media, and
 * centred vertically like the media. */
static void t44_3_the_neighbour_stands_beside_the_media(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    Frame* before = test_frame_capture(win, window_render(win));

    drag_left_button(win, -250);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_active(nav), "the held left button is not an active pan");
    expect(test_pannav_side(nav) > 0, "a pan that moved the media left previews the neighbour ahead of it");
    const char* path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, c) == 0, "the preview shows \"%s\", not the neighbour \"%s\"",
           path ? path : "(nothing)", c);

    BarAreas areas;
    test_client_areas(win, &areas);
    RECT shown, gap;
    long long shown_area;
    bool crossed;
    expect(preview_rect(win, &shown, &shown_area, &gap, &crossed),
           "the preview has no rect on screen");
    expect(!crossed, "a pan that stopped short of the middle of the display area is already counted");

    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);

    expect(shown.left >= areas.display.left && shown.right <= areas.display.right &&
           shown.top >= areas.display.top && shown.bottom <= areas.display.bottom,
           "the preview rect %d,%d..%d,%d sticks out of the display area %d,%d..%d,%d",
           shown.left, shown.top, shown.right, shown.bottom,
           areas.display.left, areas.display.top, areas.display.right, areas.display.bottom);
    expect(shown.left >= mx1, "the preview starts at %d, inside the media's rect ending at %d",
           shown.left, mx1);
    expect(shown.top + shown.bottom == my0 + my1,
           "the preview spans %d..%d while the media spans %d..%d", shown.top, shown.bottom, my0, my1);
    expect(shown_area > 0, "the preview takes no display area");

    Frame* now = test_frame_capture(win, window_render(win));
    expect(now != NULL && before != NULL, "the screen could not be captured");
    if (now && before) {
        expect_region_differs(now, shown.left, shown.top, shown.right - 1, shown.bottom - 1,
                              before, shown.left, shown.top, "the neighbour beside the media painted nothing");
        test_frame_free(now);
        test_frame_free(before);
    }

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.4 */

/* Only the neighbour the pan leans toward is shown; the other side of the media
 * keeps the display background. */
static void t44_4_only_one_neighbour_shows(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    drag_left_button(win, -100);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");
    expect(shown.left >= 100, "the preview is on the wrong side of the media");

    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);
    expect(mx0 > 0, "the media left no room on its other side to check");

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured");
    if (f) {
        expect_region_rgb_is(f, 0, my0, mx0 - 1, my1 - 1, color_bgr_aspixel(cfg->display_bg, 255), 0,
                             "the side of the media with no preview is not the display background");
        test_frame_free(f);
    }

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.5 */

/* Releasing the button once the gap between the media and the neighbour has been
 * carried past the middle of the display area steps onto that neighbour. */
static void t44_5_the_gap_past_the_middle_steps_to_the_neighbour(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    drag_left_button(win, -250);

    long long shown_area;
    bool crossed;
    expect(preview_rect(win, NULL, &shown_area, NULL, &crossed), "the pan showed no preview");
    expect(!crossed, "a gap whose centre is still right of the display area's middle stepped already");

    drag_left_button(win, -150);

    expect(preview_rect(win, NULL, &shown_area, NULL, &crossed), "the pan showed no preview");
    expect(crossed, "the gap's centre never reached the left half of the display area");

    Media* neighbour = test_split_cached_side(un(win), 1);
    expect(neighbour != NULL, "the neighbour the preview showed is not on the pipeline");

    release_left_button(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    expect(render_media(window_render(win)) == neighbour, "the release did not land on the neighbour");
    const char* now = media_current_path(render_media(window_render(win)));
    expect(now && strcmp(now, c) == 0, "the media on screen is \"%s\", not \"%s\"",
           now ? now : "(nothing)", c);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.6 */

/* Below the threshold the release steps nowhere and the media is brought back to
 * the closest position `pan-beyond-edges` allows: with `never`, its centre. */
static void t44_6_a_pan_below_the_threshold_snaps_back(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    int bx0, by0, bx1, by1;
    media_on_screen(win, &bx0, &by0, &bx1, &by1);

    drag_left_button(win, -100);

    long long shown_area;
    bool crossed;
    expect(preview_rect(win, NULL, &shown_area, NULL, &crossed), "the pan showed no preview");
    expect(shown_area > 0, "with pan-beyond-edges never the neighbour stands at the display edge the media leaves empty");
    expect(!crossed, "this pan should stop short of the middle of the display area");

    release_left_button(win);

    int x0, y0, x1, y1;
    media_on_screen(win, &x0, &y0, &x1, &y1);
    expect(x0 == bx0 && y0 == by0, "the media snapped to %d,%d instead of its centred %d,%d",
           x0, y0, bx0, by0);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.7 */

/* `pan-beyond-edges=always` never snaps a pan back: a release below the threshold
 * leaves the media exactly where the pan left it. */
static void t44_7_always_keeps_the_media_where_the_pan_left_it(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    drag_left_button(win, -100);

    expect(!preview_rect(win, NULL, NULL, NULL, NULL),
           "with pan-beyond-edges always the neighbour is built while it has no room to show");

    int px0, py0, px1, py1;
    media_on_screen(win, &px0, &py0, &px1, &py1);
    expect(px0 > 0, "the pan left the media at its centred position");

    release_left_button(win);

    int x0, y0, x1, y1;
    media_on_screen(win, &x0, &y0, &x1, &y1);
    expect(x0 == px0 && y0 == py0, "the media snapped from %d,%d to %d,%d", px0, py0, x0, y0);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.8 */

/* Two fingers on the pad hold the preview; the frame that reports one finger ends
 * the pan and steps onto the neighbour. */
static void t44_8_the_pad_holds_two_fingers_and_steps_with_one(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "touchpad-scale-x", "1000");
    config_set(cfg, "touchpad-scale-y", "1000");
    test_touchpad_motion_reset(window_touchpad(win));

    BarAreas areas;
    test_client_areas(win, &areas);
    test_ui_mouse_move(win, (areas.display.left + areas.display.right) / 2,
                          (areas.display.top + areas.display.bottom) / 2);
    test_input_pump(win);

    const ULONG pad_w = 1000, pad_h = 800;
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 500, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);

    for (int step = 0; step < 10; ++step) {
        frame[0].x += 50;
        frame[1].x += 50;
        touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);
        ui_invalidate(window_render(win));
        test_input_pump(win);
    }

    PanNav* nav = window_pannav(win);
    expect(test_pannav_active(nav), "two fingers on the pad are not a held pan");
    expect(test_pannav_side(nav) < 0, "fingers sliding right preview the neighbour behind the media");
    const char* path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, a) == 0, "the pad preview shows \"%s\", not \"%s\"",
           path ? path : "(nothing)", a);

    TouchPointerValue one[1] = { { 1, 700, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 1, one, pad_w, pad_h);
    test_input_pump(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    expect(!test_pannav_active(nav), "the pan is still held with one finger on the pad");
    const char* now = media_current_path(render_media(window_render(win)));
    expect(now && strcmp(now, a) == 0, "one finger left the pad and the viewer stayed on \"%s\"",
           now ? now : "(nothing)");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.9 */

/* One finger on the screen holds the preview; the last finger leaving the screen
 * steps onto the neighbour it showed. */
static void t44_9_a_finger_lift_off_steps_to_the_neighbour(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    config_set(cfg, "pan-beyond-edges", "always");
    test_touchscreen_reset(window_touchscreen(win));

    BarAreas areas;
    test_client_areas(win, &areas);
    int cx = (areas.display.left + areas.display.right) / 2;
    int cy = (areas.display.top + areas.display.bottom) / 2;
    HWND hwnd = window_handle(win);

    for (int step = 0; step <= 10; ++step) {
        POINT pt = { cx + 35 * step, cy };
        expect(app_ClientToScreen(test_app(), hwnd, &pt) != FALSE, "the touch point is not on screen");
        UINT message = (step == 0) ? WM_POINTERDOWN : WM_POINTERUPDATE;
        DWORD flags = POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON;
        test_ui_send_pointer(win, hwnd, message, MAKEWPARAM(1u, flags), MAKELPARAM(pt.x, pt.y));
    }

    PanNav* nav = window_pannav(win);
    expect(test_pannav_active(nav), "a finger on the screen is not a held pan");
    expect(test_pannav_side(nav) < 0, "a finger sliding right previews the neighbour behind the media");
    const char* path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, a) == 0, "the touch preview shows \"%s\", not \"%s\"",
           path ? path : "(nothing)", a);

    POINT up = { cx + 400, cy };
    expect(app_ClientToScreen(test_app(), hwnd, &up) != FALSE, "the release point is not on screen");
    test_ui_send_pointer(win, hwnd, WM_POINTERUP,
                         MAKEWPARAM(1u, POINTER_MESSAGE_FLAG_INRANGE), MAKELPARAM(up.x, up.y));
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    expect(!test_pannav_active(nav), "the pan is still held after the finger left the screen");
    const char* now = media_current_path(render_media(window_render(win)));
    expect(now && strcmp(now, a) == 0, "the last finger up left the viewer on \"%s\"",
           now ? now : "(nothing)");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.10 */

/* The neighbour the preview paints is the object the preload cache already holds:
 * nothing is decoded twice for it. */
static void t44_10_the_preview_uses_the_preloaded_object(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    Media* cached = test_split_cached_side(un(win), 1);
    expect(cached != NULL, "the neighbour is not preloaded");

    drag_left_button(win, -250);
    expect(test_pannav_preview_media(window_pannav(win)) == cached,
           "the preview built its own copy of the neighbour instead of the cached one");

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.11 */

/* With no cache room for it, a preview a pan did not step onto is let go of: its
 * picture is no longer alive afterwards. */
static void t44_11_an_uncached_preview_is_disposed(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 0, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    char* a = still_size("p44_unc_a.png", 200, 200, 411);
    char* b = still_size("p44_unc_b.png", 200, 200, 412);
    const char* order[2] = { a, b };
    expect(show_order(win, order, 2, a), "the first unit never came up");

    long long baseline = test_image_live_buffers();

    drag_left_button(win, -100);
    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the preview's decode never finished");
    expect(test_image_live_buffers() > baseline, "the preview holds no pixel buffer while it is shown");

    release_left_button(win);

    expect(test_pannav_preview_media(window_pannav(win)) == NULL, "the preview outlived the pan");
    expect(test_image_live_buffers() == baseline,
           "a preview nobody stepped onto left %d pixel buffers alive",
           (int)(test_image_live_buffers() - baseline));

    free(a); free(b);
}

/* -------------------------------------------------------------- T44.12 */

/* Stepping onto a neighbour takes the preview's object over even when the cache
 * has no room for it. */
static void t44_12_the_step_reuses_the_preview_object(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 0, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    char* a = still_size("p44_solo_a.png", 200, 200, 421);
    char* b = still_size("p44_solo_b.png", 200, 200, 422);
    const char* order[2] = { a, b };
    expect(show_order(win, order, 2, a), "the first unit never came up");

    drag_left_button(win, -350);
    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");

    /* The neighbour's decode may end after the last drag step: a composite is what
     * lets the pan take the stages it published. */
    expect(test_media_wait_loaded(preview, 2000), "the neighbour's decode never finished");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    release_left_button(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    expect(render_media(window_render(win)) == preview,
           "the navigation decoded the neighbour again instead of taking the preview's object");
    expect(media_has_pixels(preview), "the taken-over preview holds no picture: %s",
           media_error_text(preview));

    free(a); free(b);
}

static int ink_inside(const Frame* f, int x0, int y0, int x1, int y1, int* left, int* right)
{
    const Config* cfg = app_config(test_app());
    int n = 0;
    *left = x1;
    *right = -1;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            if (pixel_bgra_ascolor(test_frame_px(f, x, y)) == cfg->display_bg) continue;
            ++n;
            if (x < *left) *left = x;
            if (x > *right) *right = x;
        }
    return n;
}

/* -------------------------------------------------------------- T44.13 */

/* A neighbour that has produced no picture of its own is a flat plane carrying its
 * name: ink appears where the display background was. */
static void t44_13_a_pictureless_neighbour_shows_its_name(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* here = still_size("p44_here.png", 200, 200, 431);
    char* ahead = still_size("p44_ahead.png", 200, 200, 432);
    expect(test_write_raw("p44_broken.png", "NNNN", 4), "the test could not write the unreadable file");
    char* broken = test_private_path("p44_broken.png");

    const char* order[3] = { broken, here, ahead };
    expect(show_order(win, order, 3, here), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    drag_left_button(win, 400);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the neighbour has no media object");
    expect(test_media_wait_loaded(preview, 2000), "the unreadable neighbour never finished loading");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(!media_has_pixels(preview), "the unreadable neighbour produced a picture");

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured");
    if (f) {
        int left = 0, right = 0;
        int ink = ink_inside(f, shown.left, shown.top, shown.right, shown.bottom, &left, &right);
        expect(ink > 0, "the plane of the unreadable neighbour carries no ink");
        expect(right >= left && right - left > 10, "its name spans only %d..%d", left, right);
        test_frame_free(f);
    }

    release_left_button(win);
    free(here); free(ahead); free(broken);
}

/* A child window's rect in client coordinates; false when it has none. */
static bool child_client_rect(Window* win, HWND child, RECT* out)
{
    HWND main = window_handle(win);
    if (!main || child == NULL) return false;
    if (app_GetWindowRect(test_app(), child, out) == FALSE) return false;

    POINT origin = { 0, 0 };
    gle_warnif(!app_ClientToScreen(test_app(), main, &origin));
    out->left   -= origin.x; out->top    -= origin.y;
    out->right  -= origin.x; out->bottom -= origin.y;
    return true;
}

static int child_place(Window* win, HWND pane)
{
    HWND main = window_handle(win);
    int place = 0;
    for (HWND child = app_GetWindow(test_app(), main, GW_CHILD); child;
         child = app_GetWindow(test_app(), child, GW_HWNDNEXT)) {
        if (child == pane) return place;
        ++place;
    }
    return -1;
}

/* -------------------------------------------------------------- T44.14 */

/* A text neighbour is previewed as its pane, and that pane sits at the bottom of
 * the z order, under the pane already on screen. The pane keeps the display area's
 * size whatever the strip it stands on is: it hangs past the display area instead of
 * being fitted to it. */
static void t44_14_a_text_neighbour_is_a_pane_at_the_bottom(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* image = still_size("p44_pic.png", 200, 200, 441);
    char* other = still_size("p44_other.png", 200, 200, 443);
    expect(test_write_txt("p44_note.txt", "the neighbour that is only text"),
           "the text neighbour could not be written");
    expect(test_write_txt("p44_pic.txt", "the picture's own description"),
           "the unit description could not be written");
    char* neighbour = test_private_path("p44_note.txt");
    char* own_text  = test_private_path("p44_pic.txt");

    const char* order[4] = { neighbour, image, own_text, other };
    expect(show_order(win, order, 4, image), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    drag_left_button(win, 400);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(media_kind(preview) == KIND_TEXT, "the text neighbour is not a text item");
    expect(test_media_wait_loaded(preview, 2000), "the text neighbour never opened");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    HWND pane = test_textview_handle(media_textview(preview));
    expect(pane != NULL, "the text preview has no pane window");

    HWND shown_pane = test_textview_handle(render_textview(window_render(win)));
    expect(shown_pane != NULL, "the unit on screen has no pane window");

    int place  = child_place(win, pane);
    int above  = child_place(win, shown_pane);
    expect(place >= 0 && above >= 0 && place > above,
           "the preview pane sits at z %d, the pane on screen at z %d", place, above);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the text preview has no rect");

    BarAreas areas;
    test_client_areas(win, &areas);
    int dw = areas.display.right - areas.display.left;
    int dh = areas.display.bottom - areas.display.top;

    RECT pane_rect = { 0, 0, 0, 0 };
    expect(child_client_rect(win, pane, &pane_rect), "the pane has no position");
    expect(pane_rect.right - pane_rect.left == dw,
           "the pane is %d wide, the display area is %d", pane_rect.right - pane_rect.left, dw);
    expect(pane_rect.bottom - pane_rect.top == dh,
           "the pane is %d tall, the display area is %d", pane_rect.bottom - pane_rect.top, dh);
    expect(pane_rect.left <= shown.left && pane_rect.right >= shown.right &&
           pane_rect.top  <= shown.top  && pane_rect.bottom >= shown.bottom,
           "the pane %d..%d / %d..%d does not cover the strip %d..%d / %d..%d it stands on",
           pane_rect.left, pane_rect.right, pane_rect.top, pane_rect.bottom,
           shown.left, shown.right, shown.top, shown.bottom);
    expect(pane_rect.left < areas.display.left,
           "the pane hangs nowhere: %d..%d inside %d..%d", pane_rect.left, pane_rect.right,
           areas.display.left, areas.display.right);

    /* Moving the pan further never changes the pane's size, only where it hangs. */
    RECT moved = { 0, 0, 0, 0 };
    drag_left_button(win, 60);
    expect(child_client_rect(win, pane, &moved), "the pane lost its position");
    expect(moved.right - moved.left == dw && moved.bottom - moved.top == dh,
           "the pane shrank to %dx%d while the pan moved", moved.right - moved.left,
           moved.bottom - moved.top);

    release_left_button(win);
    free(image); free(other); free(neighbour); free(own_text);
}

/* -------------------------------------------------------------- T44.15 */

/* The description pane of the unit on screen is neither panned nor replaced, and
 * it is not part of the comparison: only the media side counts. */
static void t44_15_a_split_pair_pans_its_media_side_only(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* other = still_size("p44_pair_a.png", 200, 200, 451);
    char* image = still_size("p44_pair.png", 200, 200, 452);
    expect(test_write_txt("p44_pair.txt", "the description that stays put"),
           "the description could not be written");
    char* pair_text = test_private_path("p44_pair.txt");

    const char* order[3] = { other, image, pair_text };
    expect(show_order(win, order, 3, image), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    Media* text_side = split_side_b(un(win));
    expect(text_side != NULL, "the unit on screen has no description side");

    test_split_wait_loaded(un(win));
    ui_invalidate(window_render(win));
    test_input_pump(win);

    TextView* pane = render_textview(window_render(win));
    expect(pane != NULL, "the unit's description has no pane: %s",
           test_split_side_b_error(un(win)));
    expect(pane == media_textview(text_side), "the unit's description is not the one on screen");

    HWND hwnd = test_textview_handle(pane);
    RECT before = { 0, 0, 0, 0 };
    expect(hwnd != NULL && app_GetWindowRect(test_app(), hwnd, &before) != FALSE,
           "the description pane has no position");

    drag_left_button(win, -150);

    RECT after = { 0, 0, 0, 0 };
    expect(app_GetWindowRect(test_app(), hwnd, &after) != FALSE, "the pane lost its position");
    expect(after.left == before.left && after.right == before.right,
           "the description pane moved from %d..%d to %d..%d", before.left, before.right,
           after.left, after.right);
    expect(render_textview(window_render(win)) == pane, "the pan replaced the description pane");

    BarAreas areas;
    test_client_areas(win, &areas);
    PaneRect media_area, text_area;
    split_rects(un(win), &areas, &media_area, &text_area);

    long long shown_area;
    RECT gap;
    expect(preview_rect(win, NULL, &shown_area, &gap, NULL), "the pan showed no preview");

    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);

    /* The neighbour stands at the far edge of the media pane: the strip between it
     * and the media is the background the media's own rect leaves in that pane. */
    MediaRect mr;
    transform_rect(media_view(render_media(window_render(win))), &mr);
    int strip_left = media_area.x + mr.x1;
    if (strip_left > areas.display.right) strip_left = areas.display.right;
    int empty = media_area.w - mr.dw;
    if (empty < 0) empty = 0;
    int strip_right = strip_left + empty;
    if (strip_right > areas.display.right) strip_right = areas.display.right;
    expect(gap.left == strip_left && gap.right == strip_right,
           "the gap between the media and its neighbour is %d..%d, not %d..%d",
           gap.left, gap.right, strip_left, strip_right);

    long long room = (long long)(areas.display.right - areas.display.left) *
                     (areas.display.bottom - areas.display.top) -
                     (long long)(mx1 - mx0) * (my1 - my0);
    expect(shown_area <= room, "the preview counts %lld pixels, more than the %lld outside the media",
           shown_area, room);

    release_left_button(win);
    free(other); free(image); free(pair_text);
}

/* -------------------------------------------------------------- T44.16 */

/* A transparent preview sits on the checkerboard: its tiles keep the phase the
 * top-left of the display area gives them. */
static void t44_16_a_transparent_preview_keeps_the_checker_phase(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "media-background-mode", "checkerboard");
    config_set(cfg, "checker-tile", "16");
    config_set(cfg, "media-background", "#112233");

    char* here = still_size("p44_ck.png", 200, 200, 461);
    char* back = still_size("p44_back.png", 200, 200, 462);
    char* raw  = test_private_name("p44_clear.png");
    fixture_write_png_clear(raw, 200, 200);
    free(raw);
    char* neighbour = test_private_path("p44_clear.png");

    const char* order[3] = { back, here, neighbour };
    expect(show_order(win, order, 3, here), "the first unit never came up");

    drag_left_button(win, -250);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the transparent neighbour never decoded");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");

    MediaBg bg;
    bg.mode = cfg->media_bg_mode;
    bg.rgb  = cfg->media_bg;
    bg.tile = dpi_scale(cfg->checker_tile, window_dpi(win));

    BarAreas areas;
    test_client_areas(win, &areas);

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        for (int y = shown.top; y < shown.bottom; y += 7) {
            for (int x = shown.left; x < shown.right; x += 7) {
                pixel_bgra want = color_bgr_aspixel(test_media_bg_colour(&bg,
                                        x - areas.display.left, y - areas.display.top), 255);
                expect_region_is(f, x, y, x, y, want,
                                 "the preview at %d,%d sits on tiles anchored elsewhere", x, y);
            }
        }
        test_frame_free(f);
    }

    release_left_button(win);
    free(here); free(back); free(neighbour);
}

/* -------------------------------------------------------------- T44.17 */

/* With `pan-beyond-edges=never` the media is held centred by the rails, so the
 * neighbour stands at the edge of the display area the media would touch there: a
 * pan of `d` pixels shows the neighbour's first `d` pixels at the far edge. */
static void t44_17_never_keeps_the_neighbour_at_the_display_edge(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    BarAreas areas;
    test_client_areas(win, &areas);
    int display_w = areas.display.right - areas.display.left;

    drag_left_button(win, -10);

    RECT shown, gap;
    expect(preview_rect(win, &shown, NULL, &gap, NULL), "the pan showed no preview");
    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);

    int empty = (display_w - media_displayed_w(win)) / 2;
    expect(gap.left == mx1 && gap.right == mx1 + empty,
           "the empty strip is %d..%d, not %d..%d", gap.left, gap.right, mx1, mx1 + empty);
    expect(shown.right == areas.display.right && shown.left == areas.display.right - 10,
           "the neighbour paints %d..%d instead of the last 10 pixels of the display area",
           shown.left, shown.right);

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.18 */

/* With `pan-beyond-edges=bounded` the neighbour only shows once the media has
 * started leaving the pane on the far side: by then it shows as many of its own
 * pixels at the edge as the media has lost there. */
static void t44_18_bounded_waits_for_the_media_to_leave_the_pane(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "bounded");

    BarAreas areas;
    test_client_areas(win, &areas);
    int display_w = areas.display.right - areas.display.left;

    drag_left_button(win, -100);

    long long shown_area;
    RECT gap;
    expect(!preview_rect(win, NULL, &shown_area, &gap, NULL),
           "the neighbour is previewed while the media still fills the pane");

    drag_left_button(win, -110);

    RECT shown;
    expect(preview_rect(win, &shown, &shown_area, &gap, NULL), "the pan showed no preview");
    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);

    expect(gap.left == mx1 && gap.right - gap.left == display_w - media_displayed_w(win),
           "the empty strip is %d..%d, not %d wide", gap.left, gap.right,
           display_w - media_displayed_w(win));
    expect(shown.right == areas.display.right && shown.left == areas.display.right - 10,
           "the neighbour paints %d..%d instead of the last 10 pixels of the display area",
           shown.left, shown.right);

    release_left_button(win);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.19 */

/* A media at least as wide as its pane leaves no strip empty: the neighbour touches
 * it directly. */
static void t44_19_a_wide_media_leaves_no_gap(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    char* here = still_size("p44_wide.png", 1000, 400, 471);
    char* ahead = still_size("p44_wide_ahead.png", 200, 200, 472);
    const char* order[2] = { here, ahead };
    expect(show_order(win, order, 2, here), "the first unit never came up");

    drag_left_button(win, -300);

    RECT shown, gap;
    expect(preview_rect(win, &shown, NULL, &gap, NULL), "the pan showed no preview");
    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);

    expect(gap.left == gap.right && gap.left == mx1,
           "a media filling its pane left a gap of %d..%d instead of the edge %d",
           gap.left, gap.right, mx1);
    expect(shown.left == mx1, "the neighbour starts at %d instead of the media's edge %d",
           shown.left, mx1);

    release_left_button(win);
    free(here); free(ahead);
}

/* -------------------------------------------------------------- T44.20 */

/* A pan that steps nowhere repaints on its own: the media is back where the rails
 * hold it and the neighbour it previewed is gone from the screen. */
static void t44_20_a_pan_that_steps_nowhere_repaints(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    drag_left_button(win, -100);
    release_left_button(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the snap back never settled");

    /* Captured before anything else repaints: a pan that ends without a step has
     * to bring its own repaint with it. */
    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured");

    int x0, y0, x1, y1;
    media_on_screen(win, &x0, &y0, &x1, &y1);

    BarAreas areas;
    test_client_areas(win, &areas);

    if (f) {
        expect_region_rgb_is(f, x1, areas.display.top, areas.display.right - 1,
                             areas.display.bottom - 1, color_bgr_aspixel(cfg->display_bg, 255), 0,
                             "the neighbour a pan let go of is still painted");

        int left, right;
        int ink = ink_inside(f, areas.display.left, areas.display.top,
                            areas.display.right, areas.display.bottom, &left, &right);
        expect(ink > 0, "the display area shows no media at all");
        expect(left == x0 && right == x1 - 1,
               "the media ink spans %d..%d instead of its snapped rect %d..%d",
               left, right, x0, x1 - 1);
        test_frame_free(f);
    }

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.21 */

/* A held pan-navigate gesture lifts the horizontal rails only: a media bigger
 * than its pane dragged 500 pixels down stays covering the pane, while the same
 * drag sideways takes it out of it. */
static void t44_21_a_held_pan_keeps_the_vertical_rails(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "bounded");

    char* here  = still_size("p44_tall.png", 200, 1200, 481);
    char* ahead = still_size("p44_tall_ahead.png", 200, 200, 482);
    const char* order[2] = { here, ahead };
    expect(show_order(win, order, 2, here), "the first unit never came up");

    BarAreas areas;
    test_client_areas(win, &areas);

    int mx0, my0, mx1, my1;
    media_on_screen(win, &mx0, &my0, &mx1, &my1);
    int cx = (mx0 + mx1) / 2, cy = (my0 + my1) / 2;

    Transform* view = media_view(render_media(window_render(win)));

    test_ui_mouse_down(win, cx, cy);
    for (int step = 1; step <= 10; ++step) {
        test_ui_mouse_move(win, cx, cy + 500 * step / 10);
        test_input_pump(win);
    }
    expect(test_pannav_active(window_pannav(win)), "the held button started no pan");

    MediaRect r;
    transform_rect(view, &r);
    expect(r.y0 == areas.display.top,
           "a pan of 500 pixels down left the media at y0 = %d, out of the pane %d..%d",
           r.y0, areas.display.top, areas.display.bottom);

    for (int step = 1; step <= 10; ++step) {
        test_ui_mouse_move(win, cx - 500 * step / 10, cy);
        test_input_pump(win);
    }

    transform_rect(view, &r);
    expect(r.x0 < areas.display.left,
           "the held pan did not take the media out of its pane sideways: x0 = %d", r.x0);

    test_ui_mouse_up(win, cx - 500, cy);
    test_input_pump(win);

    transform_rect(view, &r);
    expect(r.x0 == areas.display.left, "the snap back left the media at x0 = %d", r.x0);

    free(here); free(ahead);
}

/* -------------------------------------------------------------- T44.22 */

/* A pan that lets go of its neighbour takes the neighbour off the screen: the strip
 * it was painted on is display background again, even when the media did not move
 * back (the rails never snap with `pan-beyond-edges=always`). */
static void t44_22_a_let_go_neighbour_is_painted_over(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    drag_left_button(win, -250);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");

    int before_left = 0, before_right = 0;
    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int ink = ink_inside(f, shown.left, shown.top, shown.right, shown.bottom,
                            &before_left, &before_right);
        expect(ink > 0, "the neighbour painted no ink in %d..%d", shown.left, shown.right);
        test_frame_free(f);
    }

    release_left_button(win);
    expect(!test_pannav_active(window_pannav(win)), "the pan is still held after the release");

    f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int left = 0, right = 0;
        int ink = ink_inside(f, shown.left, shown.top, shown.right, shown.bottom, &left, &right);
        expect(ink == 0, "the neighbour let go of the pan still paints %d pixels, %d..%d",
               ink, left, right);
        test_frame_free(f);
    }

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.23 */

/* A finger sliding on the screen holds the preview; the finger leaving the screen
 * lets it go, and the strip it was painted on is display background again. */
static void t44_23_a_lifted_finger_leaves_no_neighbour(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    config_set(cfg, "pan-beyond-edges", "always");
    test_touchscreen_reset(window_touchscreen(win));

    BarAreas areas;
    test_client_areas(win, &areas);
    int cx = (areas.display.left + areas.display.right) / 2;
    int cy = (areas.display.top + areas.display.bottom) / 2;
    HWND hwnd = window_handle(win);

    for (int step = 0; step <= 10; ++step) {
        POINT pt = { cx - 25 * step, cy };
        expect(app_ClientToScreen(test_app(), hwnd, &pt) != FALSE, "the touch point is not on screen");
        UINT message = (step == 0) ? WM_POINTERDOWN : WM_POINTERUPDATE;
        DWORD flags = POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON;
        test_ui_send_pointer(win, hwnd, message, MAKEWPARAM(1u, flags), MAKELPARAM(pt.x, pt.y));
    }

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the finger pan showed no preview");

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int left = 0, right = 0;
        expect(ink_inside(f, shown.left, shown.top, shown.right, shown.bottom, &left, &right) > 0,
               "the neighbour painted no ink in %d..%d", shown.left, shown.right);
        test_frame_free(f);
    }

    POINT up = { cx - 250, cy };
    expect(app_ClientToScreen(test_app(), hwnd, &up) != FALSE, "the release point is not on screen");
    test_ui_send_pointer(win, hwnd, WM_POINTERUP,
                         MAKEWPARAM(1u, POINTER_MESSAGE_FLAG_INRANGE), MAKELPARAM(up.x, up.y));
    expect(!test_pannav_active(window_pannav(win)), "the pan is still held with no finger down");

    f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int left = 0, right = 0;
        int ink = ink_inside(f, shown.left, shown.top, shown.right, shown.bottom, &left, &right);
        expect(ink == 0, "the neighbour the finger let go of still paints %d pixels, %d..%d",
               ink, left, right);
        test_frame_free(f);
    }

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.24 */

/* A neighbour preview is sampled nearest whatever `downscale-image` says: the
 * preview of a media larger than the display area paints the same pixels with
 * either setting. */
static void t44_24_a_preview_is_sampled_nearest(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "default-zoom-image", "auto-fit");
    config_set(cfg, "downscale-image", "linear");

    char* big  = still_size("p44_big.png", 2000, 1600, 492);
    char* here = still_size("p44_small.png", 200, 200, 491);
    char* tail = still_size("p44_tail.png", 200, 200, 493);
    const char* order[3] = { here, big, tail };
    expect(show_order(win, order, 3, here), "the neighbour never came up");
    test_render_wait_idle(window_render(win), 2000);

    drag_left_button(win, -350);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");
    expect(shown.right > shown.left && shown.bottom > shown.top,
           "the preview covers no pixels: %d,%d..%d,%d",
           shown.left, shown.top, shown.right, shown.bottom);

    Media* neighbour = test_pannav_preview_media(window_pannav(win));
    expect(neighbour != NULL, "the preview has no media");

    int nw = 0, nh = 0;
    MediaRect pv = { 0, 0, 0, 0 };
    if (neighbour) {
        media_natural_size(neighbour, &nw, &nh);
        transform_rect(media_view(neighbour), &pv);
    }
    expect(pv.dw > 0 && pv.dw < nw && pv.dh > 0 && pv.dh < nh,
           "the preview of a %dx%d media stands at %dx%d: no downsample",
           nw, nh, pv.dw, pv.dh);

    ui_invalidate(window_render(win));
    test_input_pump(win);
    Frame* linear = test_frame_capture(win, window_render(win));
    expect(linear != NULL, "the screen could not be captured: %s", util_last_error());

    config_set(cfg, "downscale-image", "nearest");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    Frame* nearest = test_frame_capture(win, window_render(win));
    expect(nearest != NULL, "the screen could not be captured: %s", util_last_error());

    if (linear && nearest) {
        int differed = 0;
        for (int y = shown.top; y < shown.bottom; ++y)
            for (int x = shown.left; x < shown.right; ++x)
                if (test_frame_px(linear, x, y) != test_frame_px(nearest, x, y)) ++differed;

        expect(differed == 0,
               "the preview painted %d of the %d pixels in %d,%d..%d,%d differently with a linear downscale",
               differed, (shown.right - shown.left) * (shown.bottom - shown.top),
               shown.left, shown.top, shown.right, shown.bottom);
    }

    release_left_button(win);

    test_frame_free(linear);
    test_frame_free(nearest);
    free(here); free(big); free(tail);
}

/* -------------------------------------------------------------- T44.25 */

/* A neighbour the cache has no room for is decoded by the pan itself: its picture
 * reaches the screen, not just its name. */
static void t44_25_a_preview_decodes_with_no_cache_room(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 0, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    char* back  = still_size("p44_noc_back.png", 200, 200, 5011);
    char* here  = still_size("p44_noc_here.png", 200, 200, 5012);
    char* ahead = still_size("p44_noc_ahead.png", 200, 200, 5013);
    const char* order[3] = { back, here, ahead };
    expect(show_order(win, order, 3, here), "the first unit never came up");

    drag_left_button(win, 250);

    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview != NULL, "the pan built no preview");

    /* The neighbour's decode may end after the last drag step: a composite is what
     * lets the pan take the stages it published. */
    expect(test_media_wait_loaded(preview, 2000), "the neighbour's decode never finished");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(media_has_pixels(preview), "the neighbour's picture never reached the preview: %s",
           media_error_text(preview));

    ui_invalidate(window_render(win));
    test_input_pump(win);

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the pan showed no preview");

    Frame* f = test_frame_capture(win, window_render(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int plain = 0;
        for (int y = shown.top; y < shown.bottom; ++y)
            for (int x = shown.left; x < shown.right; ++x)
                if (test_frame_px(f, x, y) == cfg->display_bg) ++plain;
        expect(plain == 0, "the preview paints %d background pixels where its picture should be",
               plain);
        test_frame_free(f);
    }

    release_left_button(win);
    free(back); free(here); free(ahead);
}

/* How far the pan's gap centre is past the middle of the display area: negative
 * while it falls short of it. */
static double pan_crossing(Window* win)
{
    RECT gap;
    BarAreas areas;
    if (!preview_rect(win, NULL, NULL, &gap, NULL)) return 0.0;
    test_client_areas(win, &areas);

    int side = test_pannav_side(window_pannav(win));
    double centre = (double)gap.left + gap.right;      /* twice the gap's centre */
    double mid    = (double)areas.display.left + areas.display.right;

    return (side < 0) ? (centre - mid) / 2.0 : (mid - centre) / 2.0;
}

/* A speed weight that makes the coast a pan's speed predicts worth `worth_px` for a
 * pan whose steps fall inside one millisecond: with no measured span its newest step
 * of `step_px` pixels stands for one tick, and a coast carries it over
 * `divisor / (divisor - 1)` ticks. */
static void speed_weight(Window* win, double worth_px, double step_px)
{
    double divisor = window_config(win)->pan_coast_inertia_divisor;
    double reach   = divisor > 1.0 ? divisor / (divisor - 1.0) : 1.0;
    char text[40];
    double dpi = (double)window_dpi(win);
    sprintf(text, "%.6f", worth_px * dpi / (step_px * reach * 96.0));
    config_set(window_config(win), "pan-navigate-speed-weight", text);
}

/* -------------------------------------------------------------- T44.26 */

/* With the ending speed worth nothing, a pan that stops short of the middle of the
 * display area steps nowhere. */
static void t44_26_a_pan_whose_speed_counts_nothing_stops_short(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-weight", "0");

    drag_left_button(win, -250);

    long long shown_area;
    bool crossed;
    expect(preview_rect(win, NULL, &shown_area, NULL, &crossed), "the pan showed no preview");
    expect(shown_area > 0 && !crossed, "this pan stands beside the media past the middle already");

    Media* before = render_media(window_render(win));
    release_left_button(win);
    expect(render_media(window_render(win)) == before,
           "a pan whose speed weighs nothing stepped onto a neighbour");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.27 */

/* The same pan, ending at the same place: the speed its last step carries is enough
 * to push it onto the neighbour. */
static void t44_27_the_speed_of_a_pan_carries_it_onto_the_neighbour(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");

    drag_left_button(win, -250);

    double short_by = -pan_crossing(win);
    expect(short_by > 0.0, "the pan ends %f pixels past the middle of the display area", short_by);

    /* Ten steps of 25 pixels: the newest one stands alone in the history. */
    speed_weight(win, 2.0 * short_by, 25.0);

    release_left_button(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    const char* now = media_current_path(render_media(window_render(win)));
    expect(now && strcmp(now, c) == 0, "the speed of the pan left it on \"%s\" instead of \"%s\"",
           now ? now : "(nothing)", c);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.28 */

/* A pan that slides back before it comes up: the step back is the newest one in the
 * history and takes the forward speed away, so the pan steps nowhere. */
static void t44_28_turning_back_takes_the_pan_speed_away(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");

    drag_left_button(win, -250);

    /* One step back: the pointer stands where the drag left it. */
    test_app_advance_tick(test_app(), DRAG_STEP_MS);
    test_ui_mouse_move(win, test_input_cursor_x(win) + 30, test_input_cursor_y(win));
    test_input_pump(win);

    double short_by = -pan_crossing(win);
    expect(short_by > 0.0, "the turned-back pan ends %f pixels past the middle", short_by);

    speed_weight(win, 2.0 * short_by, 30.0);

    Media* before = render_media(window_render(win));
    release_left_button(win);

    expect(render_media(window_render(win)) == before,
           "the pan stepped onto a neighbour although its newest step went back");
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.29 */

/* The window decides how far back the pan's motion counts: with one of 10 ms only the
 * newest of ten steps of 25 pixels stands in the history - 25 pixels over no measured
 * span - while a window of 100 ms weighs all of them: 137.5 pixels over the 45
 * milliseconds they span, 1.96 times the motion per millisecond. */
static void t44_29_the_speed_window_reaches_back_only_so_far(Window* win)
{
    Config* cfg = window_config(win);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    test_app_set_refresh_rate(test_app(), 60);   /* a coast's reach is one tick long */

    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");

    PanNav* nav = window_pannav(win);

    /* A weight that makes that single step worth nine tenths of the distance the pan
     * falls short: the steps a 100 ms window reaches carry it past it. */
    config_set(cfg, "pan-navigate-speed-window-ms", "10");
    drag_left_button(win, -250);

    const Gesture* drag = &window_input(win)->_drag;
    expect(test_gesture_step_slots(drag) == 10, "a window of 10 ms keeps %d slots, not 10",
           test_gesture_step_slots(drag));
    expect(test_gesture_step_count(drag) == 10, "ten steps ten milliseconds apart filled %d slots",
           test_gesture_step_count(drag));

    double short_by = -pan_crossing(win);
    expect(short_by > 0.0, "the pan ends %f pixels past the middle of the display area", short_by);
    speed_weight(win, 0.9 * short_by, 25.0);

    Media* before = render_media(window_render(win));
    release_left_button(win);
    expect(render_media(window_render(win)) == before,
           "a window of 10 ms let the steps before the newest one count");

    free(a); free(b); free(c);
    expect(three_stills(win, &a, &b, &c), "the order could not be shown again");

    config_set(cfg, "pan-navigate-speed-window-ms", "100");
    drag_left_button(win, -250);

    /* The neighbour the pan leans onto may still be decoding: a composite is what
     * lets the pan take the stages that decode publishes. */
    Media* preview = test_pannav_preview_media(nav);
    expect(preview != NULL, "the pan built no preview");
    expect(test_media_wait_loaded(preview, 2000), "the neighbour's decode never finished");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    release_left_button(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the step never settled");

    const char* now = media_current_path(render_media(window_render(win)));
    expect(now && strcmp(now, c) == 0, "the steps inside a 100 ms window did not carry the pan onto \"%s\"", c);

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.30 */

/* The preload cache gives the neighbour up while the pan is held: the preview is
 * taken from the cache again, or built by the pan, instead of painted from an
 * object the pipeline has released. */
static void t44_30_a_preview_the_cache_gives_up(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");

    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");

    drag_left_button(win, -250);
    Media* preview = test_pannav_preview_media(window_pannav(win));
    expect(preview == test_split_cached_side(un(win), 1),
           "the preview is not the neighbour the cache holds");

    /* The cache shrinks: its slots, and the preview object in one of them, go. */
    counts(0, 0, 2);
    ui_invalidate(rd(win));
    test_input_pump(win);

    /* The pan is still held: the next pass stands a live neighbour again, one it
     * decoded for itself. */
    test_ui_mouse_move(win, test_input_cursor_x(win) - 20, test_input_cursor_y(win));
    test_input_pump(win);

    Media* again = test_pannav_preview_media(window_pannav(win));
    expect(again != NULL, "the pan lost its neighbour when the cache gave it up");
    expect(test_media_wait_loaded(again, 2000), "the neighbour the pan built never decoded");

    /* Its stages reach the preview only through a pass that paints it. */
    ui_invalidate(rd(win));
    test_input_pump(win);

    expect(media_has_pixels(again), "the neighbour the pan built has no picture: %s",
           media_error_text(again));

    RECT shown;
    expect(preview_rect(win, &shown, NULL, NULL, NULL), "the rebuilt neighbour is not shown");
    Frame* f = test_frame_capture(win, rd(win));
    expect(f != NULL, "the screen could not be captured: %s", util_last_error());
    if (f) {
        int plain = 0;
        for (int y = shown.top; y < shown.bottom; ++y)
            for (int x = shown.left; x < shown.right; ++x)
                if (test_frame_px(f, x, y) == cfg->display_bg) ++plain;
        expect(plain == 0, "the rebuilt neighbour paints %d background pixels where its "
                           "picture should be", plain);
        test_frame_free(f);
    }

    release_left_button(win);
    expect(test_render_wait_idle(rd(win), 2000), "the pan never came to rest");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.31 */

/* The pan the media's view holds, in device pixels off the pane centre. */
static void pan_of(Window* win, long long* x, long long* y)
{
    transform_pan_get(media_view(render_media(window_render(win))), x, y);
}

/* One tick of the coasting timer, one period after the tick before it. A clock of
 * 0 starts from the coast's own last tick, so the timing is exact. */
static bool coast_tick(Window* win, unsigned long long* clock)
{
    PanNav* nav = window_pannav(win);
    if (*clock == 0) *clock = nav->_coast_last_tick;
    *clock += nav->_coast_period_ms;
    return pannav_coast_tick(nav, *clock);
}

/* A pan that ends short of the neighbour leaves the media coasting in the direction
 * the pan went. */
static void t44_31_a_pan_that_steps_nowhere_leaves_the_media_coasting(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");   /* coasting only: no step onto a neighbour */

    drag_left_button(win, -250);
    Media* before = render_media(window_render(win));
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(render_media(window_render(win)) == before, "the pan stepped onto a neighbour and coasted");
    expect(test_pannav_coasting(nav), "a pan that stepped nowhere left nothing coasting");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(x0 == -250 && y0 == 0, "the coast starts from the pan %d,%d instead of -250,0", x0, y0);

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(coast_tick(win, &clock), "the first coasting tick stopped the coast");

    long long x1, y1;
    pan_of(win, &x1, &y1);
    expect(x1 < x0, "the coast did not carry the media left: pan went from %d to %d", x0, x1);
    expect(y1 == y0, "a pan with no vertical motion coasted %d pixels up or down", y1 - y0);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.32 */

/* The speed the coast carries is the pan's motion divided by `pan-coast-inertia-divisor`
 * every tick, so every tick moves the media less than the one before it and the
 * coast comes to a halt on its own. */
static void t44_32_the_coast_divides_its_speed_every_tick(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "pan-coast-inertia-divisor", "2");
    test_app_set_refresh_rate(test_app(), 60);   /* a tick is one inertia interval */

    drag_left_button(win, -250);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "the coast never started");

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    long long x_prev, y_prev;
    pan_of(win, &x_prev, &y_prev);

    long long total = 0, last_step = 0;
    int ticks = 0;

    while (coast_tick(win, &clock)) {
        long long x, y;
        (void)y;
        pan_of(win, &x, &y);

        long long step = x_prev - x;   /* pixels the tick carried the media further left */
        expect(step > 0, "tick %d of the coast moved the media nowhere", ticks + 1);
        if (ticks) expect(step < last_step, "tick %d of the coast moved %d pixels, tick %d moved %d",
                          ticks, step, ticks + 1, last_step);

        last_step = step;
        x_prev = x;
        total += step;
        ++ticks;
        expect(ticks < 100, "the coast never stopped");
    }

    /* A newest step of -25: 12.5, 6.25, 3.125, 1.5625 pixels of motion before the
     * speed falls to one pixel per tick. */
    expect(ticks == 4, "the coast lasted %d ticks instead of 4", ticks);
    expect(total >= 20 && total <= 30, "the coast carried the media %d pixels instead of about 24", total);
    expect(!test_pannav_coasting(nav), "the coast kept its state after it ended");

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.33 */

/* The divisor is the coast's only decay: a bigger one ends it sooner. */
static void t44_33_the_divisor_decides_when_the_coast_ends(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    test_app_set_refresh_rate(test_app(), 60);   /* a tick is one inertia interval */

    /* 25 pixels of motion per tick: it lasts until the speed falls to one. */
    int ticks_by_divisor[3] = { 2, 4, 7 };
    const char* divisors[3] = { "4", "2", "1.5" };

    for (int i = 0; i < 3; ++i) {
        centre_media(win);
        config_set(cfg, "pan-coast-inertia-divisor", divisors[i]);

        drag_left_button(win, -250);
        release_left_button(win);

        PanNav* nav = window_pannav(win);
        expect(test_pannav_coasting(nav), "no coast with divisor %s", divisors[i]);

        unsigned long long clock = 0;   /* seeded from the coast's own last tick */
        int ticks = 0;
        while (coast_tick(win, &clock)) {
            ++ticks;
            expect(ticks < 100, "the coast with divisor %s never stopped", divisors[i]);
        }
        expect(ticks == ticks_by_divisor[i], "divisor %s coasted %d ticks instead of %d",
               divisors[i], ticks, ticks_by_divisor[i]);
    }

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.34 */

/* A pan with no vertical motion never counts vertically toward the step onto the
 * neighbour, but a pan that moves vertically coasts vertically. */
static void t44_34_vertical_pan_motion_coasts_without_navigating(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "100");

    /* Straight down: the media leans to no side, so the pan steps nowhere. */
    drag_left_button_xy(win, 0, -200);
    Media* before = render_media(window_render(win));
    release_left_button(win);

    expect(render_media(window_render(win)) == before, "vertical pan motion navigated");

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "a pan that only moved vertically left nothing coasting");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(x0 == 0, "the pan that moved nothing sideways ended at x %d", x0);

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(coast_tick(win, &clock), "the first coasting tick stopped the coast");

    long long x1, y1;
    pan_of(win, &x1, &y1);
    expect(y1 < y0, "the coast did not carry the media up: pan went from %d to %d", y0, y1);
    expect(x1 == x0, "a coast with no horizontal motion moved the media sideways to %d", x1);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.35 */

/* The speed-weight of the navigation decision does not touch the speed the coast
 * carries. */
static void t44_35_the_speed_weight_leaves_the_coast_alone(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "pan-coast-inertia-divisor", "2");
    test_app_set_refresh_rate(test_app(), 60);   /* a tick is one inertia interval */

    drag_left_button(win, -250);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "a pan whose speed counts nothing for navigation coasted nowhere");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(x0 == -250, "the pan ended at %d instead of -250", x0);

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(coast_tick(win, &clock), "the coast stopped before it moved the media");

    long long x1, y1;
    pan_of(win, &x1, &y1);
    expect(x0 - x1 >= 10 && x0 - x1 <= 15, "the coast carried %d pixels, not the pan's own 12.5", x0 - x1);

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.36 */

/* A coast against rails that do not let the pan go any further ends at the first
 * tick: the media stays where the rails left it. */
static void t44_36_a_clamped_pan_ends_the_coast(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");

    /* Straight down: the media is shorter than its pane, so the vertical rails
     * hold the pan at its centre and the pan steps nowhere. */
    drag_left_button_xy(win, 0, -200);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "the pan the rails held left nothing coasting");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(x0 == 0 && y0 == 0, "the rails left the pan at %d,%d", x0, y0);

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(!coast_tick(win, &clock), "a pan the rails pin kept coasting");
    expect(!test_pannav_coasting(nav), "the coast stayed armed after the rails refused its pan");

    long long x1, y1;
    pan_of(win, &x1, &y1);
    expect(x1 == 0 && y1 == 0, "the coast pushed the pinned pan to %d,%d", x1, y1);

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.37 */

/* A pan somebody else takes in hand - a new press, a key, a finger - ends the coast
 * of the gesture before it. */
static void t44_37_another_pan_ends_the_coast(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");

    PanNav* nav = window_pannav(win);

    drag_left_button(win, -250);
    release_left_button(win);
    expect(test_pannav_coasting(nav), "the first pan left nothing coasting");
    test_ui_mouse_down(win, test_input_cursor_x(win), test_input_cursor_y(win));
    test_input_pump(win);
    expect(!test_pannav_coasting(nav), "a new press left the media coasting");
    test_ui_mouse_up(win, test_input_cursor_x(win), test_input_cursor_y(win));
    test_input_pump(win);

    /* A pan by key: the coast finds the pan where it does not expect it. */
    centre_media(win);
    drag_left_button(win, -250);
    release_left_button(win);
    expect(test_pannav_coasting(nav), "the second pan left nothing coasting");
    test_ui_send_key(win, 'A');
    test_input_pump(win);

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(!coast_tick(win, &clock), "a key pan left the media coasting from the gesture before it");
    expect(!test_pannav_coasting(nav), "the coast kept its timer after a key took the pan");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.38 */

/* The coast belongs to the media it started on: navigating away ends it. */
static void t44_38_a_new_media_ends_the_coast(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");

    drag_left_button(win, -250);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "the pan left nothing coasting");

    test_ui_send_key(win, VK_RIGHT);
    test_input_pump(win);
    expect(test_render_wait_idle(window_render(win), 2000), "the navigation never settled");

    unsigned long long clock = 0;   /* seeded from the coast's own last tick */
    expect(!coast_tick(win, &clock), "the coast carried on over the media the pan never belonged to");
    expect(!test_pannav_coasting(nav), "the coast kept its state through a navigation");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.39 */

/* A finger down on the screen takes the pan back, ending a coast from the mouse. */
static void t44_39_a_finger_down_ends_the_coast(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    test_touchscreen_reset(window_touchscreen(win));

    drag_left_button(win, -250);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(test_pannav_coasting(nav), "the pan left nothing coasting");

    BarAreas areas;
    test_client_areas(win, &areas);
    POINT pt = { (areas.display.left + areas.display.right) / 2,
                 (areas.display.top  + areas.display.bottom) / 2 };
    HWND hwnd = window_handle(win);
    expect(app_ClientToScreen(test_app(), hwnd, &pt) != FALSE, "the touch point is not on screen");
    test_ui_send_pointer(win, hwnd, WM_POINTERDOWN,
                         MAKEWPARAM(1u, POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON),
                         MAKELPARAM(pt.x, pt.y));

    expect(!test_pannav_coasting(nav), "a finger on the screen left the media coasting");

    test_ui_send_pointer(win, hwnd, WM_POINTERUP,
                         MAKEWPARAM(1u, POINTER_MESSAGE_FLAG_INRANGE), MAKELPARAM(pt.x, pt.y));

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.40 */

/* The coast ticks once per screen refresh: the rate the app is told the screen
 * runs at, never faster than the shortest timer the system allows. A tick covers
 * as much time as the timer's period says, so the motion it applies follows the
 * rate. */
static void t44_40_the_coast_ticks_at_the_refresh_rate(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "pan-coast-inertia-divisor", "2");

    PanNav* nav = window_pannav(win);

    static const struct { unsigned int hz; UINT period_ms; } rates[] = {
        { 50,  20 },
        { 60,  16 },
        { 144, USER_TIMER_MINIMUM },   /* 6 ms: no timer runs faster than this */
    };

    for (size_t i = 0; i < countof(rates); ++i) {
        test_app_set_refresh_rate(test_app(), rates[i].hz);
        centre_media(win);

        drag_left_button(win, -250);
        release_left_button(win);

        expect(test_pannav_coasting(nav), "the pan at %u Hz left nothing coasting", rates[i].hz);
        expect(nav->_coast_period_ms == rates[i].period_ms,
               "the coast ticks every %u ms at %u Hz instead of %u ms",
               nav->_coast_period_ms, rates[i].hz, rates[i].period_ms);

        pannav_stop_coast(nav);
        expect(!test_pannav_coasting(nav), "the coast stayed armed after it was stopped");
    }

    /* At 50 Hz a tick covers 20 ms: the coast starts at 25 pixels per 16 ms interval
     * scaled to that tick (31.25) and halved by the divisor. */
    test_app_set_refresh_rate(test_app(), 50);
    centre_media(win);
    drag_left_button(win, -250);
    release_left_button(win);

    unsigned long long clock = 0;
    long long x0, y0, x1, y1, x2, y2;
    pan_of(win, &x0, &y0);

    expect(coast_tick(win, &clock), "the coast never ticked");
    pan_of(win, &x1, &y1);
    expect(x0 - x1 == 16, "a tick of one 20 ms period carried %d pixels instead of 16", x0 - x1);

    expect(coast_tick(win, &clock), "the coast stopped at its second tick");
    pan_of(win, &x2, &y2);
    /* 20 ms of decay is 1.25 inertia intervals: 15.625 / 2^1.25. */
    expect(x1 - x2 == 7, "the second tick carried %d pixels instead of 7", x1 - x2);

    /* A tick that covers two periods carries twice the motion of one that covers
     * a single period. */
    pannav_stop_coast(nav);
    centre_media(win);
    drag_left_button(win, -250);
    release_left_button(win);

    pan_of(win, &x0, &y0);
    clock = nav->_coast_last_tick + 2ULL * nav->_coast_period_ms;
    expect(pannav_coast_tick(nav, clock), "a coast of two periods never ticked");
    pan_of(win, &x1, &y1);
    expect(x0 - x1 == 31, "two periods carried %d pixels instead of 31", x0 - x1);
    expect(y1 == 0, "a coast with no vertical motion moved the pan to %d", y1);
    (void)y2;

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.41 */

/* The step the release itself takes is recorded even when the pointer did not
 * move: the pan's motion is measured against the moment it let go, so a hand that
 * held still for longer than the speed window ends with no speed at all - no step
 * onto the neighbour, no coast. */
static void t44_41_a_pan_that_holds_still_before_it_ends_has_no_speed(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "500");
    config_set(cfg, "pan-navigate-speed-weight", "100");

    PanNav* nav = window_pannav(win);

    /* The pan's motion: ten steps over one hundred milliseconds. */
    drag_left_button(win, -250);

    /* The hand holds still for longer than the window before the button comes up. */
    test_app_advance_tick(test_app(), 600);

    Media* before = render_media(window_render(win));
    release_left_button(win);

    expect(test_gesture_step_count(&window_input(win)->_drag) == 11,
           "the release left the pan's %d steps of motion alone in the history",
           test_gesture_step_count(&window_input(win)->_drag));
    expect(!test_pannav_coasting(nav),
           "a pan that stood still longer than its window kept the speed it built up");
    expect(render_media(window_render(win)) == before,
           "a pan whose speed fell out of the window stepped onto a neighbour");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.42 */

/* Rails pin the vertical pan: the coast loses that axis and keeps carrying the media
 * sideways until its own speed runs out. */
static void t44_42_a_pinned_axis_stops_only_that_axis(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char *a = still_size("p44_pin_a.png", 2000, 200, 441);
    char *b = still_size("p44_pin_b.png", 2000, 200, 442);
    char *c = still_size("p44_pin_c.png", 2000, 200, 443);
    const char* order[3] = { a, b, c };
    expect(show_order(win, order, 3, b), "the first unit never came up");

    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-coast-inertia-divisor", "2");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    test_app_set_refresh_rate(test_app(), 60);

    centre_media(win);

    Media* before = render_media(window_render(win));
    drag_left_button_xy(win, -200, -200);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(render_media(window_render(win)) == before, "the pan stepped onto a neighbour");
    expect(test_pannav_coasting(nav), "the pan that stepped nowhere left nothing coasting");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(y0 == 0, "the rails did not pin the vertical pan at %d", y0);

    unsigned long long clock = 0;
    expect(coast_tick(win, &clock), "the first coasting tick stopped the coast");
    expect(nav->_coast_vy == 0.0, "the pinned vertical axis kept a coast speed of %g", nav->_coast_vy);
    expect(nav->_coast_vx != 0.0, "the horizontal axis lost its coast speed to the pinned vertical one");
    expect(test_pannav_coasting(nav), "the coast ended with the axis its rails pinned");

    long long x_prev, y_prev;
    pan_of(win, &x_prev, &y_prev);
    expect(y_prev == 0, "the coast carried the pinned axis to %d", y_prev);

    long long total = 0;
    int ticks = 0;
    while (coast_tick(win, &clock)) {
        long long x, y;
        pan_of(win, &x, &y);
        expect(y == 0, "tick %d of the coast panned the pinned axis to %d", ticks + 1, y);

        long long step = x_prev - x;
        expect(step > 0, "tick %d of the coast carried the media nowhere", ticks + 1);
        total += step;
        x_prev = x;
        ++ticks;
        expect(ticks < 100, "the coast never stopped");
    }

    expect(ticks >= 3, "the coast outliving the pinned axis lasted only %d ticks", ticks);
    expect(total >= 8 && total <= 40, "the coast carried the media %d pixels instead of about 10", total);
    expect(!test_pannav_coasting(nav), "the coast kept its state after it ended");

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.43 */

/* The coast's speed is the pan's motion per millisecond, carried one tick at a
 * time: the same drag starts twice as fast on a tick twice as long. */
static void t44_43_the_coast_speed_is_the_pan_motion_per_millisecond(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-weight", "0");   /* the pan never steps onto a neighbour */
    config_set(cfg, "pan-navigate-speed-window-ms", "500");
    config_set(cfg, "pan-coast-inertia-divisor", "2");

    PanNav* nav = window_pannav(win);

    /* Ten steps of 25 pixels, spanning 90 ms: 227.5 weighted pixels over 81
     * weighted milliseconds, 2.81 per millisecond - 44.9 per 16 ms tick, halved by
     * the divisor. */
    test_app_set_refresh_rate(test_app(), 60);
    centre_media(win);
    drag_left_button(win, -250);
    release_left_button(win);

    expect(test_pannav_coasting(nav), "the pan left nothing coasting");
    expect(nav->_coast_vx > -22.7 && nav->_coast_vx < -22.2,
           "the coast carries %g pixels per 16 ms tick instead of 22.5", nav->_coast_vx);
    double per_16 = nav->_coast_vx;
    pannav_stop_coast(nav);

    /* Same drag, 20 ms tick: twice the motion. */
    test_app_set_refresh_rate(test_app(), 50);
    centre_media(win);
    drag_left_button(win, -250);
    release_left_button(win);

    expect(test_pannav_coasting(nav), "the pan at 50 Hz left nothing coasting");
    double per_20 = per_16 * 20.0 / 16.0;
    expect(nav->_coast_vx > per_20 - 0.2 && nav->_coast_vx < per_20 + 0.2,
           "a 20 ms tick starts at %g pixels per tick instead of %g", nav->_coast_vx, per_20);

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.44 */

/* The decay runs on elapsed time, so the refresh rate only decides how finely the
 * coast is sampled: the same drag carries the media about the same distance at 50,
 * 60 or 144 Hz, and the coast just lasts more ticks at the higher rate. */
static void t44_44_the_coast_reach_is_independent_of_the_refresh_rate(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "pan-coast-inertia-divisor", "2");

    PanNav* nav = window_pannav(win);

    static const unsigned int rates[] = { 50, 60, 144 };
    int last_ticks = 0;

    for (size_t i = 0; i < countof(rates); ++i) {
        test_app_set_refresh_rate(test_app(), rates[i]);
        centre_media(win);

        drag_left_button(win, -250);
        release_left_button(win);
        expect(test_pannav_coasting(nav), "the pan at %u Hz left nothing coasting", rates[i]);

        unsigned long long clock = 0;
        long long total = 0;
        int ticks = 0;
        long long x_prev, y_prev;
        pan_of(win, &x_prev, &y_prev);
        while (coast_tick(win, &clock)) {
            long long x, y;
            (void)y;
            pan_of(win, &x, &y);
            total += x_prev - x;
            x_prev = x;
            ++ticks;
            expect(ticks < 100, "the coast at %u Hz never stopped", rates[i]);
        }

        expect(total >= 18 && total <= 30, "the coast at %u Hz carried %d pixels instead of about 20",
               rates[i], total);
        expect(i == 0 || ticks >= last_ticks,
               "the coast at %u Hz lasted %d ticks, fewer than the previous rate's %d",
               rates[i], ticks, last_ticks);
        last_ticks = ticks;
    }

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.45 */

/* A device with its navigation gate closed and its coast gate open pans with no
 * preview, steps nowhere, and still leaves the media coasting when it lets go. */
static void t44_45_a_pan_that_does_not_navigate_still_coasts(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", false);
    test_config_set_bool(cfg, "pan-coast-mouse", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");

    drag_left_button(win, -250);
    expect(test_pannav_preview_media(window_pannav(win)) == NULL,
           "a pan whose navigation gate is closed painted a neighbour");

    Media* before = render_media(window_render(win));
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(render_media(window_render(win)) == before,
           "a pan with its navigation gate closed stepped onto a neighbour");
    expect(test_pannav_coasting(nav), "a pan whose coast gate is open left nothing coasting");

    long long x0, y0;
    pan_of(win, &x0, &y0);
    expect(x0 == -250 && y0 == 0, "the coast starts from the pan %d,%d instead of -250,0", x0, y0);

    unsigned long long clock = 0;
    expect(coast_tick(win, &clock), "the coast of a non-navigating pan never ticked");

    long long x1, y1;
    pan_of(win, &x1, &y1);
    expect(x1 < x0, "the coast did not carry the media left: pan went from %d to %d", x0, x1);
    expect(!test_pannav_preview_media(nav), "a coasting pan that does not navigate kept a preview");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.46 */

/* With the coast gate closed a pan that steps nowhere leaves the media exactly where
 * the pan left it, even when its navigation gate is open. */
static void t44_46_a_closed_coast_gate_leaves_nothing_coasting(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    test_config_set_bool(cfg, "pan-coast-mouse", false);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-window-ms", "1");
    config_set(cfg, "pan-navigate-speed-weight", "0");

    drag_left_button(win, -250);
    release_left_button(win);

    PanNav* nav = window_pannav(win);
    expect(!test_pannav_coasting(nav), "a pan coasted with its coast gate closed");

    long long x, y;
    pan_of(win, &x, &y);
    expect(x == -250 && y == 0, "a coastless release moved the media pan to %d,%d instead of -250,0", x, y);

    free(a); free(b); free(c);
}

/* ---------------------------------------------------- a pan held across a change */

/* The media under a held pan is the one that paints the pane at the moment the pan
 * began; the pan's rails belong to the gesture, not to that object. */

static long long held_pan_x(Window* win)
{
    long long px = 0, py = 0;
    transform_pan_get(media_view(render_media(rd(win))), &px, &py);
    return px;
}

static void t44_47_a_held_pan_pans_a_thumbnail_and_its_media(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");
    config_set(cfg, "default-zoom-image", "fit");

    char* priv = test_private_name("p44_47.jpg");
    fixture_write_jpg_preview(priv, 1200, 900, 447, 90, 40, 30, 448);
    free(priv);
    char* a = test_private_path("p44_47.jpg");
    char* b = still_size("p44_47_b.png", 200, 200, 449);
    const char* order[2] = { a, b };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);
    vo_seed(window_view_order(win), order, 2, a);
    render_show(rd(win), a);

    LoaderThread* loader = media_loader(render_media(rd(win)));
    expect(loader != NULL, "the held decode has no loader to step");

    int steps = 0;
    while (!test_loader_preview(loader) && test_loader_step(loader)) ++steps;
    render_apply_stages(rd(win));
    expect(test_media_displayed_is_preview(render_media(rd(win))),
           "the decode never published its preview stage");

    drag_left_button(win, -120);
    expect(held_pan_x(win) == -120, "the pan did not move the thumbnail");
    expect(gap_width(win) > 0, "the thumbnail's pan shows no neighbour beside it");

    test_loader_release(loader);
    test_loader_wait_terminal(loader, 4000);
    ui_invalidate(rd(win));
    test_input_pump(win);
    expect(!test_media_displayed_is_preview(render_media(rd(win))),
           "the media is still a thumbnail after its decode finished");

    test_app_advance_tick(test_app(), DRAG_STEP_MS);
    test_ui_mouse_move(win, test_input_cursor_x(win) - 60, test_input_cursor_y(win));
    test_input_pump(win);
    expect(held_pan_x(win) == -180, "the pan lost its rails when the media arrived");

    release_left_button(win);
    expect(held_pan_x(win) == 0, "the released pan did not snap back inside the rails");

    Media* neighbour = test_pannav_preview_media(window_pannav(win));
    if (neighbour) test_loader_release(media_loader(neighbour));
    test_loader_hold_upcoming(false);
    free(a); free(b);
}

static void t44_48_a_held_pan_keeps_its_rails_when_the_pane_changes(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 3);
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");

    char* a = still_size("p44_48_a.png", 400, 300, 451);
    char* b = still_size("p44_48_b.png", 400, 300, 452);
    char* c = still_size("p44_48_c.png", 400, 300, 453);
    const char* order[3] = { a, b, c };

    window_set_size(win, 600, 400);
    test_loader_hold_upcoming(true);
    vo_seed(window_view_order(win), order, 3, a);
    render_show(rd(win), a);

    LoaderThread* first = media_loader(render_media(rd(win)));
    if (first) { test_loader_release(first); test_loader_wait_terminal(first, 4000); }
    ui_invalidate(rd(win));
    test_input_pump(win);

    render_show(rd(win), b);
    expect(render_media(rd(win)) != split_side_a(un(win)),
           "the pane already paints the item still being decoded");

    drag_left_button(win, -120);
    expect(held_pan_x(win) == -120, "the pan held over the backdrop did not move it");

    LoaderThread* second = media_loader(split_side_a(un(win)));
    if (second) { test_loader_release(second); test_loader_wait_terminal(second, 4000); }
    ui_invalidate(rd(win));
    test_input_pump(win);
    expect(render_media(rd(win)) == split_side_a(un(win)),
           "the decoded item did not take the pane it belongs to");

    test_app_advance_tick(test_app(), DRAG_STEP_MS);
    test_ui_mouse_move(win, test_input_cursor_x(win) - 60, test_input_cursor_y(win));
    test_input_pump(win);
    expect(held_pan_x(win) == -60, "the pan lost its rails when the pane changed hands");

    release_left_button(win);
    expect(held_pan_x(win) == 0, "the released pan did not snap back inside the rails");

    Media* neighbour = test_pannav_preview_media(window_pannav(win));
    if (neighbour) test_loader_release(media_loader(neighbour));
    test_loader_hold_upcoming(false);
    free(a); free(b); free(c);
}

/* --------------------------------------------------- pans of several devices */

/* Slide a finger down onto the middle of the display area and carry it (dx,dy)
 * device pixels in `steps` packets, one packet per DRAG_STEP_MS. */
static void slide_finger(Window* win, unsigned id, int dx, int dy, int steps)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    int cx = (areas.display.left + areas.display.right) / 2;
    int cy = (areas.display.top + areas.display.bottom) / 2;
    HWND hwnd = window_handle(win);

    for (int step = 0; step <= steps; ++step) {
        if (step) test_app_advance_tick(test_app(), DRAG_STEP_MS);

        POINT pt = { cx + dx * step / steps, cy + dy * step / steps };
        expect(app_ClientToScreen(test_app(), hwnd, &pt) != FALSE, "the touch point is not on screen");
        UINT message = (step == 0) ? WM_POINTERDOWN : WM_POINTERUPDATE;
        DWORD flags = POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON;
        test_ui_send_pointer(win, hwnd, message, MAKEWPARAM(id, flags), MAKELPARAM(pt.x, pt.y));
    }
}

/* Lift the finger with that id off the screen. */
static void lift_finger(Window* win, unsigned id)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    POINT pt = { areas.display.right, areas.display.bottom };
    expect(app_ClientToScreen(test_app(), window_handle(win), &pt) != FALSE, "the release point is not on screen");
    test_ui_send_pointer(win, window_handle(win), WM_POINTERUP,
                         MAKEWPARAM(id, POINTER_MESSAGE_FLAG_INRANGE), MAKELPARAM(pt.x, pt.y));
}

/* -------------------------------------------------------------- T44.49 */

/* A mouse drag and a finger on the screen are held at the same time: every device
 * keeps the steps of its own pan, and the rails stay lifted as long as one of them
 * is still in hand. */
static void t44_49_two_devices_hold_their_pans_at_once(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    test_config_set_bool(cfg, "pan-coast-mouse", false);
    test_config_set_bool(cfg, "pan-coast-touchscreen", false);
    test_touchscreen_reset(window_touchscreen(win));

    PanNav* nav = window_pannav(win);
    const Gesture* drag  = &window_input(win)->_drag;
    const Gesture* touch = &window_touchscreen(win)->_gesture;

    drag_left_button(win, -250);
    slide_finger(win, 2u, 100, 0, 10);

    expect(test_pannav_holds(nav, PAN_DEVICE_MOUSE),       "the held button lost its pan");
    expect(test_pannav_holds(nav, PAN_DEVICE_TOUCHSCREEN), "a finger on the screen holds no pan");
    expect(test_gesture_step_count(drag)  == 10, "the mouse pan kept %d steps of its own",
           test_gesture_step_count(drag));
    expect(test_gesture_step_count(touch) == 10, "the finger's pan kept %d steps of its own",
           test_gesture_step_count(touch));

    release_left_button(win);

    expect(!test_pannav_holds(nav, PAN_DEVICE_MOUSE), "the button came up and still holds a pan");
    expect(test_pannav_holds(nav, PAN_DEVICE_TOUCHSCREEN), "the finger's pan went with the button");
    expect(held_pan_x(win) != 0, "the button coming up closed the rails the finger still holds: pan %lld",
           held_pan_x(win));

    lift_finger(win, 2u);

    expect(!test_pannav_active(nav), "a pan is still held with nothing in hand");
    expect(held_pan_x(win) == 0, "the last pan let go with its rails still down: pan %lld",
           held_pan_x(win));

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.50 */

/* A pan that ends while another one is still in hand leaves nothing coasting: the
 * view keeps moving only with the motion of the pan that let go last. */
static void t44_50_only_the_pan_that_ends_last_coasts(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    test_config_set_bool(cfg, "pan-coast-mouse", true);
    test_config_set_bool(cfg, "pan-navigate-touchscreen", false);
    test_config_set_bool(cfg, "pan-coast-touchscreen", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "pan-coast-inertia-divisor", "2");
    test_app_set_refresh_rate(test_app(), 60);
    test_touchscreen_reset(window_touchscreen(win));
    centre_media(win);

    PanNav* nav = window_pannav(win);

    drag_left_button(win, -250);          /* the mouse pulls the view left */
    slide_finger(win, 3u, 250, 0, 10);    /* the finger drags it right again */

    release_left_button(win);
    expect(test_pannav_holds(nav, PAN_DEVICE_TOUCHSCREEN), "the finger's pan went with the button");
    expect(!test_pannav_coasting(nav), "a pan ended while another one was still in hand and coasting started");

    lift_finger(win, 3u);
    expect(test_pannav_coasting(nav), "the pan that let go last left nothing coasting");
    expect(nav->_coast_vx > 0.0, "the coast carries %g pixels per tick: the mouse's motion, not the finger's",
           nav->_coast_vx);

    test_app_set_refresh_rate(test_app(), 0);
    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.51 */

/* The button, a finger on the screen and two fingers on the pad all hold a pan at
 * once: each keeps the steps of its own, and the view only snaps back when the last
 * of them lets go. */
static void t44_51_three_devices_pan_at_the_same_time(Window* win)
{
    Config* cfg = window_config(win);
    char *a, *b, *c;
    expect(three_stills(win, &a, &b, &c), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    test_config_set_bool(cfg, "pan-navigate-touchpad", true);
    config_set(cfg, "pan-beyond-edges", "always");
    config_set(cfg, "pan-navigate-speed-weight", "0");
    config_set(cfg, "touchpad-scale-x", "900");
    test_config_set_bool(cfg, "pan-coast-mouse", false);
    test_config_set_bool(cfg, "pan-coast-touchscreen", false);
    test_config_set_bool(cfg, "pan-coast-touchpad", false);
    test_touchscreen_reset(window_touchscreen(win));
    test_touchpad_motion_reset(window_touchpad(win));

    PanNav* nav = window_pannav(win);
    const Gesture* drag  = &window_input(win)->_drag;
    const Gesture* touch = &window_touchscreen(win)->_gesture;
    const Gesture* pad   = &window_touchpad(win)->_gesture;

    drag_left_button(win, -250);
    slide_finger(win, 5u, 100, 0, 10);

    const ULONG pad_w = 1000, pad_h = 800;
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 400, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);   /* seeds the history */
    for (int step = 0; step < 10; ++step) {
        test_app_advance_tick(test_app(), DRAG_STEP_MS);
        frame[0].x += 100; frame[1].x += 100;
        touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);
    }

    expect(test_pannav_holds(nav, PAN_DEVICE_MOUSE),       "the held button lost its pan");
    expect(test_pannav_holds(nav, PAN_DEVICE_TOUCHSCREEN), "a finger on the screen holds no pan");
    expect(test_pannav_holds(nav, PAN_DEVICE_TOUCHPAD),    "two fingers on the pad hold no pan");
    expect(test_gesture_step_count(drag)  == 10, "the mouse pan kept %d steps", test_gesture_step_count(drag));
    expect(test_gesture_step_count(touch) == 10, "the finger's pan kept %d steps", test_gesture_step_count(touch));
    expect(test_gesture_step_count(pad)   == 10, "the pad's pan kept %d steps", test_gesture_step_count(pad));

    /* One finger off the pad ends its pan; the other two are still in hand. */
    TouchPointerValue one[1] = { { 1, 200, 100, true } };
    touchpad_motion_apply(window_touchpad(win), 1, one, pad_w, pad_h);

    expect(!test_pannav_holds(nav, PAN_DEVICE_TOUCHPAD), "the pad still holds a pan with one finger down");
    expect(test_pannav_holds(nav, PAN_DEVICE_MOUSE) && test_pannav_holds(nav, PAN_DEVICE_TOUCHSCREEN),
           "the pad letting go took the other pans with it");
    expect(test_pannav_active(nav), "no pan is held although two devices still hold one");

    release_left_button(win);
    lift_finger(win, 5u);

    expect(!test_pannav_active(nav), "a pan is still held with nothing in hand");

    free(a); free(b); free(c);
}

/* -------------------------------------------------------------- T44.52 */

/* A text neighbour shows as its own pane. A pan that lets go without stepping onto
 * it takes that pane off the screen: the object stays in the cache, its pane does
 * not stay on the display area. */
static void t44_52_a_preview_pane_goes_off_when_the_pan_lets_go(Window* win)
{
    Config* cfg = window_config(win);
    counts(1, 1, 2);
    char* image   = still_size("p44_pane_pic.png", 200, 200, 441);
    char* other   = still_size("p44_pane_other.png", 200, 200, 443);
    expect(test_write_txt("p44_pane_note.txt", "the neighbour the pan never reaches"),
           "the text neighbour could not be written");
    char* neighbour = test_private_path("p44_pane_note.txt");

    const char* order[3] = { image, neighbour, other };
    expect(show_order(win, order, 3, image), "the first unit never came up");
    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-beyond-edges", "never");
    config_set(cfg, "pan-navigate-speed-weight", "0");   /* the pan's speed counts for nothing: it stops short */

    PanNav* nav = window_pannav(win);
    drag_left_button(win, -100);

    Media* preview = test_pannav_preview_media(nav);
    expect(preview != NULL, "the pan built no preview");
    expect(media_kind(preview) == KIND_TEXT, "the text neighbour is not a text item");
    expect(test_media_wait_loaded(preview, 2000), "the text neighbour never opened");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_textview_is_showing(media_textview(preview)),
           "the text preview stands on no pane");

    Media* on_screen = render_media(window_render(win));
    release_left_button(win);

    expect(render_media(window_render(win)) == on_screen, "a pan that stopped short navigated");
    expect(test_pannav_preview_media(nav) == NULL, "the pan that let go kept its preview");

    Media* kept = split_cache_find(render_split(window_render(win)), neighbour);
    expect(kept != NULL, "the neighbour the preview showed is not on the pipeline");
    expect(!test_textview_is_showing(media_textview(kept)),
           "the pane the preview stood on is still on screen");

    free(image); free(other); free(neighbour);
}

/* -------------------------------------------------------------- T44.53 */

/* A two-item order with the default preload counts (nothing behind the cursor, one
 * ahead) and a looped view order: every side of a pan has a neighbour, and with two
 * items it is the same file on both sides of each item. */
static void t44_53_a_loop_of_two_previews_both_sides(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 1, 2);
    char* a = still_size("p44_loop_a.png", 200, 200, 444);
    char* b = still_size("p44_loop_b.png", 200, 200, 445);
    const char* order[2] = { a, b };
    expect(show_order(win, order, 2, a), "the first unit never came up");

    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-navigate-speed-weight", "0");   /* the pan stops short of the neighbour */

    PanNav* nav = window_pannav(win);
    const char* path;

    drag_left_button(win, -250);   /* the media moved left: the neighbour ahead of it */
    path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, b) == 0, "a pan leaning right previews \"%s\", not \"%s\"",
           path ? path : "(nothing)", b);
    release_left_button(win);
    centre_media(win);

    drag_left_button(win, 250);    /* the media moved right: the neighbour behind it, reached by the loop */
    path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, b) == 0, "a pan leaning left at the first item of a looped order previews \"%s\", not \"%s\"",
           path ? path : "(nothing)", b);
    long long shown_area;
    expect(preview_rect(win, NULL, &shown_area, NULL, NULL) && shown_area > 0,
           "the neighbour a looped order wraps to has no room on screen");
    release_left_button(win);
    centre_media(win);

    render_go_next(window_render(win));
    expect(test_render_wait_idle(window_render(win), 2000), "the second unit never came up");
    const char* on_screen = media_current_path(render_media(window_render(win)));
    expect(on_screen && strcmp(on_screen, b) == 0, "the step landed on \"%s\", not \"%s\"",
           on_screen ? on_screen : "(nothing)", b);

    drag_left_button(win, -250);
    path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, a) == 0, "a pan leaning right at the last item of a looped order previews \"%s\", not \"%s\"",
           path ? path : "(nothing)", a);
    release_left_button(win);
    centre_media(win);

    drag_left_button(win, 250);
    path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, a) == 0, "a pan leaning left previews \"%s\", not the entry behind it \"%s\"",
           path ? path : "(nothing)", a);
    release_left_button(win);

    free(a); free(b);
}

/* -------------------------------------------------------------- T44.54 */

/* The same two-item order without the loop: an item has a preview only on the side
 * where an entry really is, whatever the preload caches hold. */
static void t44_54_without_the_loop_only_real_entries_preview(Window* win)
{
    Config* cfg = window_config(win);
    counts(0, 1, 2);
    char* a = still_size("p44_end_a.png", 200, 200, 446);
    char* b = still_size("p44_end_b.png", 200, 200, 447);
    const char* order[2] = { a, b };
    expect(show_order(win, order, 2, a), "the first unit never came up");

    test_config_set_bool(cfg, "pan-navigate-mouse", true);
    config_set(cfg, "pan-navigate-speed-weight", "0");
    test_config_set_bool(cfg, "loop-vieworder", false);

    PanNav* nav = window_pannav(win);

    drag_left_button(win, 250);   /* nothing behind the first item */
    expect(test_pannav_preview_media(nav) == NULL,
           "a pan leaning left at the first item of an unlooped order showed a preview");
    release_left_button(win);
    centre_media(win);

    drag_left_button(win, -250);  /* the item ahead of it */
    const char* path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, b) == 0, "a pan leaning right previews \"%s\", not \"%s\"",
           path ? path : "(nothing)", b);
    release_left_button(win);
    centre_media(win);

    render_go_next(window_render(win));
    expect(test_render_wait_idle(window_render(win), 2000), "the second unit never came up");

    drag_left_button(win, 250);   /* the item it came from is still behind it */
    path = test_pannav_preview_path(nav);
    expect(path && strcmp(path, a) == 0, "a pan leaning left at the last item previews \"%s\", not \"%s\"",
           path ? path : "(nothing)", a);
    release_left_button(win);
    centre_media(win);

    drag_left_button(win, -250);  /* nothing ahead of the last item */
    expect(test_pannav_preview_media(nav) == NULL,
           "a pan leaning right at the last item of an unlooped order showed a preview");
    release_left_button(win);

    test_config_set_bool(cfg, "loop-vieworder", true);
    free(a); free(b);
}

const Test phase44_pannav_tests[] = {
    UNIT_TEST("T44.1",  "the three device gates decide who may pan-navigate",          t44_1_the_three_device_gates),
    INTEGRATION_TEST("T44.2", "a disabled device pans without a preview or a step",    t44_2_a_disabled_device_only_pans),
    INTEGRATION_TEST("T44.3", "the neighbour stands beside the media it leans to",     t44_3_the_neighbour_stands_beside_the_media),
    INTEGRATION_TEST("T44.4", "only the neighbour the pan leans to is shown",          t44_4_only_one_neighbour_shows),
    INTEGRATION_TEST("T44.5", "the gap past the display middle steps onto the neighbour",  t44_5_the_gap_past_the_middle_steps_to_the_neighbour),
    INTEGRATION_TEST("T44.6", "a pan below the threshold snaps the media back",        t44_6_a_pan_below_the_threshold_snaps_back),
    INTEGRATION_TEST("T44.7", "pan-beyond-edges=always never snaps back",              t44_7_always_keeps_the_media_where_the_pan_left_it),
    INTEGRATION_TEST("T44.8", "the pad holds two fingers and steps when one leaves",   t44_8_the_pad_holds_two_fingers_and_steps_with_one),
    INTEGRATION_TEST("T44.9", "a lifted finger steps onto the neighbour it showed",    t44_9_a_finger_lift_off_steps_to_the_neighbour),
    INTEGRATION_TEST("T44.10", "the preview paints the object the cache holds",        t44_10_the_preview_uses_the_preloaded_object),
    INTEGRATION_TEST("T44.11", "a preview nobody steps onto is disposed",           t44_11_an_uncached_preview_is_disposed),
    INTEGRATION_TEST("T44.12", "the step takes over the preview's media object",       t44_12_the_step_reuses_the_preview_object),
    INTEGRATION_TEST("T44.13", "a pictureless neighbour is a plane with its name",     t44_13_a_pictureless_neighbour_shows_its_name),
    REAL_INTEGRATION_TEST("T44.14", "a text neighbour is a pane at the bottom of the order",t44_14_a_text_neighbour_is_a_pane_at_the_bottom),
    REAL_INTEGRATION_TEST("T44.15", "a split pair pans its media side only",                t44_15_a_split_pair_pans_its_media_side_only),
    INTEGRATION_TEST("T44.16", "a transparent preview keeps the checkerboard's phase", t44_16_a_transparent_preview_keeps_the_checker_phase),
    INTEGRATION_TEST("T44.17", "pan-beyond-edges never stands the neighbour at the display edge", t44_17_never_keeps_the_neighbour_at_the_display_edge),
    INTEGRATION_TEST("T44.18", "pan-beyond-edges bounded waits for the media to leave the pane",  t44_18_bounded_waits_for_the_media_to_leave_the_pane),
    INTEGRATION_TEST("T44.19", "a media as wide as its pane leaves no gap",                    t44_19_a_wide_media_leaves_no_gap),
    INTEGRATION_TEST("T44.20", "a pan that steps nowhere repaints the snap back",               t44_20_a_pan_that_steps_nowhere_repaints),
    INTEGRATION_TEST("T44.21", "a held pan lifts the horizontal rails only",                    t44_21_a_held_pan_keeps_the_vertical_rails),
    INTEGRATION_TEST("T44.22", "a neighbour the pan lets go of is painted over",                 t44_22_a_let_go_neighbour_is_painted_over),
    INTEGRATION_TEST("T44.23", "a lifted finger leaves no neighbour behind",                     t44_23_a_lifted_finger_leaves_no_neighbour),
    INTEGRATION_TEST("T44.24", "a preview is sampled nearest whatever the downscale setting is",    t44_24_a_preview_is_sampled_nearest),
    INTEGRATION_TEST("T44.25", "a preview decodes even when the cache has no room for it",          t44_25_a_preview_decodes_with_no_cache_room),
    INTEGRATION_TEST("T44.26", "a pan whose speed weighs nothing stops short of the middle",        t44_26_a_pan_whose_speed_counts_nothing_stops_short),
    INTEGRATION_TEST("T44.27", "the speed a pan ends with carries it onto the neighbour",           t44_27_the_speed_of_a_pan_carries_it_onto_the_neighbour),
    INTEGRATION_TEST("T44.28", "a pan that slides back before it ends steps nowhere",               t44_28_turning_back_takes_the_pan_speed_away),
    INTEGRATION_TEST("T44.29", "the speed window reaches only so far back into the pan",              t44_29_the_speed_window_reaches_back_only_so_far),
    INTEGRATION_TEST("T44.30", "a neighbour the cache gives up mid-pan is decoded again",           t44_30_a_preview_the_cache_gives_up),
    INTEGRATION_TEST("T44.31", "a pan that steps nowhere leaves the media coasting",                t44_31_a_pan_that_steps_nowhere_leaves_the_media_coasting),
    INTEGRATION_TEST("T44.32", "the coast divides its speed every tick and ends by itself",         t44_32_the_coast_divides_its_speed_every_tick),
    INTEGRATION_TEST("T44.33", "the coast inertia divisor decides how long the coast lasts",          t44_33_the_divisor_decides_when_the_coast_ends),
    INTEGRATION_TEST("T44.34", "vertical pan motion coasts without navigating",                     t44_34_vertical_pan_motion_coasts_without_navigating),
    INTEGRATION_TEST("T44.35", "the navigation speed weight leaves the coast alone",                t44_35_the_speed_weight_leaves_the_coast_alone),
    INTEGRATION_TEST("T44.36", "rails that pin the pan end the coast at its first tick",            t44_36_a_clamped_pan_ends_the_coast),
    INTEGRATION_TEST("T44.37", "another pan ends the coast of the one before it",                   t44_37_another_pan_ends_the_coast),
    INTEGRATION_TEST("T44.38", "the coast ends with the media it started on",                       t44_38_a_new_media_ends_the_coast),
    INTEGRATION_TEST("T44.39", "a finger down on the screen ends the coast",                        t44_39_a_finger_down_ends_the_coast),
    INTEGRATION_TEST("T44.40", "the coast ticks at the rate the screen refreshes",                   t44_40_the_coast_ticks_at_the_refresh_rate),
    INTEGRATION_TEST("T44.41", "a pan that holds still before it ends has no speed left",             t44_41_a_pan_that_holds_still_before_it_ends_has_no_speed),
    INTEGRATION_TEST("T44.42", "a coast whose axis the rails pin keeps the other axis going",         t44_42_a_pinned_axis_stops_only_that_axis),
    INTEGRATION_TEST("T44.43", "the coast speed is the pan's motion per millisecond",                 t44_43_the_coast_speed_is_the_pan_motion_per_millisecond),
    INTEGRATION_TEST("T44.44", "the coast's reach does not follow the refresh rate",                  t44_44_the_coast_reach_is_independent_of_the_refresh_rate),
    INTEGRATION_TEST("T44.45", "a pan that does not navigate still coasts",                           t44_45_a_pan_that_does_not_navigate_still_coasts),
    INTEGRATION_TEST("T44.46", "a closed coast gate leaves the media where the pan left it",          t44_46_a_closed_coast_gate_leaves_nothing_coasting),
    INTEGRATION_TEST("T44.47", "a held pan pans a thumbnail and the media it becomes",  t44_47_a_held_pan_pans_a_thumbnail_and_its_media),
    INTEGRATION_TEST("T44.48", "a held pan keeps its rails when the pane changes hands",t44_48_a_held_pan_keeps_its_rails_when_the_pane_changes),
    INTEGRATION_TEST("T44.49", "a mouse drag and a finger hold their pans side by side",t44_49_two_devices_hold_their_pans_at_once),
    INTEGRATION_TEST("T44.50", "only the pan that ends last leaves the media coasting", t44_50_only_the_pan_that_ends_last_coasts),
    INTEGRATION_TEST("T44.51", "the button, a finger and the pad pan at the same time",  t44_51_three_devices_pan_at_the_same_time),
    REAL_INTEGRATION_TEST("T44.52", "a preview's pane goes off screen when the pan lets go", t44_52_a_preview_pane_goes_off_when_the_pan_lets_go),
    INTEGRATION_TEST("T44.53", "a looped two-item order previews a neighbour on both sides",   t44_53_a_loop_of_two_previews_both_sides),
    INTEGRATION_TEST("T44.54", "without the loop only entries that exist are previewed",       t44_54_without_the_loop_only_real_entries_preview),
    TEST_TABLE_END,
};
