#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7.h"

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
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>
#include <commctrl.h>

/* --------------------------------------------------------------------------
   Phase 7: the control bar with its real GDI controls, keyboard/mouse dispatch
   and the right-click menu.

   Everything here is checked through the same handlers a user drives: the
   harness clicks a bar button, posts a key, or moves the pointer.
   -------------------------------------------------------------------------- */

/* The bar is normally hidden for still media; these tests need the controls,
   so they turn it on explicitly. Shared with test_phase7_input.c. */
void p7_bar_always(void)
{
    config_set("control-bar-visibility", "always");
}

/* Text on a control: the band's labels are short, so a fixed buffer suffices. */
char* p7_control_text(Window* win, BarSlot slot)
{
    HWND h = ui_bar_control(window_bar(win), slot);
    if (!h || !IsWindow(h)) return heap_strdup("");

    wchar_t buf[64];
    GetWindowTextW(h, buf, (int)sizeof(buf));
    char* utf8 = heap_dup_w(buf);
    return utf8 ? utf8 : heap_strdup("");
}

int p7_shown_bar_controls(Window* win)
{
    int n = 0;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i)
        if (test_ui_bar_control_shown(window_bar(win), i)) ++n;
    return n;
}

/* --------------------------------------------------------------- T7.1 */

/* Prev/Next follow the view-order: with looping on, every item has both
   neighbours; with looping off the first item has no previous one and the last
   has no next one. A disabled control cannot be clicked and dispatches nothing. */
static void t7_1_prev_next_state_body(Window* win)
{
    p7_bar_always();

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
    expect(config()->loop_vieworder, "loop-vieworder is off by default");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV),
           "Prev is disabled at the first item although looping is on");
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "Next is disabled although a second item exists");

    config_set("loop-vieworder", "false");
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV),
           "with looping off Prev is still enabled at the first item");

    int prev_before = test_input_command_exec_count(CMD_PREV);
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PREV)), "the disabled Prev accepted a click");
    expect(test_input_command_exec_count(CMD_PREV) == prev_before,
           "clicking a disabled Prev ran %d commands",
           test_input_command_exec_count(CMD_PREV) - prev_before);
    expect(test_vo_index(window_view_order(win)) == 0, "the disabled Prev moved the view-order to %d", test_vo_index(window_view_order(win)));

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_NEXT)), "Next could not be clicked");
    expect(test_vo_index(window_view_order(win)) == 1, "Next moved the view-order to %d, expected 1", test_vo_index(window_view_order(win)));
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
    config_set("loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT), "loop-vieworder=true did not enable Next");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_NEXT)), "the enabled Next could not be clicked");
    expect(test_vo_index(window_view_order(win)) == 0, "looping from the last item landed on %d, expected 0", test_vo_index(window_view_order(win)));

    /* A file with no siblings has no neighbour at all, loop or not. */
    config_set("loop-vieworder", "true");
    vo_seed(window_view_order(win), order, 1, a);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV) && !test_ui_bar_control_enabled(window_bar(win), SLOT_NEXT),
           "a lone file shows a usable Prev/Next pair");

    free(a); free(b); free(c);
    test_close_scene(win, NULL);
}

static void t7_1_prev_next_state(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_1_prev_next_state_body(win);
    window_destroy(win);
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
    v.controls_shown = p7_shown_bar_controls(win);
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

static void t7_2_fullscreen_button_body(Window* win)
{
    window_set_size(win, 640, 480);
    p7_bar_always();
    ui_invalidate(window_render(win));

    View before = view_now(win);
    expect(!before.fullscreen, "the scene starts in fullscreen");

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the fullscreen button could not be clicked");
    View via_button = view_now(win);
    expect_fullscreen(win, via_button, "the bar button");

    /* fullscreen-hides-bar is on by default: nothing of the bar survives. */
    expect(!via_button.bar_visible && via_button.controls_shown == 0,
           "fullscreen left the bar up (%d controls still shown)",
           via_button.controls_shown);
    expect(!test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)),
           "the hidden fullscreen button was still clickable inside fullscreen");

    /* With the config allowing the bar, the button itself is the way back out. */
    config_set("fullscreen-hides-bar", "false");
    window_set_fullscreen(win, false);
    test_input_pump(win);
    ui_invalidate(window_render(win));

    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the button could not be clicked");
    View stays = view_now(win);
    expect_fullscreen(win, stays, "the button with fullscreen-hides-bar=false");
    expect(stays.bar_visible && stays.controls_shown > 0,
           "fullscreen-hides-bar=false still hid the bar");
    expect(test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN)), "the button is gone inside fullscreen");

    View back = view_now(win);
    expect(!back.fullscreen, "the button did not leave fullscreen");
    expect(back.client_w == before.client_w && back.client_h == before.client_h,
           "leaving fullscreen through the button restored %dx%d, not %dx%d",
           back.client_w, back.client_h, before.client_w, before.client_h);

    test_close_scene(win, NULL);
}

