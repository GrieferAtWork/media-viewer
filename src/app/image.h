#ifndef APP_IMAGE_H
#define APP_IMAGE_H

#include "definc.h"

#include <stddef.h>
#include <stdbool.h>

#ifndef APP_APPLICATION_FWD
#define APP_APPLICATION_FWD
typedef struct Application Application;   /* opaque: defined by application.c */
#endif /* APP_APPLICATION_FWD */

/* --------------------------------------------------------------------------
   image.c - one decoded still image: a heap buffer, no caps. Pixels are 8-bit
   BGRA (the order GDI reads a 32-bit DIB); decoders expand grayscale, palette
   and deeper channels.
   -------------------------------------------------------------------------- */

typedef struct Image {
    int            w;
    int            h;
    unsigned char* bgra;                  /* [0..w * h * 4] [owned] the pixels; NULL when
                                          the image is empty                        */
    bool           has_alpha;             /* some pixel has alpha below 255 */
#ifndef WITHOUT_TESTS
    Application*   _app;                  /* [1..1] [const] the app whose pixel counters
                                          these pixels are booked on                */
#endif // !WITHOUT_TESTS
} Image;

void   image_init(Image* im, Application* app);
void   image_clear(Image* im);            /* release the pixels, stay reusable */
void   image_fini(Image* im);             /* last call on this instance        */
bool   image_is_valid(const Image* im);
size_t image_byte_count(const Image* im);

/* Adopt a decoder's buffer. Takes ownership of bgra; on failure bgra is freed
   and the image stays empty. There is no channel argument: a decoder that
   cannot deliver 4 bytes per pixel has to expand it before calling this. The
   alpha flag is scanned while the buffer is taken over. */
bool   image_set(Image* im, int w, int h, unsigned char* bgra);

/* Give an empty image a zeroed BGRA buffer of w x h. An image that already has
   pixels is resized with image_reuse, which releases the buffer it held. */
bool   image_alloc(Image* im, int w, int h);

/* Make the image exactly w x h, keeping the existing buffer when the size
   already matches. A caller that fills one Image with successive frames
   therefore allocates once for the whole run. */
bool   image_reuse(Image* im, int w, int h);

/* dst takes a copy of src's pixels (the old buffer is released). */
bool   image_copy(Image* dst, const Image* src);

/* Turn a decoder's RGBA pixels into BGRA in place. */
void   pixels_to_bgra(unsigned char* px, size_t count);


#ifndef WITHOUT_TESTS
bool   test_image_px(const Image* im, int x, int y, int* r, int* g, int* b, int* a);

/* How many pixel buffers the process holds right now, and how many bytes those
   pixels occupy. Both counters move atomically, so a decoder thread and the UI
   thread can each read a consistent number. */
long long test_image_live_buffers(void);
size_t    test_image_live_bytes(void);
#endif // !WITHOUT_TESTS
#endif
