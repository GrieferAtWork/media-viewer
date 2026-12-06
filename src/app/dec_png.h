#ifndef APP_DEC_PNG_H
#define APP_DEC_PNG_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_png.c - PNG/APNG through libpng.

   The decoder always produces 8-bit RGBA: palette and grayscale sources are
   expanded, transparency records become an alpha channel, and 16-bit channels
   are downsampled with rounding.
   -------------------------------------------------------------------------- */

int  dec_png_open(const char* path, const MediaProbe* probe, LoaderCtx** ctx);
int  dec_png_load_frame(LoaderCtx* ctx, unsigned char** rgba, int* w, int* h);
void dec_png_close(LoaderCtx* ctx);

#endif
