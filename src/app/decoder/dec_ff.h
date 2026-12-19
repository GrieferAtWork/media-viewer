#ifndef APP_DECODER_DEC_FF_H
#define APP_DECODER_DEC_FF_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_ff.c - farbfeld (.ff): the `farbfeld` magic, two big-endian 32-bit
   dimensions, then big-endian 16-bit RGBA samples row by row. One image, held
   forever (FRAME_DELAY_FOREVER). doc/decoders/ff.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_ff_open(ByteSource* src, const LoaderOptions* opts,
                       CancelCheckFn cancel, void* cancel_cookie,
                       LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_ff_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void dec_ff_close(LoaderCtx* ctx);

#endif
