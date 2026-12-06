#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../ui_bar.h"
#include "../ui_menu.h"
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 7: the control bar with its real GDI controls, keyboard/mouse dispatch
   and the right-click menu.

   Everything here is checked through the same handlers a user drives: the
   harness clicks a bar button, posts a key, or moves the pointer.
   -------------------------------------------------------------------------- */

/* The bar is normally hidden for still media; these tests need the controls,
   so they turn it on explicitly. */
static void bar_always(void)
{
    config_set("control-bar-visibility", "always");
}

static Frame* open_media(const char* fixture, int w, int h)
{
    char* path = fixture_path(fixture);
    media_load(path);
    free(path);

    window_set_size(w, h);
    render_set_status_text(NULL);
    ui_invalidate();
    input_pump();
    return frame_capture();
}

/* Text on a control, heap allocated (there is no fixed label length). */
static char* control_text(const char* id)
{
    HWND h = ui_bar_control(id);
    if (!h || !IsWindow(h)) return heap_strdup("");

    size_t cap = 16;
    for (;;) {
        wchar_t* buf = (wchar_t*)malloc((cap + 1) * sizeof(wchar_t));
        if (!buf) return heap_strdup("");
        int n = GetWindowTextW(h, buf, (int)cap);
        if ((size_t)n < cap) {
            char* utf8 = heap_dup_w(buf);
            free(buf);
            return utf8 ? utf8 : heap_strdup("");
        }
        free(buf);
        cap *= 2;
    }
}

static int shown_bar_controls(void)
{
    static const char* ids[] = { "prev", "next", "fullscreen", "playpause", "seek",
                                 "zoomfit", "zoomin", "zoomout", "volume" };
    int n = 0;
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
        if (ui_bar_control_shown(ids[i])) ++n;
    return n;
}

/* --------------------------------------------------------------- T7.1 */

/* Prev/Next follow the view-order: with looping on, every item has both
   neighbours; with looping off the first item has no previous one and the last
   has no next one. A disabled control cannot be clicked and dispatches nothing. */
static void t7_1_prev_next_state(void)
{
    bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    vo_seed(order, 3, a);
    media_show(a);
    expect(media_wait_loaded(2000), "the first item never finished loading");
    ui_invalidate();
    input_pump();

    expect(ui_bar_control_shown("prev") && ui_bar_control_shown("next"),
           "Prev and Next are missing from the bar");

    /* Looping (the default) makes both ends reachable. */
    expect(config()->loop_vieworder == 1, "loop-vieworder defaults to %d",
           config()->loop_vieworder);
    expect(ui_bar_control_enabled("prev") == 1,
           "Prev is disabled at the first item although looping is on");
    expect(ui_bar_control_enabled("next") == 1,
           "Next is disabled although a second item exists");

    config_set("loop-vieworder", "false");
    ui_invalidate();
    expect(ui_bar_control_enabled("prev") == 0,
           "with looping off Prev is still enabled at the first item");

    int prev_before = input_command_exec_count(CMD_PREV);
    expect(ui_click_button("prev") == 0, "the disabled Prev accepted a click");
    expect(input_command_exec_count(CMD_PREV) == prev_before,
           "clicking a disabled Prev ran %d commands",
           input_command_exec_count(CMD_PREV) - prev_before);
    expect(vo_index() == 0, "the disabled Prev moved the view-order to %d", vo_index());

    expect(ui_click_button("next") == 1, "Next could not be clicked");
    expect(vo_index() == 1, "Next moved the view-order to %d, expected 1", vo_index());
    expect(media_wait_loaded(2000), "navigation to the second item never finished");
    ui_invalidate();
    expect(media_current_path() && strcmp(media_current_path(), b) == 0,
           "the media on screen is \"%s\", expected \"%s\"",
           media_current_path() ? media_current_path() : "", b);

    /* Last item: the neighbour on the right is gone. */
    vo_set_index(2);
    ui_invalidate();
    expect(ui_bar_control_enabled("prev") == 1, "Prev is disabled in the middle of the list");
    expect(ui_bar_control_enabled("next") == 0, "Next is enabled at the last item with looping off");

    /* The loop config is live: it changes the answer without a reload. */
    config_set("loop-vieworder", "true");
    ui_invalidate();
    expect(ui_bar_control_enabled("next") == 1, "loop-vieworder=true did not enable Next");
    expect(ui_click_button("next") == 1, "the enabled Next could not be clicked");
    expect(vo_index() == 0, "looping from the last item landed on %d, expected 0", vo_index());

    /* A file with no siblings has no neighbour at all, loop or not. */
    config_set("loop-vieworder", "true");
    vo_seed(order, 1, a);
    ui_invalidate();
    expect(ui_bar_control_enabled("prev") == 0 && ui_bar_control_enabled("next") == 0,
           "a lone file shows a usable Prev/Next pair");

    free(a); free(b); free(c);
    test_close_scene(NULL);
}

