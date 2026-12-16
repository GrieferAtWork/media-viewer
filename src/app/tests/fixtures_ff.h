#ifndef APP_TESTS_FIXTURES_FF_H
#define APP_TESTS_FIXTURES_FF_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_ff.c - farbfeld fixtures for the farbfeld reader. A farbfeld file is
   the `farbfeld` magic, two big-endian 32-bit dimensions and w*h big-endian
   16-bit RGBA samples, so the fixtures are written by hand.
   fixture_ff_sample() is the value a file's pixel carries and fixture_ff_pixel()
   the byte the decoder reads back from it. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct FfSpec {
    const char* name;
    int         w, h;
    unsigned int seed;
    bool        alpha;  /* the fourth channel carries fixture_alpha_at */
    bool        raw16;  /* the samples are raw 16-bit values instead of 8-bit
                         ones scaled by 257, so the decode truncates */
} FfSpec;

/* The prepared fixtures, so an assertion reads the same values the writer used. */
extern const FfSpec FF_RGB;    /* 40x30, opaque, seed 80 */
extern const FfSpec FF_ALPHA;  /* 20x16, seed 81, alpha from fixture_alpha_at */
extern const FfSpec FF_16BIT;  /* 8x8, samples 257 does not divide */

bool fixture_write_ff(const FfSpec* spec);

/* The 16-bit sample `channel` (0=R, 1=G, 2=B, 3=A) of pixel (x, y) carries. */
unsigned int fixture_ff_sample(const FfSpec* spec, int x, int y, int channel);

/* The byte the decoder reads back for that sample: sample / 257. */
void fixture_ff_pixel(const FfSpec* spec, int x, int y,
                      int* r, int* g, int* b, int* a);

void fixtures_prepare_ff(void);

#endif
