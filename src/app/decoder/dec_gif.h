#ifndef APP_DECODER_DEC_GIF_H
#define APP_DECODER_DEC_GIF_H

#include "../definc.h"

#include "../loader.h"
#include "../image.h"
#include "../mediatype.h"

/* dec_gif.c - the GIF handler: header + block index in open, one composited
   frame per call, LZW decompression, disposal and interlacing. A handle that
   cannot be re-wound is read frame by frame instead. */

LoadStatus dec_gif_open (ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_gif_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_gif_next (LoaderCtx* ctx, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_gif_seek (LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void     dec_gif_close  (LoaderCtx* ctx);

#endif
