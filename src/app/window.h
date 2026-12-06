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
#include "watch.h"

/* --------------------------------------------------------------------------
   window.c - a top-level GDI window: creation, DPI awareness, resizing,
   fullscreen, and the components that belong to it (menu, control bar,
   render pipeline, touchpad session, media view-order, change-watch manager).

   A window is an opaque object: its layout is known only to window.c. Any
   number of instances can live in one process - window_create() returns a
   fresh one and window_destroy() finalizes and releases it. Every other
   function in this header works on the instance it is given and asserts that
   instance is there.

   Creation order: the HWND exists before the components are built, so a
   component's constructor can already reach the window it belongs to.
   -------------------------------------------------------------------------- */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* The message a change watch posts when a file it monitors changed: wParam is
   the WatchAction, lParam the heap-allocated path of that file, which the
   handler frees. */
#define WM_CHANGE_WATCH (WM_APP + 1)

/* Creates a window at the client size from config(), scaled to the monitor's
   DPI. `title` is the title-bar text (UTF-8); NULL means the "no media"
   message. NULL when creation failed; the reason is then in util_last_error(). */
Window* window_create(const char* title);

/* Finalizes the window and everything it owns and releases the object itself. */
void    window_destroy(Window* window);

HWND    window_handle(const Window* window);

/* Replaces the title-bar text (UTF-8). A no-op when the window is gone. */
void    window_set_title(Window* window, const char* utf8);

void    window_get_client_size(Window* window, int* w, int* h);
/* Make the client area exactly w x h device pixels. Degenerate values are
   clamped to 1; WM_SIZE then drives the render pipeline. */
void    window_set_size(Window* window, int w, int h);

void    window_set_fullscreen(Window* window, bool on);
void    window_toggle_fullscreen(Window* window);
bool    window_is_fullscreen(const Window* window);

/* The "close app" command: posts WM_CLOSE, which destroys the window with all
   its controls and ends the message loop. The object itself is released by
   whoever created it, with window_destroy(). */
void    window_request_close(Window* window);

/* The right-click menu this window owns: created with it, emptied with it. */
UIMenu* window_menu(Window* window);
void    window_menu_show(Window* window, int x, int y);   /* client coordinates */

/* The control bar this window owns: built with it, emptied with it. */
UIBar*  window_bar(Window* window);

/* The display pipeline this window owns: built with it, emptied with it. */
Render* window_render(Window* window);

/* The touchpad session this window owns: the pad its hook registers, and the
   gesture state that pad's frames land in. */
TouchpadMotion* window_touchpad(Window* window);

/* The media view-order this window walks: Prev/Next and the split unit are read
   from it. It comes up with the window and goes with it. */
ViewOrder* window_view_order(Window* window);

/* The change-watch manager of this window: one watch per directory that holds a
   file on display. It comes up with the window and ends with it. */
ChangeWatchManager* window_change_manager(Window* window);

void    window_monitor_size(Window* window, int* w, int* h);
/* The monitor the window lives on, in screen coordinates. */
void    window_monitor_rect(Window* window, RECT* out);
/* Is the mouse pointer on this window with nothing above it? */
bool    window_pointer_is_over(Window* window);
UINT    window_dpi(Window* window);


#ifndef WITHOUT_TESTS
/* Convenience: set the client size from logical (96 dpi) pixels. */
void    test_window_set_size_logical(Window* window, int logical_w, int logical_h);
#endif // !WITHOUT_TESTS
#endif
