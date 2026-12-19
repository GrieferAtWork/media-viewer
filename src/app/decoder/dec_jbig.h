#ifndef APP_DECODER_DEC_JBIG_H
#define APP_DECODER_DEC_JBIG_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_jbig.c - .jbg and .jbig through libjbig: one image per file, held
   forever (FRAME_DELAY_FOREVER). doc/decoders/jbig.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_jbig_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jbig_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

void dec_jbig_close(LoaderCtx* ctx);

#endif
