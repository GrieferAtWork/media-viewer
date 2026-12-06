#ifndef APP_TESTS_FIXTURES_GIF_H
#define APP_TESTS_FIXTURES_GIF_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_gif.c - GIF fixtures, written with gifcap (src/external/gifcap).

   Every GIF fixture draws from one palette: index 0 is the entry gifcap uses as
   the transparent delta marker, and indices 1..255 repeat 64 colours whose
   channels step by 85, so a nearest-colour search can never mistake one for
   another. fixture_gif_color() is what the assertions read back.
   -------------------------------------------------------------------------- */

void fixture_gif_color(int index, int* r, int* g, int* b);

/* Frames written through gifcap: `frames` frames of w x h palette indices in
   frame-major order, delay `delays_cs[f]` centiseconds. loop < 0 omits the
   Netscape extension. */
bool fixture_write_gif_pixels(const char* name, int w, int h, int loop,
                              const int* frame_pixels, const int* delays_cs,
                              int frames);

/* Hand-built frames: exact descriptors, disposal, transparency, local palettes
   and interlacing, compressed by gifcap's LZW encoder.
   x,y,w,h   | the frame's rectangle on the logical screen
   index     | the palette index of every pixel (index + y%4 when per_row)
   delay_cs  | the graphic control extension's delay
   dispose   | 0..3
   transparent | the frame's transparent palette index, -1 for none
   local_base  | > 0: a four-entry local colour table starting at this index
   interlaced  | non-zero paints the frame in the four interlace passes
   data_pixels | pixels the compressed stream holds, w*h when 0 (fewer makes the
                 frame's data end early) */
typedef struct GifFrameSpec {
    int x, y, w, h;
    int index;
    int delay_cs;
    int dispose;
    int transparent;
    int local_base;
    int interlaced;
    int per_row;
    int data_pixels;
} GifFrameSpec;

bool fixture_write_gif_frames(const char* name, int w, int h, int loop,
                              const GifFrameSpec* frames, int count, bool magic87);

/* A GIF89a header with no global colour table and one frame with no local one. */
bool fixture_write_gif_no_palette(const char* name, int w, int h);

/* The same file with its last 30 bytes dropped: the frame data runs off the end. */
bool fixture_write_gif_truncated(const char* name, int w, int h,
                                 const GifFrameSpec* frames, int count);

void fixtures_prepare_gif(void);

#endif
