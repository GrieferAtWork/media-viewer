#include "definc.h"
//

#include "dec_stb.h"

#include <string.h>
#include "util.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The stb decoder: bmp, jpg, tga, psd, ppm and pgm.

   stb identifies the format from the bytes themselves, so one open/load/close
   trio covers every handler that routes to it. The file is read into a heap
   buffer once at open; decoding works from that buffer, which keeps "open" and
   "load frame" separate without re-reading the file.

   stb always hands back 8-bit-per-channel data: 16-bit sources are converted on
   the way out by the library.
   -------------------------------------------------------------------------- */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_THREAD_LOCAL __declspec(thread)
#include "../external/stb/stb_image.h"

typedef struct StbCtx {
    char*          path;
    MediaFormat    format;      /* the format the probe routed this file to */
    unsigned char* file;        /* whole file, heap allocated */
    size_t         file_len;
} StbCtx;

int dec_stb_open(const char* path, const MediaProbe* probe, LoaderCtx** ctx)
{
    (void)probe;
    if (!path || !ctx) return 0;

    size_t len = 0;
    char* data = heap_read_file(path, &len);
    if (!data) {
        util_set_error("could not read \"%s\": %s", path, util_last_error());
        return 0;
    }

    StbCtx* c = (StbCtx*)heap_alloc(sizeof(StbCtx));
    if (!c) {
        free(data);
        util_set_error("out of memory for the stb context of \"%s\"", path);
        return 0;
    }

    c->path     = heap_strdup(path);
    c->format   = probe ? probe->format : FMT_UNKNOWN;
    c->file     = (unsigned char*)data;
    c->file_len = len;

    *ctx = (LoaderCtx*)c;
    return 1;
}

int dec_stb_load_frame(LoaderCtx* ctx_, unsigned char** rgba, int* w, int* h)
{
    StbCtx* c = (StbCtx*)ctx_;
    if (!c || !rgba || !w || !h) return 0;

    int channels = 0;
    unsigned char* px = stbi_load_from_memory(c->file, (int)c->file_len, w, h,
                                             &channels, 4);
    if (!px) {
        util_set_error("stb could not decode \"%s\" (%s): %s", c->path,
                       mediatype_format_name(c->format), stbi_failure_reason());
        *w = *h = 0;
        return 0;
    }
    if (*w <= 0 || *h <= 0) {
        stbi_image_free(px);
        util_set_error("stb decoded \"%s\" as %dx%d", c->path, *w, *h);
        *w = *h = 0;
        return 0;
    }

    *rgba = px;
    return 1;
}

void dec_stb_close(LoaderCtx* ctx_)
{
    StbCtx* c = (StbCtx*)ctx_;
    if (!c) return;

    free(c->file);
    free(c->path);
    free(c);
}
