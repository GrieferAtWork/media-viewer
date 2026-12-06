#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "definc.h"
//

#include <windows.h>
#include "config.h"

/* --------------------------------------------------------------------------
   render.c - flicker-free rendering pipeline.

    * Two off-screen DIBs the size of the client area: a *stage* buffer that
      is composed, and a *visible* buffer that is on screen.
    * render_stage() fills the stage only. render_commit() publishes it with a
      single memcpy and copies it to the window with a single BitBlt, so the
      content on screen never passes through a half-drawn frame.
    * ui_invalidate() is the only redraw entry point: stage + commit, then the
      refinement pass that finishes a linear downsample row by row (see below).

    `frame_capture()` returns the composited visible buffer as RGBA. It is the
    exact content that lands on the window, and it works even when the window
    has never been shown. Child GDI controls (buttons) are drawn by Windows,
    not by the composite, so they are asserted through their HWNDs, not pixels.
    -------------------------------------------------------------------------- */

typedef struct Frame {
    int          w;
    int          h;
    unsigned char* rgba;   /* w*h*4, row-major, top row first */
} Frame;

void render_init(void);
void render_resize(int w, int h);        /* client size change; no-op if <=0 */
void render_shutdown(void);              /* release buffer, font, status text */

void render_set_status_text(const char* utf8);   /* config() owns the colours */

/* The config text font (DPI scaled), for anything that draws text into the
   stage buffer. */
HFONT render_text_font(void);

void render_stage(void);                 /* compose into the stage buffer only */
void render_commit(void);                /* publish stage -> window, atomically */
void render_paint(HDC dc);               /* blit the visible composite into `dc` */
void ui_invalidate(void);                /* stage + commit + refine + repaint   */

/* A linear downsample is composited with the nearest sample first and refined
   afterwards, one complete screen row at a time, in the stage buffer; the
   finished picture is published by a single commit. render_input_pending()
   reports whether UI messages are waiting; a pending message stops the pass,
   and it picks up again at the row it stopped at once the queue is empty. */
int  render_input_pending(void);
void render_refine(void);              /* continue/finish the refinement pass   */

/* Pipeline observability for the self-test suite. */
int  render_composite_count(void);       /* how many scenes have been composed */
int  render_commit_count(void);          /* how many have been published       */
int  render_blit_count(void);            /* whole-window BitBlts               */
int  render_refine_rows(void);           /* rows the refinement sampled        */
int  render_refine_cells(void);          /* destination cells the refinement sampled */
int  render_refine_aborts(void);         /* refinements stopped by input       */
int  render_pending(void);               /* 1: a staged scene awaits commit    */
void render_buffer_size(int* w, int* h); /* size of the composite buffers      */

Frame* frame_capture(void);              /* caller must frame_free()           */
void   frame_free(Frame* f);

int frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);
int frame_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                    int r, int g, int b, int a);

#endif
