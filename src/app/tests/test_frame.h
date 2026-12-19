#ifndef APP_TESTS_TEST_FRAME_H
#define APP_TESTS_TEST_FRAME_H

#include <windows.h>
#include <stdbool.h>
#include "../render.h"   /* Render */
#include "../window.h"   /* Window */
#include "../pixel.h"    /* pixel_bgra */

/* --------------------------------------------------------------------------
   test_frame.c - the harness's copy of a rendered frame.

   A Frame is the viewport of the pipeline's world buffer: the exact pixels
   render_commit() BitBlts to the window, BGRA, top row first. It exists only
   for the self-test suite; the viewer never reads it back.
   -------------------------------------------------------------------------- */

typedef struct Frame {
    int        w;
    int        h;
    pixel_bgra* bgra;   /* w*h pixels, row-major, top row first */
} Frame;

/* Copy the viewport `render` currently composites in `win`. The caller frees
   it with test_frame_free(). NULL when there is no window or no buffer. */
Frame* test_frame_capture(Window* win, Render* render);

/* Copy whatever a plain window (its own painting plus its child controls) shows
   in its client area. Same lifetime as above. NULL when the capture fails. */
Frame* test_window_capture(HWND hwnd);

void   test_frame_free(Frame* f);

/* The BGRA channels at (x, y); false when the point is outside the frame. */
bool   test_frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);

/* Paint an opaque block of viewport pixels straight into the composite buffer:
   the harness marks the backdrop this way to see whether a composite repaints it. */
void   test_frame_paint(Render* render, int x0, int y0, int x1, int y1,
                        int r, int g, int b);

#endif
