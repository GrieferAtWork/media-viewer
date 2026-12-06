#include "definc.h"
//

#include "dec_stb.h"

#include <stdio.h>
#include <string.h>

#include "util.h"
#include "mediatype.h"
#include "image.h"

/* --------------------------------------------------------------------------
   The stb decoder: bmp, tga, psd, ppm and pgm.

   stb identifies the format from the bytes themselves, so one set of entry
   points covers every handler that routes to it. The handle the probe opened
   stays in the context: `open` reads the header through it, `load`/`first`
   decode frame 0 through it, `close` releases it. A handle that cannot be re-wound
    is decoded in one pass at `open`, so its pixels are already in the context.

   stb reads bytes through callbacks: every refill is a unit of work at which
   the cancel predicate is consulted. A
   cancelled read returns 0 - stb then stops at "end of file" and produces no
   pixels, and the decoder reports LOAD_CANCELLED with no error text.

   stb always delivers 8 bits per channel: a 16-bit source is converted by the
   library on the way out.
   -------------------------------------------------------------------------- */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_THREAD_LOCAL __declspec(thread)
#include "../external/stb/stb_image.h"

/* Bytes fetched per unit of work. */
#define STB_READ_BLOCK 4096

typedef struct StbStream {
    ByteSource*   src;
    CancelCheckFn cancel;
    void*         cookie;
    bool          cancelled;
} StbStream;

static int stb_stream_read(void* user, char* data, int size)
{
    StbStream* s = (StbStream*)user;
    size_t got = 0;

    /* stb asks for a 128 byte refill, but a bulk read (a binary PPM's pixel
       array) can ask for megabytes at once. Reading in blocks keeps every
       request a unit of work: the cancel predicate is consulted before each
       block, so a long decode is interruptable and its elapsed time is
       measured as it goes. */
    while (got < (size_t)size) {
        if (s->cancelled) return (int)got;
        if (s->cancel && s->cancel(s->cookie)) {
            s->cancelled = true;
            return (int)got;
        }

        size_t want = (size_t)size - got;
        if (want > STB_READ_BLOCK) want = STB_READ_BLOCK;

        size_t read = source_read(s->src, data + got, want);
        if (read == 0) return (int)got;
        got += read;
    }
    return (int)got;
}

static void stb_stream_skip(void* user, int n)
{
    if (n) source_skip(((StbStream*)user)->src, (size_t)n);
}

static int stb_stream_eof(void* user)
{
    StbStream* s = (StbStream*)user;
    if (s->src->head_pos < s->src->head_len) return 0;
    return feof(s->src->file) ? 1 : 0;
}

static const stbi_io_callbacks g_stb_io = {
    stb_stream_read, stb_stream_skip, stb_stream_eof
};

typedef struct StbCtx {
    ByteSource    src;           /* the handle the probe opened               */
    bool          sequential;    /* the handle cannot be re-wound            */
    int           w, h;          /* geometry read from the header            */
    bool          streaming;     /* LoaderOptions.stream_frames: the caller streams frames */
    Image         frame0;        /* decoded frame 0, owned by the context until handed over */

    /* PSD only: where Photoshop's flattened preview plane starts. preview_at is
       0 when the file has no readable preview. */
    long long     preview_at;
    int           preview_planes;
} StbCtx;

/* Move the stream to an absolute offset: forward by skipping, otherwise by
   re-winding. FALSE when the handle allows neither. */
static bool stb_goto(StbCtx* c, long long offset)
{
    long long here = source_pos(&c->src);
    if (here == offset) return true;
    if (here >= 0 && here < offset) return source_skip(&c->src, (size_t)(offset - here));
    return source_seek(&c->src, offset);
}

/* -1: cancelled. 0: failed (reason in the thread's last-error slot). 1: frame 0
   is available in c->frame0. */
static int stb_frame0(StbCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (image_is_valid(&c->frame0)) return 1;
    if (cancel && cancel(cancel_cookie)) return -1;

    StbStream s;
    s.src       = &c->src;
    s.cancel    = cancel;
    s.cookie    = cancel_cookie;
    s.cancelled = false;

    /* A sequential handle is already sitting on byte 0: only a re-windable one
       has to be positioned. */
    if (!c->sequential && !stb_goto(c, 0)) {
        util_set_error("the stream cannot be re-wound");
        return 0;
    }

    /* stb's out-parameter is the number of channels the *file* has; the pixel
       count is what was requested, so 4 bytes per pixel are guaranteed. */
    int channels_in_file = 0;
    int w = 0, h = 0;
    unsigned char* px = stbi_load_from_callbacks(&g_stb_io, &s, &w, &h,
                                                &channels_in_file, 4);

    if (s.cancelled) {
        if (px) stbi_image_free(px);
        return -1;
    }
    if (!px) {
        util_set_error("stb could not decode the image: %s", stbi_failure_reason());
        return 0;
    }
    if (w <= 0 || h <= 0) {
        stbi_image_free(px);
        util_set_error("stb decoded the image as %dx%d", w, h);
        return 0;
    }

    /* image_set() takes ownership of the buffer and records it as live. */
    pixels_to_bgra(px, (size_t)w * (size_t)h);
    return image_set(&c->frame0, w, h, px);
}

