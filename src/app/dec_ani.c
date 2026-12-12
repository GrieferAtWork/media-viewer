#include "definc.h"

#include "dec_ani.h"

#include <stdlib.h>
#include <string.h>

#include "dec_ico.h"
#include "image.h"
#include "loader.h"
#include "stream.h"
#include "util.h"

/* --------------------------------------------------------------------------
   .ani: a RIFF/ACON container. Chunks are a fourcc plus a 4-byte length:
   'anih' (the 36-byte animation header), optional 'rate' and 'seq ' tables of
   cSteps DWORDs, an optional INFO list, and a LIST chunk typed 'fram' holding
   one 'icon' chunk per unique frame, each a complete CUR resource.

   A step is a playback position: step i shows frame seq[i] when a 'seq' chunk
   exists, frame i otherwise, and is held for rate[i] jiffies when a 'rate' chunk
   exists, jifRate otherwise. The handler's frames are the steps, so the loader's
   frame count is cSteps. doc/decoders.md.
   -------------------------------------------------------------------------- */

#define ANI_HEAD_BYTES  12
#define ANI_CHUNK_BYTES 8
#define ANIH_BYTES      36
#define ANI_READ_BLOCK  4096
#define AF_ICON         1u

/* cFrames and cSteps are 16-bit in every file Windows loads. */
#define ANI_MAX_TABLE   65536

static unsigned le16(const unsigned char* p) { return (unsigned)(p[0] | (p[1] << 8)); }
static unsigned le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

/* One jiffy is 1/60 s; a run of jiffies becomes whole milliseconds. */
static int jif_to_ms(int jif)
{
    long long ms = ((long long)jif * 1000 + 30) / 60;
    if (ms < 0) ms = 0;
    return (int)ms;
}

typedef struct AniFrame {
    long long at;      /* [const] where the frame's CUR blob starts in the stream */
    long long len;     /* [const] how many bytes that blob holds                  */
    int       w, h;    /* [const] the largest directory entry of the frame        */
    int       uses;    /* [const] how many steps show this frame                  */
    Image     image;   /* [0..1] [owned] the decoded pixels, kept while the frame
                        repeats across steps                                      */
    bool      decoded;
} AniFrame;

typedef struct AniCtx {
    ByteSource  src;          /* [owned] the handle the probe opened              */
    Application* app;         /* [1..1] [const] the app its Images are booked on  */
    bool        streaming;    /* LoaderOptions.stream_frames                      */
    int         frames;       /* [const] cFrames: unique frames                   */
    int         steps;        /* [const] cSteps: playback positions               */
    int*        seq;          /* [0..steps] [owned] frame of each step; NULL: step i shows frame i */
    int*        delay_ms;     /* [1..1] [owned] [0..steps] how long each step is held */
    AniFrame*   frame;        /* [1..1] [owned] [0..frames]                       */
    int         found;        /* frames the frame list actually held              */
    long long   read_to;      /* how far a sequential handle has been read        */
    int         cursor;       /* the step the delivered frame came from; -1 before the first */
    int         blob_reads;   /* how many frame blobs were pulled from the stream */
} AniCtx;

static bool fourcc_is(const unsigned char* c, const char* want)
{
    return memcmp(c, want, 4) == 0;
}

static char fourcc_char(const unsigned char* c, int i)
{
    unsigned char v = c[i];
    return (v >= 0x20 && v < 0x7F) ? (char)v : '?';
}

static LoadStatus ani_skip(AniCtx* c, size_t count, CancelCheckFn cancel, void* cookie)
{
    while (count) {
        if (cancel && cancel(cookie)) return LOAD_CANCELLED;
        size_t n = count > ANI_READ_BLOCK ? ANI_READ_BLOCK : count;
        unsigned char scratch[ANI_READ_BLOCK];
        if (source_read(&c->src, scratch, n) != n) {
            util_set_error("the animated cursor ends before the chunk at %lld", c->read_to);
            return LOAD_ERROR;
        }
        c->read_to += (long long)n;
        count -= n;
    }
    return LOAD_OK;
}