static void t7_2_fullscreen_button(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_2_fullscreen_button_body(win);
    window_destroy(win);
}

/* F11 and the bar button produce the identical state change. */
static void t7_3_F11_equals_button_body(Window* win)
{
    window_set_size(win, 640, 480);
    p7_bar_always();
    config_set("fullscreen-hides-bar", "false");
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
    test_close_scene(win, NULL);
}

static void t7_3_F11_equals_button(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_3_F11_equals_button_body(win);
    window_destroy(win);
}

/* A double-click does the same thing. */
static void t7_4_double_click_body(Window* win)
{
    window_set_size(win, 640, 480);
    p7_bar_always();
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

    test_close_scene(win, NULL);
}

static void t7_4_double_click(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_4_double_click_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.5 */

/* ESC always leaves fullscreen and never enters it. */
static void t7_5_esc_exits_fullscreen_body(Window* win)
{
    window_set_size(win, 640, 480);
    p7_bar_always();
    ui_invalidate(window_render(win));

    int before = test_input_command_exec_count(CMD_EXIT_FULLSCREEN);
    test_ui_send_key(win, VK_ESCAPE);
    expect(!window_is_fullscreen(win), "ESC outside fullscreen entered it");
    expect(test_input_command_exec_count(CMD_EXIT_FULLSCREEN) == before + 1,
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

    test_close_scene(win, NULL);
}

static void t7_5_esc_exits_fullscreen(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_5_esc_exits_fullscreen_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.6 */

static void t7_6_zoom_cycle_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);
    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int area_h = ui_bar_band_top(window_bar(win), ch);

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_HUNDRED,
           "the harness pins the zoom to 100%%, the model says %d", transform_mode(media_view(render_media(window_render(win)))));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the zoom control is missing from the bar");

    char* label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" at 100%% zoom", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "the zoom button cycled to %d, expected Fit", transform_mode(media_view(render_media(window_render(win)))));
    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x1 - x0 == cw && y1 - y0 < area_h,
           "Fit of a 100x50 media in a %dx%d area gives %dx%d",
           cw, area_h, x1 - x0, y1 - y0);

    label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "the zoom button reads \"%s\" in Fit mode", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FILL, "the second press gives %d, expected Fill", transform_mode(media_view(render_media(window_render(win)))));
    label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fill") == 0, "the zoom button reads \"%s\" in Fill mode", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_HUNDRED, "the third press returns to 100%%, got %d", transform_mode(media_view(render_media(window_render(win)))));
    label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" back at 100%%", label);
    free(label);

    /* The O key does exactly what the button does. */
    int cycle_before = test_input_command_exec_count(CMD_ZOOM_CYCLE);
    test_ui_send_key(win, 'O');
    expect(test_input_command_exec_count(CMD_ZOOM_CYCLE) == cycle_before + 1,
           "O did not dispatch the zoom-cycle command");
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "O ends in mode %d, expected Fit", transform_mode(media_view(render_media(window_render(win)))));

    /* The +/- buttons on the bar move the zoom the same way the keys do. */
    config_set("zoom-step", "0.5");
    transform_reset(media_view(render_media(window_render(win))));
    ui_invalidate(window_render(win));
    long long n, d;
    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMIN));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 3 && d == 2, "the + button gives %lld/%lld, expected 3/2", n, d);
    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMOUT));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the - button returns to %lld/%lld, expected 1/1", n, d);

    test_close_scene(win, f);
}

