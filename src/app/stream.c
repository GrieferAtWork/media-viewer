#include "definc.h"

#include "stream.h"

#include <stdio.h>
#include <stdlib.h>
#include <io.h>
#include <string.h>

#include "util.h"

/* The CRT reports a successful seek on a pipe handle, so re-winding is decided
 * by the kind of handle the operating system actually gave the file. */
static bool source_is_seekable(FILE* f)
{
    app_assert(f != NULL);
    HANDLE h = (HANDLE)_get_osfhandle(_fileno(f));
    if (h == INVALID_HANDLE_VALUE) return false;
    return GetFileType(h) == FILE_TYPE_DISK;
}

bool source_open(MediaProbe* probe, ByteSource* out)
{
    app_assert(probe != NULL);
    app_assert(out != NULL);
    memset(out, 0, sizeof(*out));

    FILE* f = probe->stream;
    probe->stream = NULL;

    if (!f) {
        util_set_error("the media stream is closed");
        return false;
    }

    if (source_is_seekable(f)) {
        _fseeki64(f, 0, SEEK_SET);
        free(probe->head);            /* the head is no longer needed: the file starts again */
        probe->head     = NULL;
        probe->head_len = 0;
        out->file     = f;
        out->seekable = true;
        return true;
    }

    /* The handle cannot be re-wound: the probe's head bytes are the start of
     * the stream and are handed out before the rest of the handle. */
    out->file     = f;
    out->head     = probe->head;      /* stolen, not copied */
    out->head_len = probe->head_len;
    probe->head     = NULL;
    probe->head_len = 0;
    return true;
}

size_t source_read(ByteSource* s, void* dst, size_t count)
{
    app_assert(s != NULL);
    app_assert(dst != NULL);
    if (!count) return 0;

    size_t got = 0;
    if (s->head_pos < s->head_len) {
        size_t n = s->head_len - s->head_pos;
        if (n > count) n = count;
        memcpy((unsigned char*)dst, s->head + s->head_pos, n);
        s->head_pos += n;
        got += n;
    }
    if (got < count && s->file)
        got += fread((unsigned char*)dst + got, 1, count - got, s->file);
    return got;
}

bool source_skip(ByteSource* s, size_t count)
{
    app_assert(s != NULL);

    /* A re-wound handle moves the cursor without touching the bytes. */
    long long here = source_pos(s);
    if (here >= 0 && source_seek(s, here + (long long)count)) return true;

    unsigned char scratch[256];
    while (count) {
        size_t n = count > sizeof scratch ? sizeof scratch : count;
        if (source_read(s, scratch, n) != n) return false;
        count -= n;
    }
    return true;
}

bool source_seek(ByteSource* s, long long offset)
{
    app_assert(s != NULL);
    if (!s->file || offset < 0 || !s->seekable) return false;
    if (_fseeki64(s->file, offset, SEEK_SET) != 0) return false;
    s->head_pos = 0;           /* a re-wound handle starts the stream over */
    return true;
}

long long source_pos(const ByteSource* s)
{
    app_assert(s != NULL);
    if (!s->file || !s->seekable) return -1;
    long long f = _ftelli64(s->file);
    if (f < 0) return -1;
    return f - (long long)s->head_len + (long long)s->head_pos;
}

/* Moves the handle and head buffer of `src` into `dst`, leaving `src` empty. */
void source_move(ByteSource* dst, ByteSource* src)
{
    app_assert(dst != NULL);
    app_assert(src != NULL);
    app_assert(dst != src);
    *dst = *src;
    memset(src, 0, sizeof(*src));
}

void source_close(ByteSource* s)
{
    app_assert(s != NULL);
    if (s->file) fclose(s->file);
    free(s->head);
    memset(s, 0, sizeof(*s));
}
