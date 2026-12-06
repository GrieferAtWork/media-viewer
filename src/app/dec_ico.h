#ifndef APP_DEC_ICO_H
#define APP_DEC_ICO_H

#include "definc.h"

#include "loader.h"
#include "stream.h"

/* --------------------------------------------------------------------------
   dec_ico.c - .ico: header, one 16-byte directory entry per image, then the
   images. Each entry is a frame that holds forever (FRAME_DELAY_FOREVER).
   doc/decoders.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_ico_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_ico_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_ico_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_ico_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void dec_ico_close(LoaderCtx* ctx);

#endif
