#include "definc.h"
#include "application_windows.h"

#include "touchpad_motion.h"

#include "config.h"
#include "render.h"
#include "window.h"

#include <math.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Two fingers on a precision pad. Pad units become screen pixels as
 * pixel = coord / pad_dimension * scale * dpi / 96, kept in thousandths of a
 * pixel so sub-pixel moves accumulate. The pinch itself is the gesture module's
 * work: a frame counts only while the pointer is on this window, and the view is
 * repainted once the queue holds no further packet. doc/touchpad.md.
 * -------------------------------------------------------------------------- */

/* The pad this session owns reports its completed frames here. */
static void pad_frame_arrived(const TouchPointerValue points[], size_t count,
                              ULONG max_x, ULONG max_y, void* ctx)
{
    touchpad_motion_apply((TouchpadMotion*)ctx, count, points, max_x, max_y);
}

/* The two fingers' midpoint in client coordinates. The pad spans the monitor the
 * window is on: a finger at the pad's right edge is at the monitor's right edge.
 * sum_x/sum_y are the two pad coordinates. */
static bool finger_midpoint_client(const TouchpadMotion* m, long long sum_x, long long sum_y,
                                   ULONG max_x, ULONG max_y,
                                   int* out_x, int* out_y)
{
    HWND hwnd = window_handle(m->_owner_window);
    if (!hwnd || max_x == 0 || max_y == 0) return false;

    RECT mon;
    window_monitor_rect(m->_owner_window, &mon);
    long long mon_w = mon.right - mon.left;
    long long mon_h = mon.bottom - mon.top;
    if (mon_w <= 0 || mon_h <= 0) return false;

    POINT p;
    p.x = (LONG)(mon.left + sum_x * mon_w / (2LL * max_x));
    p.y = (LONG)(mon.top  + sum_y * mon_h / (2LL * max_y));
    if (!app_ScreenToClient(window_app(m->_owner_window), hwnd, &p)) return false;

    *out_x = (int)p.x;
    *out_y = (int)p.y;
    return true;
}

long long touchpad_coord_millipixels(ULONG coord, ULONG dimension,
                                     double scale, UINT dpi)
{
    if (dimension == 0) return 0;
    double pixels = (double)coord / (double)dimension * scale * (double)dpi / 96.0;
    return (long long)llround(pixels * (double)MP_PER_PIXEL);
}

void touchpad_motion_init(TouchpadMotion* m, Window* owner_window)
{
    app_assert(m != NULL);
    app_assert(owner_window != NULL);

    memset(m, 0, sizeof *m);
    m->_owner_window = owner_window;
    gesture_init(&m->_gesture, owner_window, PAN_DEVICE_TOUCHPAD);
    touchpad_init(&m->_pad, pad_frame_arrived, m);
}

void touchpad_motion_fini(TouchpadMotion* m)
{
    app_assert(m != NULL);
    touchpad_fini(&m->_pad);
    gesture_fini(&m->_gesture);
    DBG_memset(m, sizeof(TouchpadMotion));
}

bool touchpad_motion_open(TouchpadMotion* m)
{
    return touchpad_open(&m->_pad, window_handle(m->_owner_window), window_config(m->_owner_window));
}

void touchpad_motion_close(TouchpadMotion* m) { touchpad_close(&m->_pad); }

void touchpad_motion_handle_input(TouchpadMotion* m, HRAWINPUT raw_input)
{
    app_assert(m != NULL);
#ifndef WITHOUT_TESTS
    ++m->_input_count;
#endif // !WITHOUT_TESTS
    touchpad_handle_input(&m->_pad, raw_input);
}

/* Two fingers are on the pad while the newest frame reports exactly two
 * pressed contacts. */
bool touchpad_motion_gesture_active(const TouchpadMotion* m)
{
    return gesture_active(&m->_gesture);
}

bool touchpad_motion_apply(TouchpadMotion* m, size_t count,
                           const TouchPointerValue points[],
                           ULONG max_x, ULONG max_y)
{
    const Config* cfg = window_config(m->_owner_window);
    UINT dpi = window_dpi(m->_owner_window);

    GestureContact frame[2];
    long long sum_x = 0, sum_y = 0;
    int pressed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!points[i].pressed) continue;
        if (pressed < 2) {
            frame[pressed].id = points[i].id;
            frame[pressed].x_mp = touchpad_coord_millipixels(points[i].x, max_x,
                                                             cfg->touchpad_scale_x, dpi);
            frame[pressed].y_mp = touchpad_coord_millipixels(points[i].y, max_y,
                                                             cfg->touchpad_scale_y, dpi);
            sum_x += points[i].x;
            sum_y += points[i].y;
        }
        ++pressed;
    }
    /* Every pressed contact is counted; only the first two are tracked. */

    /* Pad reports are registered with RIDEV_INPUTSINK and reach this window
     * whatever has focus, so a frame counts only where a mouse would act: pointer
     * on this window, nothing stacked above it. The fingers stay tracked while
     * the pointer is away, so the gesture resumes with the next frame's delta
     * instead of a jump. */
    if (!window_pointer_is_over(m->_owner_window)) {
        gesture_note_contacts(&m->_gesture, frame, pressed);
        return false;
    }

    int anchor_x = 0, anchor_y = 0;
    bool anchored = finger_midpoint_client(m, sum_x, sum_y, max_x, max_y, &anchor_x, &anchor_y);

    return gesture_apply(&m->_gesture, frame, pressed, anchored, anchor_x, anchor_y);
}

#ifndef WITHOUT_TESTS
bool test_touchpad_hook_is_open(const TouchpadMotion* m)
{
    return touchpad_is_open(&m->_pad);
}

long long test_touchpad_input_count(const TouchpadMotion* m)
{
    app_assert(m != NULL);
    return m->_input_count;
}

void test_touchpad_motion_reset(TouchpadMotion* m)
{
    gesture_reset(&m->_gesture);
}
#endif // !WITHOUT_TESTS
