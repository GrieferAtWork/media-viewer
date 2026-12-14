#ifndef APP_TESTS_FIXTURES_PCX_H
#define APP_TESTS_FIXTURES_PCX_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_pcx.c - .pcx and .dcx fixtures, written by hand: a 128-byte header,
   run-length encoded scanlines, and the 256-colour palette an 8-bit indexed page
   carries at its end. A .dcx puts the container magic and one offset per page in
   front of the pages themselves.

   Every pixel comes from fixture_expected_pixel, so the decoded colour of any
   page is known analytically; fixture_pcx_pixel() is what the assertions read
   back.
   -------------------------------------------------------------------------- */

typedef struct PcxPageSpec {
    int          w, h;      /* the page's size */
    int          planes;    /* 1 (indexed), 3 (RGB) or 4 (RGBA / RGBI) */
    int          bits;      /* bits per plane: 1, 2, 4 or 8 */
    int          xmin, ymin;/* the origin the header declares */
    unsigned int seed;
    bool         flat;      /* every pixel the same colour: long runs */
    int          stride;    /* 0: the natural stride, padded to an even byte */
} PcxPageSpec;

/* Pages written one after the other: a plain .pcx, however many pages it holds. */
bool fixture_write_pcx(const char* name, const PcxPageSpec* pages, int count);

/* The same pages inside a DCX container: magic, offset index, then the pages. */
bool fixture_write_dcx(const char* name, const PcxPageSpec* pages, int count);

/* A page header only: fields filled in, no image data after it. */
bool fixture_write_pcx_header(const char* name, const PcxPageSpec* page,
                              int planes_override, int comp_override, int stride_override);

/* A DCX whose index holds an offset past the end of the file. */
bool fixture_write_dcx_bad_index(const char* name, const PcxPageSpec* page);

/* The colour and alpha a decoded page holds at (x,y). A flat page stores palette
   index 0 everywhere. */
void fixture_pcx_pixel(unsigned int seed, int x, int y, int planes, int bits, bool flat,
                       int* r, int* g, int* b, int* a);

/* The palette index (x,y) points at, for an indexed page. */
int fixture_pcx_index(int x, int y, int planes, int bits);

void fixtures_prepare_pcx(void);

#endif
