#ifndef APP_TESTS_FIXTURES_JBIG_H
#define APP_TESTS_FIXTURES_JBIG_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_jbig.c - JBIG files written by libjbig's encoder.

   The picture is the seeded value fixture_jbig_value(seed, x, y, planes),
   spread over `planes` bit planes, most significant bit first; the decoder
   reads that value back as the gray level fixture_jbig_luma(seed, x, y, planes).
   -------------------------------------------------------------------------- */

typedef struct JbigSpec {
    int w, h;
    int planes;         /* bit planes: 1 = bi-level */
    int layers;         /* resolution layers (0 = none) */
    int l0;             /* layer-0 lines per stripe; 0 = the library default */
    int order;          /* SDE order bits */
    int options;        /* prediction option bits */
    unsigned int seed;
} JbigSpec;

int  fixture_jbig_value(unsigned int seed, int x, int y, int planes);
int  fixture_jbig_luma(unsigned int seed, int x, int y, int planes);
bool fixture_write_jbig(const char* name, const JbigSpec* spec);

void fixtures_prepare_jbig(void);

#endif
