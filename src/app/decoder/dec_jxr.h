#ifndef APP_DECODER_DEC_JXR_H
#define APP_DECODER_DEC_JXR_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_jxr.c - JPEG XR (.jxr, .hdp, .wdp): the container's property table gives
   the size and the pixel format; the tile stream is decoded in one pass by
   libjxr into 8- or 16-bit gray or RGB samples, planar alpha included. One
   container is one image (FRAME_DELAY_FOREVER). doc/decoders/jxr.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_jxr_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jxr_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_jxr_close(LoaderCtx* ctx);

#endif
