#ifndef APP_UI_BAR_H
#define APP_UI_BAR_H

#include "definc.h"
//

#include <windows.h>

/* --------------------------------------------------------------------------
   ui_bar.c - the control bar: real GDI child windows (currently one button,
   "Fullscreen") laid out inside a band at the bottom of the client area.

   Visibility is decided by three inputs:
     - config "control-bar-visibility": never / video+animation / always
     - the current media: with "video+animation" the bar is shown only for
       animated media (video, gif, apng); still images and text hide it.
       Before any media is loaded the bar is shown - it is the window shell.
     - fullscreen, which hides the bar when "fullscreen-hides-bar" is true.

   Geometry and fonts come from config(); heights are in device pixels and are
   always config value scaled by the window's DPI.
   -------------------------------------------------------------------------- */

void ui_bar_create(void);

/* Master switch. Fullscreen sets it to 0 when the config asks for it. */
void ui_bar_set_visible(int visible);
int  ui_bar_master_visible(void);   /* the switch alone, without the config rule */

/* Effective visibility: master switch AND config rule AND media kind. */
int ui_bar_is_visible(void);

int ui_bar_height(void);                 /* device px of the band; 0 when hidden */
int ui_bar_band_height(int client_h);    /* same, clamped to fit the client area */
int ui_bar_band_top(int client_h);       /* y where the band starts; -1 if none  */

/* Called from the composite: syncs control visibility, positions the controls
   inside the band, and returns the band's top coordinate (-1 when hidden). */
int ui_bar_composite_band(int client_w, int client_h);

void ui_bar_repaint(void);               /* force controls to redraw           */

/* Media kind, set by the loader once the media model exists (Phase 5+). */
void ui_bar_media_loaded(int loaded);
void ui_bar_media_animated(int animated);

HWND ui_bar_control(const char* id);     /* stable id -> HWND, or NULL         */
void ui_bar_shutdown(void);              /* release GDI objects                */

#endif