/* ----------------------------------------------------------- T7.2 / T7.3 */

typedef struct View {
    int fullscreen;
    int bar_visible;
    int controls_shown;
    int client_w, client_h;
} View;

static View view_now(void)
{
    View v;
    ui_invalidate();
    v.fullscreen     = window_is_fullscreen();
    v.bar_visible    = ui_bar_is_visible();
    v.controls_shown = shown_bar_controls();
    window_get_client_size(&v.client_w, &v.client_h);
    return v;
}

/* A fullscreen view: no caption, the client area is the monitor. */
static void expect_fullscreen(View v, const char* how)
{
    int mw = 0, mh = 0;
    window_monitor_size(&mw, &mh);
    expect(v.fullscreen == 1, "%s did not enter fullscreen", how);
    expect(v.client_w == mw && v.client_h == mh,
           "%s fullscreen shows a %dx%d client area on a %dx%d monitor",
           how, v.client_w, v.client_h, mw, mh);
}

static void t7_2_fullscreen_button(void)
{
    window_set_size(640, 480);
    bar_always();
    ui_invalidate();

    View before = view_now();
    expect(before.fullscreen == 0, "the scene starts in fullscreen");

    expect(ui_click_button("fullscreen") == 1, "the fullscreen button could not be clicked");
    View via_button = view_now();
    expect_fullscreen(via_button, "the bar button");

    /* fullscreen-hides-bar is on by default: nothing of the bar survives. */
    expect(via_button.bar_visible == 0 && via_button.controls_shown == 0,
           "fullscreen left the bar up (%d controls still shown)",
           via_button.controls_shown);
    expect(ui_click_button("fullscreen") == 0,
           "the hidden fullscreen button was still clickable inside fullscreen");

    /* With the config allowing the bar, the button itself is the way back out. */
    config_set("fullscreen-hides-bar", "false");
    window_set_fullscreen(0);
    input_pump();
    ui_invalidate();

    expect(ui_click_button("fullscreen") == 1, "the button could not be clicked");
    View stays = view_now();
    expect_fullscreen(stays, "the button with fullscreen-hides-bar=false");
    expect(stays.bar_visible == 1 && stays.controls_shown > 0,
           "fullscreen-hides-bar=false still hid the bar");
    expect(ui_click_button("fullscreen") == 1, "the button is gone inside fullscreen");

    View back = view_now();
    expect(back.fullscreen == 0, "the button did not leave fullscreen");
    expect(back.client_w == before.client_w && back.client_h == before.client_h,
           "leaving fullscreen through the button restored %dx%d, not %dx%d",
           back.client_w, back.client_h, before.client_w, before.client_h);

    test_close_scene(NULL);
}

/* F11 and the bar button produce the identical state change. */
static void t7_3_F11_equals_button(void)
{
    window_set_size(640, 480);
    bar_always();
    config_set("fullscreen-hides-bar", "false");
    ui_invalidate();

    View via_key = view_now();
    ui_send_key(VK_F11);
    via_key = view_now();
    expect_fullscreen(via_key, "F11");
    ui_send_key(VK_F11);

    ui_click_button("fullscreen");
    View via_button = view_now();

    expect(via_button.fullscreen     == via_key.fullscreen,
           "the button gives fullscreen=%d where F11 gives %d",
           via_button.fullscreen, via_key.fullscreen);
    expect(via_button.bar_visible    == via_key.bar_visible,
           "the button leaves the bar %d, F11 leaves it %d",
           via_button.bar_visible, via_key.bar_visible);
    expect(via_button.controls_shown == via_key.controls_shown,
           "the button shows %d controls where F11 shows %d",
           via_button.controls_shown, via_key.controls_shown);
    expect(via_button.client_w == via_key.client_w && via_button.client_h == via_key.client_h,
           "the two paths end up at %dx%d and %dx%d",
           via_button.client_w, via_button.client_h, via_key.client_w, via_key.client_h);

    ui_send_key(VK_F11);
    test_close_scene(NULL);
}

/* A double-click does the same thing. */
static void t7_4_double_click(void)
{
    window_set_size(640, 480);
    bar_always();
    ui_invalidate();

    View outside = view_now();
    ui_mouse_double_click(200, 200);
    View inside = view_now();
    expect_fullscreen(inside, "a double-click");

    expect(inside.fullscreen != outside.fullscreen,
           "the double-click did not toggle fullscreen (%d -> %d)",
           outside.fullscreen, inside.fullscreen);

    /* Leaving uses the key, since the bar (and its button) is hidden inside. */
    ui_send_key(VK_ESCAPE);
    View back = view_now();
    expect(back.fullscreen == 0, "a double-click in, ESC out: still fullscreen");
    expect(back.client_w == outside.client_w && back.client_h == outside.client_h,
           "the double-click changed the client area from %dx%d to %dx%d",
           outside.client_w, outside.client_h, back.client_w, back.client_h);

    test_close_scene(NULL);
}

