#ifndef APP_DECODER_DEC_TIFF_H
#define APP_DECODER_DEC_TIFF_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_tiff.c - .tif and .tiff through libtiff: every directory of the file is
   a page, every page a frame held forever (FRAME_DELAY_FOREVER). Classic TIFF
   and BigTIFF, little- and big-endian, strips and tiles, through the library's
   RGBA reader. doc/decoders/tiff.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_tiff_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_tiff_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_tiff_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_tiff_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void dec_tiff_close(LoaderCtx* ctx);

#endif
