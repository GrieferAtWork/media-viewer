#ifndef APP_DECODER_DEC_LERC_H
#define APP_DECODER_DEC_LERC_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_lerc.c - .lerc1 and .lerc2 through liblerc: one image per blob, held
   forever (FRAME_DELAY_FOREVER). doc/decoders/lerc.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_lerc_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_lerc_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

void dec_lerc_close(LoaderCtx* ctx);

#endif
