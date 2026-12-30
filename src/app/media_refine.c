#include "definc.h"

#include "media_refine.h"

#include <string.h>
#include "util.h"
#include "scale.h"

/* --------------------------------------------------------------------------
 * Cache of displayed destination cells for a CPU linear downsample: a byte per
 * cell marking which cells hold the exact average, keyed on the item's pixels,
 * the zoom and the visible rect, so a pan keeps the cells still on screen. Its
 * size follows the window, not the media. doc/rendering.md, doc/scale.md.
 * -------------------------------------------------------------------------- */

/* Prepare the caller's storage: no cached cells, no open pass. */
void media_refine_init(MediaRefine* r)
{
    app_assert(r != NULL);
    memset(r, 0, sizeof *r);
}

/* Free everything the instance holds; the object's own storage is the caller's. */
void media_refine_fini(MediaRefine* r)
{
    app_assert(r != NULL);
    media_refine_release(r);
}

/* Free the cached grid: the object keeps no cells and no key. */
static void cells_release(MediaRefine* r)
{
    free(r->_cell_cache.cells);
    free(r->_cell_cache.exact);
    r->_cell_cache.cells = NULL;
    r->_cell_cache.exact = NULL;
    DBG_memset(&r->_cell_cache.x0,     sizeof r->_cell_cache.x0);
    DBG_memset(&r->_cell_cache.y0,     sizeof r->_cell_cache.y0);
    DBG_memset(&r->_cell_cache.grid_w, sizeof r->_cell_cache.grid_w);
    DBG_memset(&r->_cell_cache.grid_h, sizeof r->_cell_cache.grid_h);
    DBG_memset(&r->_cache_pixels,      sizeof r->_cache_pixels);
    DBG_memset(&r->_cache_content_gen, sizeof r->_cache_content_gen);
    DBG_memset(&r->_cache_zoom_num,    sizeof r->_cache_zoom_num);
    DBG_memset(&r->_cache_zoom_den,    sizeof r->_cache_zoom_den);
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
 * the rect change, carrying over the cells the old and the new rect share. */
static bool cells_prepare(MediaRefine* r, const pixel_bgra* pixels,
                          long long zn, long long zd,
                          int dx0, int dy0, int dx1, int dy1, long long content_gen)
{
    int w = dx1 - dx0, h = dy1 - dy0;
    if (w <= 0 || h <= 0) { cells_release(r); return false; }

    bool same_source = r->_cell_cache.cells && r->_cache_pixels == pixels;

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
    fresh.cells  = (pixel_bgra*)malloc(n * sizeof(pixel_bgra));
    fresh.exact  = (unsigned char*)calloc(n, 1);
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
    return cells_prepare(r, im->bgra, zn, zd, dx0, dy0, dx1, dy1, content_gen);
}

CellGrid* media_refine_grid(MediaRefine* r) { app_assert(r != NULL); return &r->_cell_cache; }

/* Whether the cached grid holds every cell of destination row dy, columns
 * [dx0, dx1). */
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
 * The queued CPU pass works on the cached cells and writes the blended result
 * into render.c's composite buffer. */

void media_refine_start(MediaRefine* r, const Image* im, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1)
{
    app_assert(r != NULL);
    app_assert(view != NULL);
    app_assert(bg != NULL);
    r->_pass_pixels     = im;
    r->_cpu_view        = *view;
    r->_cpu_background  = *bg;
    r->_cpu_x0          = x0; r->_cpu_y0 = y0;
    r->_cpu_x1          = x1; r->_cpu_y1 = y1;
    r->_cpu_next_row    = y0;
    r->_cpu_pending     = true;
}

void media_refine_clear(MediaRefine* r)
{
    app_assert(r != NULL);

    r->_cpu_pending = false;
    DBG_memset(&r->_cpu_view,       sizeof r->_cpu_view);
    DBG_memset(&r->_cpu_background, sizeof r->_cpu_background);
    DBG_memset(&r->_cpu_x0,         sizeof r->_cpu_x0);
    DBG_memset(&r->_cpu_y0,         sizeof r->_cpu_y0);
    DBG_memset(&r->_cpu_x1,         sizeof r->_cpu_x1);
    DBG_memset(&r->_cpu_y1,         sizeof r->_cpu_y1);
    DBG_memset(&r->_cpu_next_row,   sizeof r->_cpu_next_row);
    r->_pass_pixels = NULL;

    r->_pass_pending  = false;
    if (r->_pass_picture) {
        gpu_picture_destroy(r->_pass_gpu, r->_pass_picture);
        if (r->_pass_gpu) gpu_release_device(r->_pass_gpu);
        r->_pass_picture = NULL;
    }
    DBG_memset(&r->_pass_gpu,         sizeof r->_pass_gpu);
    DBG_memset(&r->_pass_view,        sizeof r->_pass_view);
    DBG_memset(&r->_pass_background,  sizeof r->_pass_background);
    DBG_memset(&r->_pass_x0,          sizeof r->_pass_x0);
    DBG_memset(&r->_pass_y0,          sizeof r->_pass_y0);
    DBG_memset(&r->_pass_x1,          sizeof r->_pass_x1);
    DBG_memset(&r->_pass_y1,          sizeof r->_pass_y1);
    DBG_memset(&r->_pass_next_row,    sizeof r->_pass_next_row);
    DBG_memset(&r->_pass_source_w,    sizeof r->_pass_source_w);
    DBG_memset(&r->_pass_source_h,    sizeof r->_pass_source_h);
    r->_pass_source = NULL;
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
    return r->_pass_picture != NULL;
}

bool media_refine_range(const MediaRefine* r, int* x0, int* y0, int* x1, int* y1)
{
    app_assert(r != NULL);
    if (r->_pass_picture) {
        if (!r->_pass_pending) return false;
        if (x0) *x0 = r->_pass_x0;
        if (y0) *y0 = r->_pass_next_row;
        if (x1) *x1 = r->_pass_x1;
        if (y1) *y1 = r->_pass_y1;
        return r->_pass_next_row < r->_pass_y1 && r->_pass_x1 > r->_pass_x0;
    }
    if (!r->_cpu_pending) return false;
    if (x0) *x0 = r->_cpu_x0;
    if (y0) *y0 = r->_cpu_next_row;
    if (x1) *x1 = r->_cpu_x1;
    if (y1) *y1 = r->_cpu_y1;
    return r->_cpu_next_row < r->_cpu_y1 && r->_cpu_x1 > r->_cpu_x0;
}

/* Draws row y of the CPU job into `bits` (stride `stride`, the visible row is
 * row_w wide). Returns the number of cells sampled: a cell the previous view
 * already computed is copied, not recalculated. */
int media_refine_row(MediaRefine* r, int y, pixel_bgra* bits, int stride, int row_w)
{
    app_assert(r != NULL);
    if (!r->_cpu_pending || !bits || row_w <= 0) return 0;
    if (y < r->_cpu_next_row || y >= r->_cpu_y1) return 0;
    r->_cpu_next_row = y + 1;

    /* A resize may have made the buffer narrower than the queued row: the
     * extra columns are skipped. */
    int x0 = r->_cpu_x0;
    int x1 = r->_cpu_x1 > row_w ? row_w : r->_cpu_x1;
    if (x1 <= x0) return 0;

    int dy  = y - r->_cpu_view.y0;
    int dx0 = x0 - r->_cpu_view.x0;
    int dx1 = x1 - r->_cpu_view.x0;

    if (!r->_cell_cache.cells) {                  /* no grid: averages straight to bits */
        scale_composite_row(r->_pass_pixels, r->_cpu_view.dw, r->_cpu_view.dh,
                            KERNEL_LINEAR, bits, stride,
                            r->_cpu_view.x0, r->_cpu_view.y0,
                            y, x0, x1, &r->_cpu_background);
        return dx1 - dx0;
    }

    if (!cells_cover(&r->_cell_cache, dy, dx0, dx1)) return 0;   /* outside the cached rect */

    int sampled = scale_grid_exact(r->_pass_pixels, r->_cpu_view.dw, r->_cpu_view.dh,
                                  &r->_cell_cache, dy, dx0, dx1);
    if (sampled)
        scale_blend_cells(media_refine_cell(r, dx0, dy), dx1 - dx0,
                          bits, stride, x0, y, &r->_cpu_background);
    return sampled;
}

/* ---------------------------------------------------------------- device pass
 * The rect the pane shows is a texture the device owns: it is first filled with
 * the nearest texel of every cell, and rows are averaged over it until the whole
 * rect holds the exact cell averages. The source texels never come back to the
 * CPU, so a refinement pass costs nothing but the draws. */

/* The pass already covers this picture, this view, this rect and this backdrop. */
static bool pass_covers(const MediaRefine* r, const GpuPicture* source, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1)
{
    return r->_pass_picture && r->_pass_source == source &&
           r->_pass_view.x0 == view->x0 && r->_pass_view.y0 == view->y0 &&
           r->_pass_view.dw  == view->dw  && r->_pass_view.dh  == view->dh &&
           r->_pass_x0 == x0 && r->_pass_y0 == y0 &&
           r->_pass_x1 == x1 && r->_pass_y1 == y1 &&
           r->_pass_background.mode == bg->mode &&
           r->_pass_background.rgb  == bg->rgb  &&
           r->_pass_background.tile == bg->tile;
}

/* The same picture at the same zoom behind a different rect: the cells the two
 * rects share move with the rect, the rest start at their nearest texel. */
static bool pass_carries(const MediaRefine* r, const GpuPicture* source, const MediaRect* view,
                         const MediaBg* bg)
{
    return r->_pass_picture && r->_pass_source == source &&
           r->_pass_view.dw == view->dw && r->_pass_view.dh == view->dh &&
           r->_pass_background.mode == bg->mode &&
           r->_pass_background.rgb  == bg->rgb  &&
           r->_pass_background.tile == bg->tile;
}

GpuPicture* media_refine_pass_picture(MediaRefine* r, GpuRenderer* gpu,
                                      const GpuPicture* source, const MediaRect* view,
                                      const MediaBg* bg, int x0, int y0, int x1, int y1)
{
    app_assert(r != NULL);
    app_assert(gpu != NULL);
    app_assert(source != NULL);
    app_assert(view != NULL);
    app_assert(bg != NULL);

    if (x1 <= x0 || y1 <= y0) { media_refine_clear(r); return NULL; }

    if (pass_covers(r, source, view, bg, x0, y0, x1, y1))
        return gpu_picture_copy(gpu, r->_pass_picture);

    int sw = gpu_picture_width(source);
    int sh = gpu_picture_height(source);
    int w  = x1 - x0, h = y1 - y0;
    if (sw <= 0 || sh <= 0) { media_refine_clear(r); return NULL; }

    bool carry = pass_carries(r, source, view, bg);

    GpuPicture* fresh = gpu_picture_target(gpu, w, h);
    if (!fresh) { media_refine_clear(r); return NULL; }

    /* Every cell of the new rect at its nearest source texel. */
    GpuDraw fill;
    memset(&fill, 0, sizeof fill);
    fill.picture = source;
    fill.src_w   = sw;  fill.src_h = sh;
    fill.rect_x0 = x0;  fill.rect_y0 = y0;
    fill.rect_x1 = x1;  fill.rect_y1 = y1;
    fill.dst_x0  = x0 - view->x0;
    fill.dst_y0  = y0 - view->y0;
    fill.view_w  = view->dw;
    fill.view_h  = view->dh;
    gpu_paint_target(gpu, fresh, &fill, x0, y0);

    int next_row = y0;

    if (carry) {
        /* Cells are shared between the two passes, not pixels: the rects can be
         * at different places while the view grid slides under them. */
        int nx0 = x0 - view->x0,  nx1 = x1 - view->x0;
        int ny0 = y0 - view->y0,  ny1 = y1 - view->y0;
        int cx0 = r->_pass_x0 - r->_pass_view.x0, cx1 = r->_pass_x1 - r->_pass_view.x0;
        int cy0 = r->_pass_y0 - r->_pass_view.y0, cy1 = r->_pass_y1 - r->_pass_view.y0;

        int ox0 = cx0 > nx0 ? cx0 : nx0, ox1 = cx1 < nx1 ? cx1 : nx1;
        int oy0 = cy0 > ny0 ? cy0 : ny0, oy1 = cy1 < ny1 ? cy1 : ny1;

        if (ox1 > ox0 && oy1 > oy0) {
            GpuDraw shift;
            memset(&shift, 0, sizeof shift);
            shift.picture = r->_pass_picture;          /* borrowed: the pass owns it */
            shift.src_w   = gpu_picture_width(r->_pass_picture);
            shift.src_h   = gpu_picture_height(r->_pass_picture);
            shift.rect_x0 = x0 + ox0 - nx0;
            shift.rect_y0 = y0 + oy0 - ny0;
            shift.rect_x1 = x0 + ox1 - nx0;
            shift.rect_y1 = y0 + oy1 - ny0;
            shift.dst_x0  = ox0 - cx0;
            shift.dst_y0  = oy0 - cy0;
            shift.view_w  = shift.src_w;
            shift.view_h  = shift.src_h;
            gpu_paint_target(gpu, fresh, &shift, x0, y0);

            /* Rows the old pass averaged and the new rect covers whole are exact
             * already; the pass starts where they run out. */
            int exact_to = r->_pass_next_row - r->_pass_view.y0;
            if (exact_to > oy1) exact_to = oy1;
            if (ox0 == nx0 && ox1 == nx1 && oy0 <= ny0 && exact_to > ny0)
                next_row = view->y0 + exact_to;
        }
    }

    GpuPicture* previous = r->_pass_picture;
    GpuRenderer* held    = previous ? r->_pass_gpu : NULL;
    if (held != gpu) {
        if (held) gpu_release_device(held);
        gpu_hold_device(gpu);
    }
    r->_pass_gpu         = gpu;
    r->_pass_source      = source;
    r->_pass_picture     = fresh;
    r->_pass_source_w    = sw;
    r->_pass_source_h    = sh;
    r->_pass_view        = *view;
    r->_pass_background  = *bg;
    r->_pass_x0          = x0; r->_pass_y0 = y0;
    r->_pass_x1          = x1; r->_pass_y1 = y1;
    r->_pass_next_row    = next_row;
    r->_pass_pending     = next_row < y1;

    if (previous) gpu_picture_destroy(gpu, previous);
    return gpu_picture_copy(gpu, fresh);
}

/* Row y of the device pass, averaged on the device. */
int media_refine_row_device(MediaRefine* r, int y)
{
    app_assert(r != NULL);
    if (!r->_pass_pending || !r->_pass_picture) return 0;
    if (y < r->_pass_next_row || y >= r->_pass_y1) return 0;

    int w = r->_pass_x1 - r->_pass_x0;
    if (w <= 0 || r->_pass_source == NULL) return 0;
    r->_pass_next_row = y + 1;

    GpuDraw strip;
    memset(&strip, 0, sizeof strip);
    strip.picture = r->_pass_source;
    strip.src_w   = r->_pass_source_w;
    strip.src_h   = r->_pass_source_h;
    strip.rect_x0 = r->_pass_x0;  strip.rect_y0 = y;
    strip.rect_x1 = r->_pass_x1;  strip.rect_y1 = y + 1;
    strip.dst_x0  = r->_pass_x0 - r->_pass_view.x0;
    strip.dst_y0  = y - r->_pass_view.y0;
    strip.view_w  = r->_pass_view.dw;
    strip.view_h  = r->_pass_view.dh;
    strip.area    = true;

    gpu_paint_target(r->_pass_gpu, r->_pass_picture, &strip, r->_pass_x0, r->_pass_y0);
    return w;
}

#ifndef WITHOUT_TESTS
/* How many destination cells the cache holds: the visible rect, never the whole
 * displayed image. 0 when nothing is cached. */
int test_media_cell_cache_cells(const MediaRefine* r)
{
    app_assert(r != NULL);
    return r->_cell_cache.cells ? r->_cell_cache.grid_w * r->_cell_cache.grid_h : 0;
}
#endif // !WITHOUT_TESTS
