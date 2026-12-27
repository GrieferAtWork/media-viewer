#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../loaderthread.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../icons.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../anim.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>
#include <commctrl.h>

/* --------------------------------------------------------------------------
 * Phase 7: the control bar with its real GDI controls, keyboard/mouse dispatch
 * and the right-click menu.

 * Everything here is checked through the same handlers a user drives: the
 * harness clicks a bar button, posts a key, or moves the pointer.
 * -------------------------------------------------------------------------- */

/* The bar is normally hidden for still media; these tests need the controls,
 * so they turn it on explicitly. Shared with test_phase7_input.c. */
void test_p7_bar_always(void)
{
    Config* cfg = app_config(test_app());
    config_set(cfg, "control-bar-visibility", "always");
}

/* Text on a control: the band's labels are short, so a fixed buffer suffices. */
char* test_p7_control_text(Window* win, BarSlot slot)
{
    HWND h = ui_bar_control(window_bar(win), slot);
    if (!h || !app_IsWindow(test_app(), h)) return heap_strdup("");

    wchar_t buf[64];
    gle_warnif(!app_GetWindowTextW(test_app(), h, buf, (int)countof(buf)));
    char* utf8 = heap_dup_w(buf);
    return utf8 ? utf8 : heap_strdup("");
}

int test_p7_shown_bar_controls(Window* win)
{
    int n = 0;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i)
        if (test_ui_bar_control_shown(window_bar(win), i)) ++n;
    return n;
}

/* --------------------------------------------------------------- T7.1 */

/* Prev/Next follow the view-order: with looping on, every item has both
 * neighbours; with looping off the first item has no previous one and the last
 * has no next one. A disabled control cannot be clicked and dispatches nothing. */
static void t7_1_prev_next_state(Window* win)
{
    require_fixture_seed16_png();
    require_fixture_seed64_png();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    test_p7_bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    vo_seed(window_view_order(win), order, 3, a);
    render_show(window_render(win), a);
    expect(test_media_wait_loaded(render_media(window_render(win)), 2000), "the first item never finished loading");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV) && test_ui_bar_control_shown(window_bar(win), SLOT_NEXT),
           "Prev and Next are missing from the bar");

    /* Looping (the default) makes both ends reachable. */
    expect(cfg->loop_vieworder, "loop-vieworder is off by default");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV),
           "Prev is disabled at the first item although looping is on");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "Next is disabled although a second item exists");

    config_set(cfg, "loop-vieworder", "false");
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV),
           "with looping off Prev is still enabled at the first item");

    int prev_before = test_input_command_exec_count(win, CMD_PREV);
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PREV)), "the disabled Prev accepted a click");
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before,
           "clicking a disabled Prev ran %d commands",
           test_input_command_exec_count(win, CMD_PREV) - prev_before);
    expect(vo_index(window_view_order(win)) == 0, "the disabled Prev moved the view-order to %d", vo_index(window_view_order(win)));

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_NEXT)), "Next could not be clicked");
    expect(vo_index(window_view_order(win)) == 1, "Next moved the view-order to %d, expected 1", vo_index(window_view_order(win)));
    expect(test_media_wait_loaded(split_side_a(render_split(window_render(win))), 2000), "navigation to the second item never finished");
    ui_invalidate(window_render(win));
    expect(media_current_path(render_media(window_render(win))) && strcmp(media_current_path(render_media(window_render(win))), b) == 0,
           "the media on screen is \"%s\", expected \"%s\"",
           media_current_path(render_media(window_render(win))) ? media_current_path(render_media(window_render(win))) : "", b);

    /* Last item: the neighbour on the right is gone. */
    vo_set_index(window_view_order(win), 2);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is disabled in the middle of the list");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT), "Next is enabled at the last item with looping off");

    /* The loop config is live: it changes the answer without a reload. */
    config_set(cfg, "loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT), "loop-vieworder=true did not enable Next");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_NEXT)), "the enabled Next could not be clicked");
    expect(vo_index(window_view_order(win)) == 0, "looping from the last item landed on %d, expected 0", vo_index(window_view_order(win)));

    /* A file with no siblings has no neighbour at all, loop or not. */
    config_set(cfg, "loop-vieworder", "true");
    vo_seed(window_view_order(win), order, 1, a);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV) && !test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "a lone file shows a usable Prev/Next pair");

    free(a); free(b); free(c);
}