/* -------------------------------------------------------------- T7.5 */

/* ESC always leaves fullscreen and never enters it. */
static void t7_5_esc_exits_fullscreen(void)
{
    window_set_size(640, 480);
    bar_always();
    ui_invalidate();

    int before = input_command_exec_count(CMD_EXIT_FULLSCREEN);
    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == 0, "ESC outside fullscreen entered it");
    expect(input_command_exec_count(CMD_EXIT_FULLSCREEN) == before + 1,
           "ESC did not dispatch the exit-fullscreen command");
    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw == 640 && ch == 480, "ESC shrank the client area to %dx%d", cw, ch);

    ui_send_key(VK_F11);
    expect(window_is_fullscreen() == 1, "F11 did not enter fullscreen");
    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == 0, "ESC inside fullscreen did not leave it");

    cw = 0; ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw == 640 && ch == 480,
           "ESC restored a %dx%d client area, not the 640x480 it had before", cw, ch);
    expect(ui_bar_is_visible() == 1, "the bar stayed hidden after leaving fullscreen");

    test_close_scene(NULL);
}

/* -------------------------------------------------------------- T7.6 */

static void t7_6_zoom_cycle(void)
{
    bar_always();
    Frame* f = open_media("media100x50.ppm", 600, 400);
    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int area_h = ui_bar_band_top(ch);

    expect(transform_mode() == ZOOM_HUNDRED,
           "the harness pins the zoom to 100%%, the model says %d", transform_mode());
    expect(ui_bar_control_shown("zoomfit") == 1, "the zoom control is missing from the bar");

    char* label = control_text("zoomfit");
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" at 100%% zoom", label);
    free(label);

    ui_click_button("zoomfit");
    expect(transform_mode() == ZOOM_FIT, "the zoom button cycled to %d, expected Fit", transform_mode());
    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == cw && y1 - y0 < area_h,
           "Fit of a 100x50 media in a %dx%d area gives %dx%d",
           cw, area_h, x1 - x0, y1 - y0);

    label = control_text("zoomfit");
    expect(strcmp(label, "Fit") == 0, "the zoom button reads \"%s\" in Fit mode", label);
    free(label);

    ui_click_button("zoomfit");
    expect(transform_mode() == ZOOM_FILL, "the second press gives %d, expected Fill", transform_mode());
    label = control_text("zoomfit");
    expect(strcmp(label, "Fill") == 0, "the zoom button reads \"%s\" in Fill mode", label);
    free(label);

    ui_click_button("zoomfit");
    expect(transform_mode() == ZOOM_HUNDRED, "the third press returns to 100%%, got %d", transform_mode());
    label = control_text("zoomfit");
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" back at 100%%", label);
    free(label);

    /* The O key does exactly what the button does. */
    int cycle_before = input_command_exec_count(CMD_ZOOM_CYCLE);
    ui_send_key('O');
    expect(input_command_exec_count(CMD_ZOOM_CYCLE) == cycle_before + 1,
           "O did not dispatch the zoom-cycle command");
    expect(transform_mode() == ZOOM_FIT, "O ends in mode %d, expected Fit", transform_mode());

    /* The +/- buttons on the bar move the zoom the same way the keys do. */
    config_set("zoom-step", "0.5");
    transform_reset();
    ui_invalidate();
    long long n, d;
    ui_click_button("zoomin");
    transform_zoom_rational(&n, &d);
    expect(n == 3 && d == 2, "the + button gives %lld/%lld, expected 3/2", n, d);
    ui_click_button("zoomout");
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the - button returns to %lld/%lld, expected 1/1", n, d);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.7 */

