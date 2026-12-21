#ifndef APP_TESTS_FIXTURES_PSD_H
#define APP_TESTS_FIXTURES_PSD_H

#include <stdbool.h>
#include "../pixel.h"   /* pixel_bgra */

/* --------------------------------------------------------------------------
   fixtures_psd.c - PSD/PSB fixtures written record by record, so every layer
   of a fixture is known from the spec that produced it.

   Layers are listed top first. A record with `group` opens a group and one
   with `group_close` ends it: the group holds the entries listed between them.
   -------------------------------------------------------------------------- */

enum {
    PSD_MODE_GRAY     = 1,   /* bitmap files are grayscale with depth 1 */
    PSD_MODE_INDEXED  = 2,
    PSD_MODE_RGB      = 3,
    PSD_MODE_CMYK     = 4,
    PSD_MODE_MULTI    = 7,
    PSD_MODE_LAB      = 9
};

typedef struct PsdLayerSpec {
    int          left, top, right, bottom;  /* picture bounds of the layer */
    unsigned int seed;                      /* 0: solid colour, else seeded pixels */
    unsigned char r, g, b;                  /* the solid colour when seed == 0 */
    unsigned char alpha;                    /* per-pixel alpha of the layer */
    unsigned char opacity;                  /* the layer's opacity, 255 = full */
    const char*  blend;                     /* blend fourcc; NULL = "norm" */
    const char*  name;                      /* NULL: no name in the file */
    bool         visible;                   /* the visibility stored in the file */
    bool         group;                     /* a group opening marker: no channels */
    bool         group_close;               /* a group closing marker: no channels */

    bool         clipped;                   /* the record's clipping byte */
    bool         fill;                      /* a solid-colour record: an SoCo block */
    bool         mask;                      /* a raster mask channel */
    int          mask_left, mask_top, mask_right, mask_bottom;  /* document coords */
    unsigned char mask_default;             /* the mask value outside that rectangle */
    bool         mask_disabled;
    bool         mask_inverted;
    bool         vmask;                     /* a vector mask over this layer-local rect */
    int          vm_left, vm_top, vm_right, vm_bottom;
    bool         vm_inverted;
    bool         blend_if;                  /* blending ranges for the first channel */
    unsigned short bl_src_low, bl_src_high, bl_dst_low, bl_dst_high;
} PsdLayerSpec;

typedef struct PsdSpec {
    int                w, h;
    const PsdLayerSpec* layers;
    int                layer_count;
    bool               psb;                 /* version 2, 8-byte lengths */
    unsigned int       preview_seed;        /* 0: no flattened preview */
    int                mode;                /* PSD_MODE_*; 0 = RGB */
    int                depth;               /* 1, 8, 16 or 32; 0 = 8 */
    unsigned int       thumb_seed;          /* 0: no embedded thumbnail resource */
} PsdSpec;

bool fixture_write_psd_spec(const char* name, const PsdSpec* spec);

/* The picture the layers of `spec` compose to at (x,y) when the layers are
   painted in `painted` order (NULL: the visibility the file itself carries). */
pixel_bgra fixture_psd_pixel(const PsdSpec* spec, int x, int y, const bool* painted);

/* One layer's own pixel at (x,y): transparent outside its bounds. */
pixel_bgra fixture_psd_layer_pixel(const PsdSpec* spec, int index, int x, int y);

extern const PsdSpec PSD_FLAT;            /* one full-canvas seeded layer, no preview */
extern const PsdSpec PSD_FLAT_PREVIEW;
extern const PsdSpec PSD_STACK;           /* four named layers, one hidden, one group */
extern const PsdSpec PSD_GROUPS;          /* nested groups, one of them hidden */
extern const PsdSpec PSD_ALPHA;           /* a translucent layer over a solid one */
extern const PsdSpec PSD_PSB;             /* large-format file, two layers */
extern const PsdSpec PSD_NO_LAYER;        /* layer & mask section empty */
extern const PsdSpec PSD_MASK;            /* a raster mask over half of a layer */
extern const PsdSpec PSD_VMASK;           /* a vector mask over a rectangle */
extern const PsdSpec PSD_CLIP;            /* a clipped layer over a smaller base */
extern const PsdSpec PSD_BLENDIF;         /* blending ranges on the red channel */
extern const PsdSpec PSD_GROPACITY;       /* a group whose opacity dims its layers */
extern const PsdSpec PSD_FILL;            /* a solid-colour record with no planes */
extern const PsdSpec PSD_GRAY;            /* 8-bit grayscale, two layers */
extern const PsdSpec PSD_BITMAP;          /* 1-bit bitmap */
extern const PsdSpec PSD_INDEXED;         /* 8-bit indexed with a palette */
extern const PsdSpec PSD_CMYK;            /* 8-bit CMYK */
extern const PsdSpec PSD_LAB;            /* 8-bit Lab: white and black only */
extern const PsdSpec PSD_MULTI;           /* 8-bit multichannel */
extern const PsdSpec PSD_DEPTH16;         /* 16-bit RGB */
extern const PsdSpec PSD_DEPTH32;         /* 32-bit RGB */
extern const PsdSpec PSD_THUMB;           /* no composite, an embedded thumbnail */
extern const PsdSpec PSD_PSB_MASK;        /* PSB with a raster mask */

void require_fixture_psd_flat_psd(void);
void require_fixture_psd_preview_psd(void);
void require_fixture_psd_stack_psd(void);
void require_fixture_psd_groups_psd(void);
void require_fixture_psd_alpha_psd(void);
void require_fixture_psd_psb_psb(void);
void require_fixture_psd_nolayer_psd(void);
void require_fixture_psd_mask_psd(void);
void require_fixture_psd_vmask_psd(void);
void require_fixture_psd_clip_psd(void);
void require_fixture_psd_blendif_psd(void);
void require_fixture_psd_gopacity_psd(void);
void require_fixture_psd_fill_psd(void);
void require_fixture_psd_gray_psd(void);
void require_fixture_psd_bitmap_psd(void);
void require_fixture_psd_indexed_psd(void);
void require_fixture_psd_cmyk_psd(void);
void require_fixture_psd_lab_psd(void);
void require_fixture_psd_multi_psd(void);
void require_fixture_psd_depth16_psd(void);
void require_fixture_psd_depth32_psd(void);
void require_fixture_psd_thumb_psd(void);
void require_fixture_psd_psb_mask_psb(void);

#endif /* APP_TESTS_FIXTURES_PSD_H */
