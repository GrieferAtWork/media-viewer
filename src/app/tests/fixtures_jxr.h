#ifndef APP_TESTS_FIXTURES_JXR_H
#define APP_TESTS_FIXTURES_JXR_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../../external/libjxr/include/JXRGlue.h"

/* --------------------------------------------------------------------------
   fixtures_jxr.c - JPEG XR fixtures for the libjxr reader, encoded with the
   vendored libjxr encoder. doc/media-fixtures.md.
   -------------------------------------------------------------------------- */

/* Pixel formats a fixture can be encoded as. */
typedef enum JxrPixFmt {
    JXR_PIX_24RGB,  JXR_PIX_32RGBA, JXR_PIX_8GRAY,
    JXR_PIX_16GRAY, JXR_PIX_48RGB,  JXR_PIX_64RGBA, JXR_PIX_32CMYK
} JxrPixFmt;

typedef struct JxrSpec {
    const char* name;
    int w, h;
    unsigned int seed;
    JxrPixFmt pixfmt;           /* the pixel format the container declares */
    COLORFORMAT color;          /* the codec color format of the tile data */
    int channels;               /* components of the pixel buffer handed to the encoder */
    int sample_bytes;           /* bytes per component of that buffer */
    int tolerance;              /* how far a decoded pixel may be from the encoded colour */
    bool flat;                  /* every pixel has the same colour */
    bool alpha;                 /* a fourth, planar alpha component */
} JxrSpec;

extern const JxrSpec JXR_RGB;
extern const JxrSpec JXR_ALPHA;
extern const JxrSpec JXR_GRAY;
extern const JxrSpec JXR_16BIT;
extern const JxrSpec JXR_GRAY16;
extern const JxrSpec JXR_RGBA16;
extern const JxrSpec JXR_YUV422;
extern const JxrSpec JXR_YUV420;
extern const JxrSpec JXR_CMYK;

/* The sample the encoder is handed for (x,y,channel) of a fixture. */
unsigned int fixture_jxr_sample(const JxrSpec* spec, int x, int y, int channel);

/* The pixel the decoder is expected to produce. */
void fixture_jxr_pixel(const JxrSpec* spec, int x, int y,
                       int* r, int* g, int* b, int* a);

/* The largest difference between a decoded pixel of a fixture and the colour
   it was encoded from. */
int fixture_jxr_tolerance(const JxrSpec* spec);

void fixtures_prepare_jxr(void);

#endif