static void t7_6_zoom_cycle(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_6_zoom_cycle_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.7 */

static void t7_7_WASD_pan_body(Window* win)
{
    config_set("control-bar-visibility", "never");   /* the bar would shrink the media area */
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

    expect(test_input_command_exec_count(CMD_PAN_LEFT) + test_input_command_exec_count(CMD_PAN_RIGHT) +
           test_input_command_exec_count(CMD_PAN_UP)   + test_input_command_exec_count(CMD_PAN_DOWN) >= 4,
           "the WASD keys dispatched fewer than four pan commands");

    test_close_scene(win, f);
}

static void t7_7_WASD_pan(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_7_WASD_pan_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.8 */

static void t7_8_bar_visibility_modes_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 400, 300);
    int band = ui_bar_band_top(window_bar(win), f->h);

    /* Default "video+animation": a still image gets no bar at all. */
    expect(config()->bar_visibility == BAR_VIDEO_ANIMATION,
           "the documented default visibility is %d", config()->bar_visibility);
    expect(!ui_bar_is_visible(window_bar(win)), "a still image gets a control bar by default");
    expect(band < 0, "the hidden bar still paints a band at row %d", band);
    expect(p7_shown_bar_controls(win) == 0, "a hidden bar still has %d controls shown",
           p7_shown_bar_controls(win));
    expect_region_is(f, 0, f->h - 1, f->w - 1, f->h - 1,
                     config()->display_bg[0], config()->display_bg[1],
                     config()->display_bg[2], 255,
                     "the row where the bar would be is not the display background");

    /* "always": the band is painted and the controls are there. */
    config_set("control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    Frame* g = test_frame_capture(win, window_render(win));
    band = ui_bar_band_top(window_bar(win), g->h);
    expect(band > 0, "'always' paints no control-bar band");
    expect_region_is(g, 0, band, g->w - 1, g->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "'always' does not paint the control bar in its own colour");
    expect(p7_shown_bar_controls(win) >= 3, "'always' shows only %d controls", p7_shown_bar_controls(win));
    test_frame_free(g);

    /* "never": no bar for any media type. */
    config_set("control-bar-visibility", "never");
    ui_invalidate(window_render(win));
    expect(!ui_bar_is_visible(window_bar(win)), "'never' shows the bar for animated media");
    expect(p7_shown_bar_controls(win) == 0, "'never' leaves %d controls on the band",
           p7_shown_bar_controls(win));

    /* And back to the media rule: animated media gets the bar, still media does not. */
    config_set("control-bar-visibility", "video+animation");
    Frame* animated = test_scene(win, "anim4.gif", 400, 300);
    test_frame_free(animated);
    expect(ui_bar_is_visible(window_bar(win)), "animated media gets no bar under 'video+animation'");

    Frame* still = test_scene(win, "seed8.png", 400, 300);
    test_frame_free(still);
    expect(!ui_bar_is_visible(window_bar(win)), "a still media gets a bar under 'video+animation'");

    /* Fullscreen turns the master switch off, whatever the config says. */
    config_set("control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "F11 did not enter fullscreen");
    expect(!ui_bar_is_visible(window_bar(win)), "fullscreen with fullscreen-hides-bar=true shows the bar");
    test_ui_send_key(win, VK_ESCAPE);
    expect(ui_bar_is_visible(window_bar(win)), "the bar is still gone after leaving fullscreen");

    test_close_scene(win, f);
}

static void t7_8_bar_visibility_modes(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_8_bar_visibility_modes_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.9 */

static void t7_9_wheel_zoom_direction_body(Window* win)
{
    config_set("control-bar-visibility", "never");
    config_set("zoom-step", "0.5");
    Frame* f = test_scene(win, "media100x50.ppm", 400, 400);

    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the wheel test starts at %lld/%lld, expected 1/1", n, d);

    /* Up = zoom in, about the cursor. The cursor sits on the media centre, so
       the picture stays centred while it grows. */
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

    test_close_scene(win, f);
}

static void t7_9_wheel_zoom_direction(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_9_wheel_zoom_direction_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.10 */

static void t7_10_drag_pan_body(Window* win)
{
    config_set("control-bar-visibility", "never");
    Frame* f = test_scene(win, "media100x50.ppm", 200, 200);

    int x0, y0, x1, y1;
    test_media_display_rect(render_media(window_render(win)), &x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "the media starts at (%d,%d)", x0, y0);

    int drags_before = test_input_drag_count();
    test_ui_mouse_drag(win, 60, 80, 90, 120);
    ui_invalidate(window_render(win));

    int nx, ny;
    test_media_display_rect(render_media(window_render(win)), &nx, &ny, &x1, &y1);
    expect(nx == x0 + 30 && ny == y0 + 40,
           "a drag to (90,120) from (60,80) moved the media to (%d,%d), expected (%d,%d)",
           nx, ny, x0 + 30, y0 + 40);
    expect(test_input_drag_count() == drags_before + 1,
           "the drag was counted %d times", test_input_drag_count() - drags_before);

    /* Dragging back along the same path restores the original position. */
    test_ui_mouse_drag(win, 90, 120, 60, 80);
    ui_invalidate(window_render(win));
    test_media_display_rect(render_media(window_render(win)), &nx, &ny, &x1, &y1);
    expect(nx == x0 && ny == y0,
           "the return drag left the media at (%d,%d), expected (%d,%d)", nx, ny, x0, y0);

    test_close_scene(win, f);
}

static void t7_10_drag_pan(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_10_drag_pan_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------ menu helper */

/* Position of the entry running `cmd`, or -1 when the menu has no such entry. */
int p7_menu_index_of(Window* win, Command cmd)
{
    int items = test_ui_menu_item_count(window_menu(win));
    for (int i = 0; i < items; ++i)
        if (test_ui_menu_item_command(window_menu(win), i) == cmd) return i;
    return -1;
}

/* -------------------------------------------------------------- T7.12 */

static void t7_12_bindings_config_live_body(Window* win)
{
    config_set("control-bar-visibility", "never");
    Frame* f = test_scene(win, "seed8.png", 300, 300);

    expect(config_set("bind-zoom-in", "none"), "unbind bind-zoom-in was rejected");
    ui_invalidate(window_render(win));

    int zoom_before = test_input_command_exec_count(CMD_ZOOM_IN);
    test_ui_send_key(win, VK_OEM_PLUS);
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == zoom_before,
           "the unbound + key still zooms (%d commands)",
           test_input_command_exec_count(CMD_ZOOM_IN) - zoom_before);
    long long n, d;
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 1 && d == 1, "the unbound key changed the zoom to %lld/%lld", n, d);

    expect(config_set("bind-zoom-in", "j"), "binding bind-zoom-in to 'j' was rejected");
    ui_invalidate(window_render(win));
    test_ui_send_key(win, 'J');
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == zoom_before + 1,
           "the newly bound 'j' did not zoom in");
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 11 && d == 10, "'j' zooms by %lld/%lld, expected 11/10 (zoom-step 0.1)", n, d);

    /* Rebinding the pan keys moves the media through the new key. */
    config_set("bind-pan-left", "h");
    ui_invalidate(window_render(win));
    int pan_before = test_input_command_exec_count(CMD_PAN_LEFT);
    test_ui_send_key(win, 'H');
    expect(test_input_command_exec_count(CMD_PAN_LEFT) == pan_before + 1,
           "'h' does not pan after bind-pan-left was changed to it");
    test_ui_send_key(win, 'A');
    expect(test_input_command_exec_count(CMD_PAN_LEFT) == pan_before + 1,
           "'a' still pans although the binding moved to 'h'");

    test_close_scene(win, f);
}

static void t7_12_bindings_config_live(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_12_bindings_config_live_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.13 */

static void t7_13_zoom_not_shown_for_text_body(Window* win)
{
    p7_bar_always();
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
    render_load(window_render(win), path);
    free(path);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "an image has no zoom control on the bar");

    test_close_scene(win, f);
}

static void t7_13_zoom_not_shown_for_text(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_13_zoom_not_shown_for_text_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.14 */

/* Controls the current media cannot use are not on the bar. */
static void t7_14_media_specific_controls_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 300);

    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "a still image shows a play/pause button");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "a still image shows a seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "media without audio shows a volume control");

    /* Animated media: play/pause and seek appear. */
    char* anim = fixture_path("anim4.gif");
    expect(render_load(window_render(win), anim), "anim4.gif could not be loaded: %s", media_error_text(render_media(window_render(win))));
    free(anim);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PLAYPAUSE), "animated media has no play/pause button");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "animated media has no seek bar");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "animation without audio shows a volume control");

    test_ui_bar_media_has_audio(window_bar(win), true);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "media with audio has no volume control");

    /* A still image takes the animation controls away again. */
    char* still = fixture_path("seed8.png");
    expect(render_load(window_render(win), still), "seed8.png could not be loaded: %s", media_error_text(render_media(window_render(win))));
    free(still);
    test_ui_bar_media_has_audio(window_bar(win), false);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_SEEK), "the seek bar stayed after the media stopped being animated");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_VOLUME), "the volume control stayed after the audio went away");

    test_close_scene(win, f);
}