/* Read a whole chunk's content into a heap buffer. */
static LoadStatus ani_read_blob(AniCtx* c, long long at, size_t len, unsigned char** out,
                                CancelCheckFn cancel, void* cookie)
{
    if (c->src.seekable) {
        if (!source_seek(&c->src, at)) {
            util_set_error("the frame at %lld cannot be reached", at);
            return LOAD_ERROR;
        }
    } else {
        if (at < c->read_to) {
            util_set_error("the frame at %lld sits before the point already read", at);
            return LOAD_ERROR;
        }
        if (!source_skip(&c->src, (size_t)(at - c->read_to))) {
            util_set_error("the frame at %lld cannot be reached", at);
            return LOAD_ERROR;
        }
    }

    unsigned char* data = (unsigned char*)malloc(len);
    if (!data) {
        util_set_error("out of memory for an animated cursor frame");
        return LOAD_ERROR;
    }

    size_t got = 0;
    while (got < len) {
        if (cancel && cancel(cookie)) { free(data); return LOAD_CANCELLED; }
        size_t n = len - got > ANI_READ_BLOCK ? ANI_READ_BLOCK : len - got;
        if (source_read(&c->src, data + got, n) != n) {
            free(data);
            util_set_error("the frame at %lld is truncated (%llu of %llu bytes readable)",
                           at, (unsigned long long)got, (unsigned long long)len);
            return LOAD_ERROR;
        }
        got += n;
    }

    c->read_to = at + (long long)len;
    *out = data;
    return LOAD_OK;
}

/* The frame a step shows. */
static int step_frame(const AniCtx* c, int step)
{
    return c->seq ? c->seq[step] : step;
}

/* ---------------------------------------------------------------- the chunk walk */

