#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>
#include "application.h"    /* Application: the app a window is created from */
#include "ui_menu.h"
#include "ui_bar.h"
#include "ui_layer_menu.h"
#include "render.h"
#include "dialog/ui_about.h"
#include "dialog/ui_settings.h"
#include "touchpad_motion.h"
#include "touchscreen.h"
#include "pannav.h"
#include "vieworder.h"
#include "watch.h"
#include "posstore.h"
#include "drop.h"

/* --------------------------------------------------------------------------
 * window.c - a top-level GDI window and the components belonging to it (menu,
 * bar, render pipeline, touchpad session, view order, watch manager). The layout
 * is opaque to everything but window.c; the HWND exists before the components are
 * built. doc/rendering.md.
 * -------------------------------------------------------------------------- */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* The window class every main window of this process is registered under. */
#define WINDOW_CLASS_NAME L"MediaViewerWindowClass"

/* The message a change watch posts when a file it monitors changed: wParam is
 * the WatchAction, lParam the heap-allocated path of that file, which the
 * handler frees. */
#define WM_CHANGE_WATCH (WM_APP + 1)

/* Creates a window at the client size from the app's settings, scaled to the
 * monitor's DPI. `title` is the title-bar text (UTF-8); NULL means the "no
 * media" message. NULL when creation failed; the reason is then in
 * util_last_error(). */
Window* window_create(Application* app, const char* title);

/* Finalizes the window and everything it owns and releases the object itself. */
void    window_destroy(Window* window);

HWND    window_handle(const Window* window);

/* The settings this window's app uses: the object every component of the window
 * reads its geometry, colours and behaviour from. */
Config* window_config(Window* window);

/* Replaces the title-bar text (UTF-8). A no-op when the window is gone. */
void    window_set_title(Window* window, const char* utf8);

void    window_get_client_size(Window* window, int* w, int* h);
/* The placement and logical (96 dpi) client size a session records for this
 * window: the origin it restores to and its show state, or - for a snapped
 * window - the rectangle it currently occupies. */
void    window_session_geometry(Window* window, int* x, int* y, bool* maximized,
                                int* logical_w, int* logical_h);

/* Make the client area exactly w x h device pixels. Degenerate values are
 * clamped to 1; WM_SIZE then drives the render pipeline. */
void    window_set_size(Window* window, int w, int h);

void    window_set_fullscreen(Window* window, bool on);
void    window_toggle_fullscreen(Window* window);
bool    window_is_fullscreen(const Window* window);

/* The UI thread's message loop: runs until the window is closed. While the media
 * on screen is playing it also times the frames - a frame is swapped exactly when
 * the one on screen has run out of its hold. */
void    window_loop(Window* window);

/* The "close app" command: posts WM_CLOSE, which destroys the window with all
 * its controls and ends the message loop. The object itself is released by
 * whoever created it, with window_destroy(). */
void    window_request_close(Window* window);

/* The right-click menu this window owns: created with it, emptied with it. */
UIMenu* window_menu(Window* window);
void    window_menu_show(Window* window, int x, int y);   /* client coordinates */

/* The control bar this window owns: built with it, emptied with it. */
UIBar*  window_bar(Window* window);

/* The layer list this window's Layers button opens: closed with the window. */
LayerMenu* window_layer_menu(Window* window);

/* The display pipeline this window owns: built with it, emptied with it. */
Render* window_render(Window* window);

/* The touchpad session this window owns: the pad its hook registers, and the
 * gesture state that pad's frames land in. */
TouchpadMotion* window_touchpad(Window* window);

/* The touchscreen state of this window: the fingers its pointer messages carry
 * and the gesture they fold into. */
TouchScreen* window_touchscreen(Window* window);

/* The pan-navigate state of this window: the pan of a finger, a pad or the left
 * button that takes the media out of its pane. */
PanNav* window_pannav(Window* window);

/* The media view-order this window walks: Prev/Next and the split unit are read
 * from it. It comes up with the window and goes with it. */
ViewOrder* window_view_order(Window* window);

/* The change-watch manager of this window: one watch per directory that holds a
 * file on display. It comes up with the window and ends with it. */
ChangeWatchManager* window_change_manager(Window* window);

/* The store of remembered positions - playback offsets of videos and animations,
 * caret and top line of text files. It comes up with the window and ends with it. */
PosStore* window_posstore(Window* window);

/* The app this window belongs to: its config, its dialogs. */
Application*    window_app(Window* window);

/* The About window of the app this window belongs to: allocated the moment it is
 * first shown and released when it is closed. NULL while no About window exists. */
AboutWindow* window_about(Window* window);
void         window_toggle_about(Window* window);  /* open it, close it if open */
void         window_close_about(Window* window);   /* destroy it when there is one */

/* The rename popup of this window: its handle while one is open, NULL otherwise.
 * ui_rename.c owns the popup object; this names the window it belongs to. */
HWND         window_rename_popup(Window* window);
void         window_set_rename_popup(Window* window, HWND hwnd);

/* The settings window belongs to the app: it is opened as an owned window of
 * this one and closed through the app. */
void            window_toggle_settings(Window* window);

/* Re-open this window's content around `path`: the pipeline, the view order and
 * the change watches are finalized and built again with that file, exactly as
 * they were when the app started with it. The window itself - geometry, show
 * state, controls - is untouched. */
void            window_open_file(Window* window, const char* path);

/* The drop target this window owns: prepared with it, ended with it. */
DropTarget*     window_drop_target(Window* window);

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
