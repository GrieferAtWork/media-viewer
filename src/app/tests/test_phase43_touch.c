#include "../application_windows.h"
#include "../definc.h"
//
#include "../stubs.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase43_touch.h"
#include "test_phase42_helpers.h"

#include "../config.h"
#include "../input.h"
#include "../media.h"
#include "../render.h"
#include "../split.h"
#include "../touchscreen.h"
#include "../transform.h"
#include "../ui_bar.h"
#include "../vieworder.h"
#include "../window.h"

#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 43: the fingers on a touchscreen. Contacts reach the window as
 * WM_POINTER messages; their motion pans the view and the change of their
 * distance zooms it. doc/touchscreen.md.
 * -------------------------------------------------------------------------- */

/* A window with a 100%-zoomed media on it and the touch state cleared. */
static Frame* touch_scene(Window* win, int w, int h)
{
    require_fixture_seed8_png();
    Frame* f = test_scene(win, "seed8.png", w, h);
    transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    test_touchscreen_reset(window_touchscreen(win));
    return f;
}

/* One pointer message for contact `id` on `hwnd`: the flags say whether it is in
 * contact, the point is in that window's client coordinates. Pointer messages are
 * made by the system, so the suite sends them instead of posting them. */
static void touch_send_on(Window* win, HWND hwnd, UINT message, ULONG id, DWORD flags, int x, int y)
{
    expect(hwnd != NULL, "there is no window to send a pointer message to");

    POINT screen = { x, y };
    expect(app_ClientToScreen(test_app(), hwnd, &screen) != FALSE,
           "the client point (%d,%d) is not on screen", x, y);

    test_ui_send_pointer(win, hwnd, message, MAKEWPARAM(id, flags), MAKELPARAM(screen.x, screen.y));
}

static void touch_send(Window* win, UINT message, ULONG id, DWORD flags, int x, int y)
{
    touch_send_on(win, window_handle(win), message, id, flags, x, y);
}

static void touch_down(Window* win, ULONG id, int x, int y)
{
    touch_send(win, WM_POINTERDOWN, id,
               POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, x, y);
}

static void touch_move(Window* win, ULONG id, int x, int y)
{
    touch_send(win, WM_POINTERUPDATE, id,
               POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, x, y);
}

static void touch_up(Window* win, ULONG id, int x, int y)
{
    touch_send(win, WM_POINTERUP, id, POINTER_MESSAGE_FLAG_INRANGE, x, y);
}

/* -------------------------------------------------------------- T43.1 */

/* A finger pressed on the window is a contact; the window keeps count of them. */
static void t43_1_contacts_are_tracked(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 200);
    expect(test_touch_contact_count(window_touchscreen(win)) == 1,
           "the finger that touched the window is not a contact");

    touch_down(win, 2, 300, 200);
    expect(test_touch_contact_count(window_touchscreen(win)) == 2,
           "the second finger is not a contact");

    touch_up(win, 1, 200, 200);
    expect(test_touch_contact_count(window_touchscreen(win)) == 1,
           "the contact that broke contact is still counted");

    touch_up(win, 2, 300, 200);
    expect(test_touch_contact_count(window_touchscreen(win)) == 0,
           "no finger is down but a contact is still counted");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.2 */

/* One finger drags the view with it. */
static void t43_2_one_finger_pans(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 200);
    MediaRect before = test_display_rect(win);

    touch_move(win, 1, 260, 240);
    MediaRect after = test_display_rect(win);

    expect(after.x0 == before.x0 + 60, "the finger moved right by 60 and the media moved by %d",
           after.x0 - before.x0);
    expect(after.y0 == before.y0 + 40, "the finger moved down by 40 and the media moved by %d",
           after.y0 - before.y0);

    touch_up(win, 1, 260, 240);
    expect(test_display_rect(win).x0 == after.x0, "lifting the finger moved the view");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.3 */

/* Two fingers drag the view by the average of their motion. The two contacts
 * here end up as far apart as they started, so the pinch is a factor of 1 and
 * only the pan shows. */
