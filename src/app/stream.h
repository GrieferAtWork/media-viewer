#ifndef APP_STREAM_H
#define APP_STREAM_H

#include "definc.h"

#include <stdio.h>
#include "mediatype.h"

/* --------------------------------------------------------------------------
 * stream.c - the byte source a decoder reads a file through. The handle the type
 * probe opened is handed to exactly one decoder, so a file is opened once; a
 * handle that cannot be re-wound is read in one pass. doc/decoders/index.md.
 * -------------------------------------------------------------------------- */

typedef struct ByteSource {
    FILE*                 file;      /* [0..1] [owned] the handle; NULL after source_close */
    bool                  seekable;  /* the handle can be re-wound, decided at open */
    unsigned char*        head;      /* [0..1] [owned] the bytes the probe read; NULL
                                      * once the handle was re-wound */
    size_t                head_len;  /* bytes in `head` */
    size_t                head_pos;  /* bytes of `head` already handed out */
} ByteSource;

/* Takes the open handle and the head buffer of `probe`; both become NULL there. */
bool      source_open(MediaProbe* probe, ByteSource* out);
size_t    source_read(ByteSource* s, void* dst, size_t count);      /* bytes delivered */
bool      source_skip(ByteSource* s, size_t count);                 /* false: stream ended */
bool      source_seek(ByteSource* s, long long offset);             /* false: no re-wind */
long long source_pos(const ByteSource* s);
/* Copies `src` into `dst` and empties `src`: the source now has a single owner. */
void      source_move(ByteSource* dst, ByteSource* src);
void      source_close(ByteSource* s);

#endif
