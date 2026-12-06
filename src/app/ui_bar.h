#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
//

#include <windows.h>

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar: real GDI child windows (currently one button,
   "Fullscreen") laid out inside a band at the bottom of the client area.
   Geometry and fonts come from settings(); heights are reported in device
   pixels.
   -------------------------------------------------------------------------- */

void ui_bar_create(void);
void ui_bar_set_visible(int visible);
int  ui_bar_is_visible(void);
int  ui_bar_height(void);                        /* device px; 0 when hidden */

void ui_bar_layout(int client_w, int client_top);  /* position/size the controls */
void ui_bar_repaint(void);                         /* force controls to redraw   */

HWND ui_bar_control(const char* id);               /* stable id -> HWND, or NULL */
void ui_bar_shutdown(void);                        /* release GDI objects        */

#endif