static void t43_3_two_fingers_pan_by_their_average(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 300);
    touch_down(win, 2, 400, 300);             /* 200 apart */
    MediaRect before = test_display_rect(win);

    touch_move(win, 1, 300, 300);             /* +100, 0 */
    touch_move(win, 2, 300, 500);             /* -100, +200 */
    MediaRect after = test_display_rect(win);

    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 1 && zd == 1, "the pinch zoomed to %lld/%lld", zn, zd);

    expect(after.x0 == before.x0, "the fingers moved the media %d pixels sideways",
           after.x0 - before.x0);
    expect(after.y0 == before.y0 + 100, "the fingers moved the media %d pixels down",
           after.y0 - before.y0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.4 */

/* Motion under a pixel is carried to the next contact update instead of being
 * rounded away, so a slow slide keeps moving the media. */
static void t43_4_pan_accumulates_below_a_pixel(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 100, 300);
    touch_down(win, 2, 900, 300);             /* 800 apart: the pinch stays under a pixel */
    MediaRect before = test_display_rect(win);

    for (int i = 1; i <= 4; ++i) {
        touch_move(win, 1, 100 + i, 300);    /* one pixel per step */
        touch_move(win, 2, 900,     300);    /* the other finger stays put */

        MediaRect now = test_display_rect(win);
        int want = i / 2;                    /* the average of one pixel and nothing */
        expect(now.x0 == before.x0 + want,
               "after %d contacts the media is at %d, expected %d", i, now.x0, before.x0 + want);
    }

    expect(before.x0 + 4 / 2 > before.x0, "four one-pixel motions never moved the media");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.5 */

/* Spreading two fingers zooms in by the ratio of their distances, pinching
 * zooms out by the same ratio inverted. */
static void t43_5_spread_and_pinch_zoom(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    config_set(window_config(win), "zoom-step", "50");   /* a factor never consults the step */

    touch_down(win, 1, 200, 300);
    touch_down(win, 2, 400, 300);          /* 200 apart */

    touch_move(win, 2, 600, 300);          /* 400 apart: a factor of 2 */
    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 2 && zd == 1, "spreading by a half gives %lld/%lld", zn, zd);

    touch_move(win, 2, 400, 300);         /* back to 200 apart: exactly 100% again */
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 1 && zd == 1, "the matching pinch gives %lld/%lld", zn, zd);

    MediaRect back = test_display_rect(win);
    expect(back.dw == 8 && back.dh == 8, "the round trip left the media at %dx%d", back.dw, back.dh);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.6 */

/* The pinch is held about the fingers' midpoint: the media point under that
 * point stays under it. */
static void t43_6_pinch_zooms_about_the_finger_midpoint(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    config_set(window_config(win), "zoom-step", "50");

    /* The media is 8x8 at 100%, centred in the display area. */
    MediaRect view = test_display_rect(win);
    int anchor_x = view.x0 + view.dw / 2;
    int anchor_y = view.y0 + view.dh / 2;

    touch_down(win, 1, anchor_x - 100, anchor_y);
    touch_down(win, 2, anchor_x + 100, anchor_y);

    touch_move(win, 1, anchor_x - 200, anchor_y);   /* spread: the distance doubles */
    touch_move(win, 2, anchor_x + 200, anchor_y);

    MediaRect grown = test_display_rect(win);
    expect(grown.dw == 16 && grown.dh == 16, "the spread zoomed to %dx%d", grown.dw, grown.dh);
    expect(grown.x0 + grown.dw / 2 == anchor_x && grown.y0 + grown.dh / 2 == anchor_y,
           "the spread moved the point between the fingers to (%d,%d), expected (%d,%d)",
           grown.x0 + grown.dw / 2, grown.y0 + grown.dh / 2, anchor_x, anchor_y);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.7 */

/* Motion needs one or two fingers: three of them move nothing. */
static void t43_7_three_fingers_move_nothing(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 200);
    touch_down(win, 2, 400, 200);
    touch_down(win, 3, 600, 200);
    MediaRect before = test_display_rect(win);

    touch_move(win, 1, 260, 260);
    touch_move(win, 2, 460, 260);
    touch_move(win, 3, 660, 260);

    MediaRect after = test_display_rect(win);
    expect(after.x0 == before.x0 && after.y0 == before.y0,
           "three fingers moved the media to (%d,%d)", after.x0 - before.x0, after.y0 - before.y0);

    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 1 && zd == 1, "three fingers zoomed to %lld/%lld", zn, zd);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.8 */

