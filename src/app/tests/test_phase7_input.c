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
#include "../touchpad.h"
#include "../touchpad_motion.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

/* --------------------------------------------------------------------------
   Phase 7, the input half: what a click, a double-click and a stray release do,
   the media-specific controls, the seek/volume bars, the play state and the
   two-finger touchpad gestures. The bar layout and its buttons are in
   test_phase7.c.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.15 */

/* A single click on the media plays or pauses it - and is a no-op for a still
   image. A right click opens the menu. */
static void t7_15_click_and_right_click(void)
{
    p7_bar_always();
    Frame* f = test_scene("seed8.png", 800, 300);

    expect(!ui_bar_playable(), "a still image is treated as playable");
    int play_before = test_input_command_exec_count(CMD_PLAY_PAUSE);
    int clicks_before = test_input_click_count();
    int drags_before = test_input_drag_count();
    bool playing_before = ui_bar_playing();

    test_ui_mouse_click(400, 100);
    ui_invalidate();
    expect(test_input_click_count() == clicks_before + 1, "the click was not counted");
    expect(test_input_drag_count() == drags_before, "a click without movement counted as a drag");
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_before + 1,
           "a single click did not dispatch play/pause");
    expect(ui_bar_playing() == playing_before,
           "clicking a still image changed its playing state from %s to %s",
           playing_before ? "playing" : "paused", ui_bar_playing() ? "playing" : "paused");

    /* Animated media: the same click pauses and then resumes. */
    Frame* g = test_scene("anim4.gif", 800, 300);
    test_frame_free(g);
    ui_invalidate();
    expect(ui_bar_playable(), "animated media is not playable");
    test_ui_mouse_click(400, 100);
    ui_invalidate();
    expect(!ui_bar_playing(), "clicking a playing animation did not pause it");
    test_ui_mouse_click(400, 100);
    ui_invalidate();
    expect(ui_bar_playing(), "the second click did not resume playback");

    int menus_before = test_ui_menu_show_count(window_menu());
    test_ui_mouse_right_click(400, 100);
    expect(test_ui_menu_show_count(window_menu()) == menus_before + 1, "the right click did not open the menu");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.16 */

