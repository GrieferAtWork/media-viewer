#ifndef APP_TESTS_FIXTURES_JXL_H
#define APP_TESTS_FIXTURES_JXL_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   fixtures_jxl.h - JPEG XL fixtures. ffmpeg.exe's libjxl encoder writes them
   with -distance 0, so every decoded pixel is exactly the seeded one.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct JxlSpec {
    const char*  name;
    int          w, h;
    unsigned int seed;
    int          channels;    /* 1 gray, 3 RGB, 4 RGBA */
    int          effort;      /* 0: the encoder default (7) */
} JxlSpec;

bool fixture_write_jxl(const JxlSpec* spec);
void fixtures_prepare_jxl(void);

#endif
