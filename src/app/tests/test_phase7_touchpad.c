#include "../definc.h"
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7.h"

#include <commctrl.h>

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../config.h"
#include "../input.h"
#include "../transform.h"
#include "../touchpad_motion.h"
#include "../util.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

/* --------------------------------------------------------------------------
   Phase 7, the touchpad half: the frames a precision pad reports and what the
   gesture session does with them. The bar, the clicks and the stray releases
   are in test_phase7_input.c.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.37 */

/* Two fingers on the pad carry the view with their average motion. One side of
   the pad covers touchpad-scale-x (or -y) DPI-adjusted screen pixels, so the
   media slides with the fingers. */
static void t7_37_two_finger_pan_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "900");
    config_set("touchpad-scale-y", "600");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad_w = 1000, pad_h = 800;
    UINT dpi = window_dpi(win);
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 400, 300, true } };

    expect(!touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h),
           "the first frame of a pad session moved the view");

    MediaRect before = test_display_rect(win);
    frame[0].x += 100; frame[0].y += 40;
    frame[1].x += 100; frame[1].y += 40;
    expect(touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h), "the finger motion was ignored");
    MediaRect after = test_display_rect(win);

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

    test_close_scene(win, f);
}

static void t7_37_two_finger_pan(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_37_two_finger_pan_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.38 */

/* Motion below a pixel is carried into the next frame instead of rounding away,
   so a slow slide keeps moving the media. */
static void t7_38_pan_accumulates_below_a_pixel_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "2");
    config_set("touchpad-scale-y", "2");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad = 1000;
    UINT dpi = window_dpi(win);
    /* 100 pad units at this scale are far less than a screen pixel. */
    long long step = touchpad_coord_millipixels(100, pad, 2.0, dpi);
    expect(2 * step < 2000, "one frame of this motion is %lld thousandths of a pixel", 2 * step);

    TouchPointerValue frame[2] = { { 1, 0, 0, true }, { 2, 500, 0, true } };
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);

    MediaRect before = test_display_rect(win);
    for (int i = 1; i <= 10; ++i) {
        frame[0].x += 100;
        frame[1].x += 100;
        touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);

        MediaRect now = test_display_rect(win);
        int want = (int)((2 * step * i) / 2000);
        expect(now.x0 == before.x0 + want,
              "after %d frames the media is at %d, expected %d", i, now.x0, before.x0 + want);
    }
    expect(before.x0 + (2 * step * 10) / 2000 > before.x0,
           "ten frames of sub-pixel motion never moved the media");

    test_close_scene(win, f);
}

static void t7_38_pan_accumulates_below_a_pixel(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_38_pan_accumulates_below_a_pixel_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.39 */

/* Spreading the fingers zooms in, pinching zooms out. The factor is the exact
   ratio of the two distances, not a zoom step. */
static void t7_39_spread_and_pinch_zoom_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 640, 480);
    config_set("zoom-step", "50");          /* a factor never consults the step */
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad = 1000;
    TouchPointerValue frame[2] = { { 1, 200, 300, true }, { 2, 400, 300, true } };  /* 200 apart */
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);

    frame[1].x = 450;                      /* 250 apart: a factor of 5/4 */
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);
    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 5 && zd == 4, "spreading by a quarter gives %lld/%lld", zn, zd);

    frame[1].x = 400;                      /* back to 200 apart: exactly 100% again */
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 1 && zd == 1, "the matching pinch gives %lld/%lld", zn, zd);

    MediaRect r = test_display_rect(win);
    expect(r.dw == 8 && r.dh == 8, "the round trip left the media at %dx%d", r.dw, r.dh);

    test_close_scene(win, f);
}

static void t7_39_spread_and_pinch_zoom(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_39_spread_and_pinch_zoom_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.40 */

/* Motion needs exactly two pressed contacts: one finger, three fingers and a
   lifted contact all do nothing. */
static void t7_40_motion_needs_exactly_two_contacts_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad = 1000;
    TouchPointerValue one[1]      = { { 1, 100, 100, true } };
    TouchPointerValue three[3]    = { { 1, 100, 100, true }, { 2, 400, 100, true },
                                      { 3, 700, 100, true } };
    TouchPointerValue lifted[2]   = { { 1, 300, 100, true }, { 2, 600, 100, false } };

    MediaRect before = test_display_rect(win);
    touchpad_motion_apply(window_touchpad(win), 1, one, pad, pad);
    touchpad_motion_apply(window_touchpad(win), 3, three, pad, pad);
    touchpad_motion_apply(window_touchpad(win), 2, lifted, pad, pad);
    touchpad_motion_apply(window_touchpad(win), 1, one, pad, pad);

    MediaRect after = test_display_rect(win);
    expect(after.x0 == before.x0 && after.y0 == before.y0,
           "motion without exactly two fingers moved the media to (%d,%d)", after.x0, after.y0);
    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    expect(zn == 1 && zd == 1, "motion without exactly two fingers zoomed to %lld/%lld", zn, zd);

    test_close_scene(win, f);
}

