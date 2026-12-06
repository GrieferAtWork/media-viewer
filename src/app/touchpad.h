#ifndef APP_TOUCHPAD_H
#define APP_TOUCHPAD_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   touchpad.c - precision-touchpad input.

   The window registers the digitizer touch-pad usage with the raw-input
   system. Each WM_INPUT packet is parsed through the device's pre-parsed HID
   data; packets are reassembled into frames, one touch point per contact:
   contact id, position in pad units, tip down or not. A complete frame goes to
   touchpad_motion.c (see touchpad_motion.h).
   -------------------------------------------------------------------------- */

/* Register the touch-pad raw-input filter for the app window. A machine
   without a precision touchpad simply has nothing registered. */
bool touchpad_register(HWND hwnd);

/* One WM_INPUT message. */
void touchpad_handle_input(HRAWINPUT raw_input);

/* Release the per-device parsing state. */
void touchpad_shutdown(void);

#endif