/* A menu item performs the same command as the key bound to it. */
static void t7_16_menu_equals_key(void)
{
    config_set("control-bar-visibility", "never");
    Frame* f = test_scene("seed16.png", 300, 300);

    int items = test_ui_menu_item_count(window_menu());
    int zoom_out_at = -1;
    for (int i = 0; i < items; ++i)
        if (test_ui_menu_item_command(window_menu(), i) == CMD_ZOOM_OUT) { zoom_out_at = i; break; }
    expect(zoom_out_at >= 0, "the menu has no \"Zoom out\" entry");

    long long n, d;
    transform_reset(media_view());
    test_ui_send_key(VK_OEM_MINUS);
    ui_invalidate();
    transform_zoom_rational(media_view(), &n, &d);
    long long key_n = n, key_d = d;

    /* Same starting zoom, other route: the menu instead of the key. */
    transform_reset(media_view());
    ui_invalidate();
    test_ui_menu_invoke(window_menu(), zoom_out_at);
    ui_invalidate();
    transform_zoom_rational(media_view(), &n, &d);
    expect(n == key_n && d == key_d,
           "the menu zooms to %lld/%lld where the key zoomed to %lld/%lld",
           n, d, key_n, key_d);

    /* "Open in default program" reaches the stubbed open path with the current file. */
    int open_at = -1;
    for (int i = 0; i < items; ++i)
        if (test_ui_menu_item_command(window_menu(), i) == CMD_OPEN_EXTERNALLY) { open_at = i; break; }
    test_ui_menu_invoke(window_menu(), open_at);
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
    p7_bar_always();
    Frame* f = test_scene("seed64.png", 800, 600);

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int band_top = ui_bar_band_top(ch);
    expect(band_top >= 0, "the bar is visible but has no band");

    int prev_right = -1;
    int shown = 0;

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        int x, y, w, h;
        if (!test_ui_bar_control_geometry(i, &x, &y, &w, &h)) continue;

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
    expect(shown == p7_shown_bar_controls(),
           "%d controls are laid out but %d are flagged visible", shown, p7_shown_bar_controls());

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.18 */

/* A window too narrow for the whole bar shrinks the buttons, and when even the
   smallest button will not fit, drops the controls at the end of the band. */
static void t7_18_narrow_window(void)
{
    p7_bar_always();
    /* Logical sizes: the band and its controls scale with the DPI together, so
       which controls fit is the same on every display. 130 logical px leave
       room for three buttons at the minimum width and nothing more. */
    Frame* f = test_scene_logical("seed8.png", 130, 120);

    expect(test_ui_bar_control_shown(SLOT_PREV), "the narrow bar dropped Prev");
    expect(test_ui_bar_control_shown(SLOT_NEXT), "the narrow bar dropped Next");
    expect(test_ui_bar_control_shown(SLOT_FULLSCREEN), "the narrow bar dropped the fullscreen button");
    expect(!test_ui_bar_control_shown(SLOT_ZOOMOUT), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(SLOT_ZOOMIN), "the narrow bar kept a zoom button that does not fit");
    expect(!test_ui_bar_control_shown(SLOT_ZOOMFIT), "the narrow bar kept a zoom button that does not fit");

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int x, y, w, h;
    expect(test_ui_bar_control_geometry(SLOT_PREV, &x, &y, &w, &h), "Prev has no geometry");
    expect(x + w <= cw && y + h <= ch,
           "Prev occupies (%d,%d)-(%d,%d) inside a %dx%d client area", x, y, x + w, y + h, cw, ch);
    expect(test_ui_bar_control_geometry(SLOT_NEXT, &x, &y, &w, &h), "Next has no geometry");
    expect(x + w <= cw, "Next is drawn %d px past a %d px wide client area", x + w, cw);

    /* A wider window brings the dropped controls back. */
    test_window_set_size_logical(600, 120);
    ui_invalidate();
    expect(test_ui_bar_control_shown(SLOT_ZOOMFIT), "the zoom control did not return when the bar grew wider");
    expect(test_ui_bar_control_shown(SLOT_ZOOMOUT), "Zoom-out did not return with the wider band");

    /* The commands behind the dropped controls still work from the keyboard. */
    config_set("zoom-step", "1");
    test_window_set_size_logical(130, 120);
    ui_invalidate();
    transform_reset(media_view());
    long long n, d;
    test_ui_send_key(VK_OEM_PLUS);
    ui_invalidate();
    transform_zoom_rational(media_view(), &n, &d);
    expect(n == 2 && d == 1, "zoom-in still works without its button: %lld/%lld", n, d);

    test_ui_send_key(VK_F11);
    expect(window_is_fullscreen(), "the fullscreen key still works without its button");
    test_ui_send_key(VK_ESCAPE);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.19 */

/* The seek and volume controls are real track bars: their thumb and range are
   set on the control itself, not only in the bar's own state. */
static void t7_19_seek_and_volume(void)
{
    p7_bar_always();
    Frame* f = test_scene("anim4.gif", 800, 300);

    test_ui_bar_media_has_audio(true);
    ui_bar_set_seek_range(0, 100);
    ui_bar_set_seek(40);
    ui_bar_set_volume(75);
    ui_invalidate();

    HWND seek = ui_bar_control(SLOT_SEEK);
    HWND vol  = ui_bar_control(SLOT_VOLUME);
    expect(seek != NULL && vol != NULL, "the seek/volume controls do not exist");

    expect((GetWindowLongPtrW(seek, GWL_STYLE) & WS_VISIBLE) != 0,
           "the seek bar is not shown for animated media");
    expect((GetWindowLongPtrW(vol, GWL_STYLE) & WS_VISIBLE) != 0,
           "the volume bar is not shown for media with audio");

    expect(test_ui_bar_seek_position() == 40, "the seek position is %d, expected 40",
           test_ui_bar_seek_position());
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 40,
           "the seek control reports a thumb at %d", (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    expect(ui_bar_volume() == 75, "the volume is %d, expected 75", ui_bar_volume());
    expect((int)SendMessageW(vol, TBM_GETPOS, 0, 0) == 75,
           "the volume control reports a thumb at %d", (int)SendMessageW(vol, TBM_GETPOS, 0, 0));

    /* Out-of-range values are clamped to the range. */
    ui_bar_set_seek(150);
    expect(test_ui_bar_seek_position() == 100, "a seek past the end landed at %d",
           test_ui_bar_seek_position());
    ui_bar_set_volume(-5);
    expect(ui_bar_volume() == 0, "a negative volume landed at %d", ui_bar_volume());

    /* A pointer press anywhere on the track pulls the thumb to that spot. */
    int vx, vy, vw, vh;
    expect(test_ui_bar_control_geometry(SLOT_VOLUME, &vx, &vy, &vw, &vh), "the volume bar has no geometry");
    RECT vc;
    SendMessageW(vol, TBM_GETCHANNELRECT, 0, (LPARAM)&vc);

    ui_bar_set_volume(50);
    PostMessageW(vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.left + 2, vh / 2));
    PostMessageW(vol, WM_LBUTTONUP,   0, MAKELONG(vc.left + 2, vh / 2));
    test_input_pump();
    expect(ui_bar_volume() < 30, "a press at the left end of the track set the volume to %d",
           ui_bar_volume());

    ui_bar_set_volume(50);
    PostMessageW(vol, WM_LBUTTONDOWN, 0, MAKELONG(vc.right - 2, vh / 2));
    PostMessageW(vol, WM_LBUTTONUP,   0, MAKELONG(vc.right - 2, vh / 2));
    test_input_pump();
    expect(ui_bar_volume() > 70, "a press at the right end of the track set the volume to %d",
           ui_bar_volume());

    /* A reversed range is normalised: the bar and the control keep the same
       thumb position instead of disagreeing about it. */
    ui_bar_set_seek_range(100, 0);
    ui_bar_set_seek(30);
    expect(test_ui_bar_seek_position() == 30, "a reversed range put the seek at %d",
           test_ui_bar_seek_position());
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 30,
           "the seek thumb is at %d after a reversed range",
           (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    /* A wider range with a thumb that has not moved is still a change, and the
       control's own range follows the bar's. */
    ui_bar_set_seek_range(0, 200);
    int rmin = (int)SendMessageW(seek, TBM_GETRANGEMIN, 0, 0);
    int rmax = (int)SendMessageW(seek, TBM_GETRANGEMAX, 0, 0);
    expect(rmin == 0 && rmax == 200, "the seek control's range is %d..%d, expected 0..200",
           rmin, rmax);
    expect((int)SendMessageW(seek, TBM_GETPOS, 0, 0) == 30,
           "the wider range moved the thumb to %d", (int)SendMessageW(seek, TBM_GETPOS, 0, 0));

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.20 */

/* The play/pause button reads what the media is doing, and clicking it flips
   that state. */
static void t7_20_play_pause_button(void)
{
    p7_bar_always();
    Frame* f = test_scene("anim4.gif", 800, 300);
    ui_invalidate();

    expect(ui_bar_playing() == config()->autoplay,
           "a freshly loaded animation is %s, autoplay says %s",
           ui_bar_playing() ? "playing" : "paused",
           config()->autoplay ? "on" : "off");

    char* label = p7_control_text(SLOT_PLAYPAUSE);
    expect(strcmp(label, config()->autoplay ? "Pause" : "Play") == 0,
           "the play/pause button reads \"%s\" while the media is %s",
           label, ui_bar_playing() ? "playing" : "paused");
    free(label);

    test_ui_click_button(ui_bar_control(SLOT_PLAYPAUSE));
    ui_invalidate();
    expect(!ui_bar_playing(), "clicking Pause did not pause");
    label = p7_control_text(SLOT_PLAYPAUSE);
    expect(strcmp(label, "Play") == 0, "after pausing the button reads \"%s\"", label);
    free(label);

    test_ui_click_button(ui_bar_control(SLOT_PLAYPAUSE));
    ui_invalidate();
    expect(ui_bar_playing(), "clicking Play did not resume");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.21 */

/* Pausing an animation is not undone when the same file is decoded again: only
   a different file restarts the playing state. */
static void t7_21_pause_survives_preview_promotion(void)
{
    p7_bar_always();
    test_window_set_size_logical(800, 600);
    char* path = fixture_path("anim4.gif");
    Request* id = media_load_request(path);
    free(path);

    expect(id != NULL, "the request was not queued");
    expect(test_loader_wait_first_frame(id, 2000), "the animation handed over no frame");
    ui_invalidate();
    expect(anim_active(), "the animation did not open");

    test_ui_click_button(ui_bar_control(SLOT_PLAYPAUSE));
    expect(!ui_bar_playing(), "the pause was not recorded");

    /* The same file is decoded again: the paused state survives. */
    path = fixture_path("anim4.gif");
    Request* again = media_load_request(path);
    free(path);
    expect(again != NULL, "the second request was not queued");
    expect(test_loader_wait_first_frame(again, 2000), "the second decode produced no frame");
    ui_invalidate();
    expect(!ui_bar_playing(),
           "decoding the same file again reset the playing state to %s",
           ui_bar_playing() ? "playing" : "paused");

    /* A different file does restart it. */
    char* other = fixture_path("apng4.png");
    media_load(other);
    free(other);
    ui_invalidate();
    expect(ui_bar_playing() == config()->autoplay,
           "a new file did not restart play/pause from the autoplay config");

    test_close_scene(test_frame_capture());
}

/* -------------------------------------------------------------- T7.22 */

/* What the bar cannot use dispatches nothing: a disabled or dropped control is
   not a command, so even the WM_COMMAND its button would send has no effect. */
static void t7_22_unusable_controls_dispatch_nothing(void)
{
    p7_bar_always();
    Frame* f = test_scene("seed8.png", 800, 600);

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    const char* order[2] = { a, b };
    vo_seed(order, 2, a);      /* at the first item: no neighbour before it */
    free(a); free(b);

    int prev_id = UI_BAR_CONTROL_ID(SLOT_PREV);

    config_set("loop-vieworder", "false");
    ui_invalidate();
    expect(test_ui_bar_control_shown(SLOT_PREV), "Prev is not on the band");
    expect(!test_ui_bar_control_enabled(SLOT_PREV), "Prev is enabled with no neighbour");
    expect(ui_bar_command_for_id(prev_id) == CMD_NONE,
           "a disabled Prev still carries command %d",
           ui_bar_command_for_id(prev_id));

    /* The very message the button would send: nothing happens. */
    int prev_moves = test_input_command_exec_count(CMD_PREV);
    PostMessageW(window_handle(), WM_COMMAND, MAKEWPARAM(prev_id, BN_CLICKED), 0);
    test_input_pump();
    expect(test_input_command_exec_count(CMD_PREV) == prev_moves,
           "the disabled Prev control still dispatched a navigation");

    /* Re-enabled: it carries its command again. */
    config_set("loop-vieworder", "true");
    ui_invalidate();
    expect(test_ui_bar_control_enabled(SLOT_PREV), "Prev stayed disabled with looping on");
    expect(ui_bar_command_for_id(prev_id) == CMD_PREV,
           "an enabled Prev carries command %d", ui_bar_command_for_id(prev_id));

    /* A control dropped from a narrow band carries none either. */
    test_window_set_size_logical(130, 120);
    ui_invalidate();
    expect(!test_ui_bar_control_shown(SLOT_ZOOMOUT), "the narrow band kept Zoom-out");
    expect(ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)) == CMD_NONE,
           "a dropped Zoom-out still carries command %d",
           ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)));

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.23 */

/* The system reports a double-click as press, double-click, release: the
   double-click runs the double-click gesture and its release is also a click,
   so a double-click toggles fullscreen and runs the single-click action once. */
static void t7_23_double_click_is_fullscreen_only(void)
{
    p7_bar_always();
    Frame* f = test_scene("anim4.gif", 600, 400);
    ui_invalidate();

    bool fullscreen_before = window_is_fullscreen();
    bool playing_before    = ui_bar_playing();
    int play_pause_before  = test_input_command_exec_count(CMD_PLAY_PAUSE);
    int fullscreen_cmd_before = test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN);

    test_ui_mouse_double_click(300, 100);   /* press, double-click, release */

    expect(window_is_fullscreen() != fullscreen_before,
           "the double-click did not toggle fullscreen");
    expect(test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) == fullscreen_cmd_before + 1,
           "the double-click ran fullscreen %d times, expected once",
           test_input_command_exec_count(CMD_TOGGLE_FULLSCREEN) - fullscreen_cmd_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before == 1,
           "the double-click ran play/pause %d times, expected once (its release)",
           test_input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before);
    expect(ui_bar_playing() != playing_before,
           "a double-click left the media %s; it was %s",
           ui_bar_playing() ? "playing" : "paused",
           playing_before ? "playing" : "paused");

    test_ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == fullscreen_before, "ESC did not restore the window");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.24 */

