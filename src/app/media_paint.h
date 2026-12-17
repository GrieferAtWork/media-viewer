#ifndef APP_MEDIA_PAINT_H
#define APP_MEDIA_PAINT_H

#include "definc.h"

#include "config.h"
#include "image.h"
#include "transform.h"
#include "scale.h"

/*
   Background painting. Every function paints a rectangle given by its top-left
   pointer, the buffer stride and its width/height, so the caller decides where
   the rectangle starts. The media area and the control-bar band are separate
   rectangles: nothing here paints the band.
*/

/* The display background everywhere in the area except the media rect. */
void paint_area_background(unsigned char* dst, int stride, int area_w, int area_h,
                           int rect_x0, int rect_y0, int rect_x1, int rect_y1,
                           const Config* c);

/* The control-bar band: a band_w x band_h box, empty when there is no bar. */
void paint_band(unsigned char* dst, int stride, int band_w, int band_h, const Config* c);

/* One horizontal run [x0,x1) of area row y: display background beside the media
   rect, media pixels inside it. */
void paint_span(unsigned char* dst, int stride, int y, int x0, int x1,
                const Config* c, const Image* im,
                const MediaRect* view, ScaleKernel kernel,
                const MediaBg* bg, int rx0, int ry0, int rx1, int ry1);

/* The part of the media area a viewport slid by (dx,dy) newly covers: whole rows
   outside the previous area, columns of the rows it shares. */
void paint_exposed(unsigned char* dst, int stride, int area_w, int area_h,
                   int dx, int dy, const Config* c,
                   const Image* im, const MediaRect* view, ScaleKernel kernel,
                   const MediaBg* bg, int rx0, int ry0, int rx1, int ry1);

#endif
