#ifndef APP_TESTS_FIXTURES_WBMP_H
#define APP_TESTS_FIXTURES_WBMP_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_wbmp.c - WBMP fixtures for the wbmp reader. A WBMP file is the type
   byte 0, an extended header of septets, the width and height as septets, then
   ceil(w/8)*h bitmap bytes, 1 bit per pixel, MSB first. fixture_wbmp_bit() is
   the bit a file carries at (x, y) and the value the assertions read back.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct WbmpSpec {
    const char* name;
    int         w, h;
    unsigned int seed;
    int         ext_septets;  /* septets in the extended header; 0 = the plain 00 */
} WbmpSpec;

extern const WbmpSpec WBMP_PLAIN;  /* 24x16, seed 130 */
extern const WbmpSpec WBMP_ODD;    /* 13x7, seed 131: the last bitmap bit of a row is padding */
extern const WbmpSpec WBMP_BIG;    /* 200x130, seed 132: dimensions over 127, two septets each */
extern const WbmpSpec WBMP_EXT;    /* 16x8, seed 133: a two-septet extended header */

/* 1 = white, 0 = black: the bit the file stores for pixel (x, y). */
unsigned int fixture_wbmp_bit(const WbmpSpec* spec, int x, int y);

bool fixture_write_wbmp(const WbmpSpec* spec);

void fixtures_prepare_wbmp(void);

#endif
