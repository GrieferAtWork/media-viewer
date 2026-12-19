#ifndef APP_DECODER_DEC_JPEG_H
#define APP_DECODER_DEC_JPEG_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_jpeg.c - JPEG through libjpeg, always 8-bit BGRA. open reads the header
   and keeps the decompressor on the byte source; load/first decode that stream.
   doc/decoders/jpeg.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_jpeg_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_jpeg_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_jpeg_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_jpeg_close(LoaderCtx* ctx);

#endif
