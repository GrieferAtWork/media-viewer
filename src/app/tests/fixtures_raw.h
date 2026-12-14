#ifndef APP_TESTS_FIXTURES_RAW_H
#define APP_TESTS_FIXTURES_RAW_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_raw.h - camera raw fixtures for the LibRaw decoder.

   The files are TIFF/DNG containers written by hand: one IFD holding the raw
   plane, an optional second IFD holding an uncompressed preview. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

/* The 16-bit sample written into band `band` of the raw plane. */
unsigned int fixture_raw_band_value(int band);

/* w x h raw plane of `bands` horizontal bands, each band h/bands rows of the
   same value. preview_seed 0 writes no preview; any other value adds a
   tw x th 8-bit RGB preview built from that seed. */
bool fixture_write_dng(const char* name, int w, int h, int bands,
                       int tw, int th, unsigned int preview_seed);

/* The same container with a raw strip that is only half as long as the file
   declares. */
bool fixture_write_dng_short(const char* name, int w, int h, int bands);

#endif
