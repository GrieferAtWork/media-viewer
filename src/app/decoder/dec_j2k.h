#ifndef APP_DECODER_DEC_J2K_H
#define APP_DECODER_DEC_J2K_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_j2k.c - JPEG 2000 (.jp2, .j2c, ...) through libopenjpeg: the JP2
   container or the bare codestream decodes to one image, held forever
   (FRAME_DELAY_FOREVER). doc/decoders/j2k.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_j2k_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_j2k_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_j2k_close(LoaderCtx* ctx);

#endif
