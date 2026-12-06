#ifndef APP_DEC_ICO_H
#define APP_DEC_ICO_H

#include "definc.h"
//

#include "loader.h"
#include "stream.h"

/* --------------------------------------------------------------------------
   dec_ico.c - the icon decoder: .ico files.

   A file is a 6-byte header, one 16-byte directory entry per image, then one
   image per entry: either a bare BITMAPINFOHEADER or a whole PNG. Every entry
   is a frame of its own, at the size the directory gives it (0 stands for 256).

   A frame never ends on its own: every entry reports FRAME_DELAY_FOREVER, so
   the media only moves when the viewer asks for another frame.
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