/* The control-bar band is UI: a click inside it is not a click on the media and
   does not play or pause anything. */
static void t7_24_band_click_is_not_a_media_click(void)
{
    p7_bar_always();
    Frame* f = test_scene("anim4.gif", 600, 400);
    ui_invalidate();

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int band_top = ui_bar_band_top(ch);
    expect(band_top > 0, "the bar is visible but has no band");

    int before = test_input_command_exec_count(CMD_PLAY_PAUSE);
    test_ui_mouse_click(cw - 2, band_top + 2);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == before,
           "a click inside the band played/paused the media");

    /* The same gesture above the band does. */
    test_ui_mouse_click(cw / 2, band_top / 2);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == before + 1,
           "a click on the media did not play/pause");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.25 */

/* A release with no press ends nothing: it is not counted as a click and
   dispatches no command. */
static void t7_25_release_without_press(void)
{
    p7_bar_always();
    Frame* f = test_scene("anim4.gif", 600, 400);
    ui_invalidate();

    int clicks_before  = test_input_click_count();
    int play_pause     = test_input_command_exec_count(CMD_PLAY_PAUSE);
    bool playing        = ui_bar_playing();

    test_ui_mouse_up(300, 100);
    expect(test_input_click_count() == clicks_before,
           "a release with no press counted as %d click(s)",
           test_input_click_count() - clicks_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_pause,
           "a release with no press played/paused the media");
    expect(ui_bar_playing() == playing, "a release with no press changed the playing state");

    /* A press that does come first makes the release a click. */
    test_ui_mouse_down(300, 100);
    test_ui_mouse_up(300, 100);
    expect(test_input_click_count() == clicks_before + 1,
           "press+release counted %d clicks", test_input_click_count() - clicks_before);
    expect(test_input_command_exec_count(CMD_PLAY_PAUSE) == play_pause + 1,
           "press+release did not dispatch play/pause");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.26 */

/* A bar control takes the keyboard focus when it is clicked. The dispatch hands
   it back to the window, so the keyboard shortcuts keep working after any bar
   interaction. */
static void t7_26_focus_returns_to_the_window_after_a_bar_click(void)
{
    p7_bar_always();
    Frame* f = test_scene("seed8.png", 800, 600);

    HWND fullscreen = ui_bar_control(SLOT_FULLSCREEN);
    expect(fullscreen != NULL, "the fullscreen control does not exist");

    SetFocus(fullscreen);                        /* what a real click does */
    expect(GetFocus() == fullscreen, "the control did not take the focus");

    test_ui_click_button(ui_bar_control(SLOT_FULLSCREEN));
    ui_invalidate();
    expect(GetFocus() == window_handle(),
           "the focus stayed on the bar control: keys would never reach the window");

    /* The window has the focus again, so a shortcut still runs. */
    int before = test_input_command_exec_count(CMD_ZOOM_CYCLE);
    test_ui_send_key('O');
    expect(test_input_command_exec_count(CMD_ZOOM_CYCLE) == before + 1,
           "the zoom shortcut did not run after a bar click");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.50 */

/* A real double-click reaches a bar button as press, release, double-click,
   release. Each release clicks - the presses do not - so the command runs
   twice, on the two releases. */
static void t7_50_bar_button_double_click_runs_twice(void)
{
    p7_bar_always();
    window_set_fullscreen(false);
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("zoom-step", "0.1");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    test_input_pump();          /* the composite lays the band out */

    HWND btn = ui_bar_control(SLOT_ZOOMIN);
    expect(btn != NULL, "the Zoom-in control does not exist");
    expect(test_ui_bar_control_shown(SLOT_ZOOMIN), "the Zoom-in control is not in the band");

    int before = test_input_command_exec_count(CMD_ZOOM_IN);

    PostMessageW(btn, WM_LBUTTONDOWN,   0, 0); test_input_pump();
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before,
           "the first press ran the command");

    PostMessageW(btn, WM_LBUTTONUP,     0, 0); test_input_pump();
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 1,
           "the first release did not run the command");

    PostMessageW(btn, WM_LBUTTONDBLCLK, 0, 0); test_input_pump();
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 1,
           "the second press ran the command");

    PostMessageW(btn, WM_LBUTTONUP,     0, 0); test_input_pump();
    expect(test_input_command_exec_count(CMD_ZOOM_IN) == before + 2,
           "the second release did not run the command");

    long long zn = 0, zd = 0;
    transform_zoom_rational(media_view(), &zn, &zd);
    expect(zn == 121 && zd == 100, "the double-click zoomed to %lld/%lld, expected 121/100",
           zn, zd);

    /* A control dropped from a narrow band answers nothing, double-click included. */
    test_window_set_size_logical(130, 120);
    ui_invalidate();
    test_input_pump();
    int zoom_out_before = test_input_command_exec_count(CMD_ZOOM_OUT);
    PostMessageW(ui_bar_control(SLOT_ZOOMOUT), WM_LBUTTONDBLCLK, 0, 0);
    test_input_pump();
    expect(test_input_command_exec_count(CMD_ZOOM_OUT) == zoom_out_before,
           "a dropped Zoom-out still answered a double-click");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.37 */

