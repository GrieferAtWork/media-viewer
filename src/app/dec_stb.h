#ifndef APP_DEC_STB_H
#define APP_DEC_STB_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_stb.c - the single stb_image translation unit.

   STB_IMAGE_IMPLEMENTATION is defined exactly once, here, so bmp, tga, psd,
   ppm and pgm all share one compiled decoder through the same registry
   entry points: open reads the header, load/first produce frame 0. A handle
   that cannot be re-wound is decoded in one pass at open.
   -------------------------------------------------------------------------- */

LoadStatus dec_stb_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_stb_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_stb_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_stb_close(LoaderCtx* ctx);

#endif