static void t7_7_WASD_pan(void)
{
    config_set("control-bar-visibility", "never");   /* the bar would shrink the media area */
    Frame* f = open_media("media100x50.ppm", 200, 200);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "the 100x50 media starts at (%d,%d), expected (50,75)", x0, y0);

    int step_x, step_y;
    transform_pan_delta(&step_x, &step_y);
    expect(step_x == 10 && step_y == 5,
           "the pan step is (%d,%d), expected 10x5 (zoom-step 0.1 of 100x50)", step_x, step_y);

    /* Looking further left slides the media to the right. */
    ui_send_key('A');
    ui_invalidate();
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x0 == 60 && y0 == 75, "A moved the media to (%d,%d), expected (60,75)", x0, y0);

    ui_send_key('D');
    ui_invalidate();
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "D did not undo what A did: (%d,%d)", x0, y0);

    /* Looking up slides the media down. */
    ui_send_key('W');
    ui_invalidate();
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(y0 == 80 && x0 == 50, "W moved the media to (%d,%d), expected (50,80)", x0, y0);

    ui_send_key('S');
    ui_invalidate();
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(y0 == 75 && x0 == 50, "S did not undo what W did: (%d,%d)", x0, y0);

    expect(input_command_exec_count(CMD_PAN_LEFT) + input_command_exec_count(CMD_PAN_RIGHT) +
           input_command_exec_count(CMD_PAN_UP)   + input_command_exec_count(CMD_PAN_DOWN) >= 4,
           "the WASD keys dispatched fewer than four pan commands");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.8 */

static void t7_8_bar_visibility_modes(void)
{
    Frame* f = open_media("seed8.png", 400, 300);
    int band = ui_bar_band_top(f->h);

    /* Default "video+animation": a still image gets no bar at all. */
    expect(config()->bar_visibility == BAR_VIDEO_ANIMATION,
           "the documented default visibility is %d", config()->bar_visibility);
    expect(ui_bar_is_visible() == 0, "a still image gets a control bar by default");
    expect(band < 0, "the hidden bar still paints a band at row %d", band);
    expect(shown_bar_controls() == 0, "a hidden bar still has %d controls shown",
           shown_bar_controls());
    expect_region_is(f, 0, f->h - 1, f->w - 1, f->h - 1,
                     config()->display_bg[0], config()->display_bg[1],
                     config()->display_bg[2], 255,
                     "the row where the bar would be is not the display background");

    /* "always": the band is painted and the controls are there. */
    config_set("control-bar-visibility", "always");
    ui_invalidate();
    Frame* g = frame_capture();
    band = ui_bar_band_top(g->h);
    expect(band > 0, "'always' paints no control-bar band");
    expect_region_is(g, 0, band, g->w - 1, g->h - 1,
                     config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2], 255,
                     "'always' does not paint the control bar in its own colour");
    expect(shown_bar_controls() >= 3, "'always' shows only %d controls", shown_bar_controls());
    frame_free(g);

    /* "never": nothing, even for media the bar would otherwise be shown for. */
    ui_bar_media_animated(1);
    config_set("control-bar-visibility", "never");
    ui_invalidate();
    expect(ui_bar_is_visible() == 0, "'never' shows the bar for animated media");
    expect(shown_bar_controls() == 0, "'never' leaves %d controls on the band",
           shown_bar_controls());

    /* And back to the media rule: animated media gets the bar, still media does not. */
    config_set("control-bar-visibility", "video+animation");
    ui_invalidate();
    expect(ui_bar_is_visible() == 1, "animated media gets no bar under 'video+animation'");
    ui_bar_media_animated(0);
    ui_invalidate();
    expect(ui_bar_is_visible() == 0, "a still media gets a bar under 'video+animation'");

    /* Fullscreen turns the master switch off, whatever the config says. */
    config_set("control-bar-visibility", "always");
    ui_invalidate();
    ui_send_key(VK_F11);
    expect(window_is_fullscreen() == 1, "F11 did not enter fullscreen");
    expect(ui_bar_is_visible() == 0, "fullscreen with fullscreen-hides-bar=true shows the bar");
    ui_send_key(VK_ESCAPE);
    expect(ui_bar_is_visible() == 1, "the bar is still gone after leaving fullscreen");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.9 */

static void t7_9_wheel_zoom_direction(void)
{
    config_set("control-bar-visibility", "never");
    config_set("zoom-step", "0.5");
    Frame* f = open_media("media100x50.ppm", 400, 400);

    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the wheel test starts at %lld/%lld, expected 1/1", n, d);

    /* Up = zoom in, about the cursor. The cursor sits on the media centre, so
       the picture stays centred while it grows. */
    ui_mouse_wheel(200, 200, +120);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 3 && d == 2, "one notch up gives %lld/%lld, expected 3/2", n, d);

    ui_mouse_wheel(200, 200, -120);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "one notch down gives %lld/%lld, expected 1/1", n, d);

    /* Several notches in one message are several steps. */
    ui_mouse_wheel(200, 200, 2 * 120);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 9 && d == 4, "two notches at once give %lld/%lld, expected 9/4", n, d);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == 225, "9/4 of a 100 px media displays as %d px, expected 225", x1 - x0);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.10 */

