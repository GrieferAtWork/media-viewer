#ifndef APP_TESTS_FIXTURES_H
#define APP_TESTS_FIXTURES_H

#include <stddef.h>

/* --------------------------------------------------------------------------
   fixtures.c - deterministic media fixtures for the self-test suite.

   Every fixture is derived from a seed, so the expected pixels are known
   analytically: fixture_expected_pixel() is the single source of truth used
   by both the writer and the assertions.

   Files are written to build\selftest\media\ before the first assertion runs.
   -------------------------------------------------------------------------- */

void fixtures_prepare(void);

char* fixture_path(const char* name);   /* heap allocated; caller frees */

void fixture_expected_pixel(unsigned int seed, int x, int y,
                            int* r, int* g, int* b, int* a);

void fixture_fill_rgba(int w, int h, unsigned char* rgba, unsigned int seed);

int fixture_write_png (const char* name, int w, int h, unsigned int seed);
int fixture_write_bmp (const char* name, int w, int h, unsigned int seed);
int fixture_write_jpg (const char* name, int w, int h, unsigned int seed, int quality);
int fixture_write_ppm (const char* name, int w, int h, unsigned int seed);
int fixture_write_pgm (const char* name, int w, int h, unsigned int seed);
int fixture_write_tga (const char* name, int w, int h, unsigned int seed);

/* Exact bytes: used to build truncated headers, disguised extensions and
   small text/SVG fixtures whose contents are asserted verbatim. */
int fixture_write_raw (const char* name, const void* data, size_t len);
int fixture_write_txt (const char* name, const char* utf8_text);
int fixture_write_svg (const char* name, int w, int h);

/* Decode any fixture back to RGBA (heap-allocated; caller frees). */
unsigned char* fixture_decode_rgba(const char* path, int* w, int* h);

#endif
