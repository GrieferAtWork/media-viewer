#ifndef APP_TESTS_FIXTURES_APNG_H
#define APP_TESTS_FIXTURES_APNG_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_apng.c - animated PNG fixtures.

   Valid files come from libpng's APNG writer. The malformed ones are assembled
   chunk by chunk, so a bad fcTL field reaches the decoder unchanged.

   The palette: an index names a colour whose channels are 0, 85, 170 or 255 -
   fixture_apng_color() is what the assertions read back. A frame is its
   rectangle on the canvas; every pixel of it has that colour and `alpha`.
   -------------------------------------------------------------------------- */

typedef struct ApngFrameSpec {
    int x, y, w, h;      /* the frame's rectangle on the canvas */
    int index;           /* palette index of every pixel */
    int alpha;           /* 255 when the frame is opaque */
    int delay_ms;        /* the fcTL delay */
    int dispose;         /* 0 none, 1 background, 2 previous */
    int blend;           /* 0 source, 1 over */
    int interlaced;      /* the file is Adam7 interlaced */
} ApngFrameSpec;

void fixture_apng_color(int index, int* r, int* g, int* b);

/* The value `src` (alpha `sa`) takes when painted over `dst` (alpha `da`) with
   the given blend op. blend 0 replaces the pixel; blend 1 composites. */
void fixture_apng_composite(int blend,
                            int dr, int dg, int db, int da,
                            int sr, int sg, int sb, int sa,
                            int* out_r, int* out_g, int* out_b, int* out_a);

bool fixture_write_apng(const char* name, int w, int h, int plays,
                        const ApngFrameSpec* frames, int count, bool hidden_first);

/* The same file with its last `drop` bytes missing. */
bool fixture_write_apng_truncated(const char* name, int w, int h, int plays,
                                  const ApngFrameSpec* frames, int count, int drop);

/* IHDR + acTL + one fcTL + one full-canvas IDAT + IEND, with the fcTL fields
   given verbatim: zero size, an offset that pushes the frame off the canvas or
   a dispose op libpng rejects. */
bool fixture_write_apng_bad_fcTL(const char* name, int w, int h,
                                 int fw, int fh, int fx, int fy, int dispose);

/* A single-frame PNG with no acTL at all; interlaced when `interlaced` is set. */
bool fixture_write_png_interlaced(const char* name, int w, int h, int index);

void fixtures_prepare_apng(void);

#endif
