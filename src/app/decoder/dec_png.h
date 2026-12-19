#ifndef APP_DECODER_DEC_PNG_H
#define APP_DECODER_DEC_PNG_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_png.c - PNG/APNG through libpng, always 8-bit BGRA. open reads the header
   (size, frame count, loop count) and sets up the transforms; next walks frames
   in file order, seek replays the stream from the start. doc/decoders/png.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_png_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_png_load(LoaderCtx* ctx, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_png_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_png_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_png_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void       dec_png_close(LoaderCtx* ctx);

#endif