/* ----------------------------------------------------------- T7.2 / T7.3 */

typedef struct View {
    bool fullscreen;
    bool bar_visible;
    int controls_shown;
    int client_w, client_h;
} View;

static View view_now(Window* win)
{
    View v;
    ui_invalidate(window_render(win));
    v.fullscreen     = window_is_fullscreen(win);
    v.bar_visible    = ui_bar_is_visible(window_bar(win));
    v.controls_shown = test_p7_shown_bar_controls(win);
    window_get_client_size(win, &v.client_w, &v.client_h);
    return v;
}

/* A fullscreen view: no caption, the client area is the monitor. */
static void expect_fullscreen(Window* win, View v, const char* how)
{
    int mw = 0, mh = 0;
    window_monitor_size(win, &mw, &mh);
    expect(v.fullscreen, "%s did not enter fullscreen", how);
    expect(v.client_w == mw && v.client_h == mh,
           "%s fullscreen shows a %dx%d client area on a %dx%d monitor",
           how, v.client_w, v.client_h, mw, mh);
}

static void t7_2_fullscreen_button(Window* win)
{
    Config* cfg = window_config(win);
    window_set_size(win, 640, 480);
    test_p7_bar_always();
    ui_invalidate(window_render(win));

    View before = view_now(win);
    expect(!before.fullscreen, "the scene starts in fullscreen");

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the fullscreen button could not be clicked");
    View via_button = view_now(win);
    expect_fullscreen(win, via_button, "the bar button");

    /* "never" is the fullscreen default: nothing of the bar survives. */
    expect(!via_button.bar_visible && via_button.controls_shown == 0,
           "fullscreen left the bar up (%d controls still shown)",
           via_button.controls_shown);
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)),
           "the hidden fullscreen button was still clickable inside fullscreen");

    /* With the fullscreen rule keeping the bar, the button itself is the way out. */
    config_set(cfg, "fullscreen-bar-visibility", "always");
    window_set_fullscreen(win, false);
    test_input_pump(win);
    ui_invalidate(window_render(win));

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the button could not be clicked");
    View stays = view_now(win);
    expect_fullscreen(win, stays, "the button with fullscreen-bar-visibility=always");
    expect(stays.bar_visible && stays.controls_shown > 0,
           "fullscreen-bar-visibility=always still hid the bar");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the button is gone inside fullscreen");

    View back = view_now(win);
    expect(!back.fullscreen, "the button did not leave fullscreen");
    expect(back.client_w == before.client_w && back.client_h == before.client_h,
           "leaving fullscreen through the button restored %dx%d, not %dx%d",
           back.client_w, back.client_h, before.client_w, before.client_h);

}

/* F11 and the bar button produce the identical state change. */
static void t7_3_F11_equals_button(Window* win)
{
    Config* cfg = window_config(win);
    window_set_size(win, 640, 480);
    test_p7_bar_always();
    config_set(cfg, "fullscreen-bar-visibility", "always");
    ui_invalidate(window_render(win));

    View via_key = view_now(win);
    test_ui_send_key(win, VK_F11);
    via_key = view_now(win);
    expect_fullscreen(win, via_key, "F11");
    test_ui_send_key(win, VK_F11);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));
    View via_button = view_now(win);

    expect(via_button.fullscreen     == via_key.fullscreen,
           "the button and F11 disagree about fullscreen");
    expect(via_button.bar_visible    == via_key.bar_visible,
           "the button leaves the bar %s, F11 leaves it %s",
           via_button.bar_visible ? "visible" : "hidden",
           via_key.bar_visible ? "visible" : "hidden");
    expect(via_button.controls_shown == via_key.controls_shown,
           "the button shows %d controls where F11 shows %d",
           via_button.controls_shown, via_key.controls_shown);
    expect(via_button.client_w == via_key.client_w && via_button.client_h == via_key.client_h,
           "the two paths end up at %dx%d and %dx%d",
           via_button.client_w, via_button.client_h, via_key.client_w, via_key.client_h);

    test_ui_send_key(win, VK_F11);
}

