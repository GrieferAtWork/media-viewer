#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include <windows.h>

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar.

   Phase 0: a real GDI button strip (currently "Fullscreen") so the test
   harness can click controls programmatically. Phase 13 grows it into the
   full bar (prev/next, seek, zoom, volume) without changing the API below.
   -------------------------------------------------------------------------- */

void ui_bar_create(void);
void ui_bar_set_visible(int visible);
int  ui_bar_is_visible(void);
int  ui_bar_height(void);                  /* device px; 0 when hidden */

void ui_bar_layout(int client_w, int client_top);  /* position/size the controls */
void ui_bar_repaint(void);                 /* force the child controls to redraw */

HWND ui_bar_control(const char* id);       /* stable id -> HWND, or NULL */

#endif
