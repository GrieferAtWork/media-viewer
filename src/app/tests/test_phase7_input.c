#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7.h"

#include <commctrl.h>

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../anim.h"
#include "../loaderthread.h"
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
#include <math.h>

/* --------------------------------------------------------------------------
   Phase 7, the input half: what a click, a double-click and a stray release do,
   the media-specific controls, the seek/volume bars and the play state. The bar
   layout and its buttons are in test_phase7.c, the pad gestures in
   test_phase7_touchpad.c.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.15 */

/* A single click on the media plays or pauses it - and is a no-op for a still
   image. A right click opens the menu. */
static void t7_15_click_and_right_click_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 300);

    expect(!ui_bar_playable(window_bar(win)), "a still image is treated as playable");
    int play_before = test_input_command_exec_count(CMD_PLAY_PAUSE);
    int clicks_before = test_input_click_count();
    int drags_before = test_input_drag_count();
    bool playing_before = ui_bar_playing(window_bar(win));

    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(test_input_click_count() == clicks_before + 1, "the click was not counted");
    expect(test_input_drag_count() == drags_before, "a click without movement counted as a drag");
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_before + 1,
           "a single click did not dispatch play/pause");
    expect(ui_bar_playing(window_bar(win)) == playing_before,
           "clicking a still image changed its playing state from %s to %s",
           playing_before ? "playing" : "paused", ui_bar_playing(window_bar(win)) ? "playing" : "paused");

    /* Animated media: the same click pauses and then resumes. */
    Frame* g = test_scene(win, "anim4.gif", 800, 300);
    test_frame_free(g);
    ui_invalidate(window_render(win));
    expect(ui_bar_playable(window_bar(win)), "animated media is not playable");
    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(!ui_bar_playing(window_bar(win)), "clicking a playing animation did not pause it");
    test_ui_mouse_click(win, 400, 100);
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)), "the second click did not resume playback");

    int menus_before = test_ui_menu_show_count(window_menu(win));
    test_ui_mouse_right_click(win, 400, 100);
    expect(test_ui_menu_show_count(window_menu(win)) == menus_before + 1, "the right click did not open the menu");

    test_close_scene(win, f);
}

static void t7_15_click_and_right_click(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_15_click_and_right_click_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.16 */

/* A menu item performs the same command as the key bound to it. */
static void t7_16_menu_equals_key_body(Window* win)
{
    config_set("control-bar-visibility", "never");
    Frame* f = test_scene(win, "seed16.png", 300, 300);

    int items = test_ui_menu_item_count(window_menu(win));
    int zoom_out_at = -1;
    for (int i = 0; i < items; ++i)
        if (test_ui_menu_item_command(window_menu(win), i) == CMD_ZOOM_OUT) { zoom_out_at = i; break; }
    expect(zoom_out_at >= 0, "the menu has no \"Zoom out\" entry");

    long long n, d;
    transform_reset(media_view(render_media(window_render(win))));
    test_ui_send_key(win, VK_OEM_MINUS);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    long long key_n = n, key_d = d;

    /* Same starting zoom, other route: the menu instead of the key. */
    transform_reset(media_view(render_media(window_render(win))));
    ui_invalidate(window_render(win));
    test_ui_menu_invoke(window_menu(win), zoom_out_at);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == key_n && d == key_d,
           "the menu zooms to %lld/%lld where the key zoomed to %lld/%lld",
           n, d, key_n, key_d);

    /* "Open in default program" reaches the stubbed open path with the current file. */
    int open_at = -1;
    for (int i = 0; i < items; ++i)
        if (test_ui_menu_item_command(window_menu(win), i) == CMD_OPEN_EXTERNALLY) { open_at = i; break; }
    test_ui_menu_invoke(window_menu(win), open_at);
    expect(test_last_open() && strcmp(test_last_open(), media_current_path(render_media(window_render(win)))) == 0,
           "\"Open in default program\" opened \"%s\" instead of \"%s\"",
           test_last_open() ? test_last_open() : "",
           media_current_path(render_media(window_render(win))) ? media_current_path(render_media(window_render(win))) : "");

    test_close_scene(win, f);
}