static void t7_14_media_specific_controls(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_14_media_specific_controls_body(win);
    window_destroy(win);
}



/* -------------------------------------------------------------- T7.49 */

static void t7_49_zoom_button_reads_auto_fit_body(Window* win)
{
    p7_bar_always();
    config_set("default-zoom", "auto-fit");
    Frame* f = test_scene(win, "media100x50.ppm", 400, 400);
    ui_invalidate(window_render(win));

    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_AUTO_FIT, "default-zoom=auto-fit left the mode at %d",
           (int)transform_mode(media_view(render_media(window_render(win)))));

    char* label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Auto-fit") == 0, "the zoom button reads \"%s\" in auto-fit mode", label);
    free(label);

    /* Auto-fit is not part of the cycle: the first press lands on Fit and the
       cycle never returns to auto-fit. */
    for (int i = 0; i < 4; ++i) {
        test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_ZOOMFIT));
        expect(transform_mode(media_view(render_media(window_render(win)))) != ZOOM_AUTO_FIT,
             "the zoom cycle stepped back into auto-fit after %d press(es)", i + 1);
    }
    expect(transform_mode(media_view(render_media(window_render(win)))) == ZOOM_FIT, "four presses end the cycle at %d, expected Fit",
           transform_mode(media_view(render_media(window_render(win)))));

    label = p7_control_text(win, SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "after the cycle the zoom button reads \"%s\"", label);
    free(label);

    test_close_scene(win, f);
}

