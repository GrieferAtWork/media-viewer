#ifndef APP_MEDIA_REFINE_H
#define APP_MEDIA_REFINE_H

#include "definc.h"
//

#include "image.h"
#include "scale.h"      /* CellGrid, MediaBg */
#include "transform.h"  /* MediaRect */

/* --------------------------------------------------------------------------
   media_refine.c - the exact averages of a linear downsample.

   The composite paints the nearest source sample of every destination cell and
   queues the exact averages as a row-by-row pass. The cells of the visible rect
   are cached in a grid keyed on the item's pixels, the zoom and that rect, so a
   pan keeps the cells still on screen and drops the ones scrolled away. The grid
   is bounded by the window, not by the media.
   -------------------------------------------------------------------------- */

/* The grid covering destination rect [dx0,dx1) x [dy0,dy1) for these pixels,
   zoom and content generation: rebuilt when any of them change, carrying over
   the cells the old and the new rect share. Returns false when the grid cannot
   be allocated, in which case the pass averages each row without a cache. */
bool media_refine_cells(const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen);

/* The grid the call above built, and the cell it holds at destination (dx, dy). */
CellGrid*      media_refine_grid(void);
unsigned char* media_refine_cell(int dx, int dy);

/* Queue the exact-average pass over the rect just painted. */
void media_refine_start(const Image* im, const MediaRect* view, const MediaBg* bg,
                        int x0, int y0, int x1, int y1);

/* Drop the queued pass, and with `media_refine_release` the cached grid too. */
void media_refine_clear(void);
void media_refine_release(void);

/* The part of the pass still outstanding: true when there is any. */
bool media_refine_range(int* x0, int* y0, int* x1, int* y1);

/* Draw row `y` of the pass into `bits` (rows `stride` pixels apart, the visible
   row `row_w` pixels wide); returns how many cells it sampled. */
int media_refine_row(int y, unsigned char* bits, int stride, int row_w);

int test_media_cell_cache_cells(void);

#endif
