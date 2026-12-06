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
    int clipped;              /* 1: part of the media is off-screen   */
} MediaRect;

/* Called by the media model whenever the media or the media area changes. */
void transform_note_media(int w, int h);
void transform_note_area(int w, int h);

/* Start from the configured default zoom, media centred. */
void transform_reset(void);

void transform_set_mode(int mode);     /* ZOOM_FIT / ZOOM_FILL / ZOOM_HUNDRED */
int  transform_mode(void);
void transform_cycle_mode(void);       /* fit -> fill -> 100% -> fit */

void transform_zoom_in(void);
void transform_zoom_out(void);
void transform_zoom_about(int anchor_x, int anchor_y, int direction);
void transform_pan(int dx, int dy);    /* screen pixels */

/* How far one pan key press moves the media at the current zoom. */
void transform_pan_delta(int* dx, int* dy);

/* Geometry of the media as it is currently displayed. */
void transform_rect(MediaRect* out);
void transform_zoom_rational(long long* n, long long* d);
int  transform_zoom_percent(void);

/* Pure arithmetic, exposed so the suite can assert the model directly. */
long long transform_round_div(long long num, long long den);
void      transform_quantise(long long* n, long long* d);
void      transform_displayed_size(int src_w, int src_h,
                                   long long zn, long long zd,
                                   int* dw, int* dh);

#endif
