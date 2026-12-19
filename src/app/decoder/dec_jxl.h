#ifndef APP_DECODER_DEC_JXL_H
#define APP_DECODER_DEC_JXL_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_jxl.c - JPEG XL (.jxl) through libjxl: the codestream, bare or inside a
   container, decodes to frames of the image size. A still is held forever
   (FRAME_DELAY_FOREVER); an animation is walked frame by frame, its input fed
   block by block so the whole file never sits in memory. The preview frame a
   codestream carries is the thumbnail. doc/decoders/jxl.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_jxl_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jxl_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jxl_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jxl_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jxl_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void dec_jxl_close(LoaderCtx* ctx);

#endif
