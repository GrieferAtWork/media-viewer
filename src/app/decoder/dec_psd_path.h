#ifndef APP_DECODER_DEC_PSD_PATH_H
#define APP_DECODER_DEC_PSD_PATH_H

#include "../definc.h"

/* --------------------------------------------------------------------------
   dec_psd_path.c - the path records of a vector mask rasterized into a w x h
   byte mask. A point is a pair of signed fixed-point numbers with 8 bits
   before the binary point, given relative to the w x h box. Each subpath is a
   chain of cubic Beziers cut into PSD_PATH_STEPS straight pieces and the whole
   path is filled by scanline with its fill rule. doc/decoders/psd.md.
   -------------------------------------------------------------------------- */

/* Fill `mask` with 255 inside the path and 0 outside it. The path's initial-fill
   record, when present, starts the mask painted. False when the records cannot
   be read. */
bool psd_path_mask(const unsigned char* data, size_t len, int w, int h,
                   unsigned char* mask);

#endif
