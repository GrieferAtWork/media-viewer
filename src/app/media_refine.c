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

static CellGrid             g_cells;
static const unsigned char* g_cells_src;      /* the pixels the grid came from */
static long long            g_cells_gen;      /* content generation of those pixels */
static long long            g_cells_zn, g_cells_zd;

static void cells_release(void)
{
    free(g_cells.cells);
    free(g_cells.exact);
    g_cells.cells = NULL;
    g_cells.exact = NULL;
    g_cells.x0 = g_cells.y0 = 0;
    g_cells.grid_w = g_cells.grid_h = 0;
    g_cells_src = NULL;
    g_cells_gen = 0;
    g_cells_zn = g_cells_zd = 0;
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

bool media_refine_cells(const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    int w = dx1 - dx0, h = dy1 - dy0;
    if (w <= 0 || h <= 0) { cells_release(); return false; }

    if (g_cells.cells && g_cells_src == im->bgra && g_cells_gen == content_gen &&
        g_cells_zn == zn && g_cells_zd == zd && g_cells.x0 == dx0 && g_cells.y0 == dy0 &&
        g_cells.grid_w == w && g_cells.grid_h == h)
        return true;

    CellGrid old = g_cells;
    bool carry = old.cells && g_cells_src == im->bgra &&
                 g_cells_gen == content_gen && g_cells_zn == zn && g_cells_zd == zd;

    size_t n = (size_t)w * (size_t)h;
    CellGrid fresh;
    fresh.cells  = (unsigned char*)heap_alloc(n * 4);
    fresh.exact  = (unsigned char*)heap_alloc_zero(n);
    fresh.x0     = dx0; fresh.y0 = dy0;
    fresh.grid_w = w;   fresh.grid_h = h;

    if (!fresh.cells || !fresh.exact) {
        free(fresh.cells);
        free(fresh.exact);
        cells_release();
        return false;
    }

    if (carry) cells_copy_overlap(&old, &fresh);
    free(old.cells);
    free(old.exact);

    g_cells     = fresh;
    g_cells_src = im->bgra;
    g_cells_gen = content_gen;
    g_cells_zn  = zn;
    g_cells_zd  = zd;
    return true;
}

CellGrid* media_refine_grid(void) { return &g_cells; }

/* The cached cell at destination (dx, dy) of the current grid. */
unsigned char* media_refine_cell(int dx, int dy)
{
    return g_cells.cells + ((size_t)(dy - g_cells.y0) * (size_t)g_cells.grid_w +
                            (size_t)(dx - g_cells.x0)) * 4;
}

/* How many destination cells the cache holds: the visible rect, never the whole
   displayed image. 0 when nothing is cached. */
int test_media_cell_cache_cells(void)
{
    return g_cells.cells ? g_cells.grid_w * g_cells.grid_h : 0;
}

/* ---------------------------------------------------------------- refinement
   The queued pass works on the cached cells and writes the blended result into
   render.c's composite buffer. */
static const Image* g_refine_item;
static MediaRect    g_refine_view;
static MediaBg      g_refine_bg;
static int          g_refine_x0, g_refine_y0, g_refine_x1, g_refine_y1;
static int          g_refine_next;          /* first row of the job not yet drawn */
static bool         g_refine_pending = false;

void media_refine_start(const Image* im, const MediaRect* view, const MediaBg* bg,
                        int x0, int y0, int x1, int y1)
{
    g_refine_item    = im;
    g_refine_view    = *view;
    g_refine_bg      = *bg;
    g_refine_x0      = x0; g_refine_y0 = y0;
    g_refine_x1      = x1; g_refine_y1 = y1;
    g_refine_next    = y0;
    g_refine_pending = true;
}

void media_refine_clear(void)
{
    g_refine_pending = false;
    g_refine_x0 = g_refine_y0 = g_refine_x1 = g_refine_y1 = 0;
    g_refine_next = 0;
}

void media_refine_release(void)
{
    cells_release();
    media_refine_clear();
}

bool media_refine_range(int* x0, int* y0, int* x1, int* y1)
{
    if (!g_refine_pending) return false;
    if (x0) *x0 = g_refine_x0;
    if (y0) *y0 = g_refine_next;
    if (x1) *x1 = g_refine_x1;
    if (y1) *y1 = g_refine_y1;
    return g_refine_next < g_refine_y1 && g_refine_x1 > g_refine_x0;
}

/* Draws row y of the job into `bits` (stride `stride`, the visible row is
   row_w wide). Returns the number of cells sampled: a cell the previous view
   already computed is copied, not recalculated. */
int media_refine_row(int y, unsigned char* bits, int stride, int row_w)
{
    if (!g_refine_pending || !bits || row_w <= 0) return 0;
    if (y < g_refine_next || y >= g_refine_y1) return 0;
    g_refine_next = y + 1;

    /* A resize may have made the buffer narrower than the queued row: the
       extra columns are skipped. */
    int x0 = g_refine_x0;
    int x1 = g_refine_x1 > row_w ? row_w : g_refine_x1;
    if (x1 <= x0) return 0;

    int dy  = y - g_refine_view.y0;
    int dx0 = x0 - g_refine_view.x0;
    int dx1 = x1 - g_refine_view.x0;

    if (!g_cells.cells) {                   /* no grid: averages straight to bits */
        scale_composite_row(g_refine_item, g_refine_view.dw, g_refine_view.dh,
                            KERNEL_LINEAR, bits, stride,
                            g_refine_view.x0, g_refine_view.y0,
                            y, x0, x1, &g_refine_bg);
        return dx1 - dx0;
    }

    int sampled = scale_grid_exact(g_refine_item, g_refine_view.dw, g_refine_view.dh,
                                  &g_cells, dy, dx0, dx1);
    if (sampled)
        scale_blend_cells(media_refine_cell(dx0, dy), dx1 - dx0,
                          bits, stride, x0, y, &g_refine_bg);
    return sampled;
}
