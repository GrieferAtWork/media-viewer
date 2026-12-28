#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "definc.h"

#include <windows.h>
#include "config.h"
#include "media.h"      /* Media */
#include "split.h"      /* MediaSplit */
#include "textview.h"   /* TextView */
#include "gpu.h"        /* GpuRenderer */

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * render.c - flicker-free pipeline: render_stage() composes an off-screen DIB,
 * render_commit() BitBlts it to the window in one copy. ui_invalidate() is the
 * only redraw entry point. window.c owns the pipeline of its window; every
 * member of Render is private to render.c. doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* Device px of scene the world DIB keeps around the viewport. */
#define PAN_MARGIN 256

/* The message the display area shows when there is nothing to display. It doubles
 * as the window title while no media item is on screen. */
#define NO_MEDIA_MESSAGE "no media loaded"

/* One rendering pipeline: the world buffer the viewport shows, the unit it
 * composes, the text font the composite lettering uses and the counters that
 * make "exactly one render pass" an assertion. */
typedef struct Render {
    Window*        _owner_window;            /* [1..1] [const] the window this pipeline paints into */
    HBITMAP        _scene_bitmap;            /* [0..1] [owned] the off-screen world DIB (BGRA) */
    pixel_bgra*    _scene_bits;              /* [0.._world_width * _world_height] pixels of _scene_bitmap */
    HDC            _scene_dc;                /* [0..1] [owned] memory DC selecting _scene_bitmap */
    int            _viewport_width;          /* client width the buffer was built for, 0 without one */
    int            _viewport_height;         /* client height the buffer was built for, 0 without one */
    int            _world_width;             /* _viewport_width + 2 * PAN_MARGIN, 0 without a buffer */
    int            _world_height;            /* _viewport_height + 2 * PAN_MARGIN, 0 without a buffer */
    int            _viewport_x;              /* [valid_if(_scene_bitmap != NULL)] viewport origin inside the world */
    int            _viewport_y;              /* [valid_if(_scene_bitmap != NULL)] likewise */
    bool           _scene_pending;           /* a composited scene awaits commit */
#ifndef WITHOUT_TESTS
    long long      _composite_count;         /* scenes this instance composed */
    long long      _commit_count;            /* scenes it published */
    long long      _blit_count;              /* whole-viewport BitBlts out of the buffer */
    long long      _refine_rows_sampled;     /* rows the refinement sampled */
    long long      _refine_cells_sampled;    /* destination cells it sampled */
    long long      _refine_abort_count;      /* refinements stopped by input */
#endif // !WITHOUT_TESTS
    HFONT          _text_font;               /* [0..1] [owned] the font the composite lettering uses */
    int            _text_font_size;          /* [valid_if(_text_font != NULL)] device px that font was built for */
    char*          _text_font_name;          /* [0..1] [owned] the face _text_font came from */
    char*          _status_text;             /* [0..1] [owned] UTF-8 text of the media-area message */
    MediaSplit     _pipeline;                /* [owned] the unit under the cursor, emptied by render_clear_display() */
    CRITICAL_SECTION _gpu_lock;              /* guards _gpu for the loader threads */
    GpuRenderer*   _gpu;                     /* [0..1] [owned] [lock(_gpu_lock)] the media pane's swap chain,
                                              * built and put aside by the window's UI thread; a loader
                                              * thread reads it through `render_gpu_hold`, which takes a
                                              * reference to it */
    bool           _gpu_active;              /* set by the UI thread: the pane is drawn by the device */
    bool           _gpu_aside;               /* the pane is put out of the way while the CPU paints beside the media */
} Render;

/* Build this pipeline for the window it belongs to: its buffers come up at the
 * current client size and its pipeline is prepared for the window's view order.
 * false when the buffer cannot be created; the reason is then in util_last_error(). */
bool render_init(Render* render, Window* owner_window);
void render_resize(Render* render, int w, int h);   /* client size change; no-op if <=0 */
void render_fini(Render* render);                   /* release buffer, font, status text, pipeline, end the instance */

/* The Media object painting the media pane: the media side of the unit on
 * screen, or the item itself when there is no unit. Its zoom, its playback, its
 * loader and its observables are reached through it. */
Media*      render_media(Render* render);
Media*      render_paced_media(Render* render);     /* the item the frame boundary advances */
/* The display pipeline this instance composes. */
MediaSplit* render_split(Render* render);           /* the pipeline this instance composes */
TextView*   render_textview(Render* render);        /* the description pane on screen, NULL without one */

