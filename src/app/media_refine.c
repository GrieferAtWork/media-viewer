#include "definc.h"

#include "media_refine.h"

#include <string.h>
#include "util.h"
#include "scale.h"

/* --------------------------------------------------------------------------
   Cache of displayed destination cells for a linear downsample: a byte per cell
   marking which cells hold the exact average, keyed on the item's pixels, the zoom
   and the visible rect, so a pan keeps the cells still on screen. Its size follows
   the window, not the media. doc/rendering.md, doc/scale.md.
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
    r->_cache_picture     = NULL;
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
        const pixel_bgra* s = from->cells +
            (size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0);
        pixel_bgra* d = to->cells +
            (size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0);
        memcpy(d, s, (size_t)(x1 - x0) * sizeof(pixel_bgra));

        const unsigned char* sf = from->exact +
            (size_t)(y - from->y0) * from->grid_w + (size_t)(x0 - from->x0);
        unsigned char* df = to->exact +
            (size_t)(y - to->y0) * to->grid_w + (size_t)(x0 - to->x0);
        memcpy(df, sf, (size_t)(x1 - x0));
    }
}

/* The grid for the rect [dx0,dx1) x [dy0,dy1): built when the source, the zoom or
   the rect change, carrying over the cells the old and the new rect share. */
static bool cells_prepare(MediaRefine* r, const pixel_bgra* pixels, const GpuPicture* picture,
                          long long zn, long long zd,
                          int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    int w = dx1 - dx0, h = dy1 - dy0;
    if (w <= 0 || h <= 0) { cells_release(r); return false; }

    bool same_source = r->_cell_cache.cells &&
                       (pixels   ? r->_cache_pixels  == pixels
                                 : r->_cache_picture == picture);

    if (same_source && r->_cache_content_gen == content_gen &&
        r->_cache_zoom_num == zn && r->_cache_zoom_den == zd &&
        r->_cell_cache.x0 == dx0 && r->_cell_cache.y0 == dy0 &&
        r->_cell_cache.grid_w == w && r->_cell_cache.grid_h == h)
        return true;

    CellGrid old = r->_cell_cache;
    bool carry = same_source && r->_cache_content_gen == content_gen &&
                 r->_cache_zoom_num == zn && r->_cache_zoom_den == zd;

    size_t n = (size_t)w * (size_t)h;
    CellGrid fresh;
    fresh.cells  = (pixel_bgra*)heap_alloc(n * sizeof(pixel_bgra));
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

    r->_cell_cache        = fresh;
    r->_cache_pixels      = pixels;
    r->_cache_picture     = picture;      /* borrowed: the caller owns it */
    r->_cache_content_gen = content_gen;
    r->_cache_zoom_num    = zn;
    r->_cache_zoom_den    = zd;
    return true;
}

bool media_refine_cells(MediaRefine* r, const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    app_assert(r != NULL);
    app_assert(im != NULL);
    if (!image_is_valid(im)) return false;
    return cells_prepare(r, im->bgra, NULL, zn, zd, dx0, dy0, dx1, dy1, content_gen);
}

bool media_refine_cells_picture(MediaRefine* r, const GpuPicture* picture,
                                long long zn, long long zd,
                                int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    app_assert(r != NULL);
    app_assert(picture != NULL);
    return cells_prepare(r, NULL, picture, zn, zd, dx0, dy0, dx1, dy1, content_gen);
}

CellGrid* media_refine_grid(MediaRefine* r) { app_assert(r != NULL); return &r->_cell_cache; }

/* Whether the cached grid holds every cell of destination row dy, columns
   [dx0, dx1). */
static bool cells_cover(const CellGrid* g, int dy, int dx0, int dx1)
{
    return g->cells && g->exact &&
           dy >= g->y0 && dy < g->y0 + g->grid_h &&
           dx0 >= g->x0 && dx1 <= g->x0 + g->grid_w && dx1 > dx0;
}

