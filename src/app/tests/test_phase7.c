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
char* p7_control_text(BarSlot slot)
{
    HWND h = ui_bar_control(slot);
    if (!h || !IsWindow(h)) return heap_strdup("");

    wchar_t buf[64];
    GetWindowTextW(h, buf, (int)sizeof(buf));
    char* utf8 = heap_dup_w(buf);
    return utf8 ? utf8 : heap_strdup("");
}

int p7_shown_bar_controls(void)
{
    int n = 0;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i)
        if (ui_bar_control_shown(i)) ++n;
    return n;
}

/* --------------------------------------------------------------- T7.1 */

/* Prev/Next follow the view-order: with looping on, every item has both
   neighbours; with looping off the first item has no previous one and the last
   has no next one. A disabled control cannot be clicked and dispatches nothing. */
static void t7_1_prev_next_state(void)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    vo_seed(order, 3, a);
    media_load_request(a);
    expect(media_wait_loaded(2000), "the first item never finished loading");
    ui_invalidate();
    input_pump();

    expect(ui_bar_control_shown(SLOT_PREV) && ui_bar_control_shown(SLOT_NEXT),
           "Prev and Next are missing from the bar");

    /* Looping (the default) makes both ends reachable. */
    expect(config()->loop_vieworder, "loop-vieworder is off by default");
    expect(ui_bar_control_enabled(SLOT_PREV),
           "Prev is disabled at the first item although looping is on");
    expect(ui_bar_control_enabled(SLOT_NEXT),
           "Next is disabled although a second item exists");

    config_set("loop-vieworder", "false");
    ui_invalidate();
    expect(!ui_bar_control_enabled(SLOT_PREV),
           "with looping off Prev is still enabled at the first item");

    int prev_before = input_command_exec_count(CMD_PREV);
    expect(!ui_click_button(ui_bar_control(SLOT_PREV)), "the disabled Prev accepted a click");
    expect(input_command_exec_count(CMD_PREV) == prev_before,
           "clicking a disabled Prev ran %d commands",
           input_command_exec_count(CMD_PREV) - prev_before);
    expect(vo_index() == 0, "the disabled Prev moved the view-order to %d", vo_index());

    expect(ui_click_button(ui_bar_control(SLOT_NEXT)), "Next could not be clicked");
    expect(vo_index() == 1, "Next moved the view-order to %d, expected 1", vo_index());
    expect(media_wait_loaded(2000), "navigation to the second item never finished");
    ui_invalidate();
    expect(media_current_path() && strcmp(media_current_path(), b) == 0,
           "the media on screen is \"%s\", expected \"%s\"",
           media_current_path() ? media_current_path() : "", b);

    /* Last item: the neighbour on the right is gone. */
    vo_set_index(2);
    ui_invalidate();
    expect(ui_bar_control_enabled(SLOT_PREV), "Prev is disabled in the middle of the list");
    expect(!ui_bar_control_enabled(SLOT_NEXT), "Next is enabled at the last item with looping off");

    /* The loop config is live: it changes the answer without a reload. */
    config_set("loop-vieworder", "true");
    ui_invalidate();
    expect(ui_bar_control_enabled(SLOT_NEXT), "loop-vieworder=true did not enable Next");
    expect(ui_click_button(ui_bar_control(SLOT_NEXT)), "the enabled Next could not be clicked");
    expect(vo_index() == 0, "looping from the last item landed on %d, expected 0", vo_index());

    /* A file with no siblings has no neighbour at all, loop or not. */
    config_set("loop-vieworder", "true");
    vo_seed(order, 1, a);
    ui_invalidate();
    expect(!ui_bar_control_enabled(SLOT_PREV) && !ui_bar_control_enabled(SLOT_NEXT),
           "a lone file shows a usable Prev/Next pair");

    free(a); free(b); free(c);
    test_close_scene(NULL);
}

/* ----------------------------------------------------------- T7.2 / T7.3 */

typedef struct View {
    bool fullscreen;
    bool bar_visible;
    int controls_shown;
    int client_w, client_h;
} View;

static View view_now(void)
{
    View v;
    ui_invalidate();
    v.fullscreen     = window_is_fullscreen();
    v.bar_visible    = ui_bar_is_visible();
    v.controls_shown = p7_shown_bar_controls();
    window_get_client_size(&v.client_w, &v.client_h);
    return v;
}

/* A fullscreen view: no caption, the client area is the monitor. */
static void expect_fullscreen(View v, const char* how)
{
    int mw = 0, mh = 0;
    window_monitor_size(&mw, &mh);
    expect(v.fullscreen, "%s did not enter fullscreen", how);
    expect(v.client_w == mw && v.client_h == mh,
           "%s fullscreen shows a %dx%d client area on a %dx%d monitor",
           how, v.client_w, v.client_h, mw, mh);
}

