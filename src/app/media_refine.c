#include "definc.h"
//

#include "media_refine.h"

#include <string.h>
#include "util.h"
#include "scale.h"

/* --------------------------------------------------------------------------
    Cache of the displayed cells.

    A linear downsample averages many source pixels per destination cell. The grid
    covers exactly the visible destination rect and holds a byte per cell marking
    the cells whose value is the exact average. It is keyed on the item's pixels,
    the zoom and that rect: a pan keeps the cells still on screen and drops the
    ones scrolled away. Its size is bounded by the window, not by the media.
    -------------------------------------------------------------------------- */

/* Free the cached grid: the object keeps no cells and no key. */
static void cells_release(MediaRefine* r)
{
    free(r->_cell_cache.cells);
    free(r->_cell_cache.exact);
    r->_cell_cache.cells  = NULL;
    r->_cell_cache.exact  = NULL;
    r->_cell_cache.x0     = 0;  r->_cell_cache.y0 = 0;
    r->_cell_cache.grid_w = 0;  r->_cell_cache.grid_h = 0;
    r->_cache_pixels      = NULL;
    r->_cache_content_gen = 0;
    r->_cache_zoom_num    = 0;
    r->_cache_zoom_den    = 0;
}

/* Copy every cell the two grids share, values and exact flags together. */
static void cells_copy_overlap(const CellGrid* from, const CellGrid* to)
{
    int x0 = from->x0 > to->x0 ? from->x0 : to->x0;
    int x1 = (from->x0 + from->grid_w) < (to->x0 + to->grid_w)
             ? from->x0 + from->grid_w : to->x0 + to->grid_w;
    int y0 = from->y0 > to->y0 ? from->y0 : to->y0;
    int y1 = (from->y0 + from->grid_h) < (to->y0 + to->grid_h)
             ? from->y0 + from->grid_h : to->y0 + to->grid_h;

    if (x1 <= x0 || y1 <= y0) return;              /* the rects do not touch */

    for (int y = y0; y < y1; ++y) {
        const unsigned char* s = from->cells +
            ((size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0)) * 4;
        unsigned char* d = to->cells +
            ((size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0)) * 4;
        memcpy(d, s, (size_t)(x1 - x0) * 4);

        const unsigned char* sf = from->exact +
            (size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0);
        unsigned char* df = to->exact +
            (size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0);
        memcpy(df, sf, (size_t)(x1 - x0));
    }
}

bool media_refine_cells(MediaRefine* r, const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    app_assert(r != NULL);
    app_assert(im != NULL);
    int w = dx1 - dx0, h = dy1 - dy0;
    if (w <= 0 || h <= 0) { cells_release(r); return false; }

    if (r->_cell_cache.cells && r->_cache_pixels == im->bgra &&
        r->_cache_content_gen == content_gen &&
        r->_cache_zoom_num == zn && r->_cache_zoom_den == zd &&
        r->_cell_cache.x0 == dx0 && r->_cell_cache.y0 == dy0 &&
        r->_cell_cache.grid_w == w && r->_cell_cache.grid_h == h)
        return true;

    CellGrid old = r->_cell_cache;
    bool carry = old.cells && r->_cache_pixels == im->bgra &&
                 r->_cache_content_gen == content_gen &&
                 r->_cache_zoom_num == zn && r->_cache_zoom_den == zd;

    size_t n = (size_t)w * (size_t)h;
    CellGrid fresh;
    fresh.cells  = (unsigned char*)heap_alloc(n * 4);
    fresh.exact  = (unsigned char*)heap_alloc_zero(n);
    fresh.x0     = dx0; fresh.y0 = dy0;
    fresh.grid_w = w;   fresh.grid_h = h;

    if (!fresh.cells || !fresh.exact) {
        free(fresh.cells);
        free(fresh.exact);
        cells_release(r);
        return false;
    }

    if (carry) cells_copy_overlap(&old, &fresh);
    free(old.cells);
    free(old.exact);

    r->_cell_cache      = fresh;
    r->_cache_pixels    = im->bgra;
    r->_cache_content_gen = content_gen;
    r->_cache_zoom_num  = zn;
    r->_cache_zoom_den  = zd;
    return true;
}

CellGrid* media_refine_grid(MediaRefine* r) { app_assert(r != NULL); return &r->_cell_cache; }