/* A double-click does the same thing. */
static void t7_4_double_click(Window* win)
{
    window_set_size(win, 640, 480);
    test_p7_bar_always();
    ui_invalidate(window_render(win));

    View outside = view_now(win);
    test_ui_mouse_double_click(win, 200, 200);
    View inside = view_now(win);
    expect_fullscreen(win, inside, "a double-click");

    expect(inside.fullscreen != outside.fullscreen,
           "the double-click left fullscreen as it was");

    /* Leaving uses the key, since the bar (and its button) is hidden inside. */
    test_ui_send_key(win, VK_ESCAPE);
    View back = view_now(win);
    expect(!back.fullscreen, "a double-click in, ESC out: still fullscreen");
    expect(back.client_w == outside.client_w && back.client_h == outside.client_h,
           "the double-click changed the client area from %dx%d to %dx%d",
           outside.client_w, outside.client_h, back.client_w, back.client_h);

}

/* -------------------------------------------------------------- T7.5 */

/* ESC always leaves fullscreen and never enters it. */
static void t7_5_esc_exits_fullscreen(Window* win)
{
    window_set_size(win, 640, 480);
    test_p7_bar_always();
    ui_invalidate(window_render(win));

    int before = test_input_command_exec_count(win, CMD_EXIT_FULLSCREEN);
    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC outside fullscreen entered it");
    expect(test_input_command_exec_count(win, CMD_EXIT_FULLSCREEN) == before + 1,
           "ESC did not dispatch the exit-fullscreen command");
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 640 && ch == 480, "ESC shrank the client area to %dx%d", cw, ch);

    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "F11 did not enter fullscreen");
    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC inside fullscreen did not leave it");

    cw = 0; ch = 0;
    window_get_client_size(win, &cw, &ch);
    expect(cw == 640 && ch == 480,
           "ESC restored a %dx%d client area, not the 640x480 it had before", cw, ch);
    expect(ui_bar_is_visible(window_bar(win)), "the bar stayed hidden after leaving fullscreen");

}

/* -------------------------------------------------------------- T7.6 */

static void t7_6_zoom_cycle(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int area_h = test_band_top(win);

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_HUNDRED,
           "the harness pins the zoom to 100%%, the model says %d", transform_mode(media_view(render_media(window_render(win)))));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the zoom control is missing from the bar");

    char* label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" at 100%% zoom", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "the zoom button cycled to %d, expected Fit", transform_mode(media_view(render_media(window_render(win)))));
    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == cw && y1 - y0 < area_h,
           "Fit of a 100x50 media in a %dx%d area gives %dx%d",
           cw, area_h, x1 - x0, y1 - y0);

    label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "the zoom button reads \"%s\" in Fit mode", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FILL, "the second press gives %d, expected Fill", transform_mode(media_view(render_media(window_render(win)))));
    label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fill") == 0, "the zoom button reads \"%s\" in Fill mode", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_HUNDRED, "the third press returns to 100%%, got %d", transform_mode(media_view(render_media(window_render(win)))));
    label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" back at 100%%", label);
    free(label);

    /* The O key does exactly what the button does. */
    int cycle_before = test_input_command_exec_count(win, CMD_ZOOM_CYCLE);
    test_ui_send_key(win, 'O');
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == cycle_before + 1,
           "O did not dispatch the zoom-cycle command");
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "O ends in mode %d, expected Fit", transform_mode(media_view(render_media(window_render(win)))));

    /* The +/- buttons on the bar move the zoom the same way the keys do. */
    config_set(cfg, "zoom-step", "0.5");
    test_reset_view_zoom(render_media(window_render(win)));
    ui_invalidate(window_render(win));
    long long n, d;
    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMIN));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 2, "the + button gives %lld/%lld, expected 3/2", n, d);
    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMOUT));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the - button returns to %lld/%lld, expected 1/1", n, d);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.7 */

static void t7_7_WASD_pan(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");   /* the bar would shrink the display area */
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "the 100x50 media starts at (%d,%d), expected (50,75)", x0, y0);

    int step_x, step_y;
    transform_pan_delta(media_view(render_media(window_render(win))), &step_x, &step_y);
    expect(step_x == 10 && step_y == 5,
           "the pan step is (%d,%d), expected 10x5 (zoom-step 0.1 of 100x50)", step_x, step_y);

    /* Looking further left slides the media to the right. */
    test_ui_send_key(win, 'A');
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x0 == 60 && y0 == 75, "A moved the media to (%d,%d), expected (60,75)", x0, y0);

    test_ui_send_key(win, 'D');
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "D did not undo what A did: (%d,%d)", x0, y0);

    /* Looking up slides the media down. */
    test_ui_send_key(win, 'W');
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(y0 == 80 && x0 == 50, "W moved the media to (%d,%d), expected (50,80)", x0, y0);

    test_ui_send_key(win, 'S');
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(y0 == 75 && x0 == 50, "S did not undo what W did: (%d,%d)", x0, y0);

    expect(test_input_command_exec_count(win, CMD_PAN_LEFT) + test_input_command_exec_count(win, CMD_PAN_RIGHT) +
           test_input_command_exec_count(win, CMD_PAN_UP)   + test_input_command_exec_count(win, CMD_PAN_DOWN) >= 4,
           "the WASD keys dispatched fewer than four pan commands");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.8 */