/* ---------------------------------------------------------------- PSD preview

   Photoshop stores a flattened copy of the image after the channel data: a
   4-byte length, a 2-byte compression flag, then one plane of w*h bytes per
   channel. An uncompressed channel block has a known length, so the preview is
   found by walking the header; an RLE-compressed one has no declared length and
   is therefore not located here. The preview carries no dimensions of its own:
   it uses the image's. */

static bool read_be32(ByteSource* f, long long* out)
{
    unsigned char b[4];
    if (source_read(f, b, 4) != 4) return false;
    *out = ((long long)b[0] << 24) | ((long long)b[1] << 16)
         | ((long long)b[2] << 8)  | (long long)b[3];
    return true;
}

static bool read_be16(ByteSource* f, int* out)
{
    unsigned char b[2];
    if (source_read(f, b, 2) != 2) return false;
    *out = (b[0] << 8) | b[1];
    return true;
}

/* Records where the preview plane starts. 0 when the file has none (or when it
   cannot be located); that is not an error, the media simply has no preview. */
static void psd_locate_preview(StbCtx* c, CancelCheckFn cancel, void* cancel_cookie)
{
    if (cancel && cancel(cancel_cookie)) return;
    if (!stb_goto(c, 0)) return;

    unsigned char head[26];
    if (source_read(&c->src, head, 26) != 26) return;
    if (memcmp(head, "8BPS", 4) != 0) return;

    int channels   = (head[12] << 8) | head[13];
    long long hh   = ((long long)head[14] << 24) | ((long long)head[15] << 16)
                   | ((long long)head[16] << 8)  | head[17];
    long long ww   = ((long long)head[18] << 24) | ((long long)head[19] << 16)
                   | ((long long)head[20] << 8)  | head[21];
    int depth      = (head[22] << 8) | head[23];
    int colormode  = (head[24] << 8) | head[25];

    if (channels < 1 || channels > 16) return;
    if (ww <= 0 || hh <= 0 || ww > 0x7fff || hh > 0x7fff) return;
    if (depth != 8 || colormode != 3) return;

    long long pos = 26;                       /* mode data, resources, reserved */
    for (int section = 0; section < 3; ++section) {
        if (cancel && cancel(cancel_cookie)) return;
        if (!stb_goto(c, pos)) return;
        long long len;
        if (!read_be32(&c->src, &len) || len < 0) return;
        pos += 4 + len;
    }

    if (cancel && cancel(cancel_cookie)) return;
    if (!stb_goto(c, pos)) return;

    int comp;
    if (!read_be16(&c->src, &comp) || comp != 0) return;    /* RLE: no fixed-length block */

    long long pixels = ww * hh;
    pos += 2 + pixels * channels;

    if (cancel && cancel(cancel_cookie)) return;
    if (!stb_goto(c, pos)) return;

    long long preview_len;
    if (!read_be32(&c->src, &preview_len) || preview_len < 6) return;

    int preview_comp;
    if (!read_be16(&c->src, &preview_comp) || preview_comp != 0) return;

    /* The preview is exactly a whole number of channel planes and nothing else.
       A section whose length does not match `planes * pixels` is some other
       trailing block, so it is not Photoshop's flattened preview. */
    long long body   = preview_len - 2;
    long long planes = body / pixels;
    if (planes < 3 || planes > 4 || body != planes * pixels) return;

    c->preview_at       = pos + 6;
    c->preview_planes   = (int)planes;
}

/* -1 cancelled, 0 no preview, 1: *out holds the preview pixels. */
static int psd_preview_image(StbCtx* c, Image* out,
                             CancelCheckFn cancel, void* cancel_cookie)
{
    if (c->preview_at <= 0 || c->preview_planes < 3) return 0;

    int w = c->w, h = c->h;
    size_t pixels = (size_t)w * (size_t)h;

    if (cancel && cancel(cancel_cookie)) return -1;
    if (!stb_goto(c, c->preview_at)) return 0;

    unsigned char* planes = (unsigned char*)heap_alloc(pixels * (size_t)c->preview_planes);
    if (!planes) {
        util_set_error("out of memory for the preview");
        return 0;
    }

    size_t total = pixels * (size_t)c->preview_planes;
    size_t got = 0;
    while (got < total) {
        if (cancel && cancel(cancel_cookie)) { free(planes); return -1; }
        size_t chunk = total - got;
        if (chunk > 8192) chunk = 8192;
        size_t n = source_read(&c->src, planes + got, chunk);
        if (n == 0) { free(planes); util_set_error("the preview is truncated"); return 0; }
        got += n;
    }

    unsigned char* bgra = (unsigned char*)heap_alloc(pixels * 4);
    if (!bgra) {
        free(planes);
        util_set_error("out of memory for the preview");
        return 0;
    }

    for (int y = 0; y < h; ++y) {
        if (cancel && cancel(cancel_cookie)) { free(planes); free(bgra); return -1; }
        for (int x = 0; x < w; ++x) {
            size_t src  = (size_t)y * (size_t)w + (size_t)x;
            size_t dst  = src * 4;
            bgra[dst + 0] = planes[2 * pixels + src];
            bgra[dst + 1] = planes[pixels + src];
            bgra[dst + 2] = planes[src];
            bgra[dst + 3] = c->preview_planes >= 4 ? planes[3 * pixels + src] : 255;
        }
    }

    free(planes);
    image_set(out, w, h, bgra);
    return 1;
}