static LoadStatus ani_read_header(AniCtx* c, CancelCheckFn cancel, void* cookie)
{
    unsigned char ch[ANI_CHUNK_BYTES];
    size_t got = source_read(&c->src, ch, ANI_CHUNK_BYTES);
    if (got == 0) return LOAD_END;          /* the container is walked to its end */
    if (got != ANI_CHUNK_BYTES) {
        util_set_error("the animated cursor ends inside a chunk header");
        return LOAD_ERROR;
    }
    c->read_to += ANI_CHUNK_BYTES;

    long long size = (long long)le32(ch + 4);
    if (size < 0) {
        util_set_error("the chunk '%c%c%c%c' declares a negative length",
                       fourcc_char(ch, 0), fourcc_char(ch, 1),
                       fourcc_char(ch, 2), fourcc_char(ch, 3));
        return LOAD_ERROR;
    }

    if (fourcc_is(ch, "anih")) {
        if (size != ANIH_BYTES) {
            util_set_error("the animation header is %lld bytes; it is 36", size);
            return LOAD_ERROR;
        }
        unsigned char anih[ANIH_BYTES];
        if (source_read(&c->src, anih, ANIH_BYTES) != ANIH_BYTES) {
            util_set_error("the animation header is truncated");
            return LOAD_ERROR;
        }
        c->read_to += ANIH_BYTES;

        if (le32(anih) != ANIH_BYTES) {
            util_set_error("the animation header declares a size of %u; it is %d",
                           le32(anih), ANIH_BYTES);
            return LOAD_ERROR;
        }

        int cFrames = (int)le32(anih + 4);
        int cSteps  = (int)le32(anih + 8);
        if (cFrames < 1 || cFrames > ANI_MAX_TABLE) {
            util_set_error("the animation header declares %d frames", cFrames);
            return LOAD_ERROR;
        }
        if (cSteps < 1 || cSteps > ANI_MAX_TABLE) {
            util_set_error("the animation header declares %d steps", cSteps);
            return LOAD_ERROR;
        }
        if (!(le32(anih + 32) & AF_ICON)) {
            util_set_error("the animation header does not mark its frames as icons");
            return LOAD_ERROR;
        }

        c->frames = cFrames;
        c->steps  = cSteps;

        c->frame = (AniFrame*)calloc((size_t)cFrames, sizeof(AniFrame));
        c->delay_ms = (int*)calloc((size_t)cSteps, sizeof(int));
        if (!c->frame || !c->delay_ms) {
            util_set_error("out of memory for the tables of a %d-step animation", cSteps);
            return LOAD_ERROR;
        }
        int default_ms = jif_to_ms((int)le32(anih + 28));
        for (int i = 0; i < cSteps; ++i) c->delay_ms[i] = default_ms;
        return LOAD_OK;
    }

    if (fourcc_is(ch, "rate")) {
        if (c->steps <= 0) {
            util_set_error("a rate table appears before the animation header");
            return LOAD_ERROR;
        }
        if (size != (long long)c->steps * 4) {
            util_set_error("the rate table holds %lld entries; %d steps need %d",
                           size / 4, c->steps, c->steps);
            return LOAD_ERROR;
        }
        unsigned char* rate = (unsigned char*)malloc((size_t)size);
        if (!rate) {
            util_set_error("out of memory for the rate table of a %d-step animation", c->steps);
            return LOAD_ERROR;
        }
        if (source_read(&c->src, rate, (size_t)size) != (size_t)size) {
            free(rate);
            util_set_error("the rate table is truncated");
            return LOAD_ERROR;
        }
        c->read_to += size;
        for (int i = 0; i < c->steps; ++i)
            c->delay_ms[i] = jif_to_ms((int)le32(rate + (size_t)i * 4));
        free(rate);
        return LOAD_OK;
    }

    if (fourcc_is(ch, "seq ")) {
        if (c->frames <= 0) {
            util_set_error("a sequence table appears before the animation header");
            return LOAD_ERROR;
        }
        if (size != (long long)c->steps * 4) {
            util_set_error("the sequence table holds %lld entries; %d steps need %d",
                           size / 4, c->steps, c->steps);
            return LOAD_ERROR;
        }
        unsigned char* table = (unsigned char*)malloc((size_t)size);
        if (!table) {
            util_set_error("out of memory for the sequence table of a %d-step animation", c->steps);
            return LOAD_ERROR;
        }
        if (source_read(&c->src, table, (size_t)size) != (size_t)size) {
            free(table);
            util_set_error("the sequence table is truncated");
            return LOAD_ERROR;
        }
        c->read_to += size;
        for (int i = 0; i < c->steps; ++i) {
            int idx = (int)le32(table + (size_t)i * 4);
            if (idx < 0 || idx >= c->frames) {
                free(table);
                util_set_error("the sequence table names frame %d; the file has %d",
                               idx, c->frames);
                return LOAD_ERROR;
            }
        }
        c->seq = (int*)malloc((size_t)c->steps * sizeof(int));
        if (!c->seq) {
            free(table);
            util_set_error("out of memory for the step table of a %d-step animation", c->steps);
            return LOAD_ERROR;
        }
        for (int i = 0; i < c->steps; ++i) c->seq[i] = (int)le32(table + (size_t)i * 4);
        free(table);
        return LOAD_OK;
    }

    /* The frames live in a LIST chunk whose type is 'fram'. */
    bool list_chunk = fourcc_is(ch, "LIST");
    if (list_chunk || fourcc_is(ch, "fram")) {
        if (c->frames <= 0) {
            util_set_error("a frame list appears before the animation header");
            return LOAD_ERROR;
        }
        if (size < 4) {
            util_set_error("the frame list is empty");
            return LOAD_ERROR;
        }

        unsigned char type[4];
        if (source_read(&c->src, type, 4) != 4) {
            util_set_error("the frame list is truncated");
            return LOAD_ERROR;
        }
        c->read_to += 4;
        long long used = 4;

        if (list_chunk) {
            if (!fourcc_is(type, "fram"))            /* an INFO list: skipped */
                return ani_skip(c, (size_t)(size - 4), cancel, cookie);
        } else {
            if (!fourcc_is(type, "LIST")) {
                util_set_error("the frame list is not a LIST chunk ('%c%c%c%c')",
                               fourcc_char(type, 0), fourcc_char(type, 1),
                               fourcc_char(type, 2), fourcc_char(type, 3));
                return LOAD_ERROR;
            }
            if (source_read(&c->src, type, 4) != 4) {
                util_set_error("the frame list has no list type");
                return LOAD_ERROR;
            }
            c->read_to += 4;
            used = ANI_CHUNK_BYTES;
        }
        int seen = 0;
        while (used < size) {
            if (cancel && cancel(cookie)) return LOAD_CANCELLED;

            unsigned char sub[ANI_CHUNK_BYTES];
            if (source_read(&c->src, sub, ANI_CHUNK_BYTES) != ANI_CHUNK_BYTES) {
                util_set_error("the frame list ends inside a frame header");
                return LOAD_ERROR;
            }
            c->read_to += ANI_CHUNK_BYTES;
            used += ANI_CHUNK_BYTES;

            long long sub_size = (long long)le32(sub + 4);
            if (sub_size < 6 || used + sub_size > size) {
                util_set_error("the frame chunk '%c%c%c%c' does not fit in the frame list",
                               fourcc_char(sub, 0), fourcc_char(sub, 1),
                               fourcc_char(sub, 2), fourcc_char(sub, 3));
                return LOAD_ERROR;
            }
            if (!fourcc_is(sub, "icon")) {
                util_set_error("the frame chunk is '%c%c%c%c'; every frame is an icon",
                               fourcc_char(sub, 0), fourcc_char(sub, 1),
                               fourcc_char(sub, 2), fourcc_char(sub, 3));
                return LOAD_ERROR;
            }
            if (seen >= c->frames) {
                util_set_error("the frame list holds more than the %d frames the header declares",
                               c->frames);
                return LOAD_ERROR;
            }

            unsigned char head[6];
            if (source_read(&c->src, head, sizeof head) != sizeof head) {
                util_set_error("the frame at %lld has no cursor header", c->read_to);
                return LOAD_ERROR;
            }
            c->read_to += (long long)sizeof head;
            used += (long long)sizeof head;

            int count = (int)le16(head + 4);
            long long dir_len = count > 0 ? (long long)count * 16 : 0;
            if (dir_len > sub_size - 6) {
                util_set_error("the frame at %lld declares %d entries the chunk cannot hold",
                               c->read_to, count);
                return LOAD_ERROR;
            }

            unsigned char* dir = (unsigned char*)malloc((size_t)(6 + dir_len));
            if (!dir) {
                util_set_error("out of memory for the directory of a frame");
                return LOAD_ERROR;
            }
            memcpy(dir, head, sizeof head);
            if (dir_len && source_read(&c->src, dir + 6, (size_t)dir_len) != (size_t)dir_len) {
                free(dir);
                util_set_error("the directory of the frame at %lld is truncated", c->read_to);
                return LOAD_ERROR;
            }
            c->read_to += dir_len;
            used += dir_len;

            IcoEntry* entries = NULL;
            int parsed = 0;
            LoadStatus st = ico_directory_parse(dir, (size_t)(6 + dir_len), &entries, &parsed);
            free(dir);
            if (st != LOAD_OK) return st;

            int w = 0, h = 0;
            for (int i = 0; i < parsed; ++i) {
                if (entries[i].w > w) w = entries[i].w;
                if (entries[i].h > h) h = entries[i].h;
            }
            free(entries);

            c->frame[seen].at  = c->read_to - dir_len - (long long)sizeof head;
            c->frame[seen].len = sub_size;
            c->frame[seen].w   = w;
            c->frame[seen].h   = h;
            image_init(&c->frame[seen].image, c->app);
            ++seen;

            long long rest = sub_size - 6 - dir_len;
            if (rest > 0) {
                st = ani_skip(c, (size_t)rest, cancel, cookie);
                if (st != LOAD_OK) return st;
                used += rest;
            }
        }

        if (seen != c->frames) {
            util_set_error("the frame list holds %d frames; the header declares %d",
                           seen, c->frames);
            return LOAD_ERROR;
        }
        c->found = seen;
        return LOAD_OK;
    }

    /* INFO and anything else the container carries: skipped. */
    return ani_skip(c, (size_t)size, cancel, cookie);
}