/* The cached cell at destination (dx, dy) of the current grid. */
pixel_bgra* media_refine_cell(const MediaRefine* r, int dx, int dy)
{
    app_assert(r != NULL);
    return r->_cell_cache.cells +
           (size_t)(dy - r->_cell_cache.y0) * (size_t)r->_cell_cache.grid_w +
           (size_t)(dx - r->_cell_cache.x0);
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

    if (r->_pass_stage) { gpu_stage_end(r->_pass_stage); r->_pass_stage = NULL; }
    r->_pass_source_bits = NULL;
    r->_pass_source_w = r->_pass_source_h = 0;
    r->_pass_pitch = 0;
    free(r->_pass_destination);
    r->_pass_destination = NULL;
    r->_pass_exact  = 0;
    r->_pass_cells  = 0;
    if (r->_pass_picture) {
        gpu_picture_destroy(r->_pass_gpu, r->_pass_picture);
        r->_pass_picture = NULL;
        r->_pass_picture_w = r->_pass_picture_h = 0;
    }
    app_assert(r->_pass_picture == NULL);
    app_assert(r->_pass_picture_w == 0);
    app_assert(r->_pass_picture_h == 0);
    r->_pass_gpu = NULL;
}

void media_refine_release(MediaRefine* r)
{
    app_assert(r != NULL);
    cells_release(r);
    media_refine_clear(r);
}

bool media_refine_is_device(const MediaRefine* r)
{
    app_assert(r != NULL);
    return r->_pass_gpu != NULL;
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
int media_refine_row(MediaRefine* r, int y, pixel_bgra* bits, int stride, int row_w)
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

    if (!cells_cover(&r->_cell_cache, dy, dx0, dx1)) return 0;   /* outside the cached rect */

    int sampled = scale_grid_exact(r->_pass_pixels, r->_pass_view.dw, r->_pass_view.dh,
                                  &r->_cell_cache, dy, dx0, dx1);
    if (sampled)
        scale_blend_cells(media_refine_cell(r, dx0, dy), dx1 - dx0,
                          bits, stride, x0, y, &r->_pass_background);
    return sampled;
}

/* ---------------------------------------------------------------- device pass
   The same refinement over a picture the pane's renderer holds: the texels are
   staged once at the start of the pass, the rect is painted into its own buffer
   from the cached cells - averaged cells as they are, the rest at the nearest
   source sample - and uploaded every time the whole rect is exact. The pane
   draws that buffer, never the source, so a picture once averaged is never
   replaced by its nearest sample. */

GpuPicture* media_refine_start_picture(MediaRefine* r, GpuRenderer* gpu, const GpuPicture* source,
                                       const MediaRect* view, const MediaBg* bg,
                                       int x0, int y0, int x1, int y1)
{
    app_assert(r != NULL);
    app_assert(gpu != NULL);
    app_assert(source != NULL);
    app_assert(view != NULL);
    app_assert(bg != NULL);

    media_refine_clear(r);
    if (x1 <= x0 || y1 <= y0) return NULL;
    if (!cells_cover(&r->_cell_cache, y0 - view->y0, x0 - view->x0, x1 - view->x0))
        return NULL;

    GpuStage* stage = gpu_stage_picture(gpu, source);
    if (!stage) return NULL;

    int w = x1 - x0, h = y1 - y0;
    pixel_bgra* dest = (pixel_bgra*)heap_alloc((size_t)w * (size_t)h * sizeof(pixel_bgra));
    if (!dest) { gpu_stage_end(stage); return NULL; }

    r->_pass_gpu          = gpu;
    r->_pass_stage        = stage;
    r->_pass_source_bits  = gpu_stage_bits(stage);
    r->_pass_source_w     = gpu_stage_width(stage);
    r->_pass_source_h     = gpu_stage_height(stage);
    r->_pass_pitch        = gpu_stage_pitch(stage);
    r->_pass_destination  = dest;
    r->_pass_view         = *view;
    r->_pass_background   = *bg;
    r->_pass_x0           = x0; r->_pass_y0 = y0;
    r->_pass_x1           = x1; r->_pass_y1 = y1;
    r->_pass_cells        = (long long)w * (long long)h;
    r->_pass_pending      = true;

    int dx0 = x0 - view->x0;
    long long exact = 0;
    int open_row = y1;

    for (int row = 0; row < h; ++row) {
        int dy = y0 - view->y0 + row;
        scale_grid_nearest_bits(r->_pass_source_bits, r->_pass_source_w, r->_pass_source_h,
                                r->_pass_pitch, view->dw, view->dh,
                                &r->_cell_cache, dy, dx0, dx0 + w);

        const unsigned char* flags = r->_cell_cache.exact + (size_t)row * (size_t)w;
        int done = 0;
        for (int c = 0; c < w; ++c) done += flags[c];
        exact += done;
        if (done < w && open_row > y0 + row) open_row = y0 + row;

        scale_blend_cells_row(media_refine_cell(r, dx0, dy), w,
                              dest + (size_t)row * (size_t)w, x0, y0 + row, bg);
    }

    r->_pass_exact     = exact;
    r->_pass_next_row  = open_row;
    if (exact == r->_pass_cells) r->_pass_pending = false;

    GpuPicture* picture = gpu_picture_create(gpu, dest, w, h);
    if (picture) media_refine_keep_picture(r, picture, w, h);
    return picture;
}