static void t7_16_menu_equals_key(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_16_menu_equals_key_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.17 */

/* Every control the band displays sits inside the band, left to right, without
   overlapping its neighbour or spilling out of the client area. */
static void t7_17_controls_fit_the_band_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "seed64.png", 800, 600);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = ui_bar_band_top(window_bar(win), ch);
    expect(band_top >= 0, "the bar is visible but has no band");

    int prev_right = -1;
    int shown = 0;

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        int x, y, w, h;
        if (!test_ui_bar_control_geometry(window_bar(win), i, &x, &y, &w, &h)) continue;

        ++shown;
        expect(x >= 0 && y >= band_top && x + w <= cw && y + h <= ch,
               "band control %d occupies (%d,%d)-(%d,%d) outside the band at row %d",
               i, x, y, x + w, y + h, band_top);
        expect(w > 0 && h > 0, "band control %d has size %dx%d", i, w, h);
        expect(x > prev_right, "band control %d starts at %d, inside its neighbour ending at %d",
               i, x, prev_right);
        prev_right = x + w;
    }

    expect(shown > 0, "not one control was laid out in the band");
    expect(shown == p7_shown_bar_controls(win),
           "%d controls are laid out but %d are flagged visible", shown, p7_shown_bar_controls(win));

    test_close_scene(win, f);
}

static void t7_17_controls_fit_the_band(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_17_controls_fit_the_band_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.18 */

/* A window too narrow for the whole bar shrinks the buttons, and when even the
   smallest button will not fit, drops the controls at the end of the band. */
static void t7_18_narrow_window_body(Window* win)
{
    p7_bar_always();
    /* Logical sizes: the band and its controls scale with the DPI together, so
       which controls fit is the same on every display. 130 logical px leave
       room for three buttons at the minimum width and nothing more. */
    Frame* f = test_scene_logical(win, "seed8.png", 130, 120);

    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV), "the narrow bar dropped Prev");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_NEXT), "the narrow bar dropped Next");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_FULLSCREEN), "the narrow bar dropped the fullscreen button");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMIN), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the narrow bar kept a zoom button that does not fit");

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int x, y, w, h;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, &x, &y, &w, &h), "Prev has no geometry");
    expect(x + w <= cw && y + h <= ch,
           "Prev occupies (%d,%d)-(%d,%d) inside a %dx%d client area", x, y, x + w, y + h, cw, ch);
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_NEXT, &x, &y, &w, &h), "Next has no geometry");
    expect(x + w <= cw, "Next is drawn %d px past a %d px wide client area", x + w, cw);

    /* A wider window brings the dropped controls back. */
    test_window_set_size_logical(win, 600, 120);
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMFIT), "the zoom control did not return when the bar grew wider");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "Zoom-out did not return with the wider band");

    /* The commands behind the dropped controls still work from the keyboard. */
    config_set("zoom-step", "1");
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    transform_reset(media_view(render_media(window_render(win))));
    long long n, d;
    test_ui_send_key(win, VK_OEM_PLUS);
    ui_invalidate(window_render(win));
    transform_zoom_rational(media_view(render_media(window_render(win))), &n, &d);
    expect(n == 2 && d == 1, "zoom-in still works without its button: %lld/%lld", n, d);

    test_ui_send_key(win, VK_F11);
    expect(window_is_fullscreen(win), "the fullscreen key still works without its button");
    test_ui_send_key(win, VK_ESCAPE);

    test_close_scene(win, f);
}

