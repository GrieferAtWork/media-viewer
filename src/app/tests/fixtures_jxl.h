#ifndef APP_TESTS_FIXTURES_JXL_H
#define APP_TESTS_FIXTURES_JXL_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   fixtures_jxl.h - JPEG XL fixtures. The vendored libjxl encoder writes them
   losslessly, so every decoded pixel is exactly the seeded one.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct JxlSpec {
    const char*  name;
    int          w, h;
    unsigned int seed;
    int          channels;        /* 1 gray, 3 RGB, 4 RGBA */
    int          thumb_w, thumb_h;/* the preview size; 0 = no preview */
    unsigned int thumb_seed;      /* seed of the preview picture */
    int          frames;          /* 0 or 1: a still; >1: that many frames */
    int          frame_delay_ms;  /* how long each frame of an animation shows */
} JxlSpec;

bool fixture_write_jxl(const JxlSpec* spec);
void fixtures_prepare_jxl(void);

#endif
