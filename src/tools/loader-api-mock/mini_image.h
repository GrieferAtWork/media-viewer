#ifndef MINI_IMAGE_H
#define MINI_IMAGE_H

#include <stddef.h>

/* Stand-in for src/app/image.h: same shape, same ownership rules. */

typedef struct Image {
    int            w;
    int            h;
    unsigned char* rgba;              /* w*h*4 bytes, or NULL */
} Image;

void   image_init(Image* im);
void   image_free(Image* im);
int    image_has_pixels(const Image* im);
size_t image_byte_count(const Image* im);

/* Adopt a decoder's buffer: the Image owns rgba afterwards. */
int    image_set(Image* im, int w, int h, unsigned char* rgba);

/* Grow/replace the buffer so it can hold w x h pixels. Reuses the existing
   allocation when the size already matches, so a frame-to-frame update needs
   no fresh malloc. */
int    image_reuse(Image* im, int w, int h);

/* Deep copy src into dst. */
int    image_copy(Image* dst, const Image* src);

int    image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a);

#endif
