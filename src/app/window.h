#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include "definc.h"
//

#include <windows.h>

/* --------------------------------------------------------------------------
   window.c - the GDI window: creation, DPI awareness, resizing, fullscreen.
   -------------------------------------------------------------------------- */

/* Creates the window at the default client size from settings(), scaled to the
   monitor's DPI. Returns 0 when creation failed (error in util_last_error()). */
int   window_create(void);
void  window_close(void);      /* destroys the window: used by self-test mode */
HWND  window_handle(void);

void  window_get_client_size(int* w, int* h);
void  window_set_client_size(int w, int h);

void  window_set_fullscreen(int on);
void  window_toggle_fullscreen(void);
int   window_is_fullscreen(void);

void  window_monitor_size(int* w, int* h);
UINT  window_dpi(void);

#endif
