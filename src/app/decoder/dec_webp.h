#ifndef APP_DECODER_DEC_WEBP_H
#define APP_DECODER_DEC_WEBP_H

#include "../definc.h"

#include "../loader.h"

/* --------------------------------------------------------------------------
   dec_webp.c - WebP through libwebp, always 8-bit BGRA. open reads the whole
   bitstream and the demuxer's canvas, first/next walk the frames in file order
   and seek replays the walk up to an index. doc/decoders/webp.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_webp_open(ByteSource* src, const LoaderOptions* opts,
                         CancelCheckFn cancel, void* cancel_cookie,
                         LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_webp_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                          CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_webp_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_webp_seek(LoaderCtx* ctx, int frame_index, Image* out, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

void       dec_webp_close(LoaderCtx* ctx);

#endif