static void t7_8_bar_visibility_modes(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "seed8.png", 400, 300);
    int band = test_band_top(win);

    /* "never": no bar at all. */
    config_set(cfg, "control-bar-visibility", "never");
    ui_invalidate(window_render(win));
    expect(!ui_bar_is_visible(window_bar(win)), "'never' shows the bar for a still image");
    expect(band < 0, "the hidden bar still paints a band at row %d", band);
    expect(test_p7_shown_bar_controls(win) == 0, "a hidden bar still has %d controls shown",
           test_p7_shown_bar_controls(win));
    expect_region_is(f, 0, f->h - 1, f->w - 1, f->h - 1,
                     color_bgr_aspixel(cfg->display_bg, 255),
                     "the row where the bar would be is not the display background");

    /* "always": the band is painted and the controls are there. */
    config_set(cfg, "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    Frame* g = test_frame_capture(win, window_render(win));
    band = test_band_top(win);
    expect(band > 0, "'always' paints no control-bar band");
    expect_region_is(g, 0, band, g->w - 1, g->h - 1,
                     color_bgr_aspixel(cfg->bar_bg, 255),
                     "'always' does not paint the control bar in its own colour");
    expect(test_p7_shown_bar_controls(win) >= 3, "'always' shows only %d controls", test_p7_shown_bar_controls(win));
    test_frame_free(g);

    /* "video+animation": the media on screen decides. */
    config_set(cfg, "control-bar-visibility", "video+animation");
    Frame* animated = test_scene(win, "anim4.gif", 400, 300);
    test_frame_free(animated);
    expect(ui_bar_is_visible(window_bar(win)), "animated media gets no bar under 'video+animation'");

    Frame* still = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(still);
    expect(!ui_bar_is_visible(window_bar(win)), "a still media gets a bar under 'video+animation'");

    /* Fullscreen applies its own rule, whatever the regular one says. */
    config_set(cfg, "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "F11 did not enter fullscreen");
    expect(!ui_bar_is_visible(window_bar(win)), "fullscreen-bar-visibility=never shows the bar");
    config_set(cfg, "fullscreen-bar-visibility", "always");
    ui_invalidate(window_render(win));
    expect(ui_bar_is_visible(window_bar(win)), "fullscreen-bar-visibility=always hides the bar");
    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC did not leave fullscreen");
    expect(ui_bar_is_visible(window_bar(win)), "the bar is gone after leaving fullscreen");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.9 */

static void t7_9_wheel_zoom_direction(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");
    config_set(cfg, "zoom-step", "0.5");
    Frame* f = test_scene(win, "media100x50.ppm", 400, 400);

    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the wheel test starts at %lld/%lld, expected 1/1", n, d);

    /* Up = zoom in, about the cursor. The cursor sits on the media centre, so
     * the picture stays centred while it grows. */
    test_ui_mouse_wheel(win, 200, 200, +120);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 2, "one notch up gives %lld/%lld, expected 3/2", n, d);

    test_ui_mouse_wheel(win, 200, 200, -120);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "one notch down gives %lld/%lld, expected 1/1", n, d);

    /* Several notches in one message are several steps. */
    test_ui_mouse_wheel(win, 200, 200, 2 * 120);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 9 && d == 4, "two notches at once give %lld/%lld, expected 9/4", n, d);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == 225, "9/4 of a 100 px media displays as %d px, expected 225", x1 - x0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.10 */

