#include "loader_api.h"
#include "mini_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ===========================================================================
   Mock animation decoder: a dummy "MOCK" container, written by mock_consumer.c
   in this same directory. It exists to show how a real decoder (apng/gif, and
   later svg) would satisfy the interface - streaming, looping, seeking,
   thumbnails and cancellation - without any third-party library.

   File layout (little endian):

     "MOCK"                       4 bytes
     u16 w, u16 h, u16 frames, u16 delay_ms
     u16 loops                  0 = forever, 1 = once, N = N passes, then pause
     u8  has_thumbnail
     if has_thumbnail: u16 tw, u16 th, then tw*th*4 RGBA bytes
     frames: `frames` x ( "FRAM" + w*h*4 RGBA bytes )

   `open` reads the 15-byte header and, if a thumbnail is present, its 4-byte
   record. Nothing else is touched, so peak memory is one frame plus the
   retained first frame - never the file.
   =========================================================================== */

#define MOCK_MAGIC "MOCK"
#define MOCK_ROW_BLOCK 32     /* rows read per chunk: the cancellation probe point */

typedef struct MockCtx {
    char*       path;
    FILE*       file;
    MediaFormat format;

    int w, h;
    int frames;
    int delay_ms;
    int loops;                  /* from the header: 0 = forever, N = N passes */

    bool has_thumbnail;         /* internal only: where the preview lives */
    int thumb_w, thumb_h;
    long thumb_offset;
    long frames_offset;

    int next_index;           /* streaming cursor: the frame `next` will read */
    Image first;              /* retained frame 0, in streaming mode */
    bool  first_retained;
    bool  streaming;
    bool  seekable;
} MockCtx;

static bool read_u16(FILE* f, int* out)
{
    unsigned char b[2];
    if (fread(b, 1, 2, f) != 2) return false;
    *out = (int)b[0] | (b[1] << 8);
    return true;
}

static long mock_frame_offset(const MockCtx* c, int index)
{
    return c->frames_offset + (long)index * (4L + (long)c->w * (long)c->h * 4L);
}

/* Read one whole frame from the current stream position into `dst`, checking
   for cancellation between row blocks. Returns 0 on truncation. */
static int read_frame_into(MockCtx* c, Image* dst, CancelCheckFn cancel, void* cookie)
{
    if (cancel && cancel(cookie)) return -1;

    char tag[4];
    if (fread(tag, 1, 4, c->file) != 4) return 0;
    if (memcmp(tag, "FRAM", 4) != 0) {
        util_set_error("mock frame header missing at frame offset %ld", ftell(c->file));
        return 0;
    }

    if (!image_reuse(dst, c->w, c->h)) {
        util_set_error("out of memory for a %dx%d mock frame", c->w, c->h);
        return 0;
    }

    size_t row_bytes = (size_t)c->w * 4u;
    for (int row = 0; row < c->h; row += MOCK_ROW_BLOCK) {
        if (cancel && cancel(cookie)) return -1;   /* -1 = cancelled, not corrupt */
        int rows = c->h - row;
        if (rows > MOCK_ROW_BLOCK) rows = MOCK_ROW_BLOCK;
        if (fread(dst->rgba + (size_t)row * row_bytes, 1, row_bytes * (size_t)rows, c->file)
            != row_bytes * (size_t)rows) {
            util_set_error("mock file \"%s\" is truncated inside a frame", path_basename(c->path));
            return 0;
        }
    }
    return 1;
}

/* Make sure ctx->first holds frame 0; re-read it from the stream if not. */
static int ensure_first(MockCtx* c, CancelCheckFn cancel, void* cookie)
{
    if (c->first_retained && image_has_pixels(&c->first)) return 1;

    if (fseek(c->file, c->frames_offset, SEEK_SET) != 0) {
        util_set_error("could not seek to frame 0 of \"%s\"", path_basename(c->path));
        return 0;
    }
    image_free(&c->first);
    int r = read_frame_into(c, &c->first, cancel, cookie);
    if (r == -1) return -1;
    if (!r) return 0;

    c->first_retained = true;
    return 1;
}

