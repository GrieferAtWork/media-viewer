#ifndef APP_DECODER_DEC_ICO_H
#define APP_DECODER_DEC_ICO_H

#include "../definc.h"

#include "../loader.h"
#include "../stream.h"

/* --------------------------------------------------------------------------
   dec_ico.c - .ico and .cur: header, one 16-byte directory entry per image,
   then the images. Each entry is a frame that holds forever
   (FRAME_DELAY_FOREVER). doc/decoders/ico.md.
   -------------------------------------------------------------------------- */

/* One directory record: the image's size (0 stands for 256) and where its bytes
   sit inside the blob the directory was parsed from. */
typedef struct IcoEntry {
    int       w, h;    /* the image's size; 0 in the directory means 256 */
    long long at;      /* where the image starts in the blob */
    long long len;     /* how many bytes the image holds */
} IcoEntry;

/* Parse a whole CUR/ICO directory held in memory: 6-byte header, then 16 bytes
   per record. The record array is allocated by the call and freed by the caller. */
LoadStatus ico_directory_parse(const unsigned char* blob, size_t len,
                               IcoEntry** out, int* out_count);

/* Decode record `e` of `blob` into `out`. The record is a bare BITMAPINFOHEADER
   or a whole PNG. */
LoadStatus ico_decode_record(const IcoEntry* e, const unsigned char* blob, size_t len,
                             Image* out);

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
