#ifndef APP_IMAGE_H
#define APP_IMAGE_H

#include "definc.h"
//

#include <stddef.h>

/* --------------------------------------------------------------------------
   image.c - one decoded still image: a heap buffer, no caps.

   Every decoder delivers the same shape: w x h pixels, 4 bytes per pixel in
   RGBA order. Channel counts below 4 (grayscale, palette) and depths above 8
   bits are expanded by the decoder on the way in, so nothing downstream has to
   know which format the pixels came from. The reason a decode failed is not
   stored here: whoever owns the media item keeps the message.
   -------------------------------------------------------------------------- */

typedef struct Image {
    int            w;
    int            h;
    unsigned char* rgba;                  /* w*h*4 bytes, or NULL */
} Image;

void   image_init(Image* im);
void   image_free(Image* im);
int    image_is_valid(const Image* im);
size_t image_byte_count(const Image* im);

/* How many pixel buffers the process holds right now, and how many bytes those
   pixels occupy. Both counters move atomically, so a decoder thread and the UI
   thread can each read a consistent number. */
long long image_live_buffers(void);
size_t    image_live_bytes(void);

/* Adopt a decoder's buffer. Takes ownership of rgba; on failure rgba is freed
   and the image stays empty. There is no channel argument: a decoder that
   cannot deliver 4 bytes per pixel has to expand it before calling this. */
int    image_set(Image* im, int w, int h, unsigned char* rgba);

/* Give an empty image a zeroed RGBA buffer of w x h. An image that already has
   pixels is resized with image_reuse, which releases the buffer it held. */
int    image_alloc(Image* im, int w, int h);

/* Make the image exactly w x h, keeping the existing buffer when the size
   already matches. A caller that fills one Image with successive frames
   therefore allocates once for the whole run. */
int    image_reuse(Image* im, int w, int h);

/* dst takes a copy of src's pixels (the old buffer is released). */
int    image_copy(Image* dst, const Image* src);

int    image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a);

#endif