/* Row y of a device pass, averaged into the pass's own buffer. A row whose cells
   are all cached is left alone: the buffer already holds it. */
int media_refine_row_device(MediaRefine* r, int y)
{
    app_assert(r != NULL);
    if (!r->_pass_pending || !r->_pass_destination) return 0;
    if (y < r->_pass_next_row || y >= r->_pass_y1) return 0;
    r->_pass_next_row = y + 1;

    int x0 = r->_pass_x0;
    int x1 = r->_pass_x1;
    int w  = x1 - x0;
    if (w <= 0) return 0;

    int dy  = y - r->_pass_view.y0;
    int dx0 = x0 - r->_pass_view.x0;
    int dx1 = x1 - r->_pass_view.x0;

    /* A row outside the cached grid has no cells to blend: the pass can never
       publish a rect with a row missing, so it is dropped and the buffer the
       pane is drawing stays as it is. */
    if (!cells_cover(&r->_cell_cache, dy, dx0, dx1)) { media_refine_clear(r); return 0; }

    int sampled = scale_grid_exact_bits(r->_pass_source_bits, r->_pass_source_w,
                                        r->_pass_source_h, r->_pass_pitch,
                                        r->_pass_view.dw,
                                        r->_pass_view.dh, &r->_cell_cache, dy, dx0, dx1);
    if (!sampled) return 0;

    r->_pass_exact += sampled;
    if (r->_pass_exact == r->_pass_cells) r->_pass_pending = false;
    scale_blend_cells_row(media_refine_cell(r, dx0, dy), dx1 - dx0,
                          r->_pass_destination + (size_t)(y - r->_pass_y0) * (size_t)w,
                          x0, y, &r->_pass_background);
    return sampled;
}

/* The device pass's rect once every cell of it holds its exact average: NULL
   while cells are still outstanding. `rect` is the rect the returned pixels
   cover. */
const pixel_bgra* media_refine_finished(MediaRefine* r, RECT* rect)
{
    app_assert(r != NULL);
    app_assert(rect != NULL);
    if (!r->_pass_destination || r->_pass_pending) return NULL;

    if (r->_pass_stage) { gpu_stage_end(r->_pass_stage); r->_pass_stage = NULL; }
    r->_pass_source_bits = NULL;
    rect->left   = r->_pass_x0;
    rect->top    = r->_pass_y0;
    rect->right  = r->_pass_x1;
    rect->bottom = r->_pass_y1;
    return r->_pass_destination;
}

/* The pass takes over `picture`, destroying the one it held; the caller must set
   its own pointer to NULL. */
void media_refine_keep_picture(MediaRefine* r, GpuPicture* picture, int w, int h)
{
    app_assert(r != NULL);
    app_assert(picture != NULL);
    if (r->_pass_picture)
        gpu_picture_destroy(r->_pass_gpu, r->_pass_picture);
    r->_pass_picture     = picture;
    r->_pass_picture_w   = w;
    r->_pass_picture_h   = h;
}

/* A copy of the pass's picture, when it covers exactly this view, rect and
   media background: the pane draws it instead of sampling the source again.
   NULL when there is none; the caller owns the picture it gets. */
GpuPicture* media_refine_result_picture(const MediaRefine* r, const MediaRect* view,
                                       int x0, int y0, int x1, int y1,
                                       const MediaBg* bg, GpuRenderer* gpu)
{
    app_assert(r != NULL);
    app_assert(view != NULL);
    app_assert(bg != NULL);
    if (!r->_pass_picture) return NULL;
    if (r->_pass_view.x0 != view->x0 || r->_pass_view.y0 != view->y0 ||
        r->_pass_view.dw  != view->dw  || r->_pass_view.dh  != view->dh) return NULL;
    if (r->_pass_x0 != x0 || r->_pass_y0 != y0 ||
        r->_pass_x1 != x1 || r->_pass_y1 != y1) return NULL;
    if (r->_pass_background.mode != bg->mode ||
        r->_pass_background.rgb  != bg->rgb  ||
        r->_pass_background.tile != bg->tile) return NULL;
    return gpu_picture_copy(gpu, r->_pass_picture);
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
