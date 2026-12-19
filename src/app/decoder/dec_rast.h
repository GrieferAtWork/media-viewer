#ifndef APP_DECODER_DEC_RAST_H
#define APP_DECODER_DEC_RAST_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_rast.c - Sun Raster (.ras, .sun, .sunras, .im1, .im8, .im24, .im32): a
   32-byte big-endian header, an optional colour map, then pixels of 1, 4, 8,
   24 or 32 bits whose rows are padded to a whole 16-bit word. Type 2 is
   run-length encoded. Several pictures may follow each other in one file; each
   is a frame held forever. doc/decoders/rast.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_rast_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_rast_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_rast_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_rast_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_rast_close(LoaderCtx* ctx);

#endif