LoadStatus dec_stb_open(ByteSource* src, const LoaderOptions* opts,
                        CancelCheckFn cancel, void* cancel_cookie,
                        LoaderCtx** ctx_out, LoaderInfo* info)
{
    app_assert(src != NULL);
    app_assert(ctx_out != NULL);
    if (!src->file) {
        util_set_error("the media stream is closed");
        return LOAD_ERROR;
    }
    if (cancel && cancel(cancel_cookie)) return LOAD_CANCELLED;

    StbCtx* c = (StbCtx*)heap_alloc_zero(sizeof(StbCtx));
    if (!c) {
        util_set_error("out of memory for the stb context");
        return LOAD_ERROR;
    }

    c->src        = *src;
    c->sequential = !source_seek(&c->src, 0);
    c->streaming  = opts ? opts->stream_frames : true;
    image_init(&c->frame0);

    if (c->sequential) {
        /* A handle that cannot be re-wound is read once: the pixels are decoded
           together with the header and stay in the context. */
        int r = stb_frame0(c, cancel, cancel_cookie);
        if (r == -1) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_CANCELLED;
        }
        if (!r) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_ERROR;
        }
        c->w = c->frame0.w;
        c->h = c->frame0.h;
    } else {
        /* Header only: dimensions and channel count, no pixel data. The stream
           read consults the cancel predicate, so a cancelled request stops here. */
        StbStream s;
        s.src       = &c->src;
        s.cancel    = cancel;
        s.cookie    = cancel_cookie;
        s.cancelled = false;

        stbi_info_res r = stbi_info2_from_callbacks(&g_stb_io, &s);
        if (s.cancelled) {
            dec_stb_close((LoaderCtx*)c);
            return LOAD_CANCELLED;
        }
        if (r.type == STBI_type_unsupported || r.x <= 0 || r.y <= 0) {
            util_set_error("stb could not read the header: %s", stbi_failure_reason());
            dec_stb_close((LoaderCtx*)c);
            return LOAD_ERROR;
        }
        c->w = r.x;
        c->h = r.y;

        /* Photoshop writes a flattened preview after the channel planes; a file
           without that header layout simply reports no preview. */
        psd_locate_preview(c, cancel, cancel_cookie);
    }

    if (info) {
        info->width             = c->w;
        info->height            = c->h;
        info->frames            = 1;      /* no handler here carries a second frame */
        info->loops             = 1;
        info->can_seek          = !c->sequential;
    }

    *ctx_out = (LoaderCtx*)c;
    return LOAD_OK;
}

LoadStatus dec_stb_load(LoaderCtx* ctx_, ThumbnailSinkFn sink, void* sink_cookie,
                        CancelCheckFn cancel, void* cancel_cookie)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);

    /* Photoshop writes a flattened preview after the channel planes: the only
       embedded image an stb format carries. */
    if (sink) {
        Image thumb; image_init(&thumb);
        int p = psd_preview_image(c, &thumb, cancel, cancel_cookie);
        if (p == -1) return LOAD_CANCELLED;
        if (p == 1) {
            sink(sink_cookie, &thumb);   /* the sink owns the buffer afterwards */
            image_init(&thumb);
        }
    }

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    return r ? LOAD_OK : LOAD_ERROR;
}

LoadStatus dec_stb_first(LoaderCtx* ctx_, Image* out, bool last_call, FrameInfo* info,
                         CancelCheckFn cancel, void* cancel_cookie)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);
    app_assert(out != NULL);

    int r = stb_frame0(c, cancel, cancel_cookie);
    if (r == -1) return LOAD_CANCELLED;
    if (!r)      return LOAD_ERROR;

    if (!loader_hand_over_frame(out, &c->frame0, last_call, c->streaming)) {
        util_set_error("out of memory for the first frame");
        return LOAD_ERROR;
    }

    if (info) {
        info->index    = 0;
        info->delay_ms = 0;
    }
    return LOAD_OK;
}

void dec_stb_close(LoaderCtx* ctx_)
{
    StbCtx* c = (StbCtx*)ctx_;
    app_assert(c != NULL);

    image_free(&c->frame0);
    source_close(&c->src);
    free(c);
}
