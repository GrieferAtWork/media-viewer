#ifndef APP_DIALOG_UI_ABOUT_H
#define APP_DIALOG_UI_ABOUT_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>
#include "../application.h"  /* Application: the app the window belongs to */
#include "../pixel.h"        /* pixel_bgra */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * ui_about.c - the About window: the application icon, the application name,
 * the build stamp and the third-party notices in a scrollable text area. It is
 * created on demand by the app and destroyed when it is closed.
 * doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* The resource res.rc embeds the notices in. */
#define RID_ABOUT_NOTICES 100

#ifndef APP_ABOUT_WINDOW_FWD
#define APP_ABOUT_WINDOW_FWD
typedef struct AboutWindow AboutWindow;         /* opaque: the object ui_about.c defines */
#endif /* APP_ABOUT_WINDOW_FWD */

/* The resource res.rc embeds the notices in. */
#define RID_ABOUT_NOTICES 100

/* Build the About window of `app` with `owner` as its owner window: the window,
 * its header band and the notice area inside it. Its HWND, NULL when anything
 * failed; util_last_error() then holds the reason. The app keeps the handle when
 * the window is opened through app_about_open(). */
HWND about_window_create(Application* app, Window* owner);

/* The About window of `app`: NULL while it is closed. */
AboutWindow* about_window_current(Application* app);

/* Destroy the About window of the given object. */
void about_window_close(AboutWindow* about);

HWND about_window_handle(const AboutWindow* about);

/* The scrollable notice area (a child of the About window). */
HWND about_window_notices(const AboutWindow* about);


#ifndef WITHOUT_TESTS
/* Client-area rectangle of the notice area, in device pixels. */
bool test_about_notice_rect(const AboutWindow* about, int* x, int* y, int* w, int* h);

/* The header band: the icon's side, the rows it occupies and the band's width. */
bool test_about_header(const AboutWindow* about, int* icon_size,
                       int* header_height, int* band_width);

/* One pixel of the composited header; 0 when it is outside the band. */
pixel_bgra test_about_pixel(const AboutWindow* about, int x, int y);

/* The notices as UTF-8 (heap copy, caller frees) and the header's two lines. */
char* test_about_notice_text(const AboutWindow* about);

/* Client size of the About window, logical (96 dpi) pixels. */
void test_about_set_size_logical(AboutWindow* about, int logical_w, int logical_h);
#endif // !WITHOUT_TESTS
#endif
