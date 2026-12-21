#ifndef APP_DECODER_DEC_PSD_EXTRA_H
#define APP_DECODER_DEC_PSD_EXTRA_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   dec_psd_extra.c - the extra data of a layer record: the layer mask header,
   the blending ranges, the Pascal name and the tagged blocks of the additional
   layer information. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

typedef struct PsdMask {
    bool present;
    int  top, left, bottom, right;   /* the rectangle enclosing the mask */
    bool relative;                   /* the rectangle is relative to the layer */
    int  default_value;               /* 0 or 255: the mask outside the rectangle */
    bool disabled;                    /* the mask is not applied */
    bool inverted;                    /* the mask value is flipped */
} PsdMask;

/* One source/destination pair per channel: pair 0 is the composite gray, pair
   1 the first channel of the record, and so on. */
typedef struct PsdBlendIf {
    int  pairs;      /* [owned] pair count, 0 when the record carries none */
    int* ranges;     /* [owned] [0..pairs*4] src_low, src_high, dst_low, dst_high */
} PsdBlendIf;

typedef struct PsdFill {
    bool          solid;
    unsigned char r, g, b;
} PsdFill;

typedef struct PsdVectorMask {
    const unsigned char* data;   /* [0..1] the path records, borrowed from the record */
    size_t             len;
    bool               inverted;
    bool               disabled;
} PsdVectorMask;

/* Fill `mask`, `ranges`, `fill` and `vmask` from the extra data of a record.
   Whatever cannot be read is left empty. */
void psd_extra_read(const unsigned char* data, size_t len,
                    PsdMask* mask, PsdBlendIf* ranges, PsdFill* fill,
                    PsdVectorMask* vmask);

void psd_blend_if_free(PsdBlendIf* ranges);

/* The value `value` (0..255) of record channel `channel` after the record's
   blending ranges; a range pair of [0,255] leaves it untouched. */
int psd_blend_if_map(const PsdBlendIf* ranges, int channel, int value);

#endif
