#ifndef APP_TRANSFORM_H
#define APP_TRANSFORM_H

#include "definc.h"

#include "config.h"   /* ZoomMode */

/* --------------------------------------------------------------------------
 * transform.c - zoom/pan of one media pane, in whole numbers: zoom = zn/zd
 * (reduced, positive), centre = (pane_w/2 + pan_x, pane_h/2 + pan_y). No
 * floating point anywhere. doc/transform.md.
 * -------------------------------------------------------------------------- */

typedef struct MediaRect {
    int x0, y0, x1, y1;       /* exclusive x1/y1: the rect on screen */
    int dw, dh;               /* displayed size of the media */
    long long zn, zd;         /* the effective zoom, reduced */
    bool clipped;             /* true when part of the media is off-screen */
} MediaRect;

/* The largest displayed side a handler working from resident pixels can sample. */
#define DISPLAY_LIMIT (1 << 27)

/* One view. The caller owns the object: it allocates it (static, stack or
 * heap) and initializes it with transform_init(). Every member is private to
 * transform.c, hence the leading underscore. */
typedef struct Transform {
    ZoomMode  _mode;            /* the zoom rule currently in effect */
    long long _zn, _zd;         /* the custom zoom, reduced */
    long long _pan_x, _pan_y;   /* device pixels off the pane centre */
    int _media_w, _media_h;     /* the media, in its own pixels */
    int _pane_w, _pane_h;       /* the pane the media is fitted to */
    int _paint_limit;           /* largest displayed side the handler can draw */
    const Config* _config;      /* [1..1] [const] the app's settings */
} Transform;

/* A fresh view: the configured default zoom of a media that is not known yet
 * (the still-image key), no pan, nothing fitted yet. */
void transform_init(Transform* t, Config* cfg);

/* Called by the media model whenever the media or its pane changes.
 * `paint_limit` is the largest displayed side the handler can produce: a pixel
 * handler uses DISPLAY_LIMIT, a handler that rasterizes on demand the range its
 * rasterizer addresses. `pan_free_x` is true while a pan-navigate gesture holds
 * the media out of its pane: the caller knows it, the view does not. */
void transform_note_media(Transform* t, int w, int h, int paint_limit, bool pan_free_x);
void transform_note_area(Transform* t, int w, int h, bool pan_free_x);

/* Start over at `mode` - the configured default zoom for the media's class -
 * with the media centred and the pan cleared. */
void transform_reset(Transform* t, ZoomMode mode);

/* Carry the zoom rule, the zoom, the pan and the sizes they were computed from
 * onto another view: a media object read again displays as its predecessor did. */
void transform_copy(Transform* dst, const Transform* src);

ZoomMode transform_mode(const Transform* t);
void transform_cycle_mode(Transform* t);       /* fit -> fill -> 100% -> fit */
void transform_set_mode(Transform* t, ZoomMode mode);  /* one of the four rules,
                                                        * pan cleared */

void transform_zoom_in(Transform* t, bool pan_free_x);
void transform_zoom_out(Transform* t, bool pan_free_x);
void transform_zoom_about(Transform* t, int anchor_x, int anchor_y, int direction,
                         bool pan_free_x);
void transform_zoom_ratio(Transform* t, long long num, long long den, bool pan_free_x);
                                /* zoom *= num/den, centre-held */
void transform_zoom_ratio_about(Transform* t, int anchor_x, int anchor_y,
                                long long num, long long den, bool pan_free_x);
                                /* same factor, held about a client-area point */
/* Zoom driven by a pointer held down and moved: `dy` device pixels of vertical
 * movement multiplied into the zoom as 1 - dy * middle-zoom-step (up = in),
 * held about the point the hold began at. */
void transform_zoom_about_pointer_dy(Transform* t, int anchor_x, int anchor_y, int dy,
                                     bool pan_free_x);

void transform_pan(Transform* t, int dx, int dy, bool pan_free_x);    /* screen pixels */
/* The pan the view holds after every rail has been applied, in device pixels off
 * the pane centre. */
void transform_pan_get(const Transform* t, long long* pan_x, long long* pan_y);

/* Bring the pan back inside the rails the config allows: the media's own view keeps
 * its pan while a navigating pan-navigate gesture is held, and this is what the end
 * of such a gesture calls. Returns true when it brought the media back. */
bool transform_pan_clamp(Transform* t);

/* How far one pan key press moves the media at the current zoom. */
void transform_pan_delta(const Transform* t, int* dx, int* dy);

/* Geometry of the media as it is currently displayed. */
void transform_rect(const Transform* t, MediaRect* out);
void transform_zoom_rational(const Transform* t, long long* n, long long* d);
int  transform_zoom_percent(const Transform* t);

#endif