static LoadStatus mock_open(const char* path, const MediaProbe* probe,
                            const LoaderOptions* opts,
                            CancelCheckFn cancel, void* cancel_cookie,
                            LoaderCtx** ctx_out, LoaderInfo* info)
{
    if (!path || !ctx_out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;   /* header walks can be long */

    FILE* f = fopen(path, "rb");
    if (!f) {
        util_set_error("could not open \"%s\"", path_basename(path));
        return LOAD_ERROR;
    }

    char magic[4];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, MOCK_MAGIC, 4) != 0) {
        fclose(f);
        util_set_error("\"%s\" is not a MOCK file", path_basename(path));
        return LOAD_ERROR;
    }

    MockCtx* c = (MockCtx*)calloc(1, sizeof(MockCtx));
    if (!c) { fclose(f); util_set_error("out of memory for the mock context"); return LOAD_ERROR; }

    if (cancel && cancel(cancel_cookie)) { fclose(f); return LOAD_CANCELLED; }

    if (!read_u16(f, &c->w) || !read_u16(f, &c->h) ||
        !read_u16(f, &c->frames) || !read_u16(f, &c->delay_ms) ||
        !read_u16(f, &c->loops)) {
        fclose(f); free(c);
        util_set_error("mock header of \"%s\" is truncated", path_basename(path));
        return LOAD_ERROR;
    }

    unsigned char has_thumb = 0;
    if (fread(&has_thumb, 1, 1, f) != 1) {
        fclose(f); free(c);
        util_set_error("mock header of \"%s\" is truncated", path_basename(path));
        return LOAD_ERROR;
    }
    c->has_thumbnail = has_thumb != 0;

    if (c->has_thumbnail) {
        if (!read_u16(f, &c->thumb_w) || !read_u16(f, &c->thumb_h)) {
            fclose(f); free(c);
            util_set_error("mock thumbnail record of \"%s\" is truncated", path_basename(path));
            return LOAD_ERROR;
        }
        c->thumb_offset = ftell(f);
        c->frames_offset = c->thumb_offset + (long)c->thumb_w * (long)c->thumb_h * 4L;
    } else {
        c->frames_offset = ftell(f);
    }

    /* A stream that cannot be re-positioned cannot be re-parsed for looping,
       so streaming is refused and every frame has to be cached by the caller. */
    c->seekable = fseek(f, c->frames_offset, SEEK_SET) == 0;
    c->streaming = opts ? opts->stream_frames : true;
    if (!c->seekable) c->streaming = false;

    c->file = f;
    c->path = (char*)malloc(strlen(path) + 1);
    if (!c->path) { fclose(f); free(c); util_set_error("out of memory"); return LOAD_ERROR; }
    strcpy(c->path, path);

    c->format = probe ? probe->format : FMT_UNKNOWN;
    c->next_index = 1;
    image_init(&c->first);

    if (info) {
        info->width = c->w;
        info->height = c->h;
        info->frames = c->frames;
        info->loops = c->loops;
        info->seekable = c->seekable;
        info->rasterize_at_zoom = false;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

static LoadStatus mock_load(MockCtx* c, ThumbnailSinkFn sink, void* sink_cookie,
                            CancelCheckFn cancel, void* cancel_cookie)
{
    if (!c) return LOAD_ERROR;

    if (c->has_thumbnail && sink) {
        if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
        if (fseek(c->file, c->thumb_offset, SEEK_SET) != 0) {
            util_set_error("could not seek to the thumbnail of \"%s\"", path_basename(c->path));
            return LOAD_ERROR;
        }
        Image thumb;
        image_init(&thumb);
        if (!image_reuse(&thumb, c->thumb_w, c->thumb_h)) {
            util_set_error("out of memory for the mock thumbnail");
            return LOAD_ERROR;
        }
        size_t n = image_byte_count(&thumb);
        if (fread(thumb.rgba, 1, n, c->file) != n) {
            image_free(&thumb);
            util_set_error("mock thumbnail of \"%s\" is truncated", path_basename(c->path));
            return LOAD_ERROR;
        }
        sink(sink_cookie, &thumb);   /* the sink owns thumb.rgba now */
    }

    /* Decode the first frame so the animation can start before the rest of
       the file has been walked. */
    if (ensure_first(c, cancel, cancel_cookie) == -1) return LOAD_CANCELLED;
    if (!image_has_pixels(&c->first)) return LOAD_ERROR;

    c->next_index = 1;
    return LOAD_OK;
}

static LoadStatus mock_first(MockCtx* c, Image* out, bool last_call, FrameInfo* info,
                             CancelCheckFn cancel, void* cancel_cookie)
{
    if (!c || !out) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    int r = ensure_first(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) return LOAD_ERROR;

    if (last_call || !c->streaming) {
        /* Ownership of frame 0 moves to the caller: either this is the last
           call the caller will make on this context, or the caller caches
           frames itself (a non-seekable stream cannot be re-parsed). */
        image_free(out);
        out->w = c->first.w;
        out->h = c->first.h;
        out->rgba = c->first.rgba;
        c->first.rgba = NULL;
        c->first_retained = false;
    } else {
        /* Refill in place: a streaming caller reuses one buffer for the run. */
        if (!image_reuse(out, c->first.w, c->first.h)) {
            util_set_error("out of memory for the first frame of \"%s\"", path_basename(c->path));
            return LOAD_ERROR;
        }
        memcpy(out->rgba, c->first.rgba, image_byte_count(&c->first));
    }

    if (info) {
        info->index = 0;
        info->delay_ms = c->delay_ms;
    }
    /* Delivering frame 0 rewinds the streaming cursor: `next` continues from 1. */
    c->next_index = 1;
    return LOAD_OK;
}

static LoadStatus mock_next(MockCtx* c, Image* inout, FrameInfo* info,
                            CancelCheckFn cancel, void* cancel_cookie)
{
    if (!c || !inout) return LOAD_ERROR;
    if (c->next_index >= c->frames) return LOAD_END;   /* exhausted: `inout` stays as it was */
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (fseek(c->file, mock_frame_offset(c, c->next_index), SEEK_SET) != 0) {
        util_set_error("could not seek to frame %d of \"%s\"", c->next_index, path_basename(c->path));
        return LOAD_ERROR;
    }

    int r = read_frame_into(c, inout, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) return LOAD_ERROR;

    if (info) {
        info->index = c->next_index;
        info->delay_ms = c->delay_ms;
    }
    ++c->next_index;
    return LOAD_OK;
}

static LoadStatus mock_seek(MockCtx* c, int index, Image* out, FrameInfo* info,
                            CancelCheckFn cancel, void* cancel_cookie)
{
    if (!c || !out) return LOAD_ERROR;
    if (index < 0 || index >= c->frames) {
        util_set_error("frame %d does not exist in \"%s\" (%d frames)", index, path_basename(c->path), c->frames);
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    if (fseek(c->file, mock_frame_offset(c, index), SEEK_SET) != 0) {
        util_set_error("cannot seek in \"%s\"", path_basename(c->path));
        return LOAD_ERROR;
    }
    int r = read_frame_into(c, out, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r) return LOAD_ERROR;

    c->next_index = index + 1;
    if (info) {
        info->index = index;
        info->delay_ms = c->delay_ms;
    }
    return LOAD_OK;
}

static void mock_close(MockCtx* c)
{
    if (!c) return;
    image_free(&c->first);
    if (c->file) fclose(c->file);
    free(c->path);
    free(c);
}

bool mock_first_retained(const LoaderCtx* ctx_)
{
    const MockCtx* c = (const MockCtx*)ctx_;
    return c && c->first_retained && image_has_pixels(&c->first);
}

/* --------------------------------------------------------------------------
   The "vector" mock: geometry known at open, pixels produced per render. This
   is the shape a nanosvg handler would take: `first` gives the UI the natural
   size without a bitmap, `raster` produces the pixels for one zoom/region and
   the caller discards them after blitting.
   -------------------------------------------------------------------------- */

typedef struct VecCtx {
    char* path;
    int w, h;
} VecCtx;

static LoadStatus vec_open(const char* path, const MediaProbe* probe,
                           const LoaderOptions* opts,
                           CancelCheckFn cancel, void* cancel_cookie,
                           LoaderCtx** ctx_out, LoaderInfo* info)
{
    (void)probe; (void)opts;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
    FILE* f = fopen(path, "rb");
    if (!f) { util_set_error("could not open \"%s\"", path_basename(path)); return LOAD_ERROR; }

    VecCtx* c = (VecCtx*)calloc(1, sizeof(VecCtx));
    if (!c) { fclose(f); util_set_error("out of memory"); return LOAD_ERROR; }

    char magic[4];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, MOCK_MAGIC, 4) != 0) {
        fclose(f); free(c);
        util_set_error("\"%s\" is not a MOCK vector", path_basename(path));
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) { fclose(f); free(c); return LOAD_CANCELLED; }
    if (!read_u16(f, &c->w) || !read_u16(f, &c->h)) {
        fclose(f); free(c);
        util_set_error("mock vector header is truncated");
        return LOAD_ERROR;
    }

    c->path = (char*)malloc(strlen(path) + 1);
    if (c->path) strcpy(c->path, path);
    /* Done with the stream: a real handler parses the vector source here, so
       that `raster` - called from the UI thread - does no I/O and changes
       nothing in the context. */
    fclose(f);

    if (info) {
        info->width = c->w;
        info->height = c->h;
        info->frames = 1;
        info->loops = 1;
        info->seekable = false;
        info->rasterize_at_zoom = true;
    }
    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

static LoadStatus vec_raster(const LoaderCtx* ctx_, Image* out, const RasterRequest* req,
                             CancelCheckFn cancel, void* cancel_cookie)
{
    const VecCtx* c = (const VecCtx*)ctx_;
    if (!c || !out || !req) return LOAD_ERROR;
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
    if (req->dst_w <= 0 || req->dst_h <= 0) {
        util_set_error("raster request has no size");
        return LOAD_ERROR;
    }

    /* Stand-in for nsvg_raster(): a gradient whose period follows the zoom, so
       a zoom change visibly moves the geometry without any cached bitmap. */
    if (!image_reuse(out, req->dst_w, req->dst_h)) {
        util_set_error("out of memory for a raster");
        return LOAD_ERROR;
    }

    double scale = req->zoom > 0.0 ? req->zoom : 1.0;
    for (int y = 0; y < req->dst_h; ++y) {
        if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;
        for (int x = 0; x < req->dst_w; ++x) {
            double vx = (double)(x + req->dst_x) / scale;
            double vy = (double)(y + req->dst_y) / scale;
            unsigned char* p = out->rgba + (size_t)((size_t)y * req->dst_w + x) * 4u;
            p[0] = (unsigned char)((int)(vx * 4.0) & 0xFF);
            p[1] = (unsigned char)((int)(vy * 4.0) & 0xFF);
            p[2] = 128;
            p[3] = 255;
        }
    }
    return LOAD_OK;
}

static void vec_close(LoaderCtx* ctx_)
{
    VecCtx* c = (VecCtx*)ctx_;
    if (!c) return;
    free(c->path);
    free(c);
}

/* --------------------------------------------------------------------------
   The registry: capability is expressed by which entry points are non-NULL.
   -------------------------------------------------------------------------- */
static const Loader g_loaders[] = {
    /* animated mock: frame 0 + streaming frames + seeking */
    { "mock anim",  KIND_IMAGE, { FMT_MOCK, FMT_UNKNOWN },
      true,
      (LoaderOpenFn)mock_open,  (LoaderLoadFn)mock_load,  (LoaderFirstFn)mock_first,
      (LoaderNextFn)mock_next,  (LoaderSeekFn)mock_seek,  NULL,
      (LoaderCloseFn)mock_close },

    /* still mock: `next` is NULL, which is the whole animation test */
    { "mock still", KIND_IMAGE, { FMT_MOCK_STILL, FMT_UNKNOWN },
      true,
      (LoaderOpenFn)mock_open,  (LoaderLoadFn)mock_load,  (LoaderFirstFn)mock_first,
      NULL, NULL, NULL,
      (LoaderCloseFn)mock_close },

    /* vector mock: raster produced per render, nothing cached */
    { "mock vector", KIND_IMAGE, { FMT_MOCK_VECTOR, FMT_UNKNOWN },
      false,
      (LoaderOpenFn)vec_open,   NULL,                     NULL,
      NULL, NULL, vec_raster,        /* exact type match: no cast needed */
      (LoaderCloseFn)vec_close },
};

static const int g_loader_count = (int)(sizeof(g_loaders) / sizeof(g_loaders[0]));

bool loader_is_animated(const Loader* l)    { return l && l->next != NULL; }
bool loader_rasterizes(const Loader* l)     { return l && l->raster != NULL; }
bool loader_can_seek(const Loader* l)       { return l && l->seek != NULL; }

/* A handler is ready when it can open a stream and produce *something*: a
   decoded frame, or a raster for a format that is rendered on demand. */
bool loader_decoder_ready(const Loader* l)
{
    return l && l->open && l->close && (l->first || l->raster);
}

int loader_count(void) { return g_loader_count; }

const Loader* loader_at(int i)
{
    if (i < 0 || i >= g_loader_count) return NULL;
    return &g_loaders[i];
}

const Loader* loader_find_format(MediaFormat fmt)
{
    if (fmt == FMT_UNKNOWN) return NULL;
    for (int i = 0; i < g_loader_count; ++i) {
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            MediaFormat f = g_loaders[i].formats[j];
            if (f == FMT_UNKNOWN) break;
            if (f == fmt) return &g_loaders[i];
        }
    }
    return NULL;
}

const Loader* loader_for_probe(const MediaProbe* probe)
{
    return probe ? loader_find_format(probe->format) : NULL;
}
