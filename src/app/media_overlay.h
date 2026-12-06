#ifndef APP_MEDIA_OVERLAY_H
#define APP_MEDIA_OVERLAY_H

#include "definc.h"

#include <windows.h>

/* --------------------------------------------------------------------------
   media_overlay.c - what a media area shows when it has no pixels of its own:
   the overlay of a decode in flight, and the error text of a failed load with
   the "Open Externally" button. Both are drawn inside the area at (ox, oy).
   -------------------------------------------------------------------------- */

/* The RGB of the ink the "Loading..." overlay's shadow is drawn in: black when
   the configured text colour is light, white when it is dark. */
void media_overlay_shadow_rgb(int* r, int* g, int* b);

void media_draw_loading_overlay(HDC dc, int area_w, int area_h, int ox, int oy);
void media_draw_error_view(HDC dc, int area_w, int area_h, int ox, int oy);

void media_hide_open_button(void);
void media_overlays_shutdown(void);

/* The "Open Externally" control: a real GDI button, shown only when the
   current item failed to decode. */
HWND test_media_open_button(void);

#endif