/* The media pane's Direct3D device: one instance per Render, built when Direct3D
 * can be taken and put aside at render_fini once every held reference is let go.
 * The window's UI thread is the only thread that builds it or puts it aside, and
 * the only one that draws the pane: a pointer it takes is borrowed for the
 * duration of the call. Anything else that keeps the pointer takes a reference
 * with `render_gpu_hold` and gives it back with `gpu_release_device`. */

/* The device drawing the media pane right now, NULL when the CPU composes it: the
 * pane comes up for the media it holds according to that media's `*-gpu-rendering`
 * key, and is out of the way when the key is `none`, Direct3D cannot be taken, or
 * the pane holds no media at all. Called on the UI thread only. */
GpuRenderer* render_gpu_visible(Render* render);

/* Put the pane's device out of the way until it is resumed: while it is aside the
 * CPU composes the media, so anything painted beside it reaches the screen. */
void render_gpu_suspend(Render* render);
void render_gpu_resume(Render* render);

/* The pane's device, referenced: whoever keeps the pointer holds it alive until
 * `gpu_release_device`. NULL when the window has no device at all. */
GpuRenderer* render_gpu_hold(Render* render);   // [lock]

/* Put the view-order entry `path` on screen: a pipeline for it, decoded on its
 * own loader threads. With a description file of the same name directly beside it
 * in the order the pair is one unit: the media fills one pane of the display area,
 * the description the other. */
void render_show(Render* render, const char* path);

/* Read the unit on screen from the start again: each of its sides is decoded from
 * the first byte, as if its entry had just been put on screen. */
void render_reload(Render* render);

/* Compose the layered pictures of the unit on screen with the visibility their
 * items carry, on their loader threads: their contexts stay open, so no file is
 * read again. */
void render_recompose(Render* render);

/* Step along the view-order, stepping over a unit as a whole. render_step
 * returns the entry the cursor landed on, or NULL when there is nowhere to
 * step in that direction. */
const char* render_step(Render* render, int delta);
void render_go_prev(Render* render);
void render_go_next(Render* render);

/* Empty the pipeline: no unit, no backdrop, no pane. The display area then shows
 * the placeholder message, and so does the window title. */
void render_clear_display(Render* render);

/* Harvest everything due: the stages the loaders published and the frames the
 * playing media produced. True when either changed what is on screen. The UI
 * thread calls this at a frame boundary - the only place a frame is taken. */
bool render_poll(Render* render);

/* Only the published stages: a decode finished, or the "Loading..." overlay
 * appeared or went away. Playback frames are left for the frame boundary. */
bool render_apply_stages(Render* render);

/* The text the display area shows while nothing paints it: the name of the item the
 * pipeline is on, or the placeholder message when it holds none. */
void render_set_status_text(Render* render, const char* utf8);   /* config() owns the colours */

/* The config text font (DPI scaled), for anything that draws text into the
 * composite buffer. */
HFONT render_text_font(Render* render);

void render_stage(Render* render);                 /* compose the scene into the DIB */
void render_commit(Render* render);                /* one BitBlt of that DIB to the window */
void render_paint(Render* render, HDC dc);         /* blit the composite into `dc` */
void ui_invalidate(Render* render);                /* stage + commit + refine + repaint */

/* A linear downsample is composited with the nearest sample first and refined
 * afterwards, one complete screen row at a time, in the stage buffer; the
 * finished picture is published by a single commit. render_input_pending()
 * reports whether UI messages are waiting; a pending message stops the pass,
 * and it picks up again at the row it stopped at once the queue is empty. */
bool render_input_pending(void);
void render_refine(Render* render);              /* continue/finish the refinement pass */


#ifndef WITHOUT_TESTS
/* Put `path` on screen and wait for it: the decodes of its pipeline are waited
 * for and their stages applied before the call returns. true when the item is
 * displayable. */
bool test_render_load(Render* render, const char* path);

/* Every loader of every pane of this pipeline is at rest. */
bool test_render_wait_idle(Render* render, int timeout_ms);

/* Pipeline observability for the self-test suite. */
int  test_render_composite_count(Render* render);       /* how many scenes have been composed */
int  test_render_commit_count(Render* render);          /* how many have been published */
int  test_render_blit_count(Render* render);            /* whole-window BitBlts */
int  test_render_refine_rows(Render* render);           /* rows the refinement sampled */
int  test_render_refine_cells(Render* render);          /* destination cells the refinement sampled */
int  test_render_refine_aborts(Render* render);         /* refinements stopped by input */
bool test_render_pending(Render* render);               /* true while a staged scene awaits commit */
void test_render_buffer_size(Render* render, int* w, int* h); /* size of the composite buffer */
const char* test_render_status_text(Render* render);          /* the text the empty display area carries */
#endif // !WITHOUT_TESTS
#endif
