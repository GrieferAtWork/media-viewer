#ifndef APP_TESTS_FIXTURES_DDS_H
#define APP_TESTS_FIXTURES_DDS_H

#include <stddef.h>
#include <stdbool.h>
#include "../pixel.h"   /* pixel_bgra */

/* --------------------------------------------------------------------------
   fixtures_dds.c - DDS fixtures for the dds reader: the "DDS " magic, a
   124-byte header, then the pixels of one level. Uncompressed formats carry
   channel masks; the BC1/BC2/BC3 fixtures write 4x4 blocks whose texels all
   share the block's colour and alpha. fixture_dds_pixel() is the value the
   assertions read back. doc/decoders/dds.md.
   -------------------------------------------------------------------------- */

typedef struct DdsSpec {
    const char* name;
    int w, h;
    int bc;              /* 0: uncompressed; 1: BC1; 2: BC2; 3: BC3 */
    int bits;            /* bits per pixel of an uncompressed format */
    unsigned rm, gm, bm, am;
    int lum;             /* one channel: its value is luminance */
    int dx10;            /* the DX10 extension header is present */
    unsigned dxgi;       /* its format code */
    int transparent;     /* every BC1 texel uses the transparent index */
    unsigned int seed;
    int alpha;           /* -1: alpha from the seed; >= 0: a flat alpha */
    int mipmaps;         /* levels after the first */
    int bad_size;        /* dwSize other than 124 */
    unsigned bad_flags;  /* header flags, when they refuse themselves */
    int bad_pfsize;      /* pixel format size other than 32 */
    int bad_bits;        /* bits per pixel other than 8/16/24/32 */
    int cut_rows;        /* >= 0: only that many pixel rows are written */
    const char* fourcc;  /* the fourcc to write, when it is not the format's own */
    int ramp;            /* a block's texels use codes 0,1,2,3 in turn */
    int opaque;          /* BC1 colour 1 is 0, so the block has no transparent index */
} DdsSpec;

extern const DdsSpec DDS_RGBA;        /* 16x12, 32-bit RGBA, seed 300 */
extern const DdsSpec DDS_BGRA;        /* 8x8, 32-bit BGRA, seed 301 */
extern const DdsSpec DDS_RGB24;       /* 10x6, 24-bit RGB, seed 302 */
extern const DdsSpec DDS_565;         /* 9x7, 16-bit 5:6:5, seed 303 */
extern const DdsSpec DDS_4444;        /* 8x8, 16-bit 4:4:4:4, seed 304 */
extern const DdsSpec DDS_LUM8;        /* 8x6, 8-bit luminance, seed 305 */
extern const DdsSpec DDS_LUM16;       /* 6x4, 16-bit luminance, seed 306 */
extern const DdsSpec DDS_A8;          /* 5x5, alpha only, seed 307 */
extern const DdsSpec DDS_R10A2;       /* 8x8, 10:10:10:2, seed 308 */
extern const DdsSpec DDS_BC1;         /* 8x8, DXT1, seed 309 */
extern const DdsSpec DDS_BC1_TRANS;   /* 8x8, DXT1, every texel transparent */
extern const DdsSpec DDS_BC1_RAMP;    /* 8x8, DXT1, codes 0..3 across a block */
extern const DdsSpec DDS_BC1_OPAQUE;  /* 8x8, DXT1, colour 1 black: no transparent index */
extern const DdsSpec DDS_BC2;         /* 8x8, DXT3, seed 311 */
extern const DdsSpec DDS_BC3;         /* 8x8, DXT5, seed 312 */
extern const DdsSpec DDS_BC3_RAMP;    /* 8x8, DXT5, codes 0..3, alpha1 = 0 */
extern const DdsSpec DDS_DX10;        /* 8x8, DX10 header, R8G8B8A8, seed 313 */
extern const DdsSpec DDS_DX10_BC3;    /* 8x8, DX10 header, BC3, seed 313 */
extern const DdsSpec DDS_BC1_ODD;     /* 6x5, DXT1: the last block row and column */
extern const DdsSpec DDS_MIP;         /* 8x8 RGBA with three mip levels */

pixel_bgra fixture_dds_pixel(const DdsSpec* s, int x, int y);
int  fixture_dds_quant(int value, int bits);
int  fixture_dds_code(int value, int bits);

#endif