static void t7_2_fullscreen_button(void)
{
    window_set_size(640, 480);
    p7_bar_always();
    ui_invalidate();

    View before = view_now();
    expect(!before.fullscreen, "the scene starts in fullscreen");

    expect(ui_click_button(ui_bar_control(SLOT_FULLSCREEN)), "the fullscreen button could not be clicked");
    View via_button = view_now();
    expect_fullscreen(via_button, "the bar button");

    /* fullscreen-hides-bar is on by default: nothing of the bar survives. */
    expect(!via_button.bar_visible && via_button.controls_shown == 0,
           "fullscreen left the bar up (%d controls still shown)",
           via_button.controls_shown);
    expect(!ui_click_button(ui_bar_control(SLOT_FULLSCREEN)),
           "the hidden fullscreen button was still clickable inside fullscreen");

    /* With the config allowing the bar, the button itself is the way back out. */
    config_set("fullscreen-hides-bar", "false");
    window_set_fullscreen(false);
    input_pump();
    ui_invalidate();

    expect(ui_click_button(ui_bar_control(SLOT_FULLSCREEN)), "the button could not be clicked");
    View stays = view_now();
    expect_fullscreen(stays, "the button with fullscreen-hides-bar=false");
    expect(stays.bar_visible && stays.controls_shown > 0,
           "fullscreen-hides-bar=false still hid the bar");
    expect(ui_click_button(ui_bar_control(SLOT_FULLSCREEN)), "the button is gone inside fullscreen");

    View back = view_now();
    expect(!back.fullscreen, "the button did not leave fullscreen");
    expect(back.client_w == before.client_w && back.client_h == before.client_h,
           "leaving fullscreen through the button restored %dx%d, not %dx%d",
           back.client_w, back.client_h, before.client_w, before.client_h);

    test_close_scene(NULL);
}

/* F11 and the bar button produce the identical state change. */
static void t7_3_F11_equals_button(void)
{
    window_set_size(640, 480);
    p7_bar_always();
    config_set("fullscreen-hides-bar", "false");
    ui_invalidate();

    View via_key = view_now();
    ui_send_key(VK_F11);
    via_key = view_now();
    expect_fullscreen(via_key, "F11");
    ui_send_key(VK_F11);

    ui_click_button(ui_bar_control(SLOT_FULLSCREEN));
    View via_button = view_now();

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

    ui_send_key(VK_F11);
    test_close_scene(NULL);
}

/* A double-click does the same thing. */
static void t7_4_double_click(void)
{
    window_set_size(640, 480);
    p7_bar_always();
    ui_invalidate();

    View outside = view_now();
    ui_mouse_double_click(200, 200);
    View inside = view_now();
    expect_fullscreen(inside, "a double-click");

    expect(inside.fullscreen != outside.fullscreen,
           "the double-click left fullscreen as it was");

    /* Leaving uses the key, since the bar (and its button) is hidden inside. */
    ui_send_key(VK_ESCAPE);
    View back = view_now();
    expect(!back.fullscreen, "a double-click in, ESC out: still fullscreen");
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
    p7_bar_always();
    ui_invalidate();

    int before = input_command_exec_count(CMD_EXIT_FULLSCREEN);
    ui_send_key(VK_ESCAPE);
    expect(!window_is_fullscreen(), "ESC outside fullscreen entered it");
    expect(input_command_exec_count(CMD_EXIT_FULLSCREEN) == before + 1,
           "ESC did not dispatch the exit-fullscreen command");
    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw == 640 && ch == 480, "ESC shrank the client area to %dx%d", cw, ch);

    ui_send_key(VK_F11);
    expect(window_is_fullscreen(), "F11 did not enter fullscreen");
    ui_send_key(VK_ESCAPE);
    expect(!window_is_fullscreen(), "ESC inside fullscreen did not leave it");

    cw = 0; ch = 0;
    window_get_client_size(&cw, &ch);
    expect(cw == 640 && ch == 480,
           "ESC restored a %dx%d client area, not the 640x480 it had before", cw, ch);
    expect(ui_bar_is_visible(), "the bar stayed hidden after leaving fullscreen");

    test_close_scene(NULL);
}

/* -------------------------------------------------------------- T7.6 */