/* A pointer that is not in contact - a hover - moves nothing, and a finger that
 * lifts ends the gesture the moment it does. */
static void t43_8_hovering_and_lifted_pointers(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_send(win, WM_POINTERENTER, 1, POINTER_MESSAGE_FLAG_INRANGE, 200, 200);
    MediaRect before = test_display_rect(win);
    expect(test_touch_contact_count(window_touchscreen(win)) == 0,
           "a pointer that is not in contact counts as a finger down");
    expect(test_display_rect(win).x0 == before.x0, "a hover moved the view");

    touch_down(win, 1, 200, 200);
    touch_down(win, 2, 400, 200);
    touch_move(win, 1, 260, 200);
    touch_move(win, 2, 460, 200);
    expect(test_display_rect(win).x0 == before.x0 + 60,
           "two fingers panned %d pixels", test_display_rect(win).x0 - before.x0);

    touch_up(win, 2, 460, 200);
    expect(test_touch_contact_count(window_touchscreen(win)) == 1,
           "the lifted finger is still a contact");

    MediaRect one = test_display_rect(win);
    touch_move(win, 1, 320, 200);                 /* the finger left on its own: +60 */
    expect(test_display_rect(win).x0 == one.x0 + 60,
           "the remaining finger panned %d pixels", test_display_rect(win).x0 - one.x0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.9 */

/* A burst of contact updates moves the view many times but paints it once: the
 * repaint waits while the burst still owes packets. A test run cannot leave a
 * pointer message in a window's queue - the system makes those - so the packets
 * still to come are named on the gesture. */
static void t43_9_repaint_waits_for_the_last_contact(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 200);
    int paints = test_render_composite_count(window_render(win));
    MediaRect before = test_display_rect(win);

    Gesture* gesture = &window_touchscreen(win)->_gesture;
    for (int x = 240; x <= 440; x += 40) {
        /* Six packets: the paint is held back for the ones still to follow. */
        test_gesture_hold_packets(gesture, (440 - x) / 40);
        touch_move(win, 1, x, 200);
    }

    expect(test_display_rect(win).x0 == before.x0 + 240,
           "the burst moved the media by %d pixels", test_display_rect(win).x0 - before.x0);
    expect(test_render_composite_count(window_render(win)) == paints + 1,
           "the burst painted %d times, expected one paint",
           test_render_composite_count(window_render(win)) - paints);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.10 */

/* A finger on the media pane reaches the window that owns the pane: the pointer
 * messages keep their screen position, so the contact lands where the finger is. */
static void t43_10_a_finger_on_the_pane_pans_the_media(Window* win)
{
    gpu_on(win);
    Frame* f = touch_scene(win, 600, 400);

    HWND pane = gpu_window(pane_of(win));
    expect(pane != NULL, "the media pane has no window to receive a finger");
    if (!pane) { test_frame_free(f); return; }

    touch_send_on(win, pane, WM_POINTERDOWN, 1,
                  POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, 50, 50);
    MediaRect before = test_display_rect(win);

    touch_send_on(win, pane, WM_POINTERUPDATE, 1,
                  POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, 110, 90);

    MediaRect after = test_display_rect(win);
    expect(after.x0 == before.x0 + 60 && after.y0 == before.y0 + 40,
           "a finger on the pane moved the media to (%d,%d)",
           after.x0 - before.x0, after.y0 - before.y0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.11 */

/* A finger that lifted is gone: the next finger to touch pans by its own motion,
 * and so does every finger after it. */
static void t43_11_lifted_fingers_do_not_stay_down(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    for (ULONG id = 1; id <= 3; ++id) {
        touch_down(win, id, 200, 200);
        MediaRect before = test_display_rect(win);

        touch_move(win, id, 260, 240);              /* one finger: +60, +40 */
        MediaRect after = test_display_rect(win);
        expect(after.x0 == before.x0 + 60 && after.y0 == before.y0 + 40,
               "finger %lu moved the media to (%d,%d)",
               id, after.x0 - before.x0, after.y0 - before.y0);

        long long zn, zd;
        transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
        expect(zn == 1 && zd == 1, "finger %lu alone zoomed to %lld/%lld", id, zn, zd);

        touch_up(win, id, 260, 240);
        expect(test_touch_contact_count(window_touchscreen(win)) == 0,
               "finger %lu lifted but is still a contact", id);
    }

    test_frame_free(f);
}

/* A finger pressed and lifted at the same point: a tap. */
static void touch_tap(Window* win, ULONG id, int x, int y)
{
    touch_down(win, id, x, y);
    touch_up(win, id, x, y);
}

/* The middle of the display area, in client pixels. */
static void display_middle(Window* win, int* x, int* y)
{
    BarAreas areas;
    test_client_areas(win, &areas);
    *x = (areas.display.left + areas.display.right) / 2;
    *y = (areas.display.top + areas.display.bottom) / 2;
}

/* -------------------------------------------------------------- T43.12 */

/* A finger that comes down and up on the media without moving is a tap, so
 * whatever the config binds to `tap_on_display` runs. */
static void t43_12_a_tap_on_the_display_runs_its_binding(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    config_set(window_config(win), "bind-fullscreen", "tap_on_display");

    int x, y;
    display_middle(win, &x, &y);
    touch_tap(win, 1, x, y);

    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 1,
           "the tap ran the fullscreen command %d times",
           test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN));

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.13 */

/* The second tap at the same spot is a tap and a double tap, the way a mouse
 * double-click is a click of its second press too. */
static void t43_13_two_taps_at_one_spot_pair(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-zoom-cycle", "tap_on_display");
    config_set(cfg, "bind-fullscreen", "double_tap_on_display");

    int x, y;
    display_middle(win, &x, &y);

    touch_tap(win, 1, x, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1, "the first tap was no tap");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 0,
           "one tap alone counted as a double tap");

    touch_tap(win, 2, x, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 2, "the second tap was no tap");
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 1,
           "the pair of taps was no double tap");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.14 */

/* Two taps far apart are two taps, not a pair. */
static void t43_14_taps_far_apart_are_not_a_pair(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-zoom-cycle", "tap_on_display");
    config_set(cfg, "bind-fullscreen", "double_tap_on_display");

    int x, y;
    display_middle(win, &x, &y);

    touch_tap(win, 1, x - 300, y);
    touch_tap(win, 2, x + 300, y);

    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 2,
           "only %d of the two distant taps ran as a tap",
           test_input_command_exec_count(win, CMD_ZOOM_CYCLE));
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 0,
           "two taps 600 pixels apart counted as a double tap");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.15 */

/* A finger that travelled is a drag: it pans, it does not tap. */
static void t43_15_a_dragged_finger_is_no_tap(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    config_set(window_config(win), "bind-fullscreen", "tap_on_display");

    int x, y;
    display_middle(win, &x, &y);
    MediaRect before = test_display_rect(win);

    touch_down(win, 1, x, y);
    touch_move(win, 1, x + 100, y);
    touch_up(win, 1, x + 100, y);

    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 0,
           "the finger that moved 100 pixels tapped");
    expect(test_display_rect(win).x0 == before.x0 + 100,
           "the drag moved the media by %d pixels", test_display_rect(win).x0 - before.x0);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.16 */

/* A tap in the control-bar band is a tap, but not one on the display: the band
 * is UI, not media. */
static void t43_16_a_tap_in_the_band_is_not_on_the_display(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "control-bar-visibility", "always");
    config_set(cfg, "bind-fullscreen", "tap_on_display");
    config_set(cfg, "bind-zoom-cycle", "tap");
    ui_invalidate(window_render(win));

    BarAreas areas;
    test_client_areas(win, &areas);
    expect(areas.band.right > areas.band.left, "the control bar has no band");

    touch_tap(win, 1, (areas.band.left + areas.band.right) / 2,
                      (areas.band.top + areas.band.bottom) / 2);

    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 0,
           "a tap in the band counted as a tap on the display");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the tap in the band was no tap at all");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.17 */

