#ifndef APP_TRANSFORM_H
#define APP_TRANSFORM_H

#include "definc.h"
//

#include "config.h"   /* ZoomMode */

/* --------------------------------------------------------------------------
   transform.c - the zoom/pan model of one media area.

   The media rectangle on screen is completely described by

        zoom = zn / zd            (a reduced rational, zn, zd > 0)
        centre = (area_w/2 + pan_x, area_h/2 + pan_y)

   Everything is whole numbers: the displayed size of a sw x sh media is
   round(sw * zn / zd), computed with integer arithmetic only. Floating point
   is deliberately not used - a 53-bit mantissa cannot hold the products this
   model reaches - so "zoom twice by 15%" is exactly 1.15^2 and never
   1.1499999.

   Every entry point asserts the view it is handed and the out parameter it
   writes to.
   -------------------------------------------------------------------------- */

typedef struct MediaRect {
    int x0, y0, x1, y1;       /* exclusive x1/y1: the rect on screen   */
    int dw, dh;               /* displayed size of the media          */
    long long zn, zd;         /* the effective zoom, reduced          */
    bool clipped;             /* true when part of the media is off-screen   */
} MediaRect;

/* The largest displayed side a handler working from resident pixels can sample. */
#define DISPLAY_LIMIT (1 << 27)

/* One view. The caller owns the object: it allocates it (static, stack or
   heap) and initializes it with transform_init(). Every member is private to
   transform.c, hence the leading underscore. */
typedef struct Transform {
    ZoomMode  _mode;            /* the zoom rule currently in effect          */
    long long _zn, _zd;         /* the custom zoom, reduced                   */
    long long _pan_x, _pan_y;   /* device pixels off the area centre          */
    int _media_w, _media_h;     /* the media, in its own pixels               */
    int _area_w, _area_h;       /* the area the media is fitted to            */
    int _paint_limit;           /* largest displayed side the handler can draw */
} Transform;

/* A fresh view: the configured default zoom, no pan, nothing fitted yet. */
void transform_init(Transform* t);

/* Called by the media model whenever the media or the media area changes.
   `paint_limit` is the largest displayed side the handler can produce: a pixel
   handler uses DISPLAY_LIMIT, a handler that rasterizes on demand the range its
   rasterizer addresses. */
void transform_note_media(Transform* t, int w, int h, int paint_limit);
void transform_note_area(Transform* t, int w, int h);

/* Start from the configured default zoom, media centred. */
void transform_reset(Transform* t);

/* Carry the zoom rule, the zoom, the pan and the sizes they were computed from
   onto another view: a media object read again displays as its predecessor did. */
void transform_copy(Transform* dst, const Transform* src);

ZoomMode transform_mode(const Transform* t);
void transform_cycle_mode(Transform* t);       /* fit -> fill -> 100% -> fit */

void transform_zoom_in(Transform* t);
void transform_zoom_out(Transform* t);
void transform_zoom_about(Transform* t, int anchor_x, int anchor_y, int direction);
void transform_zoom_ratio(Transform* t, long long num, long long den); /* zoom *= num/den, centre-held */
void transform_zoom_ratio_about(Transform* t, int anchor_x, int anchor_y,
                                long long num, long long den);
                                /* same factor, held about a client-area point */
void transform_pan(Transform* t, int dx, int dy);    /* screen pixels */

/* How far one pan key press moves the media at the current zoom. */
void transform_pan_delta(const Transform* t, int* dx, int* dy);

/* Geometry of the media as it is currently displayed. */
void transform_rect(const Transform* t, MediaRect* out);
void transform_zoom_rational(const Transform* t, long long* n, long long* d);
int  transform_zoom_percent(const Transform* t);


#ifndef WITHOUT_TESTS
void test_transform_set_mode(Transform* t, ZoomMode mode); /* ZOOM_FIT / ZOOM_FILL / ZOOM_HUNDRED */
#endif // !WITHOUT_TESTS
#endif
