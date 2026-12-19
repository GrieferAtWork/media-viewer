#ifndef APP_DECODER_DEC_RAW_H
#define APP_DECODER_DEC_RAW_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_raw.c - camera raw through LibRaw: open identifies the file and reports
   its size, load hands over the embedded preview when the file carries one,
   first unpacks the raw plane and delivers the processed image as 8-bit BGRA.
   doc/decoders/raw.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_raw_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_raw_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_raw_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_raw_close(LoaderCtx* ctx);

#endif