/* A media file and its description beside it are one unit: two taps on the
 * separator between them are the double tap of the split divider. */
static void t43_17_a_double_tap_on_the_split_divider(Window* win)
{
    require_fixture_pair_png();
    require_fixture_pair_txt();

    char* media = fixture_path("pair.png");
    char* text  = fixture_path("pair.txt");
    const char* order[2] = { media, text };

    window_set_size(win, 800, 600);
    vo_seed(window_view_order(win), order, 2, media);
    render_show(window_render(win), media);
    test_split_wait_loaded(render_split(window_render(win)));
    for (int i = 0; i < 4; ++i) ui_invalidate(window_render(win));
    free(media);
    free(text);

    expect(split_active(render_split(window_render(win))), "the pair is not a unit: %s",
           test_split_side_b_error(render_split(window_render(win))));
    test_touchscreen_reset(window_touchscreen(win));
    config_set(window_config(win), "bind-auto-separator", "double_tap_on_split_divider");

    BarAreas areas;
    test_client_areas(win, &areas);

    int divider_y = (areas.display.top + areas.display.bottom) / 2;
    int divider_x = 0;
    bool found = false;
    for (int x = areas.display.left; x < areas.display.right; ++x)
        if (split_separator_grab(render_split(window_render(win)), x, divider_y)) {
            divider_x = x;
            found = true;
            break;
        }
    expect(found, "the separator holds no finger");

    touch_send_on(win, window_handle(win), WM_POINTERDOWN, 1,
                  POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON,
                  divider_x, divider_y);
    touch_send_on(win, window_handle(win), WM_POINTERUP, 1, POINTER_MESSAGE_FLAG_INRANGE,
                  divider_x, divider_y);
    expect(test_input_command_exec_count(win, CMD_AUTO_SEPARATOR) == 0,
           "a single tap on the divider placed the separator");

    touch_send_on(win, window_handle(win), WM_POINTERDOWN, 2,
                  POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON,
                  divider_x, divider_y);
    touch_send_on(win, window_handle(win), WM_POINTERUP, 2, POINTER_MESSAGE_FLAG_INRANGE,
                  divider_x, divider_y);
    expect(test_input_command_exec_count(win, CMD_AUTO_SEPARATOR) == 1,
           "the double tap on the divider ran the command %d times",
           test_input_command_exec_count(win, CMD_AUTO_SEPARATOR));
}

