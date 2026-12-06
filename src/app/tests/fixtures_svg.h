#ifndef APP_TESTS_FIXTURES_SVG_H
#define APP_TESTS_FIXTURES_SVG_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_svg.c - svg fixtures built from shapes whose coverage is exact
   arithmetic, so the raster a test expects is computed, not measured.

   shapes100.svg is 100 x 100 device pixels at zoom 1: a red rect covers
   (10,10) .. (70,50) and a blue circle is centred at (80,80) with radius 15.
   -------------------------------------------------------------------------- */

void fixtures_prepare_svg(void);

void fixture_svg_shape(int* w, int* h,
                      int* rx, int* ry, int* rw, int* rh,
                      int* ccx, int* ccy, int* cr);

bool fixture_write_svg_shapes(const char* name);
bool fixture_write_svg_viewbox(const char* name, int vbw, int vbh);
bool fixture_write_svg_open_tag(const char* name);   /* a tag that never closes */

#endif