static void t7_40_motion_needs_exactly_two_contacts(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_40_motion_needs_exactly_two_contacts_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.41 */

/* Two fingers on the pad own the view: the wheel is ignored while the gesture
   is on and works again when a finger lifts. */
static void t7_41_wheel_is_ignored_during_a_gesture_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("zoom-step", "10");
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad = 1000;
    TouchPointerValue two[2] = { { 1, 200, 300, true }, { 2, 400, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 2, two, pad, pad);
    touchpad_motion_apply(window_touchpad(win), 2, two, pad, pad);          /* fingers still: no motion */
    expect(touchpad_motion_gesture_active(window_touchpad(win)), "two fingers down is not an active gesture");

    long long zn, zd;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn, &zd);
    int accum = test_input_wheel_accum();

    test_ui_mouse_wheel(win, 100, 100, 3 * WHEEL_DELTA);
    long long zn_after, zd_after;
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn_after, &zd_after);
    expect(zn_after == zn && zd_after == zd,
           "the wheel zoomed to %lld/%lld while two fingers were down", zn_after, zd_after);
    expect(test_input_wheel_accum() == accum,
           "the wheel accumulated %d units while two fingers were down",
           test_input_wheel_accum() - accum);

    TouchPointerValue one[1] = { { 1, 200, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 1, one, pad, pad);
    expect(!touchpad_motion_gesture_active(window_touchpad(win)), "one finger down still counts as a gesture");

    test_ui_mouse_wheel(win, 100, 100, 3 * WHEEL_DELTA);
    expect(test_input_wheel_accum() - accum == 3 * WHEEL_DELTA,
           "the wheel accumulated %d units after the fingers lifted",
           test_input_wheel_accum() - accum);
    transform_zoom_rational(media_view(render_media(window_render(win))), &zn_after, &zd_after);
    expect(!(zn_after == zn && zd_after == zd), "the wheel did not zoom after the fingers lifted");

    test_close_scene(win, f);
}

static void t7_41_wheel_is_ignored_during_a_gesture(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_41_wheel_is_ignored_during_a_gesture_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.42 */

/* A pinch zooms about the fingers' midpoint, not the media centre: the pad
   spans the monitor, so that midpoint is a point on the screen and the media
   point under it stays under it. */
static void t7_42_pinch_zooms_about_the_finger_midpoint_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad = 1000;
    TouchPointerValue frame[2] = { { 1, 400, 500, true }, { 2, 600, 500, true } };
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);

    /* The midpoint of the fingers, mapped onto the monitor and then into the
       window's client area. */
    RECT mon;
    window_monitor_rect(win, &mon);
    POINT anchor;
    anchor.x = (LONG)(mon.left + (long long)(frame[0].x + frame[1].x) * (mon.right - mon.left) / (2LL * pad));
    anchor.y = (LONG)(mon.top  + (long long)(frame[0].y + frame[1].y) * (mon.bottom - mon.top) / (2LL * pad));
    ScreenToClient(window_handle(win), &anchor);

    MediaRect before = test_display_rect(win);

    frame[0].x = 250; frame[1].x = 750;          /* 500 apart: a factor of 5/2 */
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad, pad);

    MediaRect after = test_display_rect(win);
    expect(after.dw == before.dw * 5 / 2 && after.dh == before.dh * 5 / 2,
           "the spread resized the media to %dx%d", after.dw, after.dh);

    /* The anchor keeps its place: it sits at the same media offset, scaled. */
    double want_dx = (double)(anchor.x - before.x0) * (double)after.dw / (double)before.dw;
    expect(fabs((double)(anchor.x - after.x0) - want_dx) < 1.0,
          "the finger point is %d pixels from the media edge, expected %g",
          anchor.x - after.x0, want_dx);

    test_close_scene(win, f);
}

