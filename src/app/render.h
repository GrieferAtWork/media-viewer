#ifndef APP_RENDER_H
#define APP_RENDER_H

#include <windows.h>

/* --------------------------------------------------------------------------
   render.c - flicker-free rendering pipeline.

   Everything is composited into an off-screen DIB the size of the client
   area, then copied to the window with a single BitBlt. `ui_invalidate()`
   is the only redraw entry point.

   `frame_capture()` BitBlt's the *real* window client area into an RGBA
   buffer so the self-test suite can assert on actual on-screen pixels.
   -------------------------------------------------------------------------- */

typedef struct Frame {
    int          w;
    int          h;
    unsigned char* rgba;   /* w*h*4, row-major, top row first */
} Frame;

void render_init(void);
void render_resize(int w, int h);

/* Colour model (Phase 1 wires these to the .ini config). */
void render_set_display_background(unsigned char r, unsigned char g, unsigned char b);
void render_set_bar_background(unsigned char r, unsigned char g, unsigned char b);
void render_set_text_colour(unsigned char r, unsigned char g, unsigned char b);
void render_set_status_text(const char* utf8);

void render_get_display_background(int* r, int* g, int* b);
void render_get_bar_background(int* r, int* g, int* b);

void render_composite(void);
void render_paint(HDC dc);              /* blit the composite into `dc` */
void ui_invalidate(void);               /* composite + one atomic paint */

Frame* frame_capture(void);         /* caller must frame_free() */
void   frame_free(Frame* f);

int frame_px(const Frame* f, int x, int y, int* r, int* g, int* b, int* a);
int frame_region_is(const Frame* f, int x0, int y0, int x1, int y1,
                    int r, int g, int b, int a);

#endif
