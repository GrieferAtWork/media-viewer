#ifndef APP_DEC_PNG_H
#define APP_DEC_PNG_H

#include "definc.h"
//

#include "loader.h"

/* --------------------------------------------------------------------------
   dec_png.c - PNG/APNG through libpng.

   The decoder always produces 8-bit BGRA: palette and grayscale sources are
   expanded, transparency records become an alpha channel, and 16-bit channels
   are downsampled with rounding. `open` reads the header - size, frame count
   and loop count for an animated PNG - and sets up the transforms.

   APNG frames composite onto a canvas. `next` walks the frames in file order
   and `seek` replays the stream from the beginning up to the requested frame;
   a handle that cannot be re-wound makes `seek` an error. A still image has one
   frame, so `next` ends immediately.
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
