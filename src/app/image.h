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
   know which format the pixels came from.

   `source_error` holds the library's own technical description when the decode
   failed; it is what the error view shows in place of the media.
   -------------------------------------------------------------------------- */

typedef struct Image {
    int            w;
    int            h;
    int            channels;              /* always 4: RGBA */
    unsigned char* rgba;                  /* w*h*4 bytes, or NULL */
    char*          source_error;          /* heap string or NULL */
} Image;

void   image_init(Image* im);
void   image_free(Image* im);
int    image_is_valid(const Image* im);
size_t image_byte_count(const Image* im);

/* Adopt a decoder's buffer. Takes ownership of rgba; on failure rgba is freed
   and the image stays empty. There is no channel argument: a decoder that
   cannot deliver 4 bytes per pixel has to expand it before calling this. */
int    image_set(Image* im, int w, int h, unsigned char* rgba);

/* Allocate a zeroed RGBA buffer for w x h. */
int    image_alloc(Image* im, int w, int h);

int    image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a);
void   image_note_error(Image* im, const char* fmt, ...);

#endif
