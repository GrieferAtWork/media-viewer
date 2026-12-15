#ifndef APP_TESTS_FIXTURES_LERC_H
#define APP_TESTS_FIXTURES_LERC_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_lerc.c - .lerc1 and .lerc2 files.

   The Lerc 2.x blobs are written by liblerc's encoder: `depth` values per
   pixel in `bands` bands, of the blob's data type, maxZError 0 (lossless).
   An 8-bit blob's samples are fixture_expected_pixel's channels (or its
   luminance for a single value per pixel, or fixture_alpha_at for the fourth);
   a float blob is a ramp from `min` to `min + span` along `axis`
   (1 = x, 2 = y). mask_mod N marks every (x + y) % N == 0 pixel invalid.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct LercSpec {
    int    w, h;
    int    depth;      /* values per pixel */
    int    bands;      /* 1 = interleaved, N = one band per value */
    int    dtype;      /* 1 uchar, 6 float */
    int    version;    /* codec version 2..6; 0 = the current one */
    int    mask_mod;   /* 0: all pixels valid */
    double min, span;  /* float blobs: value = min + span * t along axis */
    int    axis;       /* 1: along x, 2: along y */
    unsigned int seed;
} LercSpec;

double fixture_lerc_value(const LercSpec* spec, int x, int y, int component);
bool   fixture_write_lerc(const char* name, const LercSpec* spec);

/* Copy of the Lerc 1.0 blob shipped with liblerc; `keep` 0 copies it whole. */
bool fixture_copy_lerc1(const char* name, size_t keep);

void fixtures_prepare_lerc(void);

#endif