static void t7_18_narrow_window(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_18_narrow_window_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.19 */

/* The seek and volume controls are real track bars: their thumb and range are
   set on the control itself, not only in the bar's own state. */
static void t7_19_seek_and_volume_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);

    test_ui_bar_media_has_audio(window_bar(win), true);
    ui_bar_set_seek_range(window_bar(win), 0, 100);
    ui_bar_set_seek(window_bar(win), 40);
    ui_bar_set_volume(window_bar(win), 75);
    ui_invalidate(window_render(win));

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    HWND vol  = ui_bar_control(window_bar(win), SLOT_VOLUME);
    expect(seek != NULL && vol != NULL, "the seek/volume controls do not exist");

    expect((GetWindowLongPtrW(seek, GWL_STYLE) & WS_VISIBLE) != 0,
           "the seek bar is not shown for animated media");
    expect((GetWindowLongPtrW(vol, GWL_STYLE) & WS_VISIBLE) != 0,
           "the volume bar is not shown for media with audio");

    expect(test_ui_bar_seek_position(window_bar(win)) == 40, "the seek position is %d, expected 40",
           test_ui_bar_seek_position(window_bar(win)));
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 40,
           "the seek control reports a thumb at %d", (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    expect(ui_bar_volume(window_bar(win)) == 75, "the volume is %d, expected 75", ui_bar_volume(window_bar(win)));
    expect((int)SendMessageW(vol, TBM_GETPOS, 0, 0) == 75,
           "the volume control reports a thumb at %d", (int)SendMessageW(vol, TBM_GETPOS, 0, 0));

    /* Out-of-range values are clamped to the range. */
    ui_bar_set_seek(window_bar(win), 150);
    expect(test_ui_bar_seek_position(window_bar(win)) == 100, "a seek past the end landed at %d",
           test_ui_bar_seek_position(window_bar(win)));
    ui_bar_set_volume(window_bar(win), -5);
    expect(ui_bar_volume(window_bar(win)) == 0, "a negative volume landed at %d", ui_bar_volume(window_bar(win)));

    /* A pointer press anywhere on the track pulls the thumb to that spot. */
    int vx, vy, vw, vh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_VOLUME, &vx, &vy, &vw, &vh), "the volume bar has no geometry");
    RECT vc;
    SendMessageW(vol, TBM_GETCHANNELRECT, 0, (LPARAM)&vc);

    ui_bar_set_volume(window_bar(win), 50);
    PostMessageW(vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.left + 2, vh / 2));
    PostMessageW(vol, WM_LBUTTONUP,   0, MAKELONG(vc.left + 2, vh / 2));
    test_input_pump(win);
    expect(ui_bar_volume(window_bar(win)) < 30, "a press at the left end of the track set the volume to %d",
           ui_bar_volume(window_bar(win)));

    ui_bar_set_volume(window_bar(win), 50);
    PostMessageW(vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.right - 2, vh / 2));
    PostMessageW(vol, WM_LBUTTONUP,   0, MAKELONG(vc.right - 2, vh / 2));
    test_input_pump(win);
    expect(ui_bar_volume(window_bar(win)) > 70, "a press at the right end of the track set the volume to %d",
           ui_bar_volume(window_bar(win)));

    /* A reversed range is normalised: the bar and the control keep the same
       thumb position instead of disagreeing about it. */
    ui_bar_set_seek_range(window_bar(win), 100, 0);
    ui_bar_set_seek(window_bar(win), 30);
    expect(test_ui_bar_seek_position(window_bar(win)) == 30, "a reversed range put the seek at %d",
           test_ui_bar_seek_position(window_bar(win)));
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 30,
           "the seek thumb is at %d after a reversed range",
           (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    /* A wider range with a thumb that has not moved is still a change, and the
       control's own range follows the bar's. */
    ui_bar_set_seek_range(window_bar(win), 0, 200);
    int rmin = (int)SendMessageW(seek, TBM_GETRANGEMIN, 0, 0);
    int rmax = (int)SendMessageW(seek, TBM_GETRANGEMAX, 0, 0);
    expect(rmin == 0 && rmax == 200, "the seek control's range is %d..%d, expected 0..200",
           rmin, rmax);
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 30,
           "the wider range moved the thumb to %d", (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    test_close_scene(win, f);
}

static void t7_19_seek_and_volume(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_19_seek_and_volume_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.20 */

/* The play/pause button reads what the media is doing, and clicking it flips
   that state. */
static void t7_20_play_pause_button_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 800, 300);
    ui_invalidate(window_render(win));

    expect(ui_bar_playing(window_bar(win)) == config()->autoplay,
           "a freshly loaded animation is %s, autoplay says %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused",
           config()->autoplay ? "on" : "off");

    char* label = p7_control_text(win, SLOT_PLAYPAUSE);
    expect(strcmp(label, config()->autoplay ? "Pause" : "Play") == 0,
           "the play/pause button reads \"%s\" while the media is %s",
           label, ui_bar_playing(window_bar(win)) ? "playing" : "paused");
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    ui_invalidate(window_render(win));
    expect(!ui_bar_playing(window_bar(win)), "clicking Pause did not pause");
    label = p7_control_text(win, SLOT_PLAYPAUSE);
    expect(strcmp(label, "Play") == 0, "after pausing the button reads \"%s\"", label);
    free(label);

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)), "clicking Play did not resume");

    test_close_scene(win, f);
}

