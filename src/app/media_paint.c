#include "definc.h"
//

#include "media_paint.h"

#include "config.h"
#include "image.h"
#include "transform.h"
#include "scale.h"

/*
   The composite's background: the control-bar band, the display background
   beside the media rect, and the runs a slid viewport exposes. The media
   pixels themselves come from scale.c.
*/

void paint_area_background(unsigned char* dst, int stride, int area_w, int area_h,
                           int rect_x0, int rect_y0,
                           int rect_x1, int rect_y1, const Config* c)
{
    unsigned char r = c->display_bg[0], g = c->display_bg[1], b = c->display_bg[2];

    /* An empty rect (the media slid off the area) means the whole area is
       display background. */
    if (rect_x1 <= rect_x0 || rect_y1 <= rect_y0) {
        for (int y = 0; y < area_h; ++y)
            fill_bgra(dst + (size_t)y * (size_t)stride * 4, area_w, r, g, b, 255);
        return;
    }

    for (int y = 0; y < area_h; ++y) {
        unsigned char* row = dst + (size_t)y * (size_t)stride * 4;
        if (y < rect_y0 || y >= rect_y1) {
            fill_bgra(row, area_w, r, g, b, 255);
            continue;
        }
        if (rect_x0 > 0) fill_bgra(row, rect_x0, r, g, b, 255);
        if (rect_x1 < area_w)
            fill_bgra(row + (size_t)rect_x1 * 4, area_w - rect_x1, r, g, b, 255);
    }
}

void paint_band(unsigned char* dst, int stride, int client_w,
                int media_bottom, int client_h, const Config* c)
{
    for (int y = media_bottom; y < client_h; ++y)
        fill_bgra(dst + (size_t)y * (size_t)stride * 4, client_w,
                  c->bar_bg[0], c->bar_bg[1], c->bar_bg[2], 255);
}

void paint_span(unsigned char* dst, int stride, int y, int x0, int x1,
                int media_bottom, const Config* c, const Image* im,
                const MediaRect* view, ScaleKernel kernel,
                const MediaBg* bg, int rx0, int ry0, int rx1, int ry1)
{
    if (x1 <= x0) return;
    unsigned char* row = dst + (size_t)y * (size_t)stride * 4;

    if (y >= media_bottom) {
        fill_bgra(row + (size_t)x0 * 4, x1 - x0,
                  c->bar_bg[0], c->bar_bg[1], c->bar_bg[2], 255);
        return;
    }
    if (y < ry0 || y >= ry1 || rx1 <= rx0) {
        fill_bgra(row + (size_t)x0 * 4, x1 - x0,
                  c->display_bg[0], c->display_bg[1], c->display_bg[2], 255);
        return;
    }

    int a = x0 > rx0 ? x0 : rx0;
    int b = x1 < rx1 ? x1 : rx1;
    if (a > x0)
        fill_bgra(row + (size_t)x0 * 4, a - x0,
                  c->display_bg[0], c->display_bg[1], c->display_bg[2], 255);
    if (b > a)
        scale_composite_row(im, view->dw, view->dh, kernel, dst, stride,
                            view->x0, view->y0, y, a, b, bg);
    if (b < x1)
        fill_bgra(row + (size_t)b * 4, x1 - b,
                  c->display_bg[0], c->display_bg[1], c->display_bg[2], 255);
}

void paint_exposed(unsigned char* dst, int stride, int client_w, int client_h,
                   int media_bottom, int dx, int dy, const Config* c,
                   const Image* im, const MediaRect* view, ScaleKernel kernel,
                   const MediaBg* bg, int rx0, int ry0, int rx1, int ry1)
{
    int oy0 = dy > 0 ? dy : 0;
    int oy1 = dy + client_h < client_h ? dy + client_h : client_h;

    for (int y = 0; y < client_h; ++y) {
        int x0 = 0, x1 = client_w;

        /* World row ny+y was viewport row y - dy in the previous composite. */
        bool band_moved = (y >= media_bottom) != (y - dy >= media_bottom);

        if (!band_moved && y >= oy0 && y < oy1) {
            if (dx > 0)      x1 = dx < client_w ? dx : client_w;
            else if (dx < 0) { x0 = dx + client_w; if (x0 < 0) x0 = 0; }
            else continue;                 /* nothing moved: nothing to paint */
        }
        paint_span(dst, stride, y, x0, x1, media_bottom, c, im, view, kernel,
                   bg, rx0, ry0, rx1, ry1);
    }
}