static void t7_42_pinch_zooms_about_the_finger_midpoint(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_42_pinch_zooms_about_the_finger_midpoint_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.43 */

/* Where the fingers sit decides the anchor: the same spread with the midpoint
   at the left edge of the pad pans the media differently than at the right. */
static void t7_43_zoom_anchor_follows_the_fingers_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("zoom-step", "50");
    config_set("touchpad-scale-x", "1000");
    config_set("touchpad-scale-y", "1000");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    const ULONG pad = 1000;

    touchpad_motion_reset(window_touchpad(win));
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    TouchPointerValue left[2] = { { 1, 50, 450, true }, { 2, 150, 450, true } };
    touchpad_motion_apply(window_touchpad(win), 2, left, pad, pad);
    left[0].x = 0; left[1].x = 200;             /* 200 apart: factor 2 */
    touchpad_motion_apply(window_touchpad(win), 2, left, pad, pad);
    MediaRect a = test_display_rect(win);

    touchpad_motion_reset(window_touchpad(win));
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    TouchPointerValue right[2] = { { 1, 850, 450, true }, { 2, 950, 450, true } };
    touchpad_motion_apply(window_touchpad(win), 2, right, pad, pad);
    right[0].x = 800; right[1].x = 1000;        /* 200 apart: factor 2 again */
    touchpad_motion_apply(window_touchpad(win), 2, right, pad, pad);
    MediaRect b = test_display_rect(win);

    expect(a.dw == b.dw && a.dh == b.dh, "the two spreads resized differently: %dx%d vs %dx%d",
          a.dw, a.dh, b.dw, b.dh);
    expect(a.x0 > b.x0, "zooming at the left edge put the media at %d, the right edge at %d",
          a.x0, b.x0);

    test_close_scene(win, f);
}

static void t7_43_zoom_anchor_follows_the_fingers(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_43_zoom_anchor_follows_the_fingers_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.44 */

/* A burst of pad packets moves the view many times but paints it once: the
   repaint waits while another WM_INPUT is still in the queue. */
static void t7_44_repaint_waits_for_the_last_packet_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "900");
    config_set("touchpad-scale-y", "600");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));
    touchpad_motion_reset(window_touchpad(win));

    const ULONG pad_w = 1000, pad_h = 800;
    TouchPointerValue frame[2] = { { 1, 100, 100, true }, { 2, 400, 300, true } };
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);      /* seeds the history */

    int paints = test_render_composite_count(window_render(win));
    MediaRect before = test_display_rect(win);

    /* Packet two is already queued while packet one is applied. */
    PostMessageW(window_handle(win), WM_INPUT, 0, 0);
    frame[0].x += 100; frame[1].x += 100;
    expect(touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h),
           "the first packet did not move the view");
    expect(test_render_composite_count(window_render(win)) == paints,
          "the view was painted while a pad packet was still queued");

    /* The last packet of the burst: nothing is pending, so the pan is drawn. */
    MSG msg;
    while (PeekMessageW(&msg, NULL, WM_INPUT, WM_INPUT, PM_REMOVE)) {}
    frame[0].x += 100; frame[1].x += 100;
    expect(touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h),
           "the second packet did not move the view");
    expect(test_render_composite_count(window_render(win)) == paints + 1,
           "the burst painted %d times, expected one paint",
           test_render_composite_count(window_render(win)) - paints);

    UINT dpi = window_dpi(win);
    /* Both fingers travelled 200 pad units: the pan is that average delta. */
    long long moved = (touchpad_coord_millipixels(300, pad_w, 900.0, dpi)
                     - touchpad_coord_millipixels(100, pad_w, 900.0, dpi)) / 1000;
    expect(test_display_rect(win).x0 == before.x0 + (int)moved,
           "the deferred packets only moved the view by %d pixels",
           test_display_rect(win).x0 - before.x0);

    /* A packet that changes nothing paints nothing. */
    touchpad_motion_apply(window_touchpad(win), 2, frame, pad_w, pad_h);
    expect(test_render_composite_count(window_render(win)) == paints + 1, "an idle packet repainted the view");

    test_close_scene(win, f);
}

