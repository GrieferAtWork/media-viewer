#ifndef APP_TOUCHPAD_MOTION_H
#define APP_TOUCHPAD_MOTION_H

#include "definc.h"

#include <windows.h>
#include <stddef.h>
#include <stdbool.h>

#include "touchpad.h"

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * touchpad_motion.c - two-finger gesture math. A session owns the pad it reads
 * and is owned by the window whose message loop receives the reports. Two
 * contacts: their average motion pans, the change of their distance zooms about
 * their midpoint. doc/touchpad.md.
 * -------------------------------------------------------------------------- */

/* A contact of a folded frame, in thousandths of a screen pixel. */
typedef struct PadPoint {
    ULONG id;
    long long x_mp, y_mp;
} PadPoint;

/* One gesture session. Its members belong to touchpad_motion.c. */
typedef struct TouchpadMotion {
    Touchpad  _pad;             /* [owned] the pad whose frames land here */
    PadPoint  _history[2];      /* the pressed contacts of the previous frame */
    int       _history_count;
    int       _pressed;         /* pressed contacts of the newest frame */
    long long _pan_accum_x;     /* pan not yet applied, in half-thousandths */
    long long _pan_accum_y;
    Window*   _owner_window;    /* [1..1] [const] the window the pad frames arrive on */
    bool      _repaint_pending; /* a view change waiting for the last packet */
#ifndef WITHOUT_TESTS
    long long _input_count;     /* WM_INPUT reports this session has been handed */
#endif // !WITHOUT_TESTS
} TouchpadMotion;

/* Prepare a session and the pad it owns: the pad's completed frames are folded
 * straight into this session. */
void touchpad_motion_init(TouchpadMotion* m, Window* owner_window);

/* End the session and the pad it owns. */
void touchpad_motion_fini(TouchpadMotion* m);

/* Open/close the pad this session owns for `hwnd`. */
bool touchpad_motion_open(TouchpadMotion* m);
void touchpad_motion_close(TouchpadMotion* m);

/* One WM_INPUT destined for this session's pad. */
void touchpad_motion_handle_input(TouchpadMotion* m, HRAWINPUT raw_input);

/* Feed one complete frame to the session. Returns true when the view moved.
 * The repaint is issued here, but only once the message queue holds no further
 * WM_INPUT. Only exactly two pressed contacts produce motion. */
bool touchpad_motion_apply(TouchpadMotion* m, size_t count,
                           const TouchPointerValue points[],
                           ULONG max_x, ULONG max_y);

/* True while exactly two contacts are pressed on the pad. */
bool touchpad_motion_gesture_active(const TouchpadMotion* m);

/* Pad units -> thousandths of a screen pixel: a sweep of the whole pad side
 * covers `scale` DPI-adjusted pixels. */
long long touchpad_coord_millipixels(ULONG coord, ULONG dimension,
                                     double scale, UINT dpi);


#ifndef WITHOUT_TESTS
/* Is this session's pad registered with the raw-input system? */
bool test_touchpad_hook_is_open(const TouchpadMotion* m);

/* How many WM_INPUT reports the window's message loop has passed to this session. */
long long test_touchpad_input_count(const TouchpadMotion* m);

/* Drop the frame history and any pan held back. */
void test_touchpad_motion_reset(TouchpadMotion* m);
#endif // !WITHOUT_TESTS
#endif
