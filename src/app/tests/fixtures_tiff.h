#ifndef APP_TESTS_FIXTURES_TIFF_H
#define APP_TESTS_FIXTURES_TIFF_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_tiff.c - .tif and .tiff fixtures, written through libtiff's writer.
   Every page's samples come from fixture_expected_pixel, fixture_gray_at or
   fixture_alpha_at, so the decoded colour of any page is known analytically;
   fixture_tiff_pixel is what the assertions read back.
   -------------------------------------------------------------------------- */

typedef struct TiffPageSpec {
    int          w, h;      /* the page's size */
    int          samples;   /* samples per pixel: 1, 3 or 4 */
    int          bits;      /* bits per sample: 1 or 8 */
    int          compression; /* 1 none, 3 PackBits, 5 LZW */
    bool         palette;   /* 8-bit indices into a 256-entry Colormap */
    bool         alpha;     /* the fourth sample is alpha */
    int          rows_per_strip; /* 0: libtiff's default strip height */
    int          tile_w, tile_h; /* 0: the page is stored as strips */
    unsigned int seed;
} TiffPageSpec;

/* Pages written one after the other into one file. */
bool fixture_write_tiff(const char* name, const TiffPageSpec* pages, int count);

/* One page in a BigTIFF container. */
bool fixture_write_tiff_big(const char* name, const TiffPageSpec* page);

/* One page in a big-endian classic TIFF. */
bool fixture_write_tiff_be(const char* name, const TiffPageSpec* page);

/* The colour and alpha a decoded page holds at (x,y). */
void fixture_tiff_pixel(unsigned int seed, int x, int y, int samples, int bits,
                        bool palette, bool alpha, int* r, int* g, int* b, int* a);

/* The palette index the pixel (x,y) of a palette page carries. */
int fixture_tiff_index(int x, int y);

void fixtures_prepare_tiff(void);

#endif
