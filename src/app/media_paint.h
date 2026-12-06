#ifndef APP_MEDIA_PAINT_H
#define APP_MEDIA_PAINT_H

#include "definc.h"
//

#include "config.h"
#include "image.h"
#include "transform.h"
#include "scale.h"

/* Background painting on the composite's viewport buffer. */

/* The display background everywhere in the media area except the media rect. */
void paint_area_background(unsigned char* dst, int stride, int area_w, int area_h,
                           int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                           const Config* c);

/* The control-bar band: rows [media_bottom, client_h) of the viewport. */
void paint_band(unsigned char* dst, int stride, int client_w,
                int media_bottom, int client_h, const Config* c);

/* One horizontal run [x0,x1) of viewport row y: bar colour below the media
   area, display background beside the media rect, media pixels inside it. */
void paint_span(unsigned char* dst, int stride, int y, int x0, int x1,
                int media_bottom, const Config* c, const Image* im,
                const MediaRect* view, ScaleKernel kernel,
                const MediaBg* bg, int rx0, int ry0, int rx1, int ry1);

/* Paints the part of the new viewport the slid viewport does not already hold:
   the rows outside the old viewport, the columns of the rows it shares, and the
   rows the control band has moved out from under. */
void paint_exposed(unsigned char* dst, int stride, int client_w, int client_h,
                   int media_bottom, int dx, int dy, const Config* c,
                   const Image* im, const MediaRect* view, ScaleKernel kernel,
                   const MediaBg* bg, int rx0, int ry0, int rx1, int ry1);

#endif