/* -------------------------------------------------------------- T43.18 */

/* The pairing distance is the system's double-click rectangle at the window's
 * dpi: a tap inside it pairs with the previous one, a tap outside it does not. */
static void t43_18_the_double_tap_distance_is_the_double_click_rectangle(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    int half_w = GetSystemMetricsForDpi(SM_CXDOUBLECLK, window_dpi(win)) / 2;
    config_set(cfg, "bind-zoom-cycle", "tap_on_display");
    config_set(cfg, "bind-fullscreen", "double_tap_on_display");

    int x, y;
    display_middle(win, &x, &y);

    touch_tap(win, 1, x, y);
    touch_tap(win, 2, x + half_w, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 2,
           "only %d of the two taps ran as a tap",
           test_input_command_exec_count(win, CMD_ZOOM_CYCLE));
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 1,
           "taps %d pixels apart, inside the rectangle, were no pair", half_w);

    touch_tap(win, 3, x + 2 * half_w + 2, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 3,
           "only %d of the three taps ran as a tap",
           test_input_command_exec_count(win, CMD_ZOOM_CYCLE));
    expect(test_input_command_exec_count(win, CMD_TOGGLE_FULLSCREEN) == 1,
           "a tap %d pixels beyond the rectangle counted as a pair", half_w + 2);

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.19 */

/* The display area splits into quarters: a tap in the first quarter runs the
 * binding for that quarter, one in the last the binding for that one, and a tap
 * anywhere else the plain display binding. */
