#ifndef APP_TESTS_FIXTURES_JXL_H
#define APP_TESTS_FIXTURES_JXL_H

#include "../definc.h"
#include "../pixel.h"   /* pixel_bgra */

/* --------------------------------------------------------------------------
   fixtures_jxl.h - JPEG XL fixtures. The vendored libjxl encoder writes them
   losslessly, so every decoded pixel is exactly the seeded one.
   doc/decoders/jxl.md.
   -------------------------------------------------------------------------- */

/* One codestream frame: a layer of the picture. */
typedef struct JxlLayerSpec {
    const char*  name;      /* NULL: the codestream gives the frame no name */
    int          x0, y0;    /* offset of the frame's crop */
    int          w, h;      /* size of the crop; 0: the whole picture */
    int          blend;     /* 0 replace, 1 add, 2 blend, 3 muladd, 4 multiply */
    unsigned int seed;      /* the seed of this layer's pixels */
} JxlLayerSpec;

typedef struct JxlSpec {
    const char*  name;
    int          w, h;
    unsigned int seed;
    int          channels;        /* 1 gray, 3 RGB, 4 RGBA */
    int          thumb_w, thumb_h;/* the preview size; 0 = no preview */
    unsigned int thumb_seed;      /* seed of the preview picture */
    int          frames;          /* 0 or 1: a still; >1: that many frames */
    int          frame_delay_ms;  /* how long each frame of an animation shows */
    const JxlLayerSpec* layers;   /* NULL: plain frames seeded seed + index */
    int          layer_count;
} JxlSpec;

bool fixture_write_jxl(const JxlSpec* spec);

/* The layered fixtures: their specs and the layers they carry. */
extern const JxlSpec JXL_LAYERS_SPEC;
extern const JxlSpec JXL_LAYERS_ADD_SPEC;
extern const JxlSpec JXL_LAYERS_ANIM_SPEC;
extern const JxlLayerSpec JXL_LAYERS[];
extern const JxlLayerSpec JXL_LAYERS_ADD[];
extern const JxlLayerSpec JXL_LAYERS_ANIM[];

/* The pixel the picture composites to at (x, y) after the frames up to `up_to`
   (-1: all of them), painted with `visible` (NULL: every one painted). */
pixel_bgra fixture_jxl_composite(const JxlSpec* spec, int up_to,
                                 const bool* visible, int x, int y);

#endif
