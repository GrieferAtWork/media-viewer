#ifndef APP_DECODER_DEC_PCX_H
#define APP_DECODER_DEC_PCX_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_pcx.c - .pcx, .pcc and .dcx: a 128-byte header, run-length encoded
   scanlines, then an optional 0x0C palette marker with a 256-colour palette.
   A file may hold several such pages back to back; every page is a frame held
   forever (FRAME_DELAY_FOREVER). doc/decoders/pcx.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_pcx_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_pcx_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_pcx_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_pcx_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void dec_pcx_close(LoaderCtx* ctx);

#endif