/* Two fingers on the pad carry the view with their average motion. One side of
   the pad covers touchpad-scale-x (or -y) DPI-adjusted screen pixels, so the
   media slides with the fingers. */
static void t7_37_two_finger_pan(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("touchpad-scale-x", "900");
    config_set("touchpad-scale-y", "600");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad_w = 1000, pad_h = 800;
    UINT dpi = window_dpi();
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 400, 300, true } };

    expect(!touchpad_motion_apply(2, frame, pad_w, pad_h),
           "the first frame of a pad session moved the view");

    MediaRect before = test_display_rect();
    frame[0].x += 100; frame[0].y += 40;
    frame[1].x += 100; frame[1].y += 40;
    expect(touchpad_motion_apply(2, frame, pad_w, pad_h), "the finger motion was ignored");
    MediaRect after = test_display_rect();

    long long dx = touchpad_coord_millipixels(200, pad_w, 900.0, dpi)
                 - touchpad_coord_millipixels(100, pad_w, 900.0, dpi);
    long long dy = touchpad_coord_millipixels(140, pad_h, 600.0, dpi)
                 - touchpad_coord_millipixels(100, pad_h, 600.0, dpi);
    int want_x = (int)((2 * dx) / 2000);
    int want_y = (int)((2 * dy) / 2000);

    expect(want_x > 0 && want_y > 0, "the pad motion did not reach a whole pixel");
    expect(after.x0 == before.x0 + want_x,
          "the media slid %d pixels sideways, expected %d", after.x0 - before.x0, want_x);
    expect(after.y0 == before.y0 + want_y,
          "the media slid %d pixels down, expected %d", after.y0 - before.y0, want_y);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.38 */

