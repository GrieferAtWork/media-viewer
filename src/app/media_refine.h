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

   One MediaRefine per media item: the cached cells and the queued pass belong to
   the item whose pane they refine. Its members are private to media_refine.c.
   Every entry point asserts the refinement it is handed.
   -------------------------------------------------------------------------- */

typedef struct MediaRefine {
    /* The destination cells of the rect currently on screen. */
    CellGrid             _cell_cache;          /* [valid_if(_cell_cache.cells)] [owned] the cached cells */
    const unsigned char* _cache_pixels;        /* [valid_if(_cell_cache.cells)] the pixel buffer the
                                                grid was averaged from, not owned here */
    long long            _cache_content_gen;   /* [valid_if(_cell_cache.cells)] generation of those pixels */
    long long            _cache_zoom_num;      /* [valid_if(_cell_cache.cells)] the zoom the grid was built for */
    long long            _cache_zoom_den;      /* [valid_if(_cell_cache.cells)] ... of that zoom */

    /* The exact-average pass the last composite queued. */
    const Image*         _pass_pixels;         /* [0..1] the image whose rows the pass averages */
    MediaRect            _pass_view;           /* [valid_if(_pass_pending)] the view the pass was painted into */
    MediaBg              _pass_background;     /* [valid_if(_pass_pending)] the media background behind it */
    int                  _pass_x0, _pass_y0;   /* [valid_if(_pass_pending)] destination rect of the pass */
    int                  _pass_x1, _pass_y1;   /* [valid_if(_pass_pending)] ... [x0,x1) x [y0,y1) */
    int                  _pass_next_row;       /* [valid_if(_pass_pending)] first row not yet drawn */
    bool                 _pass_pending;        /* a pass is outstanding */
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

/* The grid the call above built, and the cell it holds at destination (dx, dy). */
CellGrid*      media_refine_grid(MediaRefine* refine);
unsigned char* media_refine_cell(const MediaRefine* refine, int dx, int dy);

/* Queue the exact-average pass over the rect just painted. */
void media_refine_start(MediaRefine* refine, const Image* im, const MediaRect* view,
                        const MediaBg* bg, int x0, int y0, int x1, int y1);

/* Drop the queued pass, and with `media_refine_release` the cached grid too. */
void media_refine_clear(MediaRefine* refine);
void media_refine_release(MediaRefine* refine);

/* The part of the pass still outstanding: true when there is any. */
bool media_refine_range(const MediaRefine* refine, int* x0, int* y0, int* x1, int* y1);

/* Draw row `y` of the pass into `bits` (rows `stride` pixels apart, the visible
   row `row_w` pixels wide); returns how many cells it sampled. */
int media_refine_row(MediaRefine* refine, int y, unsigned char* bits, int stride, int row_w);


#ifndef WITHOUT_TESTS
/* How many destination cells `refine` caches: 0 when nothing is cached. */
int test_media_cell_cache_cells(const MediaRefine* refine);
#endif // !WITHOUT_TESTS
#endif