static void t7_20_play_pause_button(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_20_play_pause_button_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.21 */

/* Showing the entry the pipeline already holds reloads it: both sides are built
   from the start, and the play state comes from the autoplay config again. */
static void t7_21_reload_of_the_same_entry_restarts_playback_body(Window* win)
{
    p7_bar_always();
    test_window_set_size_logical(win, 800, 600);
    char* path = fixture_path("anim4.gif");
    render_show(window_render(win), path);
    free(path);

    expect(render_media(window_render(win)) != NULL, "the pipeline was not created: %s", util_last_error());
    expect(test_render_wait_idle(window_render(win), 2000), "the animation never came to rest");
    ui_invalidate(window_render(win));   /* the composite pass is what hands the decode over */
    expect(anim_active(media_anim(render_media(window_render(win)))), "the animation did not open");
    expect(ui_bar_playing(window_bar(win)) == config()->autoplay,
           "a fresh animation is %s, autoplay is %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused", config()->autoplay ? "on" : "off");

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_PLAYPAUSE));
    expect(!ui_bar_playing(window_bar(win)), "the pause was not recorded");

    /* The same entry shown again: the pipeline is rebuilt and the state starts over. */
    path = fixture_path("anim4.gif");
    render_show(window_render(win), path);
    free(path);
    expect(render_media(window_render(win)) != NULL, "the item lost its pipeline");
    expect(test_render_wait_idle(window_render(win), 2000), "the reload never came to rest");
    ui_invalidate(window_render(win));
    expect(anim_active(media_anim(render_media(window_render(win)))), "the reloaded animation did not open");
    expect(ui_bar_playing(window_bar(win)) == config()->autoplay,
           "reloading the entry left it %s; the state comes from autoplay (%s)",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused", config()->autoplay ? "on" : "off");

    /* A different file restarts it the same way. */
    char* other = fixture_path("apng4.png");
    render_load(window_render(win), other);
    free(other);
    ui_invalidate(window_render(win));
    expect(ui_bar_playing(window_bar(win)) == config()->autoplay,
           "a new file did not restart play/pause from the autoplay config");

    test_close_scene(win, test_frame_capture(win, window_render(win)));
}

static void t7_21_reload_of_the_same_entry_restarts_playback(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_21_reload_of_the_same_entry_restarts_playback_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.22 */

/* What the bar cannot use dispatches nothing: a disabled or dropped control is
   not a command, so even the WM_COMMAND its button would send has no effect. */
static void t7_22_unusable_controls_dispatch_nothing_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 600);

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    const char* order[2] = { a, b };
    vo_seed(window_view_order(win), order, 2, a);      /* at the first item: no neighbour before it */
    free(a); free(b);

    int prev_id = UI_BAR_CONTROL_ID(SLOT_PREV);

    config_set("loop-vieworder", "false");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_PREV), "Prev is not on the band");
    expect(!test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev is enabled with no neighbour");
    expect(ui_bar_command_for_id(window_bar(win), prev_id) == CMD_NONE,
           "a disabled Prev still carries command %d",
           ui_bar_command_for_id(window_bar(win), prev_id));

    /* The very message the button would send: nothing happens. */
    int prev_moves = test_input_command_exec_count(CMD_PREV);
    PostMessageW(window_handle(win), WM_COMMAND, MAKEWPARAM(prev_id, BN_CLICKED), 0);
    test_input_pump(win);
    expect(test_input_command_exec_count(CMD_PREV) == prev_moves,
           "the disabled Prev control still dispatched a navigation");

    /* Re-enabled: it carries its command again. */
    config_set("loop-vieworder", "true");
    ui_invalidate(window_render(win));
    expect(test_ui_bar_control_enabled(window_bar(win), SLOT_PREV), "Prev stayed disabled with looping on");
    expect(ui_bar_command_for_id(window_bar(win), prev_id) == CMD_PREV,
           "an enabled Prev carries command %d", ui_bar_command_for_id(window_bar(win), prev_id));

    /* A control dropped from a narrow band carries none either. */
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    expect(!test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMOUT), "the narrow band kept Zoom-out");
    expect(ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)) == CMD_NONE,
           "a dropped Zoom-out still carries command %d",
           ui_bar_command_for_id(window_bar(win), UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)));

    test_close_scene(win, f);
}

