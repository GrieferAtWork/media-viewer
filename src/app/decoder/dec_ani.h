#ifndef APP_DECODER_DEC_ANI_H
#define APP_DECODER_DEC_ANI_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_ani.c - .ani: a RIFF/ACON container whose 'fram' LIST holds one CUR-format
   chunk per unique frame. A step is a playback position: step `i` shows frame
   `seq[i]` when a 'seq' chunk exists, and is held for `rate[i]` jiffies when a
   'rate' chunk exists. The loader's frames are the steps. doc/decoders/ani.md.
   -------------------------------------------------------------------------- */

LoadStatus dec_ani_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info);

LoadStatus dec_ani_first(LoaderCtx* ctx, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_ani_next(LoaderCtx* ctx, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

LoadStatus dec_ani_seek(LoaderCtx* ctx, int step_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie);

void dec_ani_close(LoaderCtx* ctx);

#ifndef WITHOUT_TESTS
/* How many frame blobs the context has pulled from the stream, and how many
   frames it keeps decoded in memory. */
int test_ani_blob_reads(LoaderCtx* ctx);
int test_ani_cached_frames(LoaderCtx* ctx);
int test_ani_step_count(LoaderCtx* ctx);
int test_ani_frame_count(LoaderCtx* ctx);
#endif // !WITHOUT_TESTS

#endif