static void t7_10_drag_pan(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "the media starts at (%d,%d)", x0, y0);

    int drags_before = test_input_drag_count(win);
    test_ui_mouse_drag(win, 60, 80, 90, 120);
    ui_invalidate(window_render(win));

    int nx, ny;
    test_media_display_rect(render_media(window_render(win)), &nx, &ny, &x1, &y1);
    expect(nx == x0 + 30 && ny == y0 + 40,
           "a drag to (90,120) from (60,80) moved the media to (%d,%d), expected (%d,%d)",
           nx, ny, x0 + 30, y0 + 40);
    expect(test_input_drag_count(win) == drags_before + 1,
           "the drag was counted %d times", test_input_drag_count(win) - drags_before);

    /* Dragging back along the same path restores the original position. */
    test_ui_mouse_drag(win, 90, 120, 60, 80);
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &nx, &ny, &x1, &y1);
    expect(nx == x0 && ny == y0,
           "the return drag left the media at (%d,%d), expected (%d,%d)", nx, ny, x0, y0);

    test_frame_free(f);
}

/* ------------------------------------------------------ menu helper */

/* Position of the entry running `cmd` in the top level of the menu, or -1 when
 * the menu has no such entry at that level (it may still sit in a sub-menu). */
int test_p7_menu_index_of(Window* win, Command cmd)
{
    int parent = -1, index = -1;
    if (!test_p7_menu_spot(win, cmd, &parent, &index) || parent != -1) return -1;
    return index;
}

/* Where the entry running `cmd` sits: *out_parent is -1 for the top level,
 * otherwise the index of the top-level entry whose sub-menu holds it. */
bool test_p7_menu_spot(Window* win, Command cmd, int* out_parent, int* out_index)
{
    return test_ui_menu_find(window_menu(win), cmd, out_parent, out_index);
}

/* -------------------------------------------------------------- T7.12 */

static void t7_12_bindings_config_live(Window* win)
{
    require_fixture_seed8_png();
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "never");
    Frame* f = test_scene(win, "seed8.png", 300, 300);

    expect(config_set(cfg, "bind-zoom-in", "none"), "unbind bind-zoom-in was rejected");
    ui_invalidate(window_render(win));

    int zoom_before = test_input_command_exec_count(win, CMD_ZOOM_IN);
    test_ui_send_key(win, VK_OEM_PLUS);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == zoom_before,
           "the unbound + key still zooms (%d commands)",
           test_input_command_exec_count(win, CMD_ZOOM_IN) - zoom_before);
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the unbound key changed the zoom to %lld/%lld", n, d);

    expect(config_set(cfg, "bind-zoom-in", "j"), "binding bind-zoom-in to 'j' was rejected");
    ui_invalidate(window_render(win));
    test_ui_send_key(win, 'J');
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == zoom_before + 1,
           "the newly bound 'j' did not zoom in");
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 11 && d == 10, "'j' zooms by %lld/%lld, expected 11/10 (zoom-step 0.1)", n, d);

    /* Rebinding the pan keys moves the media through the new key. */
    config_set(cfg, "bind-pan-left", "h");
    ui_invalidate(window_render(win));
    int pan_before = test_input_command_exec_count(win, CMD_PAN_LEFT);
    test_ui_send_key(win, 'H');
    expect(test_input_command_exec_count(win, CMD_PAN_LEFT) == pan_before + 1,
           "'h' does not pan after bind-pan-left was changed to it");
    test_ui_send_key(win, 'A');
    expect(test_input_command_exec_count(win, CMD_PAN_LEFT) == pan_before + 1,
           "'a' still pans although the binding moved to 'h'");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.13 */

static void t7_13_zoom_not_shown_for_text(Window* win)
{
    require_fixture_notes_txt();
    require_fixture_seed8_png();
    test_p7_bar_always();
    Frame* f = test_scene(win, "notes.txt", 400, 300);

    expect(media_kind(render_media(window_render(win))) == KIND_TEXT, "notes.txt is detected as kind %d, expected text",
           (int)media_kind(render_media(window_render(win))));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "the bar lost its fullscreen button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV), "the bar lost Prev");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "a text file shows a zoom control");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMIN), "a text file shows a zoom-in control");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "a text file shows a zoom-out control");

    /* An image in the same window has them back. */
    char* path = fixture_path("seed8.png");
    test_render_load(window_render(win), path);
    free(path);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "an image has no zoom control on the bar");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.14 */