static void t7_10_drag_pan(void)
{
    config_set("control-bar-visibility", "never");
    Frame* f = open_media("media100x50.ppm", 200, 200);

    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x0 == 50 && y0 == 75, "the media starts at (%d,%d)", x0, y0);

    int drags_before = input_drag_count();
    ui_mouse_drag(60, 80, 90, 120);
    ui_invalidate();

    int nx, ny;
    media_display_rect(&nx, &ny, &x1, &y1);
    expect(nx == x0 + 30 && ny == y0 + 40,
           "a drag to (90,120) from (60,80) moved the media to (%d,%d), expected (%d,%d)",
           nx, ny, x0 + 30, y0 + 40);
    expect(input_drag_count() == drags_before + 1,
           "the drag was counted %d times", input_drag_count() - drags_before);

    /* Dragging back along the same path restores the original position. */
    ui_mouse_drag(90, 120, 60, 80);
    ui_invalidate();
    media_display_rect(&nx, &ny, &x1, &y1);
    expect(nx == x0 && ny == y0,
           "the return drag left the media at (%d,%d), expected (%d,%d)", nx, ny, x0, y0);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.11 */

/* Every keyboard binding has a menu entry, and the menu has exactly one entry
   that no key has: opening the file in the default program. */
static void t7_11_menu_items(void)
{
    const Config* c = config();

    int bound = 0;
    for (int cmd = 1; cmd < CMD_COUNT; ++cmd)
        if (c->bindings[cmd]) ++bound;

    int items = ui_menu_item_count();
    expect(items == bound + 1,
           "the menu has %d entries for %d bound commands (one extra expected)",
           items, bound);

    for (int cmd = 1; cmd < CMD_COUNT; ++cmd) {
        if (!c->bindings[cmd]) continue;
        int found = 0;
        for (int i = 0; i < items; ++i)
            if (ui_menu_item_command(i) == cmd) { found = 1; break; }
        expect(found, "the menu has no entry for command %d (bound to key code %d)",
               cmd, c->bindings[cmd]);
    }

    int open_at = -1;
    for (int i = 0; i < items; ++i)
        if (ui_menu_item_command(i) == CMD_OPEN_EXTERNALLY) { open_at = i; break; }
    expect(open_at >= 0, "the menu offers no \"Open in default program\" entry");
    expect(strcmp(ui_menu_item_text(open_at), "Open in default program") == 0,
           "that entry reads \"%s\"", ui_menu_item_text(open_at));

    /* Its text is not empty for every item, and each item maps to a real command. */
    for (int i = 0; i < items; ++i) {
        expect(ui_menu_item_text(i)[0] != 0, "menu item %d has no text", i);
        expect(ui_menu_item_command(i) != CMD_NONE, "menu item %d carries no command", i);
    }

    test_close_scene(NULL);
}

/* -------------------------------------------------------------- T7.12 */