/* ---------------------------------------------------------------- the decode */

static LoadStatus ani_decode_step(AniCtx* c, int step, Image* out,
                                  CancelCheckFn cancel, void* cancel_cookie)
{
    int f = step_frame(c, step);
    AniFrame* fr = &c->frame[f];

    if (fr->decoded) return image_copy(out, &fr->image) ? LOAD_OK : LOAD_ERROR;

    unsigned char* blob = NULL;
    LoadStatus st = ani_read_blob(c, fr->at, (size_t)fr->len, &blob, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;
    ++c->blob_reads;

    IcoEntry* entries = NULL;
    int count = 0;
    st = ico_directory_parse(blob, (size_t)fr->len, &entries, &count);
    if (st != LOAD_OK) { free(blob); return st; }

    int pick = 0;
    for (int i = 1; i < count; ++i)
        if (entries[i].w * entries[i].h > entries[pick].w * entries[pick].h) pick = i;

    const IcoEntry* e = &entries[pick];
    if (e->at < 0 || e->at >= (long long)fr->len) {
        util_set_error("the entry of the frame at %lld starts past the frame", fr->at);
        free(blob);
        free(entries);
        return LOAD_ERROR;
    }

    size_t readable = (size_t)fr->len - (size_t)e->at;   /* the record decoder reports a short record */
    st = ico_decode_record(e, blob + e->at, readable < (size_t)e->len ? readable : (size_t)e->len, out);
    free(entries);
    free(blob);
    if (st != LOAD_OK) return st;

    /* A frame shown by several steps is kept so the repeat does not read the
       file again. */
    if (fr->uses > 1) {
        Image kept;
        image_init(&kept, c->app);
        if (!image_copy(&kept, out)) return LOAD_OK;
        image_fini(&fr->image);
        fr->image   = kept;
        fr->decoded = true;
    }
    return LOAD_OK;
}

/* ---------------------------------------------------------------- entry points */

LoadStatus dec_ani_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);
    *ctx = NULL;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    unsigned char head[ANI_HEAD_BYTES];
    if (source_read(src, head, sizeof head) != sizeof head) {
        util_set_error("the animated cursor header is shorter than %d bytes", ANI_HEAD_BYTES);
        return LOAD_ERROR;
    }
    if (!fourcc_is(head, "RIFF")) {
        util_set_error("the animated cursor is not a RIFF container");
        return LOAD_ERROR;
    }
    if (!fourcc_is(head + 8, "ACON")) {
        util_set_error("the RIFF container is not an animated cursor ('%c%c%c%c')",
                       fourcc_char(head + 8, 0), fourcc_char(head + 8, 1),
                       fourcc_char(head + 8, 2), fourcc_char(head + 8, 3));
        return LOAD_ERROR;
    }

    AniCtx* c = (AniCtx*)calloc(1, sizeof(AniCtx));
    if (!c) {
        util_set_error("out of memory for the animated cursor context");
        return LOAD_ERROR;
    }
    c->src       = *src;
    c->app       = opts ? opts->app : NULL;
    c->streaming = opts && opts->stream_frames;
    c->read_to   = ANI_HEAD_BYTES;
    c->cursor    = -1;

    int widest = 0, tallest = 0;
    LoadStatus st = LOAD_OK;
    for (;;) {
        if (cancel && cancel(cancel_cookie)) { st = LOAD_CANCELLED; break; }
        st = ani_read_header(c, cancel, cancel_cookie);
        if (st == LOAD_END) { st = LOAD_OK; break; }
        if (st != LOAD_OK) break;
    }

    if (st == LOAD_OK && !c->found) {
        util_set_error("the animated cursor has no frame list");
        st = LOAD_ERROR;
    }
    if (st == LOAD_OK && !c->seq && c->steps > c->frames) {
        util_set_error("the animation declares %d steps but only %d frames",
                       c->steps, c->frames);
        st = LOAD_ERROR;
    }

    if (st == LOAD_OK) {
        for (int f = 0; f < c->frames; ++f) {
            for (int s = 0; s < c->steps; ++s)
                if (step_frame(c, s) == f) ++c->frame[f].uses;
            if (c->frame[f].w > widest)  widest  = c->frame[f].w;
            if (c->frame[f].h > tallest) tallest = c->frame[f].h;
        }
    }

    if (st != LOAD_OK) {
        if (c->frame) {
            for (int f = 0; f < c->frames; ++f) image_fini(&c->frame[f].image);
            free(c->frame);
        }
        free(c->seq);
        free(c->delay_ms);
        free(c);
        return st;
    }

    if (info) {
        info->width    = widest;
        info->height   = tallest;
        info->frames   = c->steps;
        info->loops    = 0;
        info->can_seek = src->seekable;
    }
    *ctx = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_ani_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    LoadStatus st = ani_decode_step(c, 0, out, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = 0;
    if (info) {
        info->index    = 0;
        info->delay_ms = c->delay_ms[0];
    }
    return LOAD_OK;
}

