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
} PsdLayerSpec;

typedef struct PsdSpec {
    int                w, h;
    const PsdLayerSpec* layers;
    int                layer_count;
    bool               psb;                 /* version 2, 8-byte lengths */
    unsigned int       preview_seed;        /* 0: no flattened preview */
} PsdSpec;

bool fixture_write_psd_spec(const char* name, const PsdSpec* spec);

/* The picture the layers of `spec` compose to at (x,y) when the layers are
   painted in `painted` order (NULL: the visibility the file itself carries). */
pixel_bgra fixture_psd_pixel(const PsdSpec* spec, int x, int y, const bool* painted);

/* One layer's own pixel at (x,y): transparent outside its bounds. */
pixel_bgra fixture_psd_layer_pixel(const PsdSpec* spec, int index, int x, int y);

extern const PsdSpec PSD_FLAT;      /* one full-canvas seeded layer, no preview */
extern const PsdSpec PSD_FLAT_PREVIEW;
extern const PsdSpec PSD_STACK;     /* four named layers, one hidden, one group */
extern const PsdSpec PSD_GROUPS;    /* nested groups, one of them hidden */
extern const PsdSpec PSD_ALPHA;     /* a translucent layer over a solid one */
extern const PsdSpec PSD_PSB;       /* large-format file, two layers */
extern const PsdSpec PSD_NO_LAYER;  /* layer & mask section empty */

void require_fixture_psd_flat_psd(void);
void require_fixture_psd_preview_psd(void);
void require_fixture_psd_stack_psd(void);
void require_fixture_psd_groups_psd(void);
void require_fixture_psd_alpha_psd(void);
void require_fixture_psd_psb_psb(void);
void require_fixture_psd_nolayer_psd(void);

#endif /* APP_TESTS_FIXTURES_PSD_H */
