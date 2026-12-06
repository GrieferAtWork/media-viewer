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
#include "../input.h"
#include "../config.h"
#include "../vieworder.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 7, the input half: what a click, a double-click and a stray release do,
   the media-specific controls, the seek/volume bars and the play state. The bar
   layout and its buttons are in test_phase7.c; register_phase7_tests() registers
   these tests too.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.15 */

/* A single click on the media plays or pauses it - and is a no-op for a still
   image. A right click opens the menu. */
static void t7_15_click_and_right_click(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("seed8.png", 800, 300);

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
    Frame* f = p7_open_media("seed16.png", 300, 300);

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
    p7_bar_always();
    Frame* f = p7_open_media("seed64.png", 800, 600);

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
    Frame* f = p7_open_media_logical("seed8.png", 130, 120);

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
    window_set_size_logical(600, 120);
    ui_invalidate();
    expect(ui_bar_control_shown("zoomfit") == 1, "the zoom control did not return when the bar grew wider");
    expect(ui_bar_control_shown("zoomout") == 1, "Zoom-out did not return with the wider band");

    /* The commands behind the dropped controls still work from the keyboard. */
    config_set("zoom-step", "1");
    window_set_size_logical(130, 120);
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
    p7_bar_always();
    Frame* f = p7_open_media("media100x50.ppm", 800, 300);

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

    /* A reversed range is normalised: the bar and the control keep the same
       thumb position instead of disagreeing about it. */
    ui_bar_set_seek_range(100, 0);
    ui_bar_set_seek(30);
    expect(ui_bar_seek_position() == 30, "a reversed range put the seek at %d",
           ui_bar_seek_position());
    expect((int)SendMessageW(seek, SBM_GETPOS, 0, 0) == 30,
           "the seek thumb is at %d after a reversed range",
           (int)SendMessageW(seek, SBM_GETPOS, 0, 0));

    /* A wider range with a thumb that has not moved is still a change, and the
       control's own range follows the bar's. SBM_GETRANGE is the only way to read
       it: GetScrollRange answers with the empty range of a scroll-bar-less window. */
    ui_bar_set_seek_range(0, 200);
    int rmin = 0, rmax = 0;
    SendMessageW(seek, SBM_GETRANGE, (WPARAM)&rmin, (LPARAM)&rmax);
    expect(rmin == 0 && rmax == 200, "the seek control's range is %d..%d, expected 0..200",
           rmin, rmax);
    expect((int)SendMessageW(seek, SBM_GETPOS, 0, 0) == 30,
           "the wider range moved the thumb to %d", (int)SendMessageW(seek, SBM_GETPOS, 0, 0));

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.20 */

/* The play/pause button reads what the media is doing, and clicking it flips
   that state. */
static void t7_20_play_pause_button(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("media100x50.ppm", 800, 300);
    ui_bar_media_animated(1);
    ui_invalidate();

    expect(ui_bar_playing() == config()->autoplay,
           "a freshly loaded animation is %d, autoplay says %d",
           ui_bar_playing(), config()->autoplay);

    char* label = p7_control_text("playpause");
    expect(strcmp(label, config()->autoplay ? "Pause" : "Play") == 0,
           "the play/pause button reads \"%s\" while playing=%d", label, ui_bar_playing());
    free(label);

    ui_click_button(ui_bar_control("playpause"));
    ui_invalidate();
    expect(ui_bar_playing() == 0, "clicking Pause did not pause");
    label = p7_control_text("playpause");
    expect(strcmp(label, "Play") == 0, "after pausing the button reads \"%s\"", label);
    free(label);

    ui_click_button(ui_bar_control("playpause"));
    ui_invalidate();
    expect(ui_bar_playing() == 1, "clicking Play did not resume");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.21 */

/* Pausing an animation that is still loading is not undone when its embedded
   preview is replaced by the full picture: only a different file restarts the
   playing state. */
static void t7_21_pause_survives_preview_promotion(void)
{
    p7_bar_always();
    window_set_size_logical(800, 600);
    char* path = fixture_path("exif_thumb.jpg");
    Request* id = media_load_request(path);
    free(path);

    expect(id != NULL, "the request was not queued");
    expect(loader_wait_thumbnail(id, 2000), "exif_thumb.jpg handed over no preview");
    ui_invalidate();
    expect(media_displayed_is_preview(), "the preview was not applied");

    ui_bar_media_animated(1);     /* the bar may offer Play/Pause for it */
    ui_bar_set_playing(0);
    expect(ui_bar_playing() == 0, "the pause was not recorded");

    expect(loader_wait_terminal(id, 3000), "the full decode never finished");
    ui_invalidate();
    expect(!media_displayed_is_preview(), "the full media did not replace the preview");
    expect(ui_bar_playing() == 0,
           "promoting the preview of the same file reset the playing state to %d",
           ui_bar_playing());

    /* A different file does restart it. */
    char* other = fixture_path("seed8.png");
    media_load(other);
    free(other);
    ui_invalidate();
    expect(ui_bar_playing() == config()->autoplay,
           "a new file did not restart play/pause from the autoplay config");

    test_close_scene(frame_capture());
}

/* -------------------------------------------------------------- T7.22 */

/* What the bar cannot use dispatches nothing: a disabled or dropped control is
   not a command, so even the WM_COMMAND its button would send has no effect. */
static void t7_22_unusable_controls_dispatch_nothing(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("seed8.png", 800, 600);

    char* a = fixture_path("seed8.png");
    char* b = fixture_path("seed16.png");
    const char* order[2] = { a, b };
    vo_seed(order, 2, a);      /* at the first item: no neighbour before it */
    free(a); free(b);

    int prev_id = UI_BAR_CONTROL_ID(SLOT_PREV);

    config_set("loop-vieworder", "false");
    ui_invalidate();
    expect(ui_bar_control_shown("prev") == 1, "Prev is not on the band");
    expect(ui_bar_control_enabled("prev") == 0, "Prev is enabled with no neighbour");
    expect(ui_bar_command_for_id(prev_id) == CMD_NONE,
           "a disabled Prev still carries command %d",
           ui_bar_command_for_id(prev_id));

    /* The very message the button would send: nothing happens. */
    int prev_moves = input_command_exec_count(CMD_PREV);
    PostMessageW(window_handle(), WM_COMMAND, MAKEWPARAM(prev_id, BN_CLICKED), 0);
    input_pump();
    expect(input_command_exec_count(CMD_PREV) == prev_moves,
           "the disabled Prev control still dispatched a navigation");

    /* Re-enabled: it carries its command again. */
    config_set("loop-vieworder", "true");
    ui_invalidate();
    expect(ui_bar_control_enabled("prev") == 1, "Prev stayed disabled with looping on");
    expect(ui_bar_command_for_id(prev_id) == CMD_PREV,
           "an enabled Prev carries command %d", ui_bar_command_for_id(prev_id));

    /* A control dropped from a narrow band carries none either. */
    window_set_size_logical(130, 120);
    ui_invalidate();
    expect(ui_bar_control_shown("zoomout") == 0, "the narrow band kept Zoom-out");
    expect(ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)) == CMD_NONE,
           "a dropped Zoom-out still carries command %d",
           ui_bar_command_for_id(UI_BAR_CONTROL_ID(SLOT_ZOOMOUT)));

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.23 */

/* The system reports a double-click as press, double-click, release. Both the
   double-click and its release are clicks, so the play/pause they each trigger
   cancels out: a double-click only changes fullscreen. */
static void t7_23_double_click_is_fullscreen_only(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("media100x50.ppm", 600, 400);
    ui_bar_media_animated(1);
    ui_invalidate();

    int fullscreen_before = window_is_fullscreen();
    int playing_before    = ui_bar_playing();
    int play_pause_before = input_command_exec_count(CMD_PLAY_PAUSE);

    ui_mouse_double_click(300, 100);   /* press, double-click, release */

    expect(window_is_fullscreen() != fullscreen_before,
           "the double-click did not toggle fullscreen");
    expect(input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before == 2,
           "the double-click ran play/pause %d times, expected twice",
           input_command_exec_count(CMD_PLAY_PAUSE) - play_pause_before);
    expect(ui_bar_playing() == playing_before,
           "a double-click left the media %d; it was %d",
           ui_bar_playing(), playing_before);

    ui_send_key(VK_ESCAPE);
    expect(window_is_fullscreen() == fullscreen_before, "ESC did not restore the window");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.24 */

/* The control-bar band is UI: a click inside it is not a click on the media and
   does not play or pause anything. */
static void t7_24_band_click_is_not_a_media_click(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("media100x50.ppm", 600, 400);
    ui_bar_media_animated(1);
    ui_invalidate();

    int cw = 0, ch = 0;
    window_get_client_size(&cw, &ch);
    int band_top = ui_bar_band_top(ch);
    expect(band_top > 0, "the bar is visible but has no band");

    int before = input_command_exec_count(CMD_PLAY_PAUSE);
    ui_mouse_click(cw - 2, band_top + 2);
    expect(input_command_exec_count(CMD_PLAY_PAUSE) == before,
           "a click inside the band played/paused the media");

    /* The same gesture above the band does. */
    ui_mouse_click(cw / 2, band_top / 2);
    expect(input_command_exec_count(CMD_PLAY_PAUSE) == before + 1,
           "a click on the media did not play/pause");

    test_close_scene(f);
}

/* -------------------------------------------------------------- T7.25 */

/* A release with no press ends nothing: it is not counted as a click and
   dispatches no command. */
static void t7_25_release_without_press(void)
{
    p7_bar_always();
    Frame* f = p7_open_media("media100x50.ppm", 600, 400);
    ui_bar_media_animated(1);
    ui_invalidate();

    int clicks_before  = input_click_count();
    int play_pause     = input_command_exec_count(CMD_PLAY_PAUSE);
    int playing        = ui_bar_playing();

    ui_mouse_up(300, 100);
    expect(input_click_count() == clicks_before,
           "a release with no press counted as %d click(s)",
           input_click_count() - clicks_before);
    expect(input_command_exec_count(CMD_PLAY_PAUSE) == play_pause,
           "a release with no press played/paused the media");
    expect(ui_bar_playing() == playing, "a release with no press changed the playing state");

    /* A press that does come first makes the release a click. */
    ui_mouse_down(300, 100);
    ui_mouse_up(300, 100);
    expect(input_click_count() == clicks_before + 1,
           "press+release counted %d clicks", input_click_count() - clicks_before);
    expect(input_command_exec_count(CMD_PLAY_PAUSE) == play_pause + 1,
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
    Frame* f = p7_open_media("seed8.png", 800, 600);

    HWND fullscreen = ui_bar_control("fullscreen");
    expect(fullscreen != NULL, "the fullscreen control does not exist");

    SetFocus(fullscreen);                        /* what a real click does */
    expect(GetFocus() == fullscreen, "the control did not take the focus");

    ui_click_button(ui_bar_control("fullscreen"));
    ui_invalidate();
    expect(GetFocus() == window_handle(),
           "the focus stayed on the bar control: keys would never reach the window");

    /* The window has the focus again, so a shortcut still runs. */
    int before = input_command_exec_count(CMD_ZOOM_CYCLE);
    ui_send_key('O');
    expect(input_command_exec_count(CMD_ZOOM_CYCLE) == before + 1,
           "the zoom shortcut did not run after a bar click");

    test_close_scene(f);
}

/* ------------------------------------------------------ registration */

void register_phase7_input_tests(void)
{
    test_register("T7.15", "click plays/pauses, right-click opens the menu", t7_15_click_and_right_click);
    test_register("T7.16", "a menu item runs the same command as the key",   t7_16_menu_equals_key);
    test_register("T7.17", "controls are laid out inside the band",          t7_17_controls_fit_the_band);
    test_register("T7.18", "a narrow window drops what does not fit",        t7_18_narrow_window);
    test_register("T7.19", "seek and volume are real scrollbars",            t7_19_seek_and_volume);
    test_register("T7.20", "the play/pause button mirrors the playing state",t7_20_play_pause_button);
    test_register("T7.21", "a pause survives the preview-to-media promotion", t7_21_pause_survives_preview_promotion);
    test_register("T7.22", "a disabled or dropped control dispatches nothing", t7_22_unusable_controls_dispatch_nothing);
    test_register("T7.23", "the press/double-click/release pair only toggles fullscreen", t7_23_double_click_is_fullscreen_only);
    test_register("T7.24", "a click inside the band is not a click on the media", t7_24_band_click_is_not_a_media_click);
    test_register("T7.25", "a release without a press is not a click",         t7_25_release_without_press);
    test_register("T7.26", "a bar click returns the focus to the window",      t7_26_focus_returns_to_the_window_after_a_bar_click);
}


