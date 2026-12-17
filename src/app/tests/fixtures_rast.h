#ifndef APP_TESTS_FIXTURES_RAST_H
#define APP_TESTS_FIXTURES_RAST_H

#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_rast.c - Sun Raster fixtures for the sun raster reader. Every
   picture is written by hand: a big-endian 32-byte header, an optional colour
   map, then the pixel data, rows padded to a whole 16-bit word.
   fixture_rast_pixel() is the value the assertions read back.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct RastSpec {
    const char* name;
    int w, h;
    int depth;            /* bits per pixel: 1, 4, 8, 24, 32 */
    int type;             /* 1 standard, 2 run-length, 3 RGB */
    int map_type;         /* 0 none, 1 RGB, 2 raw */
    int map_len;          /* map bytes: a multiple of 3 for map type 1 */
    unsigned int seed;
    int flat;             /* >= 0: every stored index/component is this value */
    int length_field;     /* the value written to the header's length field;
                           -1 writes the size of the pixel data */
    int gap_bytes;        /* junk bytes sitting between this picture and the next */
    int trail_bytes;      /* junk bytes after the last picture's pixel data */
    int alpha_flat;       /* >= 0: every 32-bit pixel's alpha is this value */
    int alpha_clear;      /* > 0: the last `alpha_clear` pixels (row-major) have
                           alpha 0, the rest 255 */
} RastSpec;

extern const RastSpec RAST_MONO;      /* 24x16, 1 bit, no map, seed 140 */
extern const RastSpec RAST_4BIT;      /* 13x7, 4 bits, no map, seed 141 */
extern const RastSpec RAST_8BIT;      /* 10x8, 8 bits, no map, seed 142 */
extern const RastSpec RAST_MAP_RGB;   /* 12x9, 8 bits, RGB map of 768 bytes, seed 143 */
extern const RastSpec RAST_MAP_RAW;   /* 12x9, 4 bits, raw map of 16 bytes, seed 144 */
extern const RastSpec RAST_MAP_1;     /* 8x6, 1 bit, RGB map of 6 bytes, seed 145 */
extern const RastSpec RAST_MAP_LONG;  /* 8x6, 1 bit, RGB map of 768 bytes, seed 146 */
extern const RastSpec RAST_RGB24;     /* 16x12, 24 bits, type 3 (red first), seed 147 */
extern const RastSpec RAST_BGR24;     /* 16x12, 24 bits, type 1 (blue first), seed 147 */
extern const RastSpec RAST_RGBA;      /* 8x6, 32 bits, type 3, alpha per pixel, seed 148 */
extern const RastSpec RAST_BGRA;      /* 8x6, 32 bits, type 1, alpha per pixel, seed 149 */
extern const RastSpec RAST_MAP24;     /* 6x5, 24 bits with a map the reader skips, seed 150 */
extern const RastSpec RAST_RLE8;      /* 9x4, 8 bits, run-length, flat with a 128 pixel */
extern const RastSpec RAST_RLE1;      /* 24x16, 1 bit, run-length */
extern const RastSpec RAST_RLE4;      /* 13x7, 4 bits, run-length */
extern const RastSpec RAST_RLE24;     /* 6x4, 24 bits, run-length, type 3 */
extern const RastSpec RAST_RLE32;     /* 6x4, 32 bits, run-length */
extern const RastSpec RAST_RLELONG;   /* 20x16, 8 bits, run-length: one run of 256 bytes */
extern const RastSpec RAST_ALPHA0;    /* 6x4, 32 bits, every alpha byte 0 */
extern const RastSpec RAST_ALPHA_DIFF;/* 6x4, 32 bits, transparent pixels of different colour */
extern const RastSpec RAST_ALPHA_FLAT;/* 6x4, 32 bits, transparent pixels of one colour */
extern const RastSpec RAST_WRONGLEN;  /* 10x8, 8 bits, length field 0 */
extern const RastSpec RAST_BIGLEN;    /* 10x8, 8 bits, length field 99999 */
extern const RastSpec RAST_FIRST;     /* the first picture of rast_two.ras: 24x16, 1 bit */
extern const RastSpec RAST_SECOND;    /* the second: 10x8, 8 bits */

size_t fixture_rast_row_bytes(int w, int depth);
unsigned int fixture_rast_index(const RastSpec* s, int x, int y);
void   fixture_rast_pixel(const RastSpec* s, int x, int y,
                          int* r, int* g, int* b, int* a);

void fixtures_prepare_rast(void);

#endif
