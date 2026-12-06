#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "definc.h"
//

#include <windows.h>
#include "config.h"
#include "media.h"      /* Media */
#include "split.h"      /* MediaSplit */
#include "textview.h"   /* TextView */

/* --------------------------------------------------------------------------
   render.c - flicker-free rendering pipeline.

     * One off-screen DIB the size of the client area holds the scene.
     * render_stage() composes it and render_commit() copies it to the window
       with a single BitBlt, so the content on screen never passes through a
       half-drawn frame.
     * ui_invalidate() is the only redraw entry point: stage + commit, then the
       refinement pass that finishes a linear downsample row by row (see below).

   A pipeline is an object: the caller owns its storage, render_init() fills it
   and render_fini() empties it, and every call works on that instance - so any
   number of pipelines can live in one process. window.c owns the pipeline of
   its window and hands it out with window_render().

   `test_frame_capture()` copies the composited buffer (BGRA, the DIB layout). It is
   the exact content that lands on the window, and it works even when the
   window has never been shown. Child GDI controls (buttons) are drawn by
   Windows, not by the composite, so they are asserted through their HWNDs, not
   pixels.

   Every member of Render is private to render.c.
   -------------------------------------------------------------------------- */

/* Device px of scene the world DIB keeps around the viewport. */
#define PAN_MARGIN 256

typedef struct Frame {
    int          w;
    int          h;
    unsigned char* bgra;   /* w*h*4, row-major, top row first */
} Frame;

/* The message the media area shows when there is nothing to display. It doubles
   as the window title while no media item is on screen. */
#define NO_MEDIA_MESSAGE "no media loaded"

/* One rendering pipeline: the world buffer the viewport shows, the unit it
   composes, the text font the composite lettering uses and the counters that
   make "exactly one render pass" an assertion. */
typedef struct Render {
    HBITMAP        _scene_bitmap;            /* [0..1] [owned] the off-screen world DIB (BGRA) */
    unsigned char* _scene_bits;              /* [0..<_world_width * _world_height * 4>] pixels of _scene_bitmap */
    HDC            _scene_dc;                /* [0..1] [owned] memory DC selecting _scene_bitmap */
    int            _viewport_width;          /* client width the buffer was built for, 0 without one */
    int            _viewport_height;         /* client height the buffer was built for, 0 without one */
    int            _world_width;             /* _viewport_width + 2 * PAN_MARGIN, 0 without a buffer */
    int            _world_height;            /* _viewport_height + 2 * PAN_MARGIN, 0 without a buffer */
    int            _viewport_x;              /* [valid_if(_scene_bitmap != NULL)] viewport origin inside the world */
    int            _viewport_y;              /* [valid_if(_scene_bitmap != NULL)] likewise */
    bool           _scene_pending;           /* a composited scene awaits commit */
    long long      _composite_count;         /* scenes this instance composed */
    long long      _commit_count;            /* scenes it published */
    long long      _blit_count;              /* whole-viewport BitBlts out of the buffer */
    long long      _refine_rows_sampled;     /* rows the refinement sampled */
    long long      _refine_cells_sampled;    /* destination cells it sampled */
    long long      _refine_abort_count;      /* refinements stopped by input */
    HFONT          _text_font;               /* [0..1] [owned] the font the composite lettering uses */
    int            _text_font_size;          /* [valid_if(_text_font != NULL)] device px that font was built for */
    char*          _text_font_name;          /* [0..1] [owned] the face _text_font came from */
    char*          _status_text;             /* [0..1] [owned] UTF-8 text of the media-area message */
    MediaSplit     _pipeline;                /* [owned] the unit under the cursor, emptied by render_clear_display() */
} Render;

/* Build this pipeline for the window it belongs to: its buffers come up at the
   current client size and its pipeline is prepared for the window's view order.
   false when the buffer cannot be created; the reason is then in util_last_error(). */
bool render_init(Render* render);
void render_resize(Render* render, int w, int h);   /* client size change; no-op if <=0 */
void render_fini(Render* render);                   /* release buffer, font, status text, pipeline */

/* The Media object painting the media pane: the media side of the unit on
   screen, or the item itself when there is no unit. Its zoom, its playback, its
   loader and its observables are reached through it. */
Media*      render_media(Render* render);
MediaSplit* render_split(Render* render);           /* the pipeline this instance composes      */
TextView*   render_textview(Render* render);        /* the description pane on screen, NULL without one */

/* Put the view-order entry `path` on screen: a pipeline for it, decoded on its
   own loader threads. With a description file of the same name directly beside it
   in the order the pair is one unit: the media fills one pane of the media area,
   the description the other. */
void render_show(Render* render, const char* path);

/* Step along the view-order, stepping over a unit as a whole. */
void render_go_prev(Render* render);
void render_go_next(Render* render);

/* Put `path` on screen and wait for it: the decodes of its pipeline are waited
   for and their stages applied before the call returns. true when the item is
   displayable. */
bool render_load(Render* render, const char* path);

/* Empty the pipeline: no unit, no backdrop, no pane. The window title goes back
   to the placeholder message. */
void render_clear_display(Render* render);

/* Harvest the decodes that finished since the last composite. True when one
   arrived. render_stage() does it itself; a message handler calls it to know
   whether a repaint is worth doing. */
bool render_poll(Render* render);

/* Every loader of every pane of this pipeline is at rest. */
bool test_render_wait_idle(Render* render, int timeout_ms);

void render_set_status_text(Render* render, const char* utf8);   /* config() owns the colours */

/* The config text font (DPI scaled), for anything that draws text into the
   composite buffer. */
HFONT render_text_font(Render* render);

void render_stage(Render* render);                 /* compose the scene into the DIB      */
void render_commit(Render* render);                /* one BitBlt of that DIB to the window */
void render_paint(Render* render, HDC dc);         /* blit the composite into `dc`         */
void ui_invalidate(Render* render);                /* stage + commit + refine + repaint   */

/* A linear downsample is composited with the nearest sample first and refined
   afterwards, one complete screen row at a time, in the stage buffer; the
   finished picture is published by a single commit. render_input_pending()
   reports whether UI messages are waiting; a pending message stops the pass,
   and it picks up again at the row it stopped at once the queue is empty. */
bool render_input_pending(void);
void render_refine(Render* render);              /* continue/finish the refinement pass   */

/* Pipeline observability for the self-test suite. */
int  test_render_composite_count(Render* render);       /* how many scenes have been composed */
int  test_render_commit_count(Render* render);          /* how many have been published       */
int  test_render_blit_count(Render* render);            /* whole-window BitBlts               */
int  test_render_refine_rows(Render* render);           /* rows the refinement sampled        */
int  test_render_refine_cells(Render* render);          /* destination cells the refinement sampled */
int  test_render_refine_aborts(Render* render);         /* refinements stopped by input       */
bool test_render_pending(Render* render);               /* true while a staged scene awaits commit */
void test_render_buffer_size(Render* render, int* w, int* h); /* size of the composite buffer       */

Frame* test_frame_capture(Render* render);              /* caller must test_frame_free()           */
void   test_frame_free(Frame* f);

bool test_frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);

#endif