static void t7_12_bindings_config_live(void)
{
    config_set("control-bar-visibility", "never");
    Frame* f = open_media("seed8.png", 300, 300);

    expect(config_set("key-zoom-in", "none") == 1, "unbind key-zoom-in was rejected");
    ui_invalidate();

    int zoom_before = input_command_exec_count(CMD_ZOOM_IN);
    ui_send_key(VK_OEM_PLUS);
    expect(input_command_exec_count(CMD_ZOOM_IN) == zoom_before,
           "the unbound + key still zooms (%d commands)",
           input_command_exec_count(CMD_ZOOM_IN) - zoom_before);
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the unbound key changed the zoom to %lld/%lld", n, d);

    expect(config_set("key-zoom-in", "j") == 1, "binding key-zoom-in to 'j' was rejected");
    ui_invalidate();
    ui_send_key('J');
    expect(input_command_exec_count(CMD_ZOOM_IN) == zoom_before + 1,
           "the newly bound 'j' did not zoom in");
    transform_zoom_rational(&n, &d);
    expect(n == 11 && d == 10, "'j' zooms by %lld/%lld, expected 11/10 (zoom-step 0.1)", n, d);

    /* Rebinding the pan keys moves the media through the new key. */
    config_set("key-pan-left", "h");
    ui_invalidate();
    int pan_before = input_command_exec_count(CMD_PAN_LEFT);
    ui_send_key('H');
    expect(input_command_exec_count(CMD_PAN_LEFT) == pan_before + 1,
           "'h' does not pan after key-pan-left was changed to it");
    ui_send_key('A');
    expect(input_command_exec_count(CMD_PAN_LEFT) == pan_before + 1,
           "'a' still pans although the binding moved to 'h'");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.13 */

static void t7_13_zoom_not_shown_for_text(void)
{
    bar_always();
    Frame* f = open_media("notes.txt", 400, 300);

    expect(media_kind() == KIND_TEXT, "notes.txt is detected as kind %d, expected text",
           (int)media_kind());
    expect(ui_bar_control_shown("fullscreen") == 1, "the bar lost its fullscreen button");
    expect(ui_bar_control_shown("prev") == 1, "the bar lost Prev");
    expect(ui_bar_control_shown("zoomfit") == 0, "a text file shows a zoom control");
    expect(ui_bar_control_shown("zoomin")  == 0, "a text file shows a zoom-in control");
    expect(ui_bar_control_shown("zoomout") == 0, "a text file shows a zoom-out control");

    /* An image in the same window has them back. */
    char* path = fixture_path("seed8.png");
    media_load(path);
    free(path);
    ui_invalidate();
    expect(ui_bar_control_shown("zoomfit") == 1, "an image has no zoom control on the bar");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.14 */

/* Controls the current media cannot use are not on the bar. */
static void t7_14_media_specific_controls(void)
{
    bar_always();
    Frame* f = open_media("seed8.png", 800, 300);

    expect(ui_bar_control_shown("playpause") == 0, "a still image shows a play/pause button");
    expect(ui_bar_control_shown("seek") == 0, "a still image shows a seek bar");
    expect(ui_bar_control_shown("volume") == 0, "media without audio shows a volume control");

    /* Animated media (the loader sets this flag): play/pause and seek appear. */
    ui_bar_media_animated(1);
    ui_invalidate();
    expect(ui_bar_control_shown("playpause") == 1, "animated media has no play/pause button");
    expect(ui_bar_control_shown("seek") == 1, "animated media has no seek bar");
    expect(ui_bar_control_shown("volume") == 0, "animation without audio shows a volume control");

    ui_bar_media_has_audio(1);
    ui_invalidate();
    expect(ui_bar_control_shown("volume") == 1, "media with audio has no volume control");

    ui_bar_media_animated(0);
    ui_bar_media_has_audio(0);
    ui_invalidate();
    expect(ui_bar_control_shown("seek") == 0, "the seek bar stayed after the media stopped being animated");
    expect(ui_bar_control_shown("volume") == 0, "the volume control stayed after the audio went away");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.15 */

/* A single click on the media plays or pauses it - and is a no-op for a still
   image. A right click opens the menu. */
static void t7_15_click_and_right_click(void)
{
    bar_always();
    Frame* f = open_media("seed8.png", 800, 300);

    expect(ui_bar_playable() == 0, "a still image is treated as playable");
    int play_before = input_command_exec_count(CMD_PLAY_PAUSE);
    int clicks_before = input_click_count();
    int drags_before = input_drag_count();
    int playing_before = ui_bar_playing();

    ui_mouse_click(400, 100);
    ui_invalidate();
    expect(input_click_count() == clicks_before + 1, "the click was not counted");
    expect(input_drag_count() == drags_before, "a click without movement counted as a drag");
    expect(input_command_exec_count(CMD_PLAY_PAUSE) == play_before + 1,
           "a single click did not dispatch play/pause");
    expect(ui_bar_playing() == playing_before,
           "clicking a still image changed its playing state from %d to %d",
           playing_before, ui_bar_playing());

    /* Animated media: the same click pauses and then resumes. */
    ui_bar_media_animated(1);
    ui_invalidate();
    expect(ui_bar_playable() == 1, "animated media is not playable");
    ui_mouse_click(400, 100);
    ui_invalidate();
    expect(ui_bar_playing() == 0, "clicking a playing animation did not pause it");
    ui_mouse_click(400, 100);
    ui_invalidate();
    expect(ui_bar_playing() == 1, "the second click did not resume playback");

    int menus_before = ui_menu_show_count();
    ui_mouse_right_click(400, 100);
    expect(ui_menu_show_count() == menus_before + 1, "the right click did not open the menu");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.16 */

/* A menu item performs the same command as the key bound to it. */
static void t7_16_menu_equals_key(void)
{
    config_set("control-bar-visibility", "never");
    Frame* f = open_media("seed16.png", 300, 300);

    int items = ui_menu_item_count();
    int zoom_out_at = -1;
    for (int i = 0; i < items; ++i)
        if (ui_menu_item_command(i) == CMD_ZOOM_OUT) { zoom_out_at = i; break; }
    expect(zoom_out_at >= 0, "the menu has no \"Zoom out\" entry");

    long long n, d;
    transform_reset();
    ui_send_key(VK_OEM_MINUS);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    long long key_n = n, key_d = d;

    /* Same starting zoom, other route: the menu instead of the key. */
    transform_reset();
    ui_invalidate();
    ui_menu_invoke(zoom_out_at);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == key_n && d == key_d,
           "the menu zooms to %lld/%lld where the key zoomed to %lld/%lld",
           n, d, key_n, key_d);

    /* "Open in default program" reaches the stubbed open path with the current file. */
    int open_at = -1;
    for (int i = 0; i < items; ++i)
        if (ui_menu_item_command(i) == CMD_OPEN_EXTERNALLY) { open_at = i; break; }
    ui_menu_invoke(open_at);
    expect(test_last_open() && strcmp(test_last_open(), media_current_path()) == 0,
           "\"Open in default program\" opened \"%s\" instead of \"%s\"",
           test_last_open() ? test_last_open() : "",
           media_current_path() ? media_current_path() : "");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.17 */

/* Every control the band displays sits inside the band, left to right, without
   overlapping its neighbour or spilling out of the client area. */
static void t7_17_controls_fit_the_band(void)
{
    bar_always();
    Frame* f = open_media("seed64.png", 800, 600);

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int band_top = ui_bar_band_top(ch);
    expect(band_top >= 0, "the bar is visible but has no band");

    static const char* ids[] = { "prev", "next", "fullscreen", "playpause", "seek",
                                 "zoomfit", "zoomin", "zoomout", "volume" };
    int prev_right = -1;
    int shown = 0;

    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        int x, y, w, h;
        if (!ui_bar_control_geometry(ids[i], &x, &y, &w, &h)) continue;

        ++shown;
        expect(x >= 0 && y >= band_top && x + w <= cw && y + h <= ch,
               "control \"%s\" occupies (%d,%d)-(%d,%d) outside the band at row %d",
               ids[i], x, y, x + w, y + h, band_top);
        expect(w > 0 && h > 0, "control \"%s\" has size %dx%d", ids[i], w, h);
        expect(x > prev_right, "control \"%s\" starts at %d, inside its neighbour ending at %d",
               ids[i], x, prev_right);
        prev_right = x + w;
    }

    expect(shown > 0, "not one control was laid out in the band");
    expect(shown == shown_bar_controls(),
           "%d controls are laid out but %d are flagged visible", shown, shown_bar_controls());

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.18 */

/* A window too narrow for the whole bar shrinks the buttons, and when even the
   smallest button will not fit, drops the controls at the end of the band. */
static void t7_18_narrow_window(void)
{
    bar_always();
    Frame* f = open_media("seed8.png", 200, 120);

    expect(ui_bar_control_shown("prev") == 1, "the narrow bar dropped Prev");
    expect(ui_bar_control_shown("next") == 1, "the narrow bar dropped Next");
    expect(ui_bar_control_shown("fullscreen") == 1, "the narrow bar dropped the fullscreen button");
    expect(ui_bar_control_shown("zoomout") == 0, "the narrow bar kept a zoom button that does not fit");
    expect(ui_bar_control_shown("zoomin")  == 0, "the narrow bar kept a zoom button that does not fit");
    expect(ui_bar_control_shown("zoomfit") == 0, "the narrow bar kept a zoom button that does not fit");

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int x, y, w, h;
    expect(ui_bar_control_geometry("prev", &x, &y, &w, &h) == 1, "Prev has no geometry");
    expect(x + w <= cw && y + h <= ch,
           "Prev occupies (%d,%d)-(%d,%d) inside a %dx%d client area", x, y, x + w, y + h, cw, ch);
    expect(ui_bar_control_geometry("next", &x, &y, &w, &h) == 1, "Next has no geometry");
    expect(x + w <= cw, "Next is drawn %d px past a %d px wide client area", x + w, cw);

    /* A wider window brings the dropped controls back. */
    window_set_size(600, 120);
    ui_invalidate();
    expect(ui_bar_control_shown("zoomfit") == 1, "the zoom control did not return when the bar grew wider");
    expect(ui_bar_control_shown("zoomout") == 1, "Zoom-out did not return with the wider band");

    /* The commands behind the dropped controls still work from the keyboard. */
    config_set("zoom-step", "1");
    window_set_size(200, 120);
    ui_invalidate();
    transform_reset();
    long long n, d;
    ui_send_key(VK_OEM_PLUS);
    ui_invalidate();
    transform_zoom_rational(&n, &d);
    expect(n == 2 && d == 1, "zoom-in still works without its button: %lld/%lld", n, d);

    ui_send_key(VK_F11);
    expect(window_is_fullscreen() == 1, "the fullscreen key still works without its button");
    ui_send_key(VK_ESCAPE);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.19 */

/* The seek and volume controls are real scrollbars: their thumb and range are
   set on the control itself, not only in the bar's own state. */
static void t7_19_seek_and_volume(void)
{
    bar_always();
    Frame* f = open_media("media100x50.ppm", 800, 300);

    ui_bar_media_animated(1);
    ui_bar_media_has_audio(1);
    ui_bar_set_seek_range(0, 100);
    ui_bar_set_seek(40);
    ui_bar_set_volume(75);
    ui_invalidate();

    HWND seek = ui_bar_control("seek");
    HWND vol  = ui_bar_control("volume");
    expect(seek != NULL && vol != NULL, "the seek/volume controls do not exist");

    expect((GetWindowLongPtrW(seek, GWL_STYLE) & WS_VISIBLE) != 0,
           "the seek bar is not shown for animated media");
    expect((GetWindowLongPtrW(vol, GWL_STYLE) & WS_VISIBLE) != 0,
           "the volume bar is not shown for media with audio");

    expect(ui_bar_seek_position() == 40, "the seek position is %d, expected 40",
           ui_bar_seek_position());
    expect((int)SendMessageW(seek, SBM_GETPOS, 0, 0) == 40,
           "the seek control reports a thumb at %d", (int)SendMessageW(seek, SBM_GETPOS, 0, 0));

    expect(ui_bar_volume() == 75, "the volume is %d, expected 75", ui_bar_volume());
    expect((int)SendMessageW(vol, SBM_GETPOS, 0, 0) == 75,
           "the volume control reports a thumb at %d", (int)SendMessageW(vol, SBM_GETPOS, 0, 0));

    /* Out-of-range values are clamped to the range. */
    ui_bar_set_seek(150);
    expect(ui_bar_seek_position() == 100, "a seek past the end landed at %d",
           ui_bar_seek_position());
    ui_bar_set_volume(-5);
    expect(ui_bar_volume() == 0, "a negative volume landed at %d", ui_bar_volume());

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.20 */

/* The play/pause button reads what the media is doing, and clicking it flips
   that state. */
static void t7_20_play_pause_button(void)
{
    bar_always();
    Frame* f = open_media("media100x50.ppm", 800, 300);
    ui_bar_media_animated(1);
    ui_invalidate();

    expect(ui_bar_playing() == config()->autoplay,
           "a freshly loaded animation is %d, autoplay says %d",
           ui_bar_playing(), config()->autoplay);

    char* label = control_text("playpause");
    expect(strcmp(label, config()->autoplay ? "Pause" : "Play") == 0,
           "the play/pause button reads \"%s\" while playing=%d", label, ui_bar_playing());
    free(label);

    ui_click_button("playpause");
    ui_invalidate();
    expect(ui_bar_playing() == 0, "clicking Pause did not pause");
    label = control_text("playpause");
    expect(strcmp(label, "Play") == 0, "after pausing the button reads \"%s\"", label);
    free(label);

    ui_click_button("playpause");
    ui_invalidate();
    expect(ui_bar_playing() == 1, "clicking Play did not resume");

    test_close_scene(f);
}

/* ------------------------------------------------------ registration */

void register_phase7_tests(void)
{
    test_register("T7.1",  "prev/next enable per neighbour and loop config", t7_1_prev_next_state);
    test_register("T7.2",  "the fullscreen button toggles fullscreen",       t7_2_fullscreen_button);
    test_register("T7.3",  "F11 and the button give the identical state",    t7_3_F11_equals_button);
    test_register("T7.4",  "a double-click toggles fullscreen",              t7_4_double_click);
    test_register("T7.5",  "ESC leaves fullscreen, never enters it",         t7_5_esc_exits_fullscreen);
    test_register("T7.6",  "zoom cycle Fit/Fill/100 via button and O",       t7_6_zoom_cycle);
    test_register("T7.7",  "WASD pans in the documented directions",         t7_7_WASD_pan);
    test_register("T7.8",  "control-bar visibility modes",                   t7_8_bar_visibility_modes);
    test_register("T7.9",  "wheel direction and multi-notch zoom",           t7_9_wheel_zoom_direction);
    test_register("T7.10", "dragging the pointer pans the media",            t7_10_drag_pan);
    test_register("T7.11", "menu entries mirror the keyboard bindings",      t7_11_menu_items);
    test_register("T7.12", "a changed key binding takes effect at once",     t7_12_bindings_config_live);
    test_register("T7.13", "zoom controls are absent for pure text",         t7_13_zoom_not_shown_for_text);
    test_register("T7.14", "controls the media cannot use are hidden",       t7_14_media_specific_controls);
    test_register("T7.15", "click plays/pauses, right-click opens the menu", t7_15_click_and_right_click);
    test_register("T7.16", "a menu item runs the same command as the key",   t7_16_menu_equals_key);
    test_register("T7.17", "controls are laid out inside the band",          t7_17_controls_fit_the_band);
    test_register("T7.18", "a narrow window drops what does not fit",        t7_18_narrow_window);
    test_register("T7.19", "seek and volume are real scrollbars",            t7_19_seek_and_volume);
    test_register("T7.20", "the play/pause button mirrors the playing state",t7_20_play_pause_button);
}
