#ifndef APP_DECODER_DEC_STB_H
#define APP_DECODER_DEC_STB_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_stb.c - the single stb_image translation unit: STB_IMAGE_IMPLEMENTATION is
   defined here, so bmp/tga/psd/ppm/pgm share one compiled decoder. doc/decoders/stb.md.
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
