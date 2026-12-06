#ifndef APP_TOUCHPAD_MOTION_H
#define APP_TOUCHPAD_MOTION_H

#include "definc.h"
//

#include <windows.h>
#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   touchpad_motion.c - the two-finger gesture math.

   A gesture session is an object: touchpad_motion_init prepares one, and every
   call works on that instance, so several sessions can live in one process at
   the same time. The touchpad hook (touchpad.c) owns the session its frames
   are folded into.

   A completed frame is the set of contacts the pad reported for one report.
   Pad coordinates are mapped to screen pixels through the pad dimension and the
   touchpad-scale configs, carried in thousandths of a pixel, and compared with
   the previous frame: the average of the two fingers' motion pans, the change
   of the distance between them zooms about their midpoint, a point on the
   monitor the pad spans.
   -------------------------------------------------------------------------- */

/* One contact as the pad reports it: position in pad units, tip down or not. */
typedef struct TouchPointerValue {
    ULONG id;
    ULONG x;
    ULONG y;
    bool pressed;
} TouchPointerValue;

/* A contact of a folded frame, in thousandths of a screen pixel. */
typedef struct PadPoint {
    ULONG id;
    long long x_mp, y_mp;
} PadPoint;

/* One gesture session. Its members belong to touchpad_motion.c. */
typedef struct TouchpadMotion {
    PadPoint  _history[2];      /* the pressed contacts of the previous frame */
    int       _history_count;
    int       _pressed;         /* pressed contacts of the newest frame       */
    long long _pan_accum_x;     /* pan not yet applied, in half-thousandths   */
    long long _pan_accum_y;
    bool      _repaint_pending; /* a view change waiting for the last packet  */
} TouchpadMotion;

/* Prepare a session the caller owns. */
void touchpad_motion_init(TouchpadMotion* m);

/* Feed one complete frame to the session. Returns true when the view moved.
   The repaint is issued here, but only once the message queue holds no further
   WM_INPUT. Only exactly two pressed contacts produce motion. */
bool touchpad_motion_apply(TouchpadMotion* m, size_t count,
                           const TouchPointerValue points[],
                           ULONG max_x, ULONG max_y);

/* True while exactly two contacts are pressed on the pad. */
bool touchpad_motion_gesture_active(const TouchpadMotion* m);

/* Drop the frame history and any pan held back. */
void touchpad_motion_reset(TouchpadMotion* m);

/* Pad units -> thousandths of a screen pixel: a sweep of the whole pad side
   covers `scale` DPI-adjusted pixels. */
long long touchpad_coord_millipixels(ULONG coord, ULONG dimension,
                                     double scale, UINT dpi);

#endif
