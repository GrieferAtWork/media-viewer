#ifndef APP_UI_ABOUT_H
#define APP_UI_ABOUT_H

#include "definc.h"

#include <windows.h>
#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   ui_about.c - the About window: the application icon, the application name,
   the build stamp and the third-party notices in a scrollable text area. It is
   created on demand (window.c owns the object) and destroyed when it is closed.
   doc/rendering.md.
   -------------------------------------------------------------------------- */

/* The resource res.rc embeds the notices in. */
#define RID_ABOUT_NOTICES 100

/* One About window. Its members are private to ui_about.c. */
typedef struct AboutWindow AboutWindow;

/* Build the About window of `owner`: the object, its window and the notice
   area inside it. NULL when anything failed; util_last_error() then holds the
   reason. */
AboutWindow* about_window_create(Window* owner);

/* Destroy the window and free the object. */
void about_window_destroy(AboutWindow* about);

HWND about_window_handle(const AboutWindow* about);

/* The scrollable notice area (a child of the About window). */
HWND about_window_notices(const AboutWindow* about);


#ifndef WITHOUT_TESTS
/* Client-area rectangle of the notice area, in device pixels. */
bool test_about_notice_rect(const AboutWindow* about, int* x, int* y, int* w, int* h);

/* The header band: the icon's side and the rows it occupies. */
bool test_about_header(const AboutWindow* about, int* icon_size, int* header_height);

/* One pixel of the composited header, RGBA. false when it is outside the scene. */
bool test_about_pixel(const AboutWindow* about, int x, int y,
                      int* r, int* g, int* b, int* a);

/* The notices as UTF-8 (heap copy, caller frees) and the header's two lines. */
char* test_about_notice_text(const AboutWindow* about);

/* Client size of the About window, logical (96 dpi) pixels. */
void test_about_set_size_logical(AboutWindow* about, int logical_w, int logical_h);
#endif // !WITHOUT_TESTS
#endif