static void t7_49_zoom_button_reads_auto_fit(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_49_zoom_button_reads_auto_fit_body(win);
    window_destroy(win);
}

/* ------------------------------------------------------ registration */

const Test phase7_tests[] = {
    { "T7.1", "prev/next enable per neighbour and loop config", t7_1_prev_next_state },
    { "T7.2", "the fullscreen button toggles fullscreen", t7_2_fullscreen_button },
    { "T7.3", "F11 and the button give the identical state", t7_3_F11_equals_button },
    { "T7.4", "a double-click toggles fullscreen", t7_4_double_click },
    { "T7.5", "ESC leaves fullscreen, never enters it", t7_5_esc_exits_fullscreen },
    { "T7.6", "zoom cycle Fit/Fill/100 via button and O", t7_6_zoom_cycle },
    { "T7.7", "WASD pans in the documented directions", t7_7_WASD_pan },
    { "T7.8", "control-bar visibility modes", t7_8_bar_visibility_modes },
    { "T7.9", "wheel direction and multi-notch zoom", t7_9_wheel_zoom_direction },
    { "T7.10", "dragging the pointer pans the media", t7_10_drag_pan },
    { "T7.12", "a changed key binding takes effect at once", t7_12_bindings_config_live },
    { "T7.13", "zoom controls are absent for pure text", t7_13_zoom_not_shown_for_text },
    { "T7.14", "controls the media cannot use are hidden", t7_14_media_specific_controls },
    { "T7.49", "the zoom button names auto-fit and the cycle steps out of it", t7_49_zoom_button_reads_auto_fit },
    { NULL, NULL, NULL },   /* end of table */
};
