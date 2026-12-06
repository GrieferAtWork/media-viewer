#ifndef APP_RENDER_H
#define APP_RENDER_H

#include "definc.h"
//

#include <windows.h>
#include "settings.h"

/* --------------------------------------------------------------------------
   render.c - flicker-free rendering pipeline.

   Everything is composited into an off-screen DIB the size of the client
   area, then copied to the window with a single BitBlt. `ui_invalidate()`
   is the only redraw entry point.

   `frame_capture()` returns that composited buffer as RGBA. It is the exact
   content that lands on the window, and it works even when the window has
   never been shown. Child GDI controls (buttons) are drawn by Windows, not
   by the composite, so they are asserted through their HWNDs, not pixels.
   -------------------------------------------------------------------------- */

typedef struct Frame {
    int          w;
    int          h;
    unsigned char* rgba;   /* w*h*4, row-major, top row first */
} Frame;

void render_init(void);
void render_resize(int w, int h);
void render_shutdown(void);           /* release buffer, font, status text */

void render_set_status_text(const char* utf8);   /* settings() owns the colours */

void render_composite(void);
void render_paint(HDC dc);              /* blit the composite into `dc` */
void ui_invalidate(void);               /* composite + one atomic paint */

Frame* frame_capture(void);         /* caller must frame_free() */
void   frame_free(Frame* f);

int frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);
int frame_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                    int r, int g, int b, int a);

#endif