/* Controls the current media cannot use are not on the bar. */
static void t7_14_media_specific_controls(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_seed8_png();
    require_fixture_video_av_mkv();
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 300);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "a still image shows a play/pause button");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "a still image shows a seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "media without audio shows a volume control");

    /* Animated media: play/pause and seek appear. */
    char* anim = fixture_path("anim4.gif");
    expect(test_render_load(window_render(win), anim), "anim4.gif could not be loaded: %s", media_error_text(render_media(window_render(win))));
    free(anim);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "animated media has no play/pause button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "animated media has no seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "animation without audio shows a volume control");

    /* A video with a sound track brings the volume control in. */
    char* movie = fixture_path("video_av.mkv");
    expect(test_render_load(window_render(win), movie), "video_av.mkv could not be loaded: %s", media_error_text(render_media(window_render(win))));
    free(movie);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "a video has no play/pause button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "a video has no seek bar");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "a video with audio has no volume control");

    /* A still image takes the animation controls away again. */
    char* still = fixture_path("seed8.png");
    expect(test_render_load(window_render(win), still), "seed8.png could not be loaded: %s", media_error_text(render_media(window_render(win))));
    free(still);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar stayed after the media stopped being animated");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "the volume control stayed after the audio went away");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.79 */

/* The lettered label beside the seek bar belongs to media with a run to play:
 * an animation or a video. A still, a text file and a multi-resolution icon
 * have no run. */
static void t7_79_time_label_follows_playable_media(Window* win)
{
    require_fixture_anim4_gif();
    require_fixture_icon3_ico();
    require_fixture_notes_txt();
    require_fixture_seed8_png();
    require_fixture_video_av_mkv();
    test_p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 300);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_TIME), "a still image shows a time label");

    char* anim = fixture_path("anim4.gif");
    expect(test_render_load(window_render(win), anim), "anim4.gif could not be loaded: %s",
           media_error_text(render_media(window_render(win))));
    free(anim);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_TIME), "an animation has no time label");

    char* movie = fixture_path("video_av.mkv");
    expect(test_render_load(window_render(win), movie), "video_av.mkv could not be loaded: %s",
           media_error_text(render_media(window_render(win))));
    free(movie);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_TIME), "a video has no time label");

    /* The icon's seek bar selects an entry; nothing plays, so no label. */
    char* icon = fixture_path("icon3.ico");
    expect(test_render_load(window_render(win), icon), "icon3.ico could not be loaded: %s",
           media_error_text(render_media(window_render(win))));
    free(icon);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "a multi-resolution icon has no seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_TIME), "a multi-resolution icon shows a time label");

    /* A text file has neither a seek bar nor a label. */
    char* text = fixture_path("notes.txt");
    expect(test_render_load(window_render(win), text), "notes.txt could not be loaded: %s",
           media_error_text(render_media(window_render(win))));
    free(text);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "a text file has a seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_TIME), "a text file shows a time label");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.80 */

/* The label reads "played / total" or "-left / total"; a click on it switches
 * between the two, and the choice is the config's `time-label-mode`. */
static void t7_80_time_label_mode(Window* win)
{
    require_fixture_video_long_mkv();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "time-label-mode", "current");
    Frame* f = test_scene(win, "video_long.mkv", 800, 300);

    char* label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "00:00 / 01:00") == 0, "the start of a 60 s run reads \"%s\"", label);
    free(label);

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(seek != NULL, "a video has no seek control");
    if (!seek) { test_frame_free(f); return; }

    app_SendMessageW(test_app(), seek, TBM_SETPOS, TRUE, 45000);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 0), (LPARAM)seek));
    test_input_pump(win);
    ui_invalidate(window_render(win));

    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "00:45 / 01:00") == 0, "45 s into the run the label reads \"%s\"", label);
    free(label);

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_TIME)),
           "the time label is not clickable");
    ui_invalidate(window_render(win));

    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "-00:15 / 01:00") == 0, "after the click the label reads \"%s\"", label);
    expect(cfg->time_label_mode == TIME_LABEL_REMAINING, "the click left time-label-mode at %d",
           (int)cfg->time_label_mode);
    free(label);

    /* Clicking again returns to the time played. */
    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_TIME));
    ui_invalidate(window_render(win));
    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "00:45 / 01:00") == 0, "the second click reads \"%s\"", label);
    expect(cfg->time_label_mode == TIME_LABEL_CURRENT, "the second click left time-label-mode at %d",
           (int)cfg->time_label_mode);
    free(label);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.81 */

/* An animation's label counts frames: the 1-based number of the frame on screen
 * over the size of the run, the frame padded to the width of the total so the
 * text keeps its length through the run. */
