#ifndef APP_TESTS_FIXTURES_PDN_H
#define APP_TESTS_FIXTURES_PDN_H

#include <stddef.h>
#include <stdbool.h>
#include "../pixel.h"   /* pixel_bgra */

/* --------------------------------------------------------------------------
   fixtures_pdn.c - Paint.NET fixtures for the pdn reader: the "PDN3" magic, a
   length-prefixed XML header that may carry a base64 preview, a .NET
   BinaryFormatter graph naming the document, its layers and their surfaces,
   then one chunk stream per surface (gzip or raw). fixture_pdn_pixel() is the
   composited value the assertions read back. doc/decoders/pdn.md.
   -------------------------------------------------------------------------- */

enum {
    PDN_NORMAL      = 0,
    PDN_MULTIPLY    = 1,
    PDN_ADDITIVE    = 2,
    PDN_COLOR_BURN  = 3,
    PDN_COLOR_DODGE = 4,
    PDN_REFLECT     = 5,
    PDN_GLOW        = 6,
    PDN_OVERLAY     = 7,
    PDN_DIFFERENCE  = 8,
    PDN_NEGATION    = 9,
    PDN_LIGHTEN     = 10,
    PDN_DARKEN      = 11,
    PDN_SCREEN      = 12,
    PDN_XOR         = 13
};

typedef struct PdnLayerSpec {
    unsigned int seed;    /* the surface holds fixture_expected_pixel(seed, x, y) */
    int alpha;            /* -1: the seeded alpha; >= 0: this alpha in every pixel */
    int opacity;          /* 0..255 */
    int blend;            /* the LayerBlendMode number; -1: no blendMode member */
    bool visible;
    bool by_name;         /* the blend lives in properties/blendOp's class name */
    int w, h;             /* 0: the document's size */
    int stride_extra;     /* padding bytes after each row */
    const char* name;     /* the layer's name in its properties; NULL: an empty one */
} PdnLayerSpec;

typedef struct PdnSpec {
    const char*     name;
    int             w, h;
    int             layers;
    PdnLayerSpec    layer[14];
    int             chunk;        /* bytes of one deferred chunk; 0: the whole surface */
    int             format;       /* 0 gzip, 1 raw, anything else a byte the reader refuses */
    bool            reverse;      /* chunk indices descend instead of ascend */
    bool            thumb;        /* the header carries a base64 PNG preview */
    int             thumb_w, thumb_h;
    unsigned int    thumb_seed;
    bool            thumb_bad;    /* the preview is not a PNG */
    bool            bad_magic;    /* "PDN4" instead of "PDN3" */
    int             xml_delta;    /* the declared XML length differs by this */
    bool            bad_index;    /* one chunk index past the end of the surface */
    bool            bad_stride;   /* a stride narrower than width * 4 */
    bool            bad_length;   /* the surface's declared length is too small */
    bool            bad_record;   /* a record type byte of 99 */
    int             cut;          /* > 0: the file ends after that many bytes */
} PdnSpec;

/* The composited value a fixture's layers produce at (x,y). */
pixel_bgra fixture_pdn_pixel(const PdnSpec* s, int x, int y);

extern const PdnSpec PDN_ONE;        /* 10x8, one layer, a 4x4 preview */
extern const PdnSpec PDN_TWO;        /* 12x9, two layers, the top one multiplies */
extern const PdnSpec PDN_BLEND;      /* 8x6, fourteen layers, one per blend op */
extern const PdnSpec PDN_BLENDNAME;  /* 8x6, the blend op comes from a class name */
extern const PdnSpec PDN_ALPHA;      /* 8x6, one layer with alpha 128 */
extern const PdnSpec PDN_INVISIBLE;  /* 8x6, the top layer hidden */
extern const PdnSpec PDN_OPACITY;    /* 8x6, the top layer at 100/255 */
extern const PdnSpec PDN_RAW;        /* 8x6, uncompressed 8-byte chunks */
extern const PdnSpec PDN_ORDER;      /* 8x6, chunks with descending indices */
extern const PdnSpec PDN_STRIDE;     /* 8x6, rows padded to 40 bytes */
extern const PdnSpec PDN_CLIP;       /* 10x8, a 6x4 layer and a 12x10 one */
extern const PdnSpec PDN_WHOLE;      /* 10x8, one chunk covering a whole surface */
extern const PdnSpec PDN_NAMES;      /* 8x6, three layers named, unnamed and named again */

#endif
