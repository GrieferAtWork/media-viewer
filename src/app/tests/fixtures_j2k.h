#ifndef APP_TESTS_FIXTURES_J2K_H
#define APP_TESTS_FIXTURES_J2K_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   fixtures_j2k.h - JPEG 2000 fixtures. ffmpeg.exe's jpeg2000 encoder writes
   them with the reversible DWT, so every decoded pixel is exactly the seeded
   one. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct J2kSpec {
    const char*  name;
    int          w, h;
    unsigned int seed;
    int          channels;        /* 1 gray, 3 RGB, 4 RGBA */
    int          tile_w, tile_h;  /* 0: the encoder default */
    bool         codestream;      /* true: a bare J2K codestream, no JP2 container */
} J2kSpec;

bool fixture_write_j2k(const J2kSpec* spec);
void fixtures_prepare_j2k(void);

#endif