/* Motion below a pixel is carried into the next frame instead of rounding away,
   so a slow slide keeps moving the media. */
static void t7_38_pan_accumulates_below_a_pixel(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("touchpad-scale-x", "2");
    config_set("touchpad-scale-y", "2");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad = 1000;
    UINT dpi = window_dpi();
    /* 100 pad units at this scale are far less than a screen pixel. */
    long long step = touchpad_coord_millipixels(100, pad, 2.0, dpi);
    expect(2 * step < 2000, "one frame of this motion is %lld thousandths of a pixel", 2 * step);

    TouchPointerValue frame[2] = { { 1, 0, 0, true }, { 2, 500, 0, true } };
    touchpad_motion_apply(2, frame, pad, pad);

    MediaRect before = test_display_rect();
    for (int i = 1; i <= 10; ++i) {
        frame[0].x += 100;
        frame[1].x += 100;
        touchpad_motion_apply(2, frame, pad, pad);

        MediaRect now = test_display_rect();
        int want = (int)((2 * step * i) / 2000);
        expect(now.x0 == before.x0 + want,
              "after %d frames the media is at %d, expected %d", i, now.x0, before.x0 + want);
    }
    expect(before.x0 + (2 * step * 10) / 2000 > before.x0,
           "ten frames of sub-pixel motion never moved the media");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.39 */

/* Spreading the fingers zooms in, pinching zooms out. The factor is the exact
   ratio of the two distances, not a zoom step. */
static void t7_39_spread_and_pinch_zoom(void)
{
    Frame* f = test_scene("seed8.png", 640, 480);
    config_set("zoom-step", "50");          /* a factor never consults the step */
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad = 1000;
    TouchPointerValue frame[2] = { { 1, 200, 300, true }, { 2, 400, 300, true } };  /* 200 apart */
    touchpad_motion_apply(2, frame, pad, pad);

    frame[1].x = 450;                      /* 250 apart: a factor of 5/4 */
    touchpad_motion_apply(2, frame, pad, pad);
    long long zn, zd;
    transform_zoom_rational(media_view(), &zn, &zd);
    expect(zn == 5 && zd == 4, "spreading by a quarter gives %lld/%lld", zn, zd);

    frame[1].x = 400;                      /* back to 200 apart: exactly 100% again */
    touchpad_motion_apply(2, frame, pad, pad);
    transform_zoom_rational(media_view(), &zn, &zd);
    expect(zn == 1 && zd == 1, "the matching pinch gives %lld/%lld", zn, zd);

    MediaRect r = test_display_rect();
    expect(r.dw == 8 && r.dh == 8, "the round trip left the media at %dx%d", r.dw, r.dh);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.40 */

/* Motion needs exactly two pressed contacts: one finger, three fingers and a
   lifted contact all do nothing. */
static void t7_40_motion_needs_exactly_two_contacts(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad = 1000;
    TouchPointerValue one[1]      = { { 1, 100, 100, true } };
    TouchPointerValue three[3]    = { { 1, 100, 100, true }, { 2, 400, 100, true },
                                      { 3, 700, 100, true } };
    TouchPointerValue lifted[2]   = { { 1, 300, 100, true }, { 2, 600, 100, false } };

    MediaRect before = test_display_rect();
    touchpad_motion_apply(1, one, pad, pad);
    touchpad_motion_apply(3, three, pad, pad);
    touchpad_motion_apply(2, lifted, pad, pad);
    touchpad_motion_apply(1, one, pad, pad);

    MediaRect after = test_display_rect();
    expect(after.x0 == before.x0 && after.y0 == before.y0,
           "motion without exactly two fingers moved the media to (%d,%d)", after.x0, after.y0);
    long long zn, zd;
    transform_zoom_rational(media_view(), &zn, &zd);
    expect(zn == 1 && zd == 1, "motion without exactly two fingers zoomed to %lld/%lld", zn, zd);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.41 */

/* Two fingers on the pad own the view: the wheel is ignored while the gesture
   is on and works again when a finger lifts. */
static void t7_41_wheel_is_ignored_during_a_gesture(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("zoom-step", "10");
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad = 1000;
    TouchPointerValue two[2] = { { 1, 200, 300, true }, { 2, 400, 300, true } };
    touchpad_motion_apply(2, two, pad, pad);
    touchpad_motion_apply(2, two, pad, pad);          /* fingers still: no motion */
    expect(touchpad_motion_gesture_active(), "two fingers down is not an active gesture");

    long long zn, zd;
    transform_zoom_rational(media_view(), &zn, &zd);
    int accum = test_input_wheel_accum();

    test_ui_mouse_wheel(100, 100, 3 * WHEEL_DELTA);
    long long zn_after, zd_after;
    transform_zoom_rational(media_view(), &zn_after, &zd_after);
    expect(zn_after == zn && zd_after == zd,
           "the wheel zoomed to %lld/%lld while two fingers were down", zn_after, zd_after);
    expect(test_input_wheel_accum() == accum,
           "the wheel accumulated %d units while two fingers were down",
           test_input_wheel_accum() - accum);

    TouchPointerValue one[1] = { { 1, 200, 300, true } };
    touchpad_motion_apply(1, one, pad, pad);
    expect(!touchpad_motion_gesture_active(), "one finger down still counts as a gesture");

    test_ui_mouse_wheel(100, 100, 3 * WHEEL_DELTA);
    expect(test_input_wheel_accum() - accum == 3 * WHEEL_DELTA,
           "the wheel accumulated %d units after the fingers lifted",
           test_input_wheel_accum() - accum);
    transform_zoom_rational(media_view(), &zn_after, &zd_after);
    expect(!(zn_after == zn && zd_after == zd), "the wheel did not zoom after the fingers lifted");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.42 */

/* A pinch zooms about the fingers' midpoint, not the media centre: the pad
   spans the monitor, so that midpoint is a point on the screen and the media
   point under it stays under it. */
static void t7_42_pinch_zooms_about_the_finger_midpoint(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad = 1000;
    TouchPointerValue frame[2] = { { 1, 400, 500, true }, { 2, 600, 500, true } };
    touchpad_motion_apply(2, frame, pad, pad);

    /* The midpoint of the fingers, mapped onto the monitor and then into the
       window's client area. */
    RECT mon;
    window_monitor_rect(&mon);
    POINT anchor;
    anchor.x = (LONG)(mon.left + (long long)(frame[0].x + frame[1].x) * (mon.right - mon.left) / (2LL * pad));
    anchor.y = (LONG)(mon.top  + (long long)(frame[0].y + frame[1].y) * (mon.bottom - mon.top) / (2LL * pad));
    ScreenToClient(window_handle(), &anchor);

    MediaRect before = test_display_rect();

    frame[0].x = 250; frame[1].x = 750;          /* 500 apart: a factor of 5/2 */
    touchpad_motion_apply(2, frame, pad, pad);

    MediaRect after = test_display_rect();
    expect(after.dw == before.dw * 5 / 2 && after.dh == before.dh * 5 / 2,
           "the spread resized the media to %dx%d", after.dw, after.dh);

    /* The anchor keeps its place: it sits at the same media offset, scaled. */
    double want_dx = (double)(anchor.x - before.x0) * (double)after.dw / (double)before.dw;
    expect(fabs((double)(anchor.x - after.x0) - want_dx) < 1.0,
          "the finger point is %d pixels from the media edge, expected %g",
          anchor.x - after.x0, want_dx);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.43 */

/* Where the fingers sit decides the anchor: the same spread with the midpoint
   at the left edge of the pad pans the media differently than at the right. */
static void t7_43_zoom_anchor_follows_the_fingers(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("zoom-step", "50");
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();

    const ULONG pad = 1000;

    touchpad_motion_reset();
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    TouchPointerValue left[2] = { { 1, 50, 450, true }, { 2, 150, 450, true } };
    touchpad_motion_apply(2, left, pad, pad);
    left[0].x = 0; left[1].x = 200;             /* 200 apart: factor 2 */
    touchpad_motion_apply(2, left, pad, pad);
    MediaRect a = test_display_rect();

    touchpad_motion_reset();
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    TouchPointerValue right[2] = { { 1, 850, 450, true }, { 2, 950, 450, true } };
    touchpad_motion_apply(2, right, pad, pad);
    right[0].x = 800; right[1].x = 1000;        /* 200 apart: factor 2 again */
    touchpad_motion_apply(2, right, pad, pad);
    MediaRect b = test_display_rect();

    expect(a.dw == b.dw && a.dh == b.dh, "the two spreads resized differently: %dx%d vs %dx%d",
          a.dw, a.dh, b.dw, b.dh);
    expect(a.x0 > b.x0, "zooming at the left edge put the media at %d, the right edge at %d",
          a.x0, b.x0);

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.44 */

/* A burst of pad packets moves the view many times but paints it once: the
   repaint waits while another WM_INPUT is still in the queue. */
static void t7_44_repaint_waits_for_the_last_packet(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    config_set("touchpad-scale-x", "900");
    config_set("touchpad-scale-y", "600");
    test_transform_set_mode(media_view(), ZOOM_HUNDRED);
    ui_invalidate();
    touchpad_motion_reset();

    const ULONG pad_w = 1000, pad_h = 800;
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 400, 300, true } };
    touchpad_motion_apply(2, frame, pad_w, pad_h);      /* seeds the history */

    int paints = test_render_composite_count();
    MediaRect before = test_display_rect();

    /* Packet two is already queued while packet one is applied. */
    PostMessageW(window_handle(), WM_INPUT, 0, 0);
    frame[0].x += 100; frame[1].x += 100;
    expect(touchpad_motion_apply(2, frame, pad_w, pad_h),
           "the first packet did not move the view");
    expect(test_render_composite_count() == paints,
          "the view was painted while a pad packet was still queued");

    /* The last packet of the burst: nothing is pending, so the pan is drawn. */
    MSG msg;
    while (PeekMessageW(&msg, NULL, WM_INPUT, WM_INPUT, PM_REMOVE)) {}
    frame[0].x += 100; frame[1].x += 100;
    expect(touchpad_motion_apply(2, frame, pad_w, pad_h),
           "the second packet did not move the view");
    expect(test_render_composite_count() == paints + 1,
           "the burst painted %d times, expected one paint",
           test_render_composite_count() - paints);

    UINT dpi = window_dpi();
    /* Both fingers travelled 200 pad units: the pan is that average delta. */
    long long moved = (touchpad_coord_millipixels(300, pad_w, 900.0, dpi)
                     - touchpad_coord_millipixels(100, pad_w, 900.0, dpi)) / 1000;
    expect(test_display_rect().x0 == before.x0 + (int)moved,
           "the deferred packets only moved the view by %d pixels",
           test_display_rect().x0 - before.x0);

    /* A packet that changes nothing paints nothing. */
    touchpad_motion_apply(2, frame, pad_w, pad_h);
    expect(test_render_composite_count() == paints + 1, "an idle packet repainted the view");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.48 */

/* The touchpad hook follows the pointer: a leave closes it, a move back over
   the window opens it again. */
static void t7_48_touchpad_hook_follows_the_pointer(void)
{
    Frame* f = test_scene("seed8.png", 800, 600);
    HWND hwnd = window_handle();

    PostMessageW(hwnd, WM_MOUSELEAVE, 0, 0);
    test_input_pump();
    expect(!test_touchpad_hook_is_open(), "the hook stayed open after the pointer left");

    test_ui_mouse_move(400, 300);
    expect(test_touchpad_hook_is_open(), "the pointer on the window did not open the hook");

    test_ui_mouse_move(410, 310);
    expect(test_touchpad_hook_is_open(), "a second move closed the hook");

    PostMessageW(hwnd, WM_MOUSELEAVE, 0, 0);
    test_input_pump();
    expect(!test_touchpad_hook_is_open(), "the hook is open at the end of the test");

    test_close_scene(f);
}

/* ------------------------------------------------------ registration */

const Test phase7_input_tests[] = {
    { "T7.15", "click plays/pauses, right-click opens the menu", t7_15_click_and_right_click },
    { "T7.16", "a menu item runs the same command as the key", t7_16_menu_equals_key },
    { "T7.17", "controls are laid out inside the band", t7_17_controls_fit_the_band },
    { "T7.18", "a narrow window drops what does not fit", t7_18_narrow_window },
    { "T7.19", "seek and volume are real track bars", t7_19_seek_and_volume },
    { "T7.20", "the play/pause button mirrors the playing state", t7_20_play_pause_button },
    { "T7.21", "a pause survives the preview-to-media promotion", t7_21_pause_survives_preview_promotion },
    { "T7.22", "a disabled or dropped control dispatches nothing", t7_22_unusable_controls_dispatch_nothing },
    { "T7.23", "the press/double-click/release pair only toggles fullscreen", t7_23_double_click_is_fullscreen_only },
    { "T7.24", "a click inside the band is not a click on the media", t7_24_band_click_is_not_a_media_click },
    { "T7.25", "a release without a press is not a click", t7_25_release_without_press },
    { "T7.26", "a bar click returns the focus to the window", t7_26_focus_returns_to_the_window_after_a_bar_click },
    { "T7.37", "two fingers pan with their average pad motion", t7_37_two_finger_pan },
    { "T7.38", "sub-pixel pad motion accumulates", t7_38_pan_accumulates_below_a_pixel },
    { "T7.39", "spread and pinch zoom by exact factors", t7_39_spread_and_pinch_zoom },
    { "T7.40", "motion needs exactly two pressed contacts", t7_40_motion_needs_exactly_two_contacts },
    { "T7.41", "the wheel is ignored while two fingers are down", t7_41_wheel_is_ignored_during_a_gesture },
    { "T7.42", "a pinch zooms about the fingers' midpoint", t7_42_pinch_zooms_about_the_finger_midpoint },
    { "T7.43", "the zoom anchor follows the fingers", t7_43_zoom_anchor_follows_the_fingers },
    { "T7.44", "a burst of packets repaints once", t7_44_repaint_waits_for_the_last_packet },
    { "T7.48", "the touchpad hook follows the pointer", t7_48_touchpad_hook_follows_the_pointer },
    { "T7.50", "a double-click on a bar button runs its command twice", t7_50_bar_button_double_click_runs_twice },
    { NULL, NULL, NULL },   /* end of table */
};
