#ifndef APP_MEDIA_REFINE_H
#define APP_MEDIA_REFINE_H

#include "definc.h"

#include "image.h"
#include "scale.h"      /* CellGrid, MediaBg */
#include "transform.h"  /* MediaRect */
#include "gpu.h"        /* GpuRenderer, GpuStage */

/* --------------------------------------------------------------------------
   media_refine.c - exact averages of a linear downsample, painted row by row
   after the composite. Cells are cached in a window-sized grid keyed on the
   pixels, zoom and visible rect, so a pan keeps the cells still on screen. One
   instance per media item; members are private to media_refine.c. doc/rendering.md.
   -------------------------------------------------------------------------- */

typedef struct MediaRefine {
    /* The destination cells of the rect currently on screen. */
    CellGrid             _cell_cache;          /* [valid_if(_cell_cache.cells)] [owned] the cached cells */
    const pixel_bgra*    _cache_pixels;        /* [valid_if(_cell_cache.cells)] the pixel buffer the
                                                grid was averaged from, not owned here */
    const GpuPicture*      _cache_picture;       /* [0..1] the device picture the grid was
                                                averaged from, borrowed, NULL for a pixel buffer */
    long long            _cache_content_gen;   /* [valid_if(_cell_cache.cells)] generation of those pixels */
    long long            _cache_zoom_num;      /* [valid_if(_cell_cache.cells)] the zoom the grid was built for */
    long long            _cache_zoom_den;      /* [valid_if(_cell_cache.cells)] denominator of that zoom */

    /* The exact-average pass the last composite queued. */
    const Image*         _pass_pixels;         /* [0..1] the image whose rows the pass averages */
    MediaRect            _pass_view;           /* [valid_if(_pass_pending)] the view the pass was painted into */
    MediaBg              _pass_background;     /* [valid_if(_pass_pending)] the media background behind it */
    int                  _pass_x0, _pass_y0;   /* [valid_if(_pass_pending)] destination rect of the pass */
    int                  _pass_x1, _pass_y1;   /* [valid_if(_pass_pending)] ... [x0,x1) x [y0,y1) */
    int                  _pass_next_row;       /* [valid_if(_pass_pending)] first row not yet drawn */
    int                  _pass_rows_written;   /* [valid_if(_pass_pending)] device rows blended into _pass_destination */
    bool                 _pass_pending;        /* a pass is outstanding */

    /* The same pass drawn through the media pane's renderer: the source texels
       come from a staging copy of the device texture, the finished rect lands in
       a buffer the pane uploads when the pass is done. */
    GpuRenderer*         _pass_gpu;            /* [0..1] [const] the renderer the pass draws through */
    GpuStage*            _pass_stage;          /* [0..1] [owned] the source texels, mapped */
    const pixel_bgra*    _pass_source_bits;    /* [0..1] [valid_if(_pass_stage)] rows of _pass_stage */
    int                  _pass_source_w, _pass_source_h;
    int                  _pass_pitch;          /* [1..1] pixels between rows of _pass_source_bits */
    pixel_bgra*          _pass_destination;    /* [0..1] [owned] the exact rect, (x1-x0) x (y1-y0) */
    GpuPicture*          _pass_picture;        /* [0..1] [owned] the finished rect, on the device */
    int                  _pass_picture_w, _pass_picture_h;
} MediaRefine;

/* Prepare the storage the caller supplies: no cached cells, no queued pass. */
void media_refine_init(MediaRefine* refine);

/* Free the cached grid, drop the queued pass and end the instance; the object's
   own storage belongs to the caller. */
void media_refine_fini(MediaRefine* refine);

/* The grid covering destination rect [dx0,dx1) x [dy0,dy1) for these pixels,
   zoom and content generation: rebuilt when any of them change, carrying over
   the cells the old and the new rect share. Returns false when the grid cannot
   be allocated, in which case the pass averages each row without a cache. */
bool media_refine_cells(MediaRefine* refine, const Image* im, long long zn, long long zd,
                        int dx0, int dy0, int dx1, int dy1, long long content_gen);

/* The same grid for a picture the device holds: the cache is keyed on the
   picture instead of a pixel buffer. */
bool media_refine_cells_picture(MediaRefine* refine, const GpuPicture* picture,
                                long long zn, long long zd,
                                int dx0, int dy0, int dx1, int dy1, long long content_gen);

/* The grid the call above built, and the cell it holds at destination (dx, dy). */
CellGrid*      media_refine_grid(MediaRefine* refine);
pixel_bgra*    media_refine_cell(const MediaRefine* refine, int dx, int dy);

/* true when the queued pass draws through the media pane's renderer. */
bool media_refine_is_device(const MediaRefine* refine);

/* Queue the exact-average pass over the rect just painted. */
void media_refine_start(MediaRefine* refine, const Image* im, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1);

/* The same pass for a picture the pane's renderer holds: the source texels are
   read from a staging copy of `source`, and the finished rect is kept in the
   pass's own buffer until the pane uploads it. */
void media_refine_start_picture(MediaRefine* refine, GpuRenderer* gpu, const GpuPicture* source,
                                const MediaRect* view, const MediaBg* bg,
                                int x0, int y0, int x1, int y1);

/* Draw row `y` of a device pass into its destination buffer; returns how many
   cells the row sampled. A row the cached grid cannot cover drops the pass: its
   destination buffer would stay unwritten. */
int media_refine_row_device(MediaRefine* refine, int y);

/* The finished rect of a device pass, once every row of it is drawn: NULL while
   the pass is outstanding or when a row was never averaged. `rect` is the rect the
   returned pixels cover - the whole rect the pass was queued for, not the rows
   drawn since the last composite. */
const pixel_bgra* media_refine_finished(MediaRefine* refine, RECT* rect);

/* The pass takes over `picture`, destroying the one it held; the caller must
   set its own pointer to NULL. `w`/`h` are the rect the picture covers. */
void media_refine_keep_picture(MediaRefine* refine, GpuPicture* picture, int w, int h);

/* A copy of the finished device pass's picture, when it still covers exactly
   this view and rect: the pane draws it instead of sampling the source again.
   Returns NULL when there is none; the caller owns the picture it returns. */
GpuPicture* media_refine_result_picture(const MediaRefine* refine, const MediaRect* view,
                                        int x0, int y0, int x1, int y1,
                                        GpuRenderer* gpu);

/* Drop the queued pass, and with `media_refine_release` the cached grid too. */
void media_refine_clear(MediaRefine* refine);
void media_refine_release(MediaRefine* refine);

/* The part of the pass still outstanding: true when there is any. */
bool media_refine_range(const MediaRefine* refine, int* x0, int* y0, int* x1, int* y1);

/* Draw row `y` of the pass into `bits` (rows `stride` pixels apart, the visible
   row `row_w` pixels wide); returns how many cells it sampled. */
int media_refine_row(MediaRefine* refine, int y, pixel_bgra* bits, int stride, int row_w);


#ifndef WITHOUT_TESTS
/* How many destination cells `refine` caches: 0 when nothing is cached. */
int test_media_cell_cache_cells(const MediaRefine* refine);
#endif // !WITHOUT_TESTS
#endif
