#ifndef APP_TESTS_FIXTURES_ICO_H
#define APP_TESTS_FIXTURES_ICO_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
   fixtures_ico.c - .ico fixtures, written by hand in the shape icon-generator
   writes: a 6-byte header, one 16-byte directory record per image, then one
   image per record.

   The pixels of every entry come from fixture_expected_pixel, so the decoded
   colour of any frame is known analytically. fixture_ico_pixel() is what the
   assertions read back.
   -------------------------------------------------------------------------- */

typedef struct IcoFrameSpec {
    int            w, h;    /* the directory's size; 0 stands for 256        */
    int            bpp;     /* 32, 24, 16, 8, 4, 1; 0 stores a whole PNG       */
    unsigned int   seed;
    bool           mask;    /* a 1-bit AND mask follows the pixels           */
    int            rows;    /* 0: the header's height is 2*h with a mask,
                               h without one; any other value is written as-is */
    int            comp;    /* the header's compression field                */
    long long      offset;  /* -1: the entry's natural place in the file      */
} IcoFrameSpec;

bool fixture_write_ico(const char* name, const IcoFrameSpec* frames, int count);

/* A cursor: the same layout with header type 2 and the hotspot written into the
   record's planes and bit-count bytes. */
bool fixture_write_cur(const char* name, const IcoFrameSpec* frames, int count,
                       int hotspot_x, int hotspot_y);

/* One CUR resource as a heap buffer: the bytes an ANI frame chunk carries.
   `type` is the directory type the header carries; 2 is a cursor. */
bool fixture_cur_blob(const IcoFrameSpec* frame, int type,
                      unsigned char** out, size_t* out_len);

/* A header of 6 bytes followed by `count` zero-filled directory records. */
bool fixture_write_ico_header(const char* name, int type, int count);

/* The colour and alpha a decoded entry holds at (x,y). */
void fixture_ico_pixel(unsigned int seed, int x, int y, int bpp, bool mask,
                       int* r, int* g, int* b, int* a);

void fixtures_prepare_ico(void);

#endif
