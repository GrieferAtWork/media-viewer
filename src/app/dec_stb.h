#ifndef APP_DEC_STB_H
#define APP_DEC_STB_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_stb.c - the single stb_image translation unit.

   STB_IMAGE_IMPLEMENTATION is defined exactly once, here, so bmp, jpg, tga,
   psd, ppm and pgm all share one compiled decoder through the same three
   registry entry points.
   -------------------------------------------------------------------------- */

int  dec_stb_open(const char* path, const MediaProbe* probe, LoaderCtx** ctx);
int  dec_stb_load_frame(LoaderCtx* ctx, unsigned char** rgba, int* w, int* h);
void dec_stb_close(LoaderCtx* ctx);

#endif
