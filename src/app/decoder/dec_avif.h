#ifndef APP_DECODER_DEC_AVIF_H
#define APP_DECODER_DEC_AVIF_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_avif.c - AVIF (.avif, .avifs): the ISOBMFF container is parsed by libavif,
   which hands out the frames of an image sequence one at a time; every frame
   becomes an 8-bit BGRA raster, alpha plane included. doc/decoders/avif.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_avif_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_avif_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_avif_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_avif_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_avif_close(LoaderCtx* ctx);

#endif
