#ifndef APP_TOUCHPAD_MOTION_H
#define APP_TOUCHPAD_MOTION_H

#include "definc.h"
//

#include <windows.h>
#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   touchpad_motion.c - the two-finger gesture math.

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

/* Feed one complete frame to the gesture model. Returns true when the view
   moved. The repaint is issued here, but only once the message queue holds no
   further WM_INPUT. Only exactly two pressed contacts produce motion. */
bool touchpad_motion_apply(size_t count, const TouchPointerValue points[],
                           ULONG max_x, ULONG max_y);

/* True while exactly two contacts are pressed on the pad. */
bool touchpad_motion_gesture_active(void);

/* Drop the frame history and any pan held back. */
void touchpad_motion_reset(void);

/* Pad units -> thousandths of a screen pixel: a sweep of the whole pad side
   covers `scale` DPI-adjusted pixels. */
long long touchpad_coord_millipixels(ULONG coord, ULONG dimension,
                                     double scale, UINT dpi);

#endif