static void t7_22_unusable_controls_dispatch_nothing(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_22_unusable_controls_dispatch_nothing_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.23 */

/* The system reports a double-click as press, double-click, release: the
   double-click runs the double-click gesture and its release is also a click,
   so a double-click toggles fullscreen and runs the single-click action once. */
static void t7_23_double_click_is_fullscreen_only_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    bool fullscreen_before = window_is_fullscreen(win);
    bool playing_before    = ui_bar_playing(window_bar(win));
    int play_pause_before  = test_input_command_exec_count(CMD_PLAY_PAUSE);
    int fullscreen_cmd_before = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);

    test_ui_mouse_double_click(win, 300, 100);   /* press, double-click, release */

    expect(window_is_fullscreen(win) != fullscreen_before,
           "the double-click did not toggle fullscreen");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == fullscreen_cmd_before + 1,
           "the double-click ran fullscreen %d times, expected once",
           test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) - fullscreen_cmd_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before == 1,
           "the double-click ran play/pause %d times, expected once (its release)",
           test_input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before);
    expect(ui_bar_playing(window_bar(win)) != playing_before,
           "a double-click left the media %s; it was %s",
           ui_bar_playing(window_bar(win)) ? "playing" : "paused",
           playing_before ? "playing" : "paused");

    test_ui_send_key(win, VK_ESCAPE);
    expect(window_is_fullscreen(win) == fullscreen_before, "ESC did not restore the window");

    test_close_scene(win, f);
}

static void t7_23_double_click_is_fullscreen_only(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_23_double_click_is_fullscreen_only_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.24 */

/* The control-bar band is UI: a click inside it is not a click on the media and
   does not play or pause anything. */
static void t7_24_band_click_is_not_a_media_click_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int band_top = ui_bar_band_top(window_bar(win), ch);
    expect(band_top > 0, "the bar is visible but has no band");

    int before = test_input_command_exec_count(CMD_PLAY_PAUSE);
    test_ui_mouse_click(win, cw - 2, band_top + 2);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == before,
           "a click inside the band played/paused the media");

    /* The same gesture above the band does. */
    test_ui_mouse_click(win, cw / 2, band_top / 2);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == before + 1,
           "a click on the media did not play/pause");

    test_close_scene(win, f);
}

static void t7_24_band_click_is_not_a_media_click(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_24_band_click_is_not_a_media_click_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.25 */

/* A release with no press ends nothing: it is not counted as a click and
   dispatches no command. */
static void t7_25_release_without_press_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "anim4.gif", 600, 400);
    ui_invalidate(window_render(win));

    int clicks_before  = test_input_click_count();
    int play_pause     = test_input_command_exec_count(CMD_PLAY_PAUSE);
    bool playing        = ui_bar_playing(window_bar(win));

    test_ui_mouse_up(win, 300, 100);
    expect(test_input_click_count() == clicks_before,
           "a release with no press counted as %d click(s)",
           test_input_click_count() - clicks_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_pause,
           "a release with no press played/paused the media");
    expect(ui_bar_playing(window_bar(win)) == playing, "a release with no press changed the playing state");

    /* A press that does come first makes the release a click. */
    test_ui_mouse_down(win, 300, 100);
    test_ui_mouse_up(win, 300, 100);
    expect(test_input_click_count() == clicks_before + 1,
           "press+release counted %d clicks", test_input_click_count() - clicks_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_pause + 1,
           "press+release did not dispatch play/pause");

    test_close_scene(win, f);
}

