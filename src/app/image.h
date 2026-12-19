#ifndef APP_IMAGE_H
#define APP_IMAGE_H

#include "definc.h"

#include <stddef.h>
#include <stdbool.h>

#include "pixel.h"

#ifndef APP_APPLICATION_FWD
#define APP_APPLICATION_FWD
typedef struct Application Application;   /* opaque: defined by application.c */
#endif /* APP_APPLICATION_FWD */

/* --------------------------------------------------------------------------
   image.c - one decoded still image: a heap buffer, no caps. Pixels are
   pixel_bgra values (the order GDI reads a 32-bit DIB); decoders expand
   grayscale, palette and deeper channels.
   -------------------------------------------------------------------------- */

/* Whether any pixel of an image carries alpha below 255. A decoder that knows
   the answer records it; ALPHA_UNKNOWN is scanned once, on the first read. */
typedef enum alpha_state {
    ALPHA_UNKNOWN = 0,    /* not settled yet */
    ALPHA_NO      = 1,    /* every pixel is opaque */
    ALPHA_YES     = 2     /* at least one pixel has alpha below 255 */
} alpha_state;

typedef struct Image {
    int         w;
    int         h;
    pixel_bgra* bgra;                   /* [0..w * h] [owned] the pixels; NULL when
                                        the image is empty */
    alpha_state _alpha;                 /* private: read with image_has_alpha() */
#ifndef WITHOUT_TESTS
    Application*   _app;                  /* [1..1] [const] the app whose pixel counters
                                          these pixels are booked on */
#endif // !WITHOUT_TESTS
} Image;

void   image_init(Image* im, Application* app);
void   image_clear(Image* im);            /* release the pixels, stay reusable */
void   image_fini(Image* im);             /* last call on this instance */
bool   image_is_valid(const Image* im);
size_t image_byte_count(const Image* im);

/* Whether some pixel has alpha below 255. An ALPHA_UNKNOWN state is scanned and
   cached the first time it is read; every later read is free. */
bool   image_has_alpha(const Image* im);

/* Record the answer for pixels written outside these functions. */
void   image_set_alpha(Image* im, alpha_state alpha);

/* Adopt a decoder's buffer. Takes ownership of bgra; on failure bgra is freed
   and the image stays empty. There is no channel argument: a decoder that
   cannot deliver a full pixel has to expand it before calling this. `alpha`
   is the decoder's own answer; pass ALPHA_UNKNOWN when it is not known.
   `set`, `alloc`, `reuse` and `copy` record the reason for a false return in
   util_last_error(); callers do not add one. */
bool   image_set(Image* im, int w, int h, pixel_bgra* bgra, alpha_state alpha);

/* Give an empty image a zeroed pixel buffer of w x h. An image that already has
   pixels is resized with image_reuse, which releases the buffer it held. */
bool   image_alloc(Image* im, int w, int h, alpha_state alpha);

/* Make the image exactly w x h, keeping the existing buffer when the size
   already matches. A caller that fills one Image with successive frames
   therefore allocates once for the whole run. The buffer is refilled by the
   caller, so `alpha` describes what it is about to contain. */
bool   image_reuse(Image* im, int w, int h, alpha_state alpha);

/* dst takes a copy of src's pixels (the old buffer is released). An empty src
   empties dst. */
bool   image_copy(Image* dst, const Image* src);

/* dst ends up holding src's pixels; src is left empty. */
void   image_take(Image* dst, Image* src);

/* Turn a decoder's RGBA pixels into BGRA in place. */
void   pixels_to_bgra(pixel_bgra* px, size_t count);


#ifndef WITHOUT_TESTS
/* The pixel at (x, y); 0 when the point is outside the image. */
pixel_bgra test_image_px(const Image* im, int x, int y);

/* How many pixel buffers the process holds right now, and how many bytes those
   pixels occupy. Both counters move atomically, so a decoder thread and the UI
   thread can each read a consistent number. */
long long test_image_live_buffers(void);
size_t    test_image_live_bytes(void);
#endif // !WITHOUT_TESTS
#endif
