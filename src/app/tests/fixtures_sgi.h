#ifndef APP_TESTS_FIXTURES_SGI_H
#define APP_TESTS_FIXTURES_SGI_H

#include <stddef.h>
#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_sgi.c - SGI fixtures for the sgi reader. Every picture is written
   by hand: a 512-byte big-endian header, then the planes one after the other,
   each plane's scanlines bottom row first, samples 1 or 2 bytes wide. Plain
   storage writes the samples as they are; run-length storage writes an offset
   table, a length table and one block per scanline.
   fixture_sgi_pixel() is the value the assertions read back.
   doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

typedef struct SgiSpec {
    const char* name;
    int w, h;             /* the size the reader gets out of the header */
    int planes;           /* 1, 3 or 4 */
    int bpc;              /* bytes per sample: 1 or 2 */
    int storage;          /* 0 plain, 1 run-length encoded */
    int dim;              /* 1, 2 or 3 */
    unsigned int seed;
    int flat;             /* >= 0: every colour sample is this value */
    int alpha;            /* planes == 4: >= 0 flat alpha, -1 alpha per pixel */
    int reversed;         /* run-length blocks written in reverse table order */
    int gap;              /* junk bytes between run-length blocks */
    int term;             /* the terminator byte written after a block */
    int overlap;          /* >= 0: that table entry repeats entry 0's offset and length */
} SgiSpec;

extern const SgiSpec SGI_GRAY;      /* 24x16, one plane, 1 byte, seed 200 */
extern const SgiSpec SGI_RGB;       /* 20x12, three planes, 1 byte, seed 201 */
extern const SgiSpec SGI_RGBA;      /* 16x10, four planes, 1 byte, seed 202 */
extern const SgiSpec SGI_RGB16;     /* 12x8, three planes, 2 bytes, seed 203 */
extern const SgiSpec SGI_RGBA16;    /* 12x8, four planes, 2 bytes, seed 204 */
extern const SgiSpec SGI_DIM1;      /* 5x1: dimension 1, ysize 7 ignored */
extern const SgiSpec SGI_DIM2;      /* 8x4: dimension 2, one plane */
extern const SgiSpec SGI_RLE_MAXRUN;/* 127x1: one token covers the whole row */
extern const SgiSpec SGI_RLE_TERM8; /* 6x2, terminator written as 80 */
extern const SgiSpec SGI_RLE_TERM16;/* 6x2, 2 bytes, terminator written as 00 80 */
extern const SgiSpec SGI_RLE_UNSORT;/* 10x4, 2 bytes: blocks out of order, with gaps */

void fixture_sgi_pixel(const SgiSpec* s, int x, int y, int* r, int* g, int* b, int* a);
int  fixture_sgi_scaled(unsigned int sample);   /* a 2-byte sample as 8 bits */

void fixtures_prepare_sgi(void);

#endif
