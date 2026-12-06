#ifndef MINI_IMAGE_H
#define MINI_IMAGE_H

#include <stddef.h>
#include <stdbool.h>

/* Stand-in for src/app/image.h: same shape, same ownership rules. */

typedef struct Image {
    int            w;
    int            h;
    unsigned char* rgba;              /* [0..w * h * 4] [owned] the pixels; NULL when empty */
} Image;

void   image_init(Image* im);
void   image_fini(Image* im);
bool   image_has_pixels(const Image* im);
size_t image_byte_count(const Image* im);

/* Adopt a decoder's buffer: the Image owns rgba afterwards. */
bool   image_set(Image* im, int w, int h, unsigned char* rgba);

/* Grow/replace the buffer so it can hold w x h pixels. Reuses the existing
   allocation when the size already matches, so a frame-to-frame update needs
   no fresh malloc. */
bool   image_reuse(Image* im, int w, int h);

/* Deep copy src into dst. */
bool   image_copy(Image* dst, const Image* src);

bool   image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a);

#endif