static void t7_6_zoom_cycle(void)
{
    p7_bar_always();
    Frame* f = test_scene("media100x50.ppm", 600, 400);
    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int area_h = ui_bar_band_top(ch);

    expect(transform_mode() == ZOOM_HUNDRED,
           "the harness pins the zoom to 100%%, the model says %d", transform_mode());
    expect(ui_bar_control_shown(SLOT_ZOOMFIT), "the zoom control is missing from the bar");

    char* label = p7_control_text(SLOT_ZOOMFIT);
    expect(strcmp(label, "100%") == 0, "the zoom button reads \"%s\" at 100%% zoom", label);
    free(label);

    ui_click_button(ui_bar_control(SLOT_ZOOMFIT));
    expect(transform_mode() == ZOOM_FIT, "the zoom button cycled to %d, expected Fit", transform_mode());
    int x0, y0, x1, y1;
    media_display_rect(&x0, &y0, &x1, &y1);
    expect(x1 - x0 == cw && y1 - y0 < area_h,
           "Fit of a 100x50 media in a %dx%d area gives %dx%d",
           cw, area_h, x1 - x0, y1 - y0);

    label = p7_control_text(SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "the zoom button reads \"%s\" in Fit mode", label);
    free(label);

    ui_click_button(ui_bar_control(SLOT_ZOOMFIT));
    expect(transform_mode() == ZOOM_FILL, "the second press gives %d, expected Fill", transform_mode());
    label = p7_control_text(SLOT_ZOOMFIT);
    expect(strcmp(label, "Fill") == 0, "the zoom button reads \"%s\" in Fill mode", label);
    free(label);

    ui_click_button(ui_bar_control(SLOT_ZOOMFIT));
    expect(transform_mode() == ZOOM_HUNDRED, "the third press returns to 100%%, got %d", transform_mode());
    label = p7_control_text(SLOT_ZOOMFIT);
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
    ui_click_button(ui_bar_control(SLOT_ZOOMIN));
    transform_zoom_rational(&n, &d);
    expect(n == 3 && d == 2, "the + button gives %lld/%lld, expected 3/2", n, d);
    ui_click_button(ui_bar_control(SLOT_ZOOMOUT));
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the - button returns to %lld/%lld, expected 1/1", n, d);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.7 */

static void t7_7_WASD_pan(void)
{
    config_set("control-bar-visibility", "never");   /* the bar would shrink the media area */
    Frame* f = test_scene("media100x50.ppm", 200, 200);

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
    Frame* f = test_scene("seed8.png", 400, 300);
    int band = ui_bar_band_top(f->h);

    /* Default "video+animation": a still image gets no bar at all. */
    expect(config()->bar_visibility == BAR_VIDEO_ANIMATION,
           "the documented default visibility is %d", config()->bar_visibility);
    expect(!ui_bar_is_visible(), "a still image gets a control bar by default");
    expect(band < 0, "the hidden bar still paints a band at row %d", band);
    expect(p7_shown_bar_controls() == 0, "a hidden bar still has %d controls shown",
           p7_shown_bar_controls());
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
    expect(p7_shown_bar_controls() >= 3, "'always' shows only %d controls", p7_shown_bar_controls());
    frame_free(g);

    /* "never": no bar for any media type. */
    config_set("control-bar-visibility", "never");
    ui_invalidate();
    expect(!ui_bar_is_visible(), "'never' shows the bar for animated media");
    expect(p7_shown_bar_controls() == 0, "'never' leaves %d controls on the band",
           p7_shown_bar_controls());

    /* And back to the media rule: animated media gets the bar, still media does not. */
    config_set("control-bar-visibility", "video+animation");
    Frame* animated = test_scene("anim4.gif", 400, 300);
    frame_free(animated);
    expect(ui_bar_is_visible(), "animated media gets no bar under 'video+animation'");

    Frame* still = test_scene("seed8.png", 400, 300);
    frame_free(still);
    expect(!ui_bar_is_visible(), "a still media gets a bar under 'video+animation'");

    /* Fullscreen turns the master switch off, whatever the config says. */
    config_set("control-bar-visibility", "always");
    ui_invalidate();
    ui_send_key(VK_F11);
    expect(window_is_fullscreen(), "F11 did not enter fullscreen");
    expect(!ui_bar_is_visible(), "fullscreen with fullscreen-hides-bar=true shows the bar");
    ui_send_key(VK_ESCAPE);
    expect(ui_bar_is_visible(), "the bar is still gone after leaving fullscreen");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.9 */

static void t7_9_wheel_zoom_direction(void)
{
    config_set("control-bar-visibility", "never");
    config_set("zoom-step", "0.5");
    Frame* f = test_scene("media100x50.ppm", 400, 400);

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
    Frame* f = test_scene("media100x50.ppm", 200, 200);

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

/* Position of the entry running `cmd`, or -1 when the menu has no such entry. */
int p7_menu_index_of(Command cmd)
{
    int items = ui_menu_item_count();
    for (int i = 0; i < items; ++i)
        if (ui_menu_item_command(i) == cmd) return i;
    return -1;
}

/* Every keyboard binding has a menu entry. Actions with no key are offered when
   the media can use them: volume only with an audio track, play/pause only for
   animated media; Settings and "Open in default program" are always there. */
static void t7_11_menu_items(void)
{
    const Config* c = config();

    int bound = 0;
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd)
        if (c->bindings[cmd]) ++bound;

    /* Keyless actions with no media support requirement. */
    Frame* still = test_scene("seed8.png", 400, 300);
    frame_free(still);
    ui_bar_media_has_audio(false);
    int items = ui_menu_item_count();
    expect(items == bound + 2,
           "the menu has %d entries for %d bound commands plus Settings and "
           "\"Open in default program\"", items, bound);

    expect(p7_menu_index_of(CMD_SETTINGS) >= 0, "the menu offers no Settings entry");
    expect(p7_menu_index_of(CMD_PLAY_PAUSE) < 0, "a still image has a Play/pause entry");
    expect(p7_menu_index_of(CMD_PREV_FRAME) < 0, "a still image has a Previous frame entry");
    expect(p7_menu_index_of(CMD_NEXT_FRAME) < 0, "a still image has a Next frame entry");
    expect(p7_menu_index_of(CMD_VOLUME_UP)   < 0, "media without audio has a volume entry");
    expect(p7_menu_index_of(CMD_VOLUME_DOWN) < 0, "media without audio has a volume entry");
    expect(p7_menu_index_of(CMD_VOLUME_MUTE) < 0, "media without audio has a mute entry");
    expect(p7_menu_index_of(CMD_RENAME_CONFIRM) < 0,
           "the rename popup's buttons are on the context menu");
    expect(p7_menu_index_of(CMD_RENAME_CANCEL)  < 0,
           "the rename popup's buttons are on the context menu");

    /* Animated media with an audio track: play/pause, the frame steps and the
       three volume entries. */
    Frame* animated = test_scene("anim4.gif", 400, 300);
    frame_free(animated);
    ui_bar_media_has_audio(true);
    items = ui_menu_item_count();
    expect(items == bound + 2 + 1 + 2 + 3,
           "with animation and audio the menu has %d entries, expected %d",
           items, bound + 2 + 1 + 2 + 3);

    expect(p7_menu_index_of(CMD_PLAY_PAUSE)    >= 0, "animated media has no Play/pause entry");
    expect(p7_menu_index_of(CMD_PREV_FRAME)    >= 0, "animated media has no Previous frame entry");
    expect(p7_menu_index_of(CMD_NEXT_FRAME)    >= 0, "animated media has no Next frame entry");
    expect(p7_menu_index_of(CMD_VOLUME_UP)     >= 0, "media with audio has no Volume up entry");
    expect(p7_menu_index_of(CMD_VOLUME_DOWN)   >= 0, "media with audio has no Volume down entry");
    expect(p7_menu_index_of(CMD_VOLUME_MUTE)   >= 0, "media with audio has no mute entry");

    /* Each bound command is reachable through the menu. */
    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd) {
        if (!c->bindings[cmd]) continue;
        expect(p7_menu_index_of(cmd) >= 0,
               "the menu has no entry for command %d (bound to key code %d)",
               cmd, c->bindings[cmd]);
    }

    int open_at = p7_menu_index_of(CMD_OPEN_EXTERNALLY);
    expect(open_at >= 0, "the menu offers no \"Open in default program\" entry");
    expect(strcmp(ui_menu_item_text(open_at), "Open in default program") == 0,
           "that entry reads \"%s\"", ui_menu_item_text(open_at));

    /* Every entry has text, maps to a real command, and appears exactly once. */
    for (int i = 0; i < items; ++i) {
        expect(ui_menu_item_text(i)[0] != 0, "menu item %d has no text", i);
        Command cmd = ui_menu_item_command(i);
        expect(cmd != CMD_NONE, "menu item %d carries no command", i);
        expect(p7_menu_index_of(cmd) == i, "command %d is on the menu twice", cmd);
    }

    ui_bar_media_has_audio(false);
    media_clear();
    test_close_scene(NULL);
}

/* -------------------------------------------------------------- T7.12 */

static void t7_12_bindings_config_live(void)
{
    config_set("control-bar-visibility", "never");
    Frame* f = test_scene("seed8.png", 300, 300);

    expect(config_set("key-zoom-in", "none"), "unbind key-zoom-in was rejected");
    ui_invalidate();

    int zoom_before = input_command_exec_count(CMD_ZOOM_IN);
    ui_send_key(VK_OEM_PLUS);
    expect(input_command_exec_count(CMD_ZOOM_IN) == zoom_before,
           "the unbound + key still zooms (%d commands)",
           input_command_exec_count(CMD_ZOOM_IN) - zoom_before);
    long long n, d;
    transform_zoom_rational(&n, &d);
    expect(n == 1 && d == 1, "the unbound key changed the zoom to %lld/%lld", n, d);

    expect(config_set("key-zoom-in", "j"), "binding key-zoom-in to 'j' was rejected");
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
    p7_bar_always();
    Frame* f = test_scene("notes.txt", 400, 300);

    expect(media_kind() == KIND_TEXT, "notes.txt is detected as kind %d, expected text",
           (int)media_kind());
    expect(ui_bar_control_shown(SLOT_FULLSCREEN), "the bar lost its fullscreen button");
    expect(ui_bar_control_shown(SLOT_PREV), "the bar lost Prev");
    expect(!ui_bar_control_shown(SLOT_ZOOMFIT), "a text file shows a zoom control");
    expect(!ui_bar_control_shown(SLOT_ZOOMIN), "a text file shows a zoom-in control");
    expect(!ui_bar_control_shown(SLOT_ZOOMOUT), "a text file shows a zoom-out control");

    /* An image in the same window has them back. */
    char* path = fixture_path("seed8.png");
    media_load(path);
    free(path);
    ui_invalidate();
    expect(ui_bar_control_shown(SLOT_ZOOMFIT), "an image has no zoom control on the bar");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.14 */

/* Controls the current media cannot use are not on the bar. */
static void t7_14_media_specific_controls(void)
{
    p7_bar_always();
    Frame* f = test_scene("seed8.png", 800, 300);

    expect(!ui_bar_control_shown(SLOT_PLAYPAUSE), "a still image shows a play/pause button");
    expect(!ui_bar_control_shown(SLOT_SEEK), "a still image shows a seek bar");
    expect(!ui_bar_control_shown(SLOT_VOLUME), "media without audio shows a volume control");

    /* Animated media: play/pause and seek appear. */
    char* anim = fixture_path("anim4.gif");
    expect(media_load(anim), "anim4.gif could not be loaded: %s", media_error_text());
    free(anim);
    ui_invalidate();
    expect(ui_bar_control_shown(SLOT_PLAYPAUSE), "animated media has no play/pause button");
    expect(ui_bar_control_shown(SLOT_SEEK), "animated media has no seek bar");
    expect(!ui_bar_control_shown(SLOT_VOLUME), "animation without audio shows a volume control");

    ui_bar_media_has_audio(true);
    ui_invalidate();
    expect(ui_bar_control_shown(SLOT_VOLUME), "media with audio has no volume control");

    /* A still image takes the animation controls away again. */
    char* still = fixture_path("seed8.png");
    expect(media_load(still), "seed8.png could not be loaded: %s", media_error_text());
    free(still);
    ui_bar_media_has_audio(false);
    ui_invalidate();
    expect(!ui_bar_control_shown(SLOT_SEEK), "the seek bar stayed after the media stopped being animated");
    expect(!ui_bar_control_shown(SLOT_VOLUME), "the volume control stayed after the audio went away");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.27 */

/* The keyless menu actions do something: Volume up/down step the thumb, mute
   silences it, and each entry is dispatched as its own command. */
static void t7_27_menu_volume_actions(void)
{
    p7_bar_always();
    Frame* f = test_scene("seed8.png", 800, 300);

    ui_bar_media_has_audio(true);
    ui_invalidate();

    int up   = p7_menu_index_of(CMD_VOLUME_UP);
    int down = p7_menu_index_of(CMD_VOLUME_DOWN);
    int mute = p7_menu_index_of(CMD_VOLUME_MUTE);
    expect(up >= 0 && down >= 0 && mute >= 0, "the menu is missing a volume entry");

    int before = input_command_exec_count(CMD_VOLUME_UP);
    ui_bar_set_volume(40);

    ui_menu_invoke(up);                     /* 40 -> 50 */
    expect(ui_bar_volume() == 50, "Volume up from 40 gave %d", ui_bar_volume());
    expect(input_command_exec_count(CMD_VOLUME_UP) == before + 1,
           "the Volume up entry did not dispatch its command");

    ui_menu_invoke(down);                   /* 50 -> 40 */
    ui_menu_invoke(down);                   /* 40 -> 30 */
    expect(ui_bar_volume() == 30, "two Volume down steps from 50 gave %d",
           ui_bar_volume());

    /* Steps stop at the top of the range instead of overshooting it. */
    for (int i = 0; i < 12; ++i) ui_menu_invoke(up);
    expect(ui_bar_volume() == 100, "Volume up ended at %d, not 100", ui_bar_volume());

    ui_menu_invoke(mute);
    expect(ui_bar_volume() == 0, "mute left the volume at %d", ui_bar_volume());
    ui_menu_invoke(mute);
    expect(ui_bar_volume() == 100, "unmute gave %d", ui_bar_volume());

    /* The track bar's own thumb follows the bar's model. */
    HWND vol = ui_bar_control(SLOT_VOLUME);
    expect(vol != NULL, "the volume control is gone");
    expect((int)SendMessageW(vol, TBM_GETPOS, 0, 0) == 100,
           "the volume control reports a thumb at %d",
           (int)SendMessageW(vol, TBM_GETPOS, 0, 0));

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.45 */

/* An entry the current state cannot carry stays on the menu greyed: no
   view-order neighbour, no fullscreen to leave, no zoomable media. Invoking a
   greyed entry dispatches nothing. */
static void t7_45_unusable_menu_entries_are_greyed(void)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    char* c = fixture_path("seed64.png");
    const char* order[3] = { a, b, c };

    Frame* f = test_scene("seed8.png", 600, 400);
    vo_seed(order, 3, a);
    config_set("loop-vieworder", "false");
    ui_invalidate();

    int prev_at  = p7_menu_index_of(CMD_PREV);
    int next_at  = p7_menu_index_of(CMD_NEXT);
    int toggle_at = p7_menu_index_of(CMD_TOGGLE_FULLSCREEN);
    int exit_at  = p7_menu_index_of(CMD_EXIT_FULLSCREEN);
    expect(prev_at >= 0 && next_at >= 0 && toggle_at >= 0 && exit_at >= 0,
           "the menu is missing a navigation entry");

    /* Outside fullscreen: "Exit fullscreen" is there, but cannot be used. */
    expect(!window_is_fullscreen(), "the scene starts in fullscreen");
    expect(!ui_menu_item_enabled(exit_at),
           "Exit fullscreen is enabled although the window is not fullscreen");
    int exit_before = input_command_exec_count(CMD_EXIT_FULLSCREEN);
    expect(!ui_menu_invoke(exit_at), "the greyed Exit fullscreen entry was invoked");
    expect(input_command_exec_count(CMD_EXIT_FULLSCREEN) == exit_before,
           "the greyed entry ran %d commands",
           input_command_exec_count(CMD_EXIT_FULLSCREEN) - exit_before);
    expect(!window_is_fullscreen(), "the greyed entry changed the fullscreen state");

    /* The toggle is always usable: it flips the state either way. */
    expect(ui_menu_item_enabled(toggle_at), "the Fullscreen entry is greyed");
    expect(ui_menu_invoke(toggle_at), "the Fullscreen entry could not be invoked");
    expect(window_is_fullscreen(), "the Fullscreen entry did not enter fullscreen");

    /* Inside fullscreen the entry is usable and leaves it. */
    expect(ui_menu_item_enabled(exit_at), "Exit fullscreen is greyed inside fullscreen");
    expect(ui_menu_invoke(exit_at), "the Exit fullscreen entry could not be invoked");
    expect(input_command_exec_count(CMD_EXIT_FULLSCREEN) == exit_before + 1,
           "the Exit fullscreen entry ran %d commands",
           input_command_exec_count(CMD_EXIT_FULLSCREEN) - exit_before);
    expect(!window_is_fullscreen(), "Exit fullscreen stayed fullscreen");
    expect(!ui_menu_item_enabled(exit_at), "Exit fullscreen is enabled after leaving fullscreen");

    /* Neighbours: the first item with looping off has no previous one. */
    vo_set_index(0);
    ui_invalidate();
    expect(!ui_menu_item_enabled(prev_at), "Prev is enabled at the first item with looping off");
    expect(!ui_menu_invoke(prev_at), "the greyed Prev entry was invoked");
    expect(vo_index() == 0, "the greyed Prev moved the view-order to %d", vo_index());

    expect(ui_menu_item_enabled(next_at), "Next is greyed although a second item exists");
    expect(ui_menu_invoke(next_at), "the Next entry could not be invoked");
    expect(vo_index() == 1, "Next moved the view-order to %d, expected 1", vo_index());
    expect(media_wait_loaded(2000), "navigation to the second item never finished");

    /* Turning looping on makes Prev usable again without a reload. */
    config_set("loop-vieworder", "true");
    ui_invalidate();
    expect(ui_menu_item_enabled(prev_at), "loop-vieworder=true did not enable Prev");
    expect(ui_menu_invoke(prev_at), "the enabled Prev entry could not be invoked");
    expect(vo_index() == 0, "looping from the second item landed on %d", vo_index());

    /* Pure text has no zoom: the zoom entries stay, greyed. */
    char* txt = fixture_path("notes.txt");
    media_load(txt);
    free(txt);
    ui_invalidate();

    long long zn = 0, zd = 0;
    transform_zoom_rational(&zn, &zd);
    static const Command zoom_cmds[] = { CMD_ZOOM_CYCLE, CMD_ZOOM_IN, CMD_ZOOM_OUT };
    for (size_t i = 0; i < sizeof(zoom_cmds) / sizeof(zoom_cmds[0]); ++i) {
        int at = p7_menu_index_of(zoom_cmds[i]);
        expect(at >= 0, "the menu has no entry for command %d", (int)zoom_cmds[i]);
        expect(!ui_menu_item_enabled(at),
              "the zoom entry \"%s\" is enabled for a text file",
              ui_menu_item_text(at));
        expect(!ui_menu_invoke(at), "the greyed zoom entry was invoked");
    }
    long long zn_after = 0, zd_after = 0;
    transform_zoom_rational(&zn_after, &zd_after);
    expect(zn_after == zn && zd_after == zd,
           "the greyed zoom entries changed the zoom to %lld/%lld", zn_after, zd_after);

    free(a); free(b); free(c);
    window_set_fullscreen(false);
    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.47 */

/* Pan and zoom need media that actually shows something: with nothing loaded, or
   with a file whose decode failed and whose error text stands in place of the
   media, those entries are greyed and the band's zoom buttons are disabled.
   "Open in default program", "Show in Explorer" and "Rename file" need only the
   file, so they are greyed only when there is no file at all. */
static void t7_47_menu_entries_need_viewable_media(void)
{
    p7_bar_always();

    char* a = fixture_path("seed8.png");
    const char* order[1] = { a };

    Frame* f = test_scene("seed8.png", 600, 400);
    vo_seed(order, 1, a);
    ui_invalidate();

    static const Command cmds[] = { CMD_PAN_LEFT, CMD_PAN_RIGHT, CMD_PAN_UP,
                                    CMD_PAN_DOWN, CMD_ZOOM_CYCLE, CMD_ZOOM_IN,
                                    CMD_ZOOM_OUT, CMD_OPEN_EXTERNALLY,
                                    CMD_SHOW_IN_EXPLORER, CMD_RENAME };
    const size_t n = sizeof(cmds) / sizeof(cmds[0]);

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(cmds[i]);
        expect(at >= 0, "the menu has no entry for command %d", (int)cmds[i]);
        expect(ui_menu_item_enabled(at),
               "the entry \"%s\" is greyed although media is on screen",
               ui_menu_item_text(at));
        expect(ui_menu_invoke(at), "the entry \"%s\" could not be invoked",
               ui_menu_item_text(at));
    }
    expect(ui_bar_control_enabled(SLOT_ZOOMFIT), "the zoom button is disabled with media loaded");

    media_clear();
    ui_invalidate();

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(cmds[i]);
        expect(at >= 0, "the menu lost the entry for command %d", (int)cmds[i]);
        expect(!ui_menu_item_enabled(at),
               "the entry \"%s\" is enabled with no media loaded", ui_menu_item_text(at));

        int ran = input_command_exec_count(cmds[i]);
        expect(!ui_menu_invoke(at), "the greyed entry \"%s\" was invoked", ui_menu_item_text(at));
        expect(input_command_exec_count(cmds[i]) == ran,
               "the greyed entry \"%s\" ran %d commands", ui_menu_item_text(at),
               input_command_exec_count(cmds[i]) - ran);
    }

    expect(ui_bar_control_shown(SLOT_ZOOMFIT), "the zoom button vanished with no media loaded");
    expect(!ui_bar_control_enabled(SLOT_ZOOMFIT), "the zoom button is enabled with no media loaded");
    expect(ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMIN)) == CMD_NONE,
           "the disabled zoom-in control carries command %d",
           ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMIN)));

    media_load(a);
    expect(media_wait_loaded(2000), "the reload never finished");
    ui_invalidate();

    for (size_t i = 0; i < n; ++i) {
        int at = p7_menu_index_of(cmds[i]);
        expect(ui_menu_item_enabled(at), "the entry \"%s\" stayed greyed after the reload",
               ui_menu_item_text(at));
    }
    expect(ui_bar_control_enabled(SLOT_ZOOMFIT), "the zoom button stayed disabled after the reload");

    /* A file whose decode failed: its error text stands in place of the media. */
    char* bad = fixture_path("truncated.png");
    media_load(bad);
    ui_invalidate();
    expect(media_error_text()[0], "the broken file did not produce an error view");

    for (size_t i = 0; i < n; ++i) {
        Command cmd = cmds[i];
        int at = p7_menu_index_of(cmd);
        bool usable = (cmd == CMD_OPEN_EXTERNALLY ||
                       cmd == CMD_SHOW_IN_EXPLORER ||
                       cmd == CMD_RENAME);

        expect(ui_menu_item_enabled(at) == usable,
               "the entry \"%s\" is %s for a file displayed as an error",
               ui_menu_item_text(at), usable ? "greyed" : "enabled");

        int ran = input_command_exec_count(cmd);
        bool invoked = ui_menu_invoke(at);
        expect(invoked == usable, "invoking the entry \"%s\" returned %d",
               ui_menu_item_text(at), invoked ? 1 : 0);
        expect(input_command_exec_count(cmd) - ran == (usable ? 1 : 0),
               "the entry \"%s\" ran %d commands", ui_menu_item_text(at),
               input_command_exec_count(cmd) - ran);
    }

    expect(!ui_bar_control_enabled(SLOT_ZOOMFIT), "the zoom button is live for a failed load");
    expect(media_open_button() && IsWindowEnabled(media_open_button()),
           "the error view's Open Externally control is unusable");

    free(bad);
    free(a);
    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.49 */