static void t43_19_quarter_taps_run_their_own_bindings(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-zoom-in",   "tap_on_display_left_quarter");
    config_set(cfg, "bind-zoom-out",  "tap_on_display_right_quarter");
    config_set(cfg, "bind-explorer",  "tap_on_display");

    BarAreas areas;
    test_client_areas(win, &areas);
    int w = areas.display.right - areas.display.left;
    int y = (areas.display.top + areas.display.bottom) / 2;
    expect(w >= 16, "the display area is only %d pixels wide", w);

    touch_tap(win, 1, areas.display.left, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == 1,
           "the tap in the first quarter ran no quarter binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == 0,
           "the first-quarter tap fell back to the display binding");

    touch_tap(win, 2, areas.display.left + w / 2, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == 1,
           "the tap in the middle ran the first-quarter binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == 1,
           "the tap in the middle ran no display binding");

    touch_tap(win, 3, areas.display.right - 1, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_OUT) == 1,
           "the tap in the last quarter ran no quarter binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == 1,
           "the last-quarter tap fell back to the display binding");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.20 */

/* A quarter with nothing bound to it is a display tap like any other. */
static void t43_20_an_unbound_quarter_is_a_plain_display_tap(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-prev", "left");               /* the quarter trigger is gone */
    config_set(cfg, "bind-zoom-cycle", "tap_on_display");

    BarAreas areas;
    test_client_areas(win, &areas);
    int prev_before = test_input_command_exec_count(win, CMD_PREV);

    touch_tap(win, 1, areas.display.left, (areas.display.top + areas.display.bottom) / 2);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before,
           "the unbound quarter still ran a binding");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the quarter tap did not coalesce into the display tap");

    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.21 */

/* A quarter binding whose command cannot run right now leaves the gesture to the
 * area above it: Prev with no neighbour gives way to the display tap. */
static void t43_21_a_quarter_tap_whose_command_cannot_run_falls_back(Window* win)
{
    require_fixture_seed64_png();
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-zoom-cycle", "tap_on_display");   /* bind-prev keeps its quarter tap */

    char* only  = fixture_path("seed8.png");
    char* other = fixture_path("seed64.png");

    BarAreas areas;
    test_client_areas(win, &areas);
    int x = areas.display.left;
    int y = (areas.display.top + areas.display.bottom) / 2;

    const char* one[1] = { only };
    vo_seed(window_view_order(win), one, 1, only);          /* nothing before it */

    int prev_before = test_input_command_exec_count(win, CMD_PREV);
    touch_tap(win, 1, x, y);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before,
           "Prev ran with no predecessor");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the quarter tap did not coalesce into the display tap");

    const char* two[2] = { other, only };
    vo_seed(window_view_order(win), two, 2, only);          /* a predecessor now */

    touch_tap(win, 2, x, y);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 1,
           "Prev did not run once a predecessor existed");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the display tap ran again after the quarter took over");

    free(only);
    free(other);
    test_frame_free(f);
}

/* -------------------------------------------------------------- T43.22 */

/* The middle half of the display - what the two quarters leave over - is an area
 * of its own: a double tap there runs the center-half binding and nothing above
 * it; one in a quarter stays in that quarter. */
static void t43_22_the_center_half_is_its_own_area(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);
    Config* cfg = window_config(win);
    config_set(cfg, "bind-fullscreen", "none");
    config_set(cfg, "bind-zoom-in",    "double_tap_on_display_left_quarter");
    config_set(cfg, "bind-zoom-out",   "double_tap_on_display_right_quarter");
    config_set(cfg, "bind-zoom-cycle", "double_tap_on_display_center_half");
    config_set(cfg, "bind-explorer",   "double_tap_anywhere");

    BarAreas areas;
    test_client_areas(win, &areas);
    int w = areas.display.right - areas.display.left;
    int y = (areas.display.top + areas.display.bottom) / 2;
    expect(w >= 16, "the display area is only %d pixels wide", w);

    touch_tap(win, 1, areas.display.left + w / 2, y);
    touch_tap(win, 2, areas.display.left + w / 2, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the double tap in the middle half ran no center-half binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == 0,
           "the center-half double tap fell back to the anywhere binding");

    touch_tap(win, 3, areas.display.left, y);
    touch_tap(win, 4, areas.display.left, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_IN) == 1,
           "the double tap in the first quarter ran no quarter binding");
    expect(test_input_command_exec_count(win, CMD_ZOOM_CYCLE) == 1,
           "the first-quarter double tap ran the center-half binding");

    touch_tap(win, 5, areas.display.right - 1, y);
    touch_tap(win, 6, areas.display.right - 1, y);
    expect(test_input_command_exec_count(win, CMD_ZOOM_OUT) == 1,
           "the double tap in the last quarter ran no quarter binding");
    expect(test_input_command_exec_count(win, CMD_SHOW_IN_EXPLORER) == 0,
           "the quarter double tap ran the anywhere binding");

    test_frame_free(f);
}