static void t7_25_release_without_press(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_25_release_without_press_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.26 */

/* A bar control takes the keyboard focus when it is clicked. The dispatch hands
   it back to the window, so the keyboard shortcuts keep working after any bar
   interaction. */
static void t7_26_focus_returns_to_the_window_after_a_bar_click_body(Window* win)
{
    p7_bar_always();
    Frame* f = test_scene(win, "seed8.png", 800, 600);

    HWND fullscreen = ui_bar_control(window_bar(win), SLOT_FULLSCREEN);
    expect(fullscreen != NULL, "the fullscreen control does not exist");

    SetFocus(fullscreen);                        /* what a real click does */
    expect(GetFocus() == fullscreen, "the control did not take the focus");

    test_ui_click_button(win, ui_bar_control(window_bar(win), SLOT_FULLSCREEN));
    ui_invalidate(window_render(win));
    expect(GetFocus() == window_handle(win),
           "the focus stayed on the bar control: keys would never reach the window");

    /* The window has the focus again, so a shortcut still runs. */
    int before = test_input_command_exec_count(CMD_ZOOM_CYCLE);
    test_ui_send_key(win, 'O');
    expect(test_input_command_exec_count(CMD_ZOOM_CYCLE) == before + 1,
           "the zoom shortcut did not run after a bar click");

    test_close_scene(win, f);
}

static void t7_26_focus_returns_to_the_window_after_a_bar_click(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_26_focus_returns_to_the_window_after_a_bar_click_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.50 */

/* A real double-click reaches a bar button as press, release, double-click,
   release. Each release clicks - the presses do not - so the command runs
   twice, on the two releases. */
static void t7_50_bar_button_double_click_runs_twice_body(Window* win)
{
    p7_bar_always();
    window_set_fullscreen(win, false);
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("zoom-step", "0.1");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_input_pump(win);          /* the composite lays the band out */

    HWND btn = ui_bar_control(window_bar(win), SLOT_ZOOMIN);
    expect(btn != NULL, "the Zoom-in control does not exist");
    expect(test_ui_bar_control_shown(window_bar(win), SLOT_ZOOMIN), "the Zoom-in control is not in the band");

    int before = test_input_command_exec_count(CMD_ZOOM_IN);

    PostMessageW(btn, WM_LBUTTONDOWN,   0, 0); test_input_pump(win);
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before,
           "the first press ran the command");

    PostMessageW(btn, WM_LBUTTONUP,     0, 0); test_input_pump(win);
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 1,
           "the first release did not run the command");

    PostMessageW(btn, WM_LBUTTONDBLCLK, 0, 0); test_input_pump(win);
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 1,
           "the second press ran the command");

    PostMessageW(btn, WM_LBUTTONUP,     0, 0); test_input_pump(win);
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 2,
           "the second release did not run the command");

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 121 && zd == 100, "the double-click zoomed to %lld/%lld, expected 121/100",
           zn, zd);

    /* A control dropped from a narrow band answers nothing, double-click included. */
    test_window_set_size_logical(win, 130, 120);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    int zoom_out_before = test_input_command_exec_count(CMD_ZOOM_OUT);
    PostMessageW(ui_bar_control(window_bar(win), SLOT_ZOOMOUT), WM_LBUTTONDBLCLK, 0, 0);
    test_input_pump(win);
    expect(test_input_command_exec_count(CMD_ZOOM_OUT) == zoom_out_before,
           "a dropped Zoom-out still answered a double-click");

    test_close_scene(win, f);
}

static void t7_50_bar_button_double_click_runs_twice(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_50_bar_button_double_click_runs_twice_body(win);
    window_destroy(win);
}


/* ------------------------------------------------------ registration */

const Test phase7_input_tests[] = {
    { "T7.15", "click plays/pauses, right-click opens the menu", t7_15_click_and_right_click },
    { "T7.16", "a menu item runs the same command as the key", t7_16_menu_equals_key },
    { "T7.17", "controls are laid out inside the band", t7_17_controls_fit_the_band },
    { "T7.18", "a narrow window drops what does not fit", t7_18_narrow_window },
    { "T7.19", "seek and volume are real track bars", t7_19_seek_and_volume },
    { "T7.20", "the play/pause button mirrors the playing state", t7_20_play_pause_button },
    { "T7.21", "a reload of the entry on screen restarts playback", t7_21_reload_of_the_same_entry_restarts_playback },
    { "T7.22", "a disabled or dropped control dispatches nothing", t7_22_unusable_controls_dispatch_nothing },
    { "T7.23", "the press/double-click/release pair only toggles fullscreen", t7_23_double_click_is_fullscreen_only },
    { "T7.24", "a click inside the band is not a click on the media", t7_24_band_click_is_not_a_media_click },
    { "T7.25", "a release without a press is not a click", t7_25_release_without_press },
    { "T7.26", "a bar click returns the focus to the window", t7_26_focus_returns_to_the_window_after_a_bar_click },
    { "T7.50", "a double-click on a bar button runs its command twice", t7_50_bar_button_double_click_runs_twice },
    { NULL, NULL, NULL },   /* end of table */
};