static void t7_49_zoom_button_reads_auto_fit(void)
{
    p7_bar_always();
    config_set("default-zoom", "auto-fit");
    Frame* f = test_scene("media100x50.ppm", 400, 400);
    ui_invalidate();

    expect(transform_mode() == ZOOM_AUTO_FIT, "default-zoom=auto-fit left the mode at %d",
           (int)transform_mode());

    char* label = p7_control_text(SLOT_ZOOMFIT);
    expect(strcmp(label, "Auto-fit") == 0, "the zoom button reads \"%s\" in auto-fit mode", label);
    free(label);

    /* Auto-fit is not part of the cycle: the first press lands on Fit and the
       cycle never returns to auto-fit. */
    for (int i = 0; i < 4; ++i) {
        ui_click_button(ui_bar_control(SLOT_ZOOMFIT));
        expect(transform_mode() != ZOOM_AUTO_FIT,
             "the zoom cycle stepped back into auto-fit after %d press(es)", i + 1);
    }
    expect(transform_mode() == ZOOM_FIT, "four presses end the cycle at %d, expected Fit",
           transform_mode());

    label = p7_control_text(SLOT_ZOOMFIT);
    expect(strcmp(label, "Fit") == 0, "after the cycle the zoom button reads \"%s\"", label);
    free(label);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.51 */

/* The frame entries are on the menu only for animated media, are clickable
   there, carry their own glyphs and dispatch their own commands. */
static void t7_51_menu_frame_entries(void)
{
    p7_bar_always();
    Frame* f = test_scene("media100x50.ppm", 600, 400);
    ui_invalidate();
    expect(p7_menu_index_of(CMD_PREV_FRAME) < 0, "a still image has a Previous frame entry");
    expect(p7_menu_index_of(CMD_NEXT_FRAME) < 0, "a still image has a Next frame entry");

    Frame* g = test_scene("anim4.gif", 600, 400);
    frame_free(g);
    ui_invalidate();
    int prev_at = p7_menu_index_of(CMD_PREV_FRAME);
    int next_at = p7_menu_index_of(CMD_NEXT_FRAME);
    expect(prev_at >= 0 && next_at >= 0, "animated media has no frame entry");

    expect(strcmp(ui_menu_item_text(prev_at), "Previous frame") == 0,
           "the frame entry reads \"%s\"", ui_menu_item_text(prev_at));
    expect(strcmp(ui_menu_item_text(next_at), "Next frame") == 0,
           "the frame entry reads \"%s\"", ui_menu_item_text(next_at));

    unsigned char mask[64 * 64];
    expect(icon_mask(CMD_PREV_FRAME, 32, mask), "the Previous frame entry has no glyph");
    expect(icon_mask(CMD_NEXT_FRAME, 32, mask), "the Next frame entry has no glyph");

    expect(ui_menu_item_enabled(prev_at) && ui_menu_item_enabled(next_at),
           "a frame entry is greyed for animated media");

    int prev_before = input_command_exec_count(CMD_PREV_FRAME);
    int next_before = input_command_exec_count(CMD_NEXT_FRAME);
    expect(ui_menu_invoke(prev_at), "the Previous frame entry could not be invoked");
    expect(ui_menu_invoke(next_at), "the Next frame entry could not be invoked");
    expect(input_command_exec_count(CMD_PREV_FRAME) == prev_before + 1,
           "the Previous frame entry ran %d commands",
           input_command_exec_count(CMD_PREV_FRAME) - prev_before);
    expect(input_command_exec_count(CMD_NEXT_FRAME) == next_before + 1,
           "the Next frame entry ran %d commands",
           input_command_exec_count(CMD_NEXT_FRAME) - next_before);

    media_clear();
    test_close_scene(f);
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
    { "T7.11", "menu entries mirror the keyboard bindings and the media's actions", t7_11_menu_items },
    { "T7.12", "a changed key binding takes effect at once", t7_12_bindings_config_live },
    { "T7.13", "zoom controls are absent for pure text", t7_13_zoom_not_shown_for_text },
    { "T7.14", "controls the media cannot use are hidden", t7_14_media_specific_controls },
    { "T7.27", "the menu's volume entries step and mute the volume", t7_27_menu_volume_actions },
    { "T7.45", "menu entries the current state cannot use are greyed", t7_45_unusable_menu_entries_are_greyed },
    { "T7.47", "pan/zoom need viewable media, Explorer/open-external/rename a file", t7_47_menu_entries_need_viewable_media },
    { "T7.49", "the zoom button names auto-fit and the cycle steps out of it", t7_49_zoom_button_reads_auto_fit },
    { "T7.51", "the frame entries exist for animated media and dispatch their commands", t7_51_menu_frame_entries },
    { NULL, NULL, NULL },   /* end of table */
};