const Test phase43_touch_tests[] = {
    INTEGRATION_TEST("T43.1", "touch contacts are tracked",                         t43_1_contacts_are_tracked),
    INTEGRATION_TEST("T43.2", "one finger pans the view with its motion",           t43_2_one_finger_pans),
    INTEGRATION_TEST("T43.3", "two fingers pan by the average of their motion",     t43_3_two_fingers_pan_by_their_average),
    INTEGRATION_TEST("T43.4", "pan motion below a pixel is carried over",           t43_4_pan_accumulates_below_a_pixel),
    INTEGRATION_TEST("T43.5", "spreading fingers zoom in, pinching zooms out",      t43_5_spread_and_pinch_zoom),
    INTEGRATION_TEST("T43.6", "the pinch is held about the fingers' midpoint",      t43_6_pinch_zooms_about_the_finger_midpoint),
    INTEGRATION_TEST("T43.7", "three fingers move nothing",                         t43_7_three_fingers_move_nothing),
    INTEGRATION_TEST("T43.8", "a hover is no finger, a lifted one ends the pinch",  t43_8_hovering_and_lifted_pointers),
    INTEGRATION_TEST("T43.9", "a burst of contacts repaints once",                  t43_9_repaint_waits_for_the_last_contact),
    REAL_INTEGRATION_TEST("T43.10", "a finger on the media pane pans the media",   t43_10_a_finger_on_the_pane_pans_the_media),
    INTEGRATION_TEST("T43.11", "a lifted finger stops being a contact",            t43_11_lifted_fingers_do_not_stay_down),
    INTEGRATION_TEST("T43.12", "a tap on the display runs its binding",            t43_12_a_tap_on_the_display_runs_its_binding),
    INTEGRATION_TEST("T43.13", "two taps at one spot pair into a double tap",      t43_13_two_taps_at_one_spot_pair),
    INTEGRATION_TEST("T43.14", "taps far apart are not a pair",                    t43_14_taps_far_apart_are_not_a_pair),
    INTEGRATION_TEST("T43.15", "a dragged finger is no tap",                       t43_15_a_dragged_finger_is_no_tap),
    INTEGRATION_TEST("T43.16", "a tap in the band is not on the display",          t43_16_a_tap_in_the_band_is_not_on_the_display),
    REAL_INTEGRATION_TEST("T43.17", "a double tap on the split divider",           t43_17_a_double_tap_on_the_split_divider),
    INTEGRATION_TEST("T43.18", "the double-tap distance is the double-click rect",  t43_18_the_double_tap_distance_is_the_double_click_rectangle),
    INTEGRATION_TEST("T43.19", "quarter taps run their own bindings",                t43_19_quarter_taps_run_their_own_bindings),
    INTEGRATION_TEST("T43.20", "an unbound quarter is a plain display tap",          t43_20_an_unbound_quarter_is_a_plain_display_tap),
    INTEGRATION_TEST("T43.21", "a quarter tap whose command cannot run falls back",  t43_21_a_quarter_tap_whose_command_cannot_run_falls_back),
    INTEGRATION_TEST("T43.22", "the middle half of the display is its own area",     t43_22_the_center_half_is_its_own_area),
    TEST_TABLE_END
};