static void t7_81_time_label_of_an_animation(Window* win)
{
    require_fixture_slow75_gif();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "autoplay", "false");
    config_set(cfg, "time-label-mode", "current");

    /* slow75.gif: 75 frames held one second each. */
    Frame* f = test_scene(win, "slow75.gif", 400, 300);
    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(seek != NULL, "an animation has no seek control");
    if (!seek) { test_frame_free(f); return; }

    char* label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "01 / 75") == 0, "frame 0 of a 75 frame run reads \"%s\"", label);
    free(label);

    app_SendMessageW(test_app(), seek, TBM_SETPOS, TRUE, 30);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 30), (LPARAM)seek));
    test_input_pump(win);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000),
           "the thumb at 30 did not settle");
    ui_invalidate(window_render(win));

    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "31 / 75") == 0, "frame 30 reads \"%s\"", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_TIME));
    ui_invalidate(window_render(win));
    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "-44 / 75") == 0, "in remaining mode frame 30 reads \"%s\"", label);
    free(label);

    /* The last frame has no frames left. */
    app_SendMessageW(test_app(), seek, TBM_SETPOS, TRUE, 74);
    gle_warnif(!app_PostMessageW(test_app(), window_handle(win), WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, 74), (LPARAM)seek));
    test_input_pump(win);
    expect(test_anim_wait_quiet(media_anim(render_media(window_render(win))), 2000),
           "the thumb at 74 did not settle");
    ui_invalidate(window_render(win));

    label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "-00 / 75") == 0, "the last frame in remaining mode reads \"%s\"", label);
    free(label);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.107 */

/* A run of fewer than ten frames has a one-digit total, so nothing is padded. */
static void t7_107_short_animation_label(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "autoplay", "false");
    config_set(cfg, "time-label-mode", "current");

    Frame* f = test_scene(win, "anim4.gif", 400, 300);

    char* label = test_p7_control_text(win, SLOT_TIME);
    expect(strcmp(label, "1 / 4") == 0, "the first frame of a 4 frame run reads \"%s\"", label);
    free(label);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.83 */

/* The volume track bar is capped by `volume-slider-max-width`; the width that
 * frees up goes to the seek bar. */
static void t7_83_volume_slider_is_capped(Window* win)
{
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "volume-slider-max-width", "150");
    Frame* f = test_scene_logical(win, "video_av.mkv", 1200, 300);
    int dpi = (int)window_dpi(win);

    int x, y, h;
    int seek_w = 0, vol_w = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &seek_w, &h), "the seek bar has no geometry");
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &x, &y, &vol_w, &h), "the volume bar has no geometry");

    expect(vol_w == dpi_scale(150, dpi), "with a 150 logical px ceiling the volume bar measures %d px", vol_w);
    expect(seek_w > vol_w, "the seek bar (%d px) is not wider than the capped volume bar (%d px)", seek_w, vol_w);

    /* A lower ceiling narrows the volume bar and widens the seek bar by exactly
     * the freed width. */
    config_set(cfg, "volume-slider-max-width", "100");
    ui_invalidate(window_render(win));

    int seek_w2 = 0, vol_w2 = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &seek_w2, &h), "the seek bar lost its geometry");
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &x, &y, &vol_w2, &h), "the volume bar lost its geometry");
    expect(vol_w2 == dpi_scale(100, dpi), "with a 100 logical px ceiling the volume bar measures %d px", vol_w2);
    expect(seek_w2 == seek_w + (vol_w - vol_w2), "the seek bar grew to %d px, expected %d px",
           seek_w2, seek_w + (vol_w - vol_w2));

    /* A ceiling past the bar's share leaves the two bars equal again. */
    config_set(cfg, "volume-slider-max-width", "100000");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &seek_w2, &h), "the seek bar lost its geometry");
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &x, &y, &vol_w2, &h), "the volume bar lost its geometry");
    expect(seek_w2 == vol_w2, "with no effective ceiling the bars measure %d and %d px", seek_w2, vol_w2);

    config_set(cfg, "volume-slider-max-width", "150");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.84 */

/* Media without a sound stream has no volume control: it is neither on the band
 * nor counted in its width, so the seek bar keeps the space. */