LoadStatus dec_ani_next(LoaderCtx* ctx_, Image* inout, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    int step = c->cursor + 1;
    if (step >= c->steps) return LOAD_END;

    LoadStatus st = ani_decode_step(c, step, inout, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = step;
    if (info) {
        info->index    = step;
        info->delay_ms = c->delay_ms[step];
    }
    return LOAD_OK;
}

LoadStatus dec_ani_seek(LoaderCtx* ctx_, int step_index, Image* out, FrameInfo* info,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (step_index < 0 || step_index >= c->steps) {
        util_set_error("step %d is out of range: the animation has %d steps",
                       step_index, c->steps);
        return LOAD_ERROR;
    }

    LoadStatus st = ani_decode_step(c, step_index, out, cancel, cancel_cookie);
    if (st != LOAD_OK) return st;

    c->cursor = step_index;
    if (info) {
        info->index    = step_index;
        info->delay_ms = c->delay_ms[step_index];
    }
    return LOAD_OK;
}

void dec_ani_close(LoaderCtx* ctx_)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);

    if (c->frame) {
        for (int f = 0; f < c->frames; ++f) image_fini(&c->frame[f].image);
        free(c->frame);
    }
    free(c->seq);
    free(c->delay_ms);
    source_close(&c->src);
    free(c);
}

#ifndef WITHOUT_TESTS
int test_ani_blob_reads(LoaderCtx* ctx_)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    return c->blob_reads;
}

int test_ani_cached_frames(LoaderCtx* ctx_)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    int n = 0;
    for (int f = 0; f < c->frames; ++f) if (c->frame[f].decoded) ++n;
    return n;
}

int test_ani_step_count(LoaderCtx* ctx_)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    return c->steps;
}

int test_ani_frame_count(LoaderCtx* ctx_)
{
    AniCtx* c = (AniCtx*)ctx_;
    app_assert(c != NULL);
    return c->frames;
}
#endif // !WITHOUT_TESTS
