#ifndef APP_TOUCHPAD_H
#define APP_TOUCHPAD_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>
#include "touchpad_motion.h"

/* --------------------------------------------------------------------------
   touchpad.c - precision-touchpad input.

   The hook follows the mouse pointer: the digitizer touch-pad usage is
   registered with the raw-input system while the pointer is inside the window
   and removed when it leaves. Each WM_INPUT packet is parsed through the
   device's pre-parsed HID data; packets are reassembled into frames, one touch
   point per contact: contact id, position in pad units, tip down or not. A
   complete frame goes to the gesture session this module owns (see
   touchpad_motion.h).
   -------------------------------------------------------------------------- */

/* Open the touch-pad hook: the raw-input filter is registered for the app
   window. A machine without a precision touchpad simply has nothing to
   register. Returns false when the filter could not be registered. */
bool touchpad_hook_open(HWND hwnd);

/* The gesture session this hook owns: assembled frames are folded into it, and
   it is what says whether two fingers are down. */
TouchpadMotion* touchpad_motion(void);

/* Close it: the filter is removed and half-assembled frames are dropped. */
void touchpad_hook_close(void);

/* Is the hook open, i.e. is the pointer inside the window? */
bool test_touchpad_hook_is_open(void);

/* One WM_INPUT message. */
void touchpad_handle_input(HRAWINPUT raw_input);

/* Release the per-device parsing state. */
void touchpad_shutdown(void);

#endif