static void t7_44_repaint_waits_for_the_last_packet(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_44_repaint_waits_for_the_last_packet_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.66 */

/* Each session is an object the caller owns: two sessions seeded with different
   frames keep their own history, so the same frame is a jump for one and no
   motion at all for the other. */
static void t7_66_pad_sessions_are_independent_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    config_set("touchpad-scale-x", "900");
    config_set("touchpad-scale-y", "600");
    test_transform_set_mode(media_view(render_media(window_render(win))), ZOOM_HUNDRED);
    ui_invalidate(window_render(win));

    const ULONG pad_w = 1000, pad_h = 800;
    TouchpadMotion a, b;
    touchpad_motion_init(&a, win);
    touchpad_motion_init(&b, win);

    TouchPointerValue left[2]  = { { 1, 100, 100, true }, { 2, 400, 300, true } };
    TouchPointerValue right[2] = { { 1, 600, 500, true }, { 2, 900, 700, true } };

    touchpad_motion_apply(&a, 2, left,  pad_w, pad_h);   /* a remembers `left`  */
    touchpad_motion_apply(&b, 2, right, pad_w, pad_h);   /* b remembers `right` */

    MediaRect before = test_display_rect(win);
    expect(!touchpad_motion_apply(&a, 2, left, pad_w, pad_h),
           "a session whose fingers did not move panned the view");
    expect(test_display_rect(win).x0 == before.x0 && test_display_rect(win).y0 == before.y0,
           "the untouched session moved the media to (%d,%d)",
           test_display_rect(win).x0, test_display_rect(win).y0);

    expect(touchpad_motion_apply(&b, 2, left, pad_w, pad_h),
           "the second session ignored the history of its own fingers");
    expect(test_display_rect(win).x0 != before.x0,
           "the second session did not move the media from its own history");

    expect(touchpad_motion_gesture_active(&a) && touchpad_motion_gesture_active(&b),
           "a session lost count of its two fingers");

    touchpad_motion_release(&a);   /* each session frees its own pad */
    touchpad_motion_release(&b);

    test_close_scene(win, f);
}

static void t7_66_pad_sessions_are_independent(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_66_pad_sessions_are_independent_body(win);
    window_destroy(win);
}

/* -------------------------------------------------------------- T7.48 */

/* The touchpad hook follows the pointer: a leave closes it, a move back over
   the window opens it again. */
static void t7_48_touchpad_hook_follows_the_pointer_body(Window* win)
{
    Frame* f = test_scene(win, "seed8.png", 800, 600);
    HWND hwnd = window_handle(win);

    PostMessageW(hwnd, WM_MOUSELEAVE, 0, 0);
    test_input_pump(win);
    expect(!test_touchpad_hook_is_open(window_touchpad(win)), "the hook stayed open after the pointer left");

    test_ui_mouse_move(win, 400, 300);
    expect(test_touchpad_hook_is_open(window_touchpad(win)), "the pointer on the window did not open the hook");

    test_ui_mouse_move(win, 410, 310);
    expect(test_touchpad_hook_is_open(window_touchpad(win)), "a second move closed the hook");

    PostMessageW(hwnd, WM_MOUSELEAVE, 0, 0);
    test_input_pump(win);
    expect(!test_touchpad_hook_is_open(window_touchpad(win)), "the hook is open at the end of the test");

    test_close_scene(win, f);
}

static void t7_48_touchpad_hook_follows_the_pointer(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t7_48_touchpad_hook_follows_the_pointer_body(win);
    window_destroy(win);
}
/* ------------------------------------------------------ registration */

const Test phase7_touchpad_tests[] = {
    { "T7.37", "two fingers pan with their average pad motion", t7_37_two_finger_pan },
    { "T7.38", "sub-pixel pad motion accumulates", t7_38_pan_accumulates_below_a_pixel },
    { "T7.39", "spread and pinch zoom by exact factors", t7_39_spread_and_pinch_zoom },
    { "T7.40", "motion needs exactly two pressed contacts", t7_40_motion_needs_exactly_two_contacts },
    { "T7.41", "the wheel is ignored while two fingers are down", t7_41_wheel_is_ignored_during_a_gesture },
    { "T7.42", "a pinch zooms about the fingers' midpoint", t7_42_pinch_zooms_about_the_finger_midpoint },
    { "T7.43", "the zoom anchor follows the fingers", t7_43_zoom_anchor_follows_the_fingers },
    { "T7.44", "a burst of packets repaints once", t7_44_repaint_waits_for_the_last_packet },
    { "T7.66", "two gesture sessions keep their own history", t7_66_pad_sessions_are_independent },
    { "T7.48", "the touchpad hook follows the pointer", t7_48_touchpad_hook_follows_the_pointer },
    { NULL, NULL, NULL },   /* end of table */
};
