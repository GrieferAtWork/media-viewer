#ifndef APP_SCALE_H
#define APP_SCALE_H

#include "definc.h"
//

#include "config.h"   /* ScaleMethod, MediaBgMode */
#include "image.h"

/* --------------------------------------------------------------------------
   scale.c - the four resampling kernels and the media-background composite.

   A destination pixel d of an axis of length D built from a source axis of
   length S covers the source span [d*S/D, (d+1)*S/D). Every weight is an
   integer:

     nearest : the source pixel containing the centre of that span, weight 1
     linear  : when the axis grows, the two source pixels either side of
               d*S/D with weights (D - f) and f, f = (d*S) mod D
     area    : the overlap of each source pixel with the span

   The nearest pixel is the one whose own centre is closest to the centre of the
   span, so a nearest paint and the exact average of the same destination cell
   describe the same point of the source: refinement does not move the picture.

   A destination pixel is the weighted average of its source pixels; the same
   weights apply to the alpha channel.
   -------------------------------------------------------------------------- */

typedef struct MediaBg {
    MediaBgMode   mode;          /* MEDIA_BG_CHECKERBOARD or MEDIA_BG_SOLID */
    unsigned char rgb[3];        /* one tile of the checkerboard            */
    int           tile;          /* device px per checkerboard tile         */
} MediaBg;

/* The colour of the media background at one screen pixel. Tiles are anchored
   at the origin of the media area, so zooming and panning never move them. */
void media_bg_colour(const MediaBg* bg, int screen_x, int screen_y,
                     unsigned char* out);

/* Write `count` BGRA pixels (RGBA colour given as components) with SSE2. Used
   by the stage fills and by runs of media that need no blending. */
void fill_bgra(unsigned char* dst, int count,
               unsigned char r, unsigned char g, unsigned char b, unsigned char a);

/* The kernel the sampler runs. The config offers "nearest" and "linear";
   "linear" interpolates on a growing axis and area-averages on a shrinking one,
   KERNEL_AREA averages on both. */
typedef enum ScaleKernel {
    KERNEL_NEAREST = 0,
    KERNEL_LINEAR  = 1,
    KERNEL_AREA    = 2
} ScaleKernel;

/* The media kind whose config pair decides the kernel. */
typedef enum ScaleSource {
    SCALE_IMAGE     = 0,
    SCALE_ANIMATION = 1,
    SCALE_VIDEO     = 2
} ScaleSource;

/* The kernel the config picks for going from (sw,sh) to (dw,dh). */
ScaleKernel scale_method_for(const Config* c, ScaleSource source, int sw, int sh, int dw, int dh);

/* Draw the part of `src` that falls inside [x0,x1) x [y0,y1) of the composite
   buffer (BGRA, stride dst_w). The media is displayed as dw x dh with its
   top-left corner at (origin_x, origin_y); transparent pixels are composited
   over the media background. */
void scale_composite(const Image* src, int dw, int dh, ScaleKernel kernel,
                     unsigned char* dst, int dst_w,
                     int origin_x, int origin_y,
                     int x0, int y0, int x1, int y1,
                     const MediaBg* bg);

/* One scanline of the same composite: columns [x0,x1) of row y. Letting the
   caller walk the media one row at a time is what makes a slow downsample
   interruptible. */
void scale_composite_row(const Image* src, int dw, int dh, ScaleKernel kernel,
                         unsigned char* dst, int dst_w,
                         int origin_x, int origin_y,
                         int y, int x0, int x1, const MediaBg* bg);

/* --------------------------------------------------------------------------
   Cached destination cells.

   A CellGrid holds one value per destination cell of the part of the view that
   is on screen: `cells` is grid_w x grid_h BGRA, `exact` one byte per cell (1 =
   the exact area average, 0 = nearest sample or empty). The grid covers the
   destination rect [x0, x0+grid_w) x [y0, y0+grid_h), so it follows the visible
   rect instead of the whole displayed image; cells that scroll off screen are
   dropped.
   -------------------------------------------------------------------------- */

typedef struct CellGrid {
    unsigned char* cells;   /* BGRA, grid_w x grid_h */
    unsigned char* exact;   /* one byte per cell     */
    int x0, y0;             /* destination coords of cell (0,0) */
    int grid_w, grid_h;
} CellGrid;

/* Nearest samples for destination row dy, columns [x0,x1), skipping the cells
   that are already exact. */
void scale_grid_nearest(const Image* src, int dw, int dh, CellGrid* g,
                        int dy, int x0, int x1);

/* Exact area averages for the same cells; returns how many cells were sampled. */
int  scale_grid_exact(const Image* src, int dw, int dh, CellGrid* g,
                      int dy, int x0, int x1);

/* Blend `count` cells of the grid onto dst at screen position (screen_x,
   screen_y), against the media background. */
void scale_blend_cells(const unsigned char* cells, int count,
                       unsigned char* dst, int dst_w,
                       int screen_x, int screen_y, const MediaBg* bg);


#ifndef WITHOUT_TESTS
/* Pure whole-image resampling; dst is dw*dh*4 bytes. */
bool test_scale_nearest(const unsigned char* src, int sw, int sh,
                        unsigned char* dst, int dw, int dh);
bool test_scale_linear (const unsigned char* src, int sw, int sh,
                        unsigned char* dst, int dw, int dh);
bool test_scale_area   (const unsigned char* src, int sw, int sh,
                        unsigned char* dst, int dw, int dh);
#endif // !WITHOUT_TESTS
#endif