static void t7_84_no_volume_control_without_audio(Window* win)
{
    require_fixture_video_100s_mkv();
    require_fixture_video_av_mkv();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "volume-slider-max-width", "100000");
    Frame* f = test_scene_logical(win, "video_av.mkv", 1200, 300);

    int x, y, w, h;
    int seek_with_audio = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &seek_with_audio, &h), "the seek bar has no geometry");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "a video with audio has no volume control");

    char* silent = fixture_path("video_100s.mkv");
    expect(test_render_load(window_render(win), silent), "video_100s.mkv could not be loaded: %s",
           media_error_text(render_media(window_render(win))));
    free(silent);
    ui_invalidate(window_render(win));

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "media without audio shows a volume control");
    expect(!test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &x, &y, &w, &h), "the absent volume control still has a box");

    int seek_silent = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &seek_silent, &h), "the seek bar lost its geometry");
    expect(seek_silent > seek_with_audio, "the seek bar stayed at %d px after the volume control vanished", seek_silent);

    config_set(cfg, "volume-slider-max-width", "150");
    test_frame_free(f);
}

/* -------------------------------------------------------------- T7.49 */

static void t7_49_zoom_button_reads_auto_fit(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "default-zoom-image", "auto-fit");
    Frame* f = test_scene(win, "media100x50.ppm", 400, 400);
    ui_invalidate(window_render(win));

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "default-zoom=auto-fit left the mode at %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));

    char* label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Auto-fit") == 0, "the zoom button reads \"%s\" in auto-fit mode", label);
    free(label);

    /* Auto-fit is not part of the cycle: the first press lands on Fit and the
     * cycle never returns to auto-fit. */
    for (int i = 0; i < 4; ++i) {
        test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
        expect(transform_mode(media_view(render_media(window_render(win)))) != ZOOM_AUTO_FIT,
             "the zoom cycle stepped back into auto-fit after %d press(es)", i + 1);
    }
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "four presses end the cycle at %d, expected Fit",
           transform_mode(media_view(render_media(window_render(win)))));

    label = test_p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "after the cycle the zoom button reads \"%s\"", label);
    free(label);

    test_frame_free(f);
}

/* ------------------------------------------------------ registration */

const Test phase7_tests[] = {
    INTEGRATION_TEST("T7.1", "prev/next enable per neighbour and loop config", t7_1_prev_next_state),
    INTEGRATION_TEST("T7.2", "the fullscreen button toggles fullscreen", t7_2_fullscreen_button),
    INTEGRATION_TEST("T7.3", "F11 and the button give the identical state", t7_3_F11_equals_button),
    INTEGRATION_TEST("T7.4", "a double-click toggles fullscreen", t7_4_double_click),
    INTEGRATION_TEST("T7.5", "ESC leaves fullscreen, never enters it", t7_5_esc_exits_fullscreen),
    INTEGRATION_TEST("T7.6", "zoom cycle Fit/Fill/100 via button and O", t7_6_zoom_cycle),
    INTEGRATION_TEST("T7.7", "WASD pans in the documented directions", t7_7_WASD_pan),
    INTEGRATION_TEST("T7.8", "control-bar visibility modes", t7_8_bar_visibility_modes),
    INTEGRATION_TEST("T7.9", "wheel direction and multi-notch zoom", t7_9_wheel_zoom_direction),
    INTEGRATION_TEST("T7.10", "dragging the pointer pans the media", t7_10_drag_pan),
    INTEGRATION_TEST("T7.12", "a changed key binding takes effect at once", t7_12_bindings_config_live),
    REAL_INTEGRATION_TEST("T7.13", "zoom controls are absent for pure text", t7_13_zoom_not_shown_for_text),
    INTEGRATION_TEST("T7.14", "controls the media cannot use are hidden", t7_14_media_specific_controls),
    REAL_INTEGRATION_TEST("T7.79", "the time label follows playable media", t7_79_time_label_follows_playable_media),
    INTEGRATION_TEST("T7.80", "the time label shows played or left time and a click switches it", t7_80_time_label_mode),
    INTEGRATION_TEST("T7.81", "an animation's label counts frames", t7_81_time_label_of_an_animation),
    INTEGRATION_TEST("T7.83", "the volume bar obeys its width ceiling and frees the rest to the seek bar", t7_83_volume_slider_is_capped),
    INTEGRATION_TEST("T7.84", "media without audio has no volume control and no volume width", t7_84_no_volume_control_without_audio),
    INTEGRATION_TEST("T7.107", "a run under ten frames pads nothing",                t7_107_short_animation_label),
    INTEGRATION_TEST("T7.49", "the zoom button names auto-fit and the cycle steps out of it", t7_49_zoom_button_reads_auto_fit),
    TEST_TABLE_END,
};
