#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include "definc.h"
//

#include <windows.h>
#include <stdbool.h>
#include "ui_menu.h"
#include "ui_bar.h"
#include "render.h"
#include "touchpad_motion.h"
#include "vieworder.h"

/* --------------------------------------------------------------------------
   window.c - the GDI window: creation, DPI awareness, resizing, fullscreen.
   The window also owns the right-click menu it displays, the touchpad session
   its hook feeds and the view order Prev/Next walk.
   -------------------------------------------------------------------------- */

/* Creates the window at the client size from config(), scaled to the
   monitor's DPI. `title` is the title-bar text (UTF-8); NULL means the
   "no media" message. Returns false when creation failed (error in
   util_last_error()). */
bool  window_create(const char* title);
void  window_close(void);      /* destroys the window: used by self-test mode */
HWND  window_handle(void);

/* Replaces the title-bar text (UTF-8). A no-op when there is no window. */
void  window_set_title(const char* utf8);

void  window_get_client_size(int* w, int* h);
/* Make the client area exactly w x h device pixels. Degenerate values are
   clamped to 1; WM_SIZE then drives the render pipeline. */
void  window_set_size(int w, int h);

/* Convenience: set the client size from logical (96 dpi) pixels. */
void  test_window_set_size_logical(int logical_w, int logical_h);

void  window_set_fullscreen(bool on);
void  window_toggle_fullscreen(void);
bool  window_is_fullscreen(void);

/* The "close app" command: posts WM_CLOSE, which destroys the window with all
   its controls and ends the message loop. */
void  window_request_close(void);

/* The right-click menu this window owns: created with the window, destroyed
    with it (see doc/rendering.md). */
UIMenu* window_menu(void);
void    window_menu_show(int x, int y);      /* client coordinates */

/* The control bar this window owns: built with the window, emptied with it. */
UIBar* window_bar(void);

/* The display pipeline this window owns: built with the window, emptied with it. */
Render* window_render(void);

/* The touchpad session this window owns: the pad its hook registers, and the
   gesture state that pad's frames land in. */
TouchpadMotion* window_touchpad(void);

/* The media view-order this window walks: Prev/Next and the split unit are read
   from it. It comes up with the window and goes with it. */
ViewOrder* window_view_order(void);

void  window_monitor_size(int* w, int* h);
/* The monitor the window lives on, in screen coordinates. */
void  window_monitor_rect(RECT* out);
/* Is the mouse pointer on this window with nothing above it? */
bool  window_pointer_is_over(void);
UINT  window_dpi(void);

#endif
