#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "definc.h"
//

#include <windows.h>
#include "config.h"

/* --------------------------------------------------------------------------
   render.c - flicker-free rendering pipeline.

    * One off-screen DIB the size of the client area holds the scene.
    * render_stage() composes it and render_commit() copies it to the window
      with a single BitBlt, so the content on screen never passes through a
      half-drawn frame.
    * ui_invalidate() is the only redraw entry point: stage + commit, then the
      refinement pass that finishes a linear downsample row by row (see below).

    `test_frame_capture()` copies the composited buffer (BGRA, the DIB layout). It is
    the exact content that lands on the window, and it works even when the
    window has never been shown. Child GDI controls (buttons) are drawn by
    Windows, not by the composite, so they are asserted through their HWNDs, not
    pixels.
    -------------------------------------------------------------------------- */

typedef struct Frame {
    int          w;
    int          h;
    unsigned char* bgra;   /* w*h*4, row-major, top row first */
} Frame;

/* The message the media area shows when there is nothing to display. It doubles
   as the window title while no media item is on screen. */
#define NO_MEDIA_MESSAGE "no media loaded"

void render_init(void);
void render_resize(int w, int h);        /* client size change; no-op if <=0 */
void render_shutdown(void);              /* release buffer, font, status text */

void render_set_status_text(const char* utf8);   /* config() owns the colours */

/* The config text font (DPI scaled), for anything that draws text into the
   composite buffer. */
HFONT render_text_font(void);

void render_stage(void);                 /* compose the scene into the DIB      */
void render_commit(void);                /* one BitBlt of that DIB to the window */
void render_paint(HDC dc);               /* blit the composite into `dc`         */
void ui_invalidate(void);                /* stage + commit + refine + repaint   */

/* A linear downsample is composited with the nearest sample first and refined
   afterwards, one complete screen row at a time, in the stage buffer; the
   finished picture is published by a single commit. render_input_pending()
   reports whether UI messages are waiting; a pending message stops the pass,
   and it picks up again at the row it stopped at once the queue is empty. */
bool render_input_pending(void);
void render_refine(void);              /* continue/finish the refinement pass   */

/* Pipeline observability for the self-test suite. */
int  test_render_composite_count(void);       /* how many scenes have been composed */
int  test_render_commit_count(void);          /* how many have been published       */
int  test_render_blit_count(void);            /* whole-window BitBlts               */
int  test_render_refine_rows(void);           /* rows the refinement sampled        */
int  test_render_refine_cells(void);          /* destination cells the refinement sampled */
int  test_render_refine_aborts(void);         /* refinements stopped by input       */
bool test_render_pending(void);               /* true while a staged scene awaits commit */
void test_render_buffer_size(int* w, int* h); /* size of the composite buffer       */

Frame* test_frame_capture(void);              /* caller must test_frame_free()           */
void   test_frame_free(Frame* f);

bool test_frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);

#endif
