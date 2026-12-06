#ifndef APP_STREAM_H
#define APP_STREAM_H

#include "definc.h"
//

#include <stdio.h>
#include "mediatype.h"

/* --------------------------------------------------------------------------
   stream.c - the byte source a decoder reads a media file through.

   The handle the type probe opened is handed to exactly one decoder: a file is
   opened once. The probe's head bytes sit in front of the stream, so a handle
   that cannot be re-wound still starts at byte 0 and is read in one pass.

   | entry point   | what it does                                     |
   |---------------|--------------------------------------------------|
   | source_open   | take the probe's handle, rewind it if possible   |
   | source_read   | copy up to count bytes from the current position |
   | source_skip   | move the position forward                        |
   | source_seek   | jump to an absolute offset, false when impossible|
   | source_pos    | the offset of the next byte, -1 when unknown     |
   | source_close  | release the handle                               |

   A source whose handle refuses source_seek is read in order only. Every entry
   point asserts the source it is handed.
   -------------------------------------------------------------------------- */

typedef struct ByteSource {
    FILE*                 file;   /* [0..1] [owned] the handle; NULL after source_close      */
    bool                  seekable;  /* the handle can be re-wound, decided at open */
    unsigned char         head[MEDIATYPE_HEAD_BYTES]; /* bytes the probe read  */
    size_t                head_len;  /* bytes in `head`                       */
    size_t                head_pos;  /* bytes of `head` already handed out     */
} ByteSource;

/* Takes the open handle of `probe`; probe->stream becomes NULL. */
bool      source_open(MediaProbe* probe, ByteSource* out);
size_t    source_read(ByteSource* s, void* dst, size_t count);      /* bytes delivered */
bool      source_skip(ByteSource* s, size_t count);                 /* false: stream ended */
bool      source_seek(ByteSource* s, long long offset);             /* false: no re-wind */
long long source_pos(const ByteSource* s);
void      source_close(ByteSource* s);

#endif
