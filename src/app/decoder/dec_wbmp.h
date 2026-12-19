#ifndef APP_DECODER_DEC_WBMP_H
#define APP_DECODER_DEC_WBMP_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_wbmp.c - WBMP (.wbmp): the type byte 0, an extended header of septets,
   the width and height as septets, then ceil(width/8)*height bitmap bytes,
   1 bit per pixel, MSB first. One monochrome image, held forever
   (FRAME_DELAY_FOREVER). doc/decoders/wbmp.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_wbmp_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_wbmp_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

void dec_wbmp_close(LoaderCtx* ctx);

#endif