/* The cached cell at destination (dx, dy) of the current grid. */
unsigned char* media_refine_cell(const MediaRefine* r, int dx, int dy)
{
    app_assert(r != NULL);
    return r->_cell_cache.cells +
           ((size_t)(dy - r->_cell_cache.y0) * (size_t)r->_cell_cache.grid_w +
            (size_t)(dx - r->_cell_cache.x0)) * 4;
}

/* ---------------------------------------------------------------- refinement
   The queued pass works on the cached cells and writes the blended result into
   render.c's composite buffer. */

void media_refine_start(MediaRefine* r, const Image* im, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1)
{
    app_assert(r != NULL);
    app_assert(view != NULL);
    app_assert(bg != NULL);
    r->_pass_pixels    = im;
    r->_pass_view      = *view;
    r->_pass_background = *bg;
    r->_pass_x0        = x0; r->_pass_y0 = y0;
    r->_pass_x1        = x1; r->_pass_y1 = y1;
    r->_pass_next_row  = y0;
    r->_pass_pending   = true;
}

void media_refine_clear(MediaRefine* r)
{
    app_assert(r != NULL);
    r->_pass_pending  = false;
    r->_pass_x0 = r->_pass_y0 = r->_pass_x1 = r->_pass_y1 = 0;
    r->_pass_next_row = 0;
    r->_pass_pixels   = NULL;
}

void media_refine_release(MediaRefine* r)
{
    app_assert(r != NULL);
    cells_release(r);
    media_refine_clear(r);
}

bool media_refine_range(const MediaRefine* r, int* x0, int* y0, int* x1, int* y1)
{
    app_assert(r != NULL);
    if (!r->_pass_pending) return false;
    if (x0) *x0 = r->_pass_x0;
    if (y0) *y0 = r->_pass_next_row;
    if (x1) *x1 = r->_pass_x1;
    if (y1) *y1 = r->_pass_y1;
    return r->_pass_next_row < r->_pass_y1 && r->_pass_x1 > r->_pass_x0;
}

/* Draws row y of the job into `bits` (stride `stride`, the visible row is
   row_w wide). Returns the number of cells sampled: a cell the previous view
   already computed is copied, not recalculated. */
int media_refine_row(MediaRefine* r, int y, unsigned char* bits, int stride, int row_w)
{
    app_assert(r != NULL);
    if (!r->_pass_pending || !bits || row_w <= 0) return 0;
    if (y < r->_pass_next_row || y >= r->_pass_y1) return 0;
    r->_pass_next_row = y + 1;

    /* A resize may have made the buffer narrower than the queued row: the
       extra columns are skipped. */
    int x0 = r->_pass_x0;
    int x1 = r->_pass_x1 > row_w ? row_w : r->_pass_x1;
    if (x1 <= x0) return 0;

    int dy  = y - r->_pass_view.y0;
    int dx0 = x0 - r->_pass_view.x0;
    int dx1 = x1 - r->_pass_view.x0;

    if (!r->_cell_cache.cells) {                  /* no grid: averages straight to bits */
        scale_composite_row(r->_pass_pixels, r->_pass_view.dw, r->_pass_view.dh,
                            KERNEL_LINEAR, bits, stride,
                            r->_pass_view.x0, r->_pass_view.y0,
                            y, x0, x1, &r->_pass_background);
        return dx1 - dx0;
    }

    int sampled = scale_grid_exact(r->_pass_pixels, r->_pass_view.dw, r->_pass_view.dh,
                                  &r->_cell_cache, dy, dx0, dx1);
    if (sampled)
        scale_blend_cells(media_refine_cell(r, dx0, dy), dx1 - dx0,
                          bits, stride, x0, y, &r->_pass_background);
    return sampled;
}

void media_refine_init(MediaRefine* r)
{
    app_assert(r != NULL);
    memset(r, 0, sizeof(*r));
}

void media_refine_fini(MediaRefine* r)
{
    app_assert(r != NULL);
    media_refine_release(r);
    DBG_memset(r, sizeof(MediaRefine));
}

#ifndef WITHOUT_TESTS
/* How many destination cells the cache holds: the visible rect, never the whole
   displayed image. 0 when nothing is cached. */
int test_media_cell_cache_cells(const MediaRefine* r)
{
    app_assert(r != NULL);
    return r->_cell_cache.cells ? r->_cell_cache.grid_w * r->_cell_cache.grid_h : 0;
}
#endif // !WITHOUT_TESTS
