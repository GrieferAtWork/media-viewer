#ifndef APP_MEDIA_REFINE_H
#define APP_MEDIA_REFINE_H

#include "definc.h"

#include "image.h"
#include "scale.h"      /* CellGrid, MediaBg */
#include "transform.h"  /* MediaRect */
#include "gpu.h"        /* GpuRenderer, GpuPicture */

/* --------------------------------------------------------------------------
 * media_refine.c - exact averages of a linear downsample, painted row by row
 * after the composite. The CPU pass caches its destination cells in a
 * window-sized grid keyed on the pixels, the zoom and the visible rect, so a
 * pan keeps the cells still on screen; the device pass keeps the rect as a
 * texture on the device. One instance per media item; members are private to
 * media_refine.c. doc/rendering.md, doc/gpu.md.
 * -------------------------------------------------------------------------- */

typedef struct MediaRefine {
    /* The destination cells of the rect currently on screen, for a pass the CPU
     * runs. */
    CellGrid             _cell_cache;          /* [valid_if(_cell_cache.cells)] [owned] the cached cells */
    const pixel_bgra*    _cache_pixels;        /* [valid_if(_cell_cache.cells)] the pixel buffer the
                                                * grid was averaged from, not owned here */
    long long            _cache_content_gen;   /* [valid_if(_cell_cache.cells)] generation of those pixels */
    long long            _cache_zoom_num;      /* [valid_if(_cell_cache.cells)] the zoom the grid was built for */
    long long            _cache_zoom_den;      /* [valid_if(_cell_cache.cells)] denominator of that zoom */

    /* The pass the media pane's renderer runs: the rect is a texture on the
     * device, every cell of it first sampled at its nearest texel, then averaged
     * row by row until the whole rect holds the exact cell averages. Nothing of
     * the source ever leaves the device. */
    GpuRenderer*         _pass_gpu;            /* [0..1] [valid_if(_pass_picture != NULL)] the renderer the
                                                * pass draws through; the pass holds a reference to it */
    const GpuPicture*    _pass_source;         /* [0..1] the picture being refined, borrowed */
    GpuPicture*          _pass_picture;        /* [0..1] [owned] the rect's cells, on the device */
    int                  _pass_source_w;       /* [valid_if(_pass_picture)] texels of _pass_source */
    int                  _pass_source_h;       /* ... */
    MediaRect            _pass_view;           /* [valid_if(_pass_picture)] the view the pass paints into */
    MediaBg              _pass_background;     /* [valid_if(_pass_picture)] the media background behind it */
    int                  _pass_x0, _pass_y0;   /* [valid_if(_pass_picture)] destination rect of the pass */
    int                  _pass_x1, _pass_y1;   /* ... [x0,x1) x [y0,y1) */
    int                  _pass_next_row;       /* [valid_if(_pass_picture)] first row not yet averaged */
    bool                 _pass_pending;        /* a pass is outstanding */

    /* The pass the CPU runs over the composite buffer. */
    const Image*         _pass_pixels;         /* [0..1] the image whose rows the pass averages */
    MediaRect            _cpu_view;            /* [valid_if(_cpu_pending)] the view the pass was painted into */
    MediaBg              _cpu_background;      /* [valid_if(_cpu_pending)] the media background behind it */
    int                  _cpu_x0, _cpu_y0;     /* [valid_if(_cpu_pending)] destination rect of the pass */
    int                  _cpu_x1, _cpu_y1;     /* ... [x0,x1) x [y0,y1) */
    int                  _cpu_next_row;        /* [valid_if(_cpu_pending)] first row not yet drawn */
    bool                 _cpu_pending;         /* a pass is outstanding */
} MediaRefine;

/* Prepare the storage the caller supplies: no cached cells, no queued pass. */
void media_refine_init(MediaRefine* refine);

/* Free the cached grid, drop the queued pass and end the instance; the object's
 * own storage belongs to the caller. */
void media_refine_fini(MediaRefine* refine);

/* The grid covering destination rect [dx0,dx1) x [dy0,dy1) for these pixels,
 * zoom and content generation: rebuilt when any of them change, carrying over
 * the cells the old and the new rect share. Returns false when the grid cannot
 * be allocated, in which case the pass averages each row without a cache. */
bool media_refine_cells(MediaRefine* refine, const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen);

/* The grid the call above built, and the cell it holds at destination (dx, dy). */
CellGrid*      media_refine_grid(MediaRefine* refine);
pixel_bgra*    media_refine_cell(const MediaRefine* refine, int dx, int dy);

/* true when an outstanding pass runs on the device rather than on the CPU. */
bool media_refine_is_device(const MediaRefine* refine);

/* Queue the exact-average pass over the rect the CPU composite just painted. */
void media_refine_start(MediaRefine* refine, const Image* im, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1);

/* The same pass run by the pane's renderer. The rect [x0,x1) x [y0,y1) of
 * `source` becomes a texture on the device: every cell starts at its nearest
 * source texel, and rows are averaged in turn until the whole rect is exact. A
 * pass already open for the same picture at the same zoom keeps the cells its
 * old rect and this one share, so a pan moves the refined rect and only the
 * newly exposed cells come from the source.
 * Returns the picture the pane draws (a copy the caller owns), NULL when the
 * pass cannot be opened. */
GpuPicture* media_refine_pass_picture(MediaRefine* refine, GpuRenderer* gpu,
                                      const GpuPicture* source, const MediaRect* view,
                                      const MediaBg* bg, int x0, int y0, int x1, int y1);

/* Average row `y` of a device pass on the device; returns how many cells it drew. */
int media_refine_row_device(MediaRefine* refine, int y);

/* Draw row `y` of the CPU pass into `bits` (rows `stride` pixels apart, the
 * visible row `row_w` pixels wide); returns how many cells it sampled. */
int media_refine_row(MediaRefine* refine, int y, pixel_bgra* bits, int stride, int row_w);

/* Drop the queued pass, and with `media_refine_release` the cached grid too. */
void media_refine_clear(MediaRefine* refine);
void media_refine_release(MediaRefine* refine);

/* The part of the pass still outstanding: true when there is any. */
bool media_refine_range(const MediaRefine* refine, int* x0, int* y0, int* x1, int* y1);

#ifndef WITHOUT_TESTS
/* How many destination cells `refine` caches: 0 when nothing is cached. */
int test_media_cell_cache_cells(const MediaRefine* refine);
#endif // !WITHOUT_TESTS
#endif
