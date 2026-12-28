#include "../application_windows.h"
#include "../definc.h"
//
#include "../stubs.h"

#include "test_core.h"
#include "fixtures.h"
#include "test_phase43_touch.h"
#include "test_phase42_helpers.h"

#include "../config.h"
#include "../media.h"
#include "../render.h"
#include "../touchscreen.h"
#include "../transform.h"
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
 * contact, the point is in that window's client coordinates. */
static void touch_post_on(Window* win, HWND hwnd, UINT message, ULONG id, DWORD flags, int x, int y)
{
    expect(hwnd != NULL, "there is no window to post a pointer message to");

    POINT screen = { x, y };
    expect(app_ClientToScreen(test_app(), hwnd, &screen) != FALSE,
           "the client point (%d,%d) is not on screen", x, y);

    WPARAM wp = MAKEWPARAM(id, flags);
    expect(app_PostMessageW(test_app(), hwnd, message, wp, MAKELPARAM(screen.x, screen.y)) != FALSE,
           "the pointer message for contact %lu never reached the window", id);
    test_input_pump(win);
}

/* The same contact delivered straight to a window: the pane's procedure takes it
 * and hands it to the window it sits in. */
static void touch_send_on(Window* win, HWND hwnd, UINT message, ULONG id, DWORD flags, int x, int y)
{
    POINT screen = { x, y };
    if (!app_ClientToScreen(test_app(), hwnd, &screen)) { expect(false, "the pane has no screen position"); return; }
    app_SendMessageW(test_app(), hwnd, message, MAKEWPARAM(id, flags), MAKELPARAM(screen.x, screen.y));
    test_input_pump(win);
}

static void touch_post(Window* win, UINT message, ULONG id, DWORD flags, int x, int y)
{
    touch_post_on(win, window_handle(win), message, id, flags, x, y);
}

static void touch_down(Window* win, ULONG id, int x, int y)
{
    touch_post(win, WM_POINTERDOWN, id,
               POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, x, y);
}

static void touch_move(Window* win, ULONG id, int x, int y)
{
    touch_post(win, WM_POINTERUPDATE, id,
               POINTER_MESSAGE_FLAG_INCONTACT | POINTER_MESSAGE_FLAG_FIRSTBUTTON, x, y);
}

static void touch_up(Window* win, ULONG id, int x, int y)
{
    touch_post(win, WM_POINTERUP, id, POINTER_MESSAGE_FLAG_INRANGE, x, y);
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

    touch_post(win, WM_POINTERENTER, 1, POINTER_MESSAGE_FLAG_INRANGE, 200, 200);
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
 * repaint waits while another pointer message is still in the queue. */
static void t43_9_repaint_waits_for_the_last_contact(Window* win)
{
    Frame* f = touch_scene(win, 800, 600);

    touch_down(win, 1, 200, 200);
    int paints = test_render_composite_count(window_render(win));
    MediaRect before = test_display_rect(win);

    HWND hwnd = window_handle(win);
    for (int x = 240; x <= 440; x += 40) {
        POINT screen = { x, 200 };
        gle_warnif(!app_ClientToScreen(test_app(), hwnd, &screen));
        gle_warnif(!app_PostMessageW(test_app(), hwnd, WM_POINTERUPDATE,
                                     MAKEWPARAM(1, POINTER_MESSAGE_FLAG_INCONTACT),
                                     MAKELPARAM(screen.x, screen.y)));
    }
    test_input_pump(win);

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
    TEST_TABLE_END
};
