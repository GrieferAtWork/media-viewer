#ifndef APP_TRANSFORM_H
#define APP_TRANSFORM_H

#include "definc.h"
//

#include "config.h"   /* ZoomMode */

/* --------------------------------------------------------------------------
   transform.c - the zoom/pan model.

   The media rectangle on screen is completely described by

       zoom = zn / zd            (a reduced rational, zn, zd > 0)
       centre = (area_w/2 + pan_x, area_h/2 + pan_y)

   Everything is whole numbers: the displayed size of a sw x sh media is
   round(sw * zn / zd), computed with integer arithmetic only. Floating point
   is deliberately not used - a 53-bit mantissa cannot hold the products this
   model reaches - so "zoom twice by 15%" is exactly 1.15^2 and never
   1.1499999.
   -------------------------------------------------------------------------- */

typedef struct MediaRect {
    int x0, y0, x1, y1;       /* exclusive x1/y1: the rect on screen   */
    int dw, dh;               /* displayed size of the media          */
    long long zn, zd;         /* the effective zoom, reduced          */
    bool clipped;             /* true when part of the media is off-screen   */
} MediaRect;

/* The largest displayed side a handler working from resident pixels can sample. */
#define DISPLAY_LIMIT (1 << 27)

/* Called by the media model whenever the media or the media area changes.
   `paint_limit` is the largest displayed side the handler can produce: a pixel
   handler uses DISPLAY_LIMIT, a handler that rasterizes on demand the range its
   rasterizer addresses. */
void transform_note_media(int w, int h, int paint_limit);
void transform_note_area(int w, int h);

/* Start from the configured default zoom, media centred. */
void transform_reset(void);

void test_transform_set_mode(ZoomMode mode); /* ZOOM_FIT / ZOOM_FILL / ZOOM_HUNDRED */
ZoomMode transform_mode(void);
void transform_cycle_mode(void);       /* fit -> fill -> 100% -> fit */

void transform_zoom_in(void);
void transform_zoom_out(void);
void transform_zoom_about(int anchor_x, int anchor_y, int direction);
void transform_zoom_ratio(long long num, long long den); /* zoom *= num/den, centre-held */
void transform_zoom_ratio_about(int anchor_x, int anchor_y, long long num, long long den);
                                          /* same factor, held about a client-area point */
void transform_pan(int dx, int dy);    /* screen pixels */

/* How far one pan key press moves the media at the current zoom. */
void transform_pan_delta(int* dx, int* dy);

/* Geometry of the media as it is currently displayed. */
void transform_rect(MediaRect* out);
void transform_zoom_rational(long long* n, long long* d);
int  transform_zoom_percent(void);

#endif
