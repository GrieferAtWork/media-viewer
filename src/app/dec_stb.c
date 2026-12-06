#include "definc.h"
//

#include "dec_stb.h"

#include <errno.h>
#include <string.h>
#include "util.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   The stb decoder: bmp, jpg, tga, psd, ppm and pgm.

   stb identifies the format from the bytes themselves, so one open/load/close
   trio covers every handler that routes to it. The handle opened at "open" stays
   in the context and stb reads through it while decoding, so the app never holds
   a copy of the file next to the decoded pixels.

   stb always hands back 8-bit-per-channel data: 16-bit sources are converted on
   the way out by the library.
   -------------------------------------------------------------------------- */

#define STB_IMAGE_IMPLEMENTATION
#define STBI_THREAD_LOCAL __declspec(thread)
#include "../external/stb/stb_image.h"

typedef struct StbCtx {
    char*       path;
    MediaFormat format;      /* the format the probe routed this file to */
    FILE*       file;        /* left open: stb reads the bytes as it decodes */
} StbCtx;

int dec_stb_open(const char* path, const MediaProbe* probe, LoaderCtx** ctx)
{
    (void)probe;
    if (!path || !ctx) return 0;

    /* The path is UTF-8, so it becomes wide before reaching the C runtime. */
    wchar_t* wide = wide_from_utf8(path);
    FILE* file = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);

    if (!file) {
        util_set_error("could not open \"%s\": %s", path, strerror(errno));
        return 0;
    }

    StbCtx* c = (StbCtx*)heap_alloc(sizeof(StbCtx));
    if (!c) {
        fclose(file);
        util_set_error("out of memory for the stb context of \"%s\"", path);
        return 0;
    }

    c->path = heap_strdup(path);
    if (!c->path) {
        fclose(file);
        free(c);
        util_set_error("out of memory for the stb context of \"%s\"", path);
        return 0;
    }

    c->format = probe ? probe->format : FMT_UNKNOWN;
    c->file   = file;

    *ctx = (LoaderCtx*)c;
    return 1;
}

int dec_stb_load_frame(LoaderCtx* ctx_, unsigned char** rgba, int* w, int* h)
{
    StbCtx* c = (StbCtx*)ctx_;
    if (!c || !c->file || !rgba || !w || !h) return 0;

    /* stb reads from the handle's current position, so every frame load starts
       at the beginning of the file. */
    if (fseek(c->file, 0, SEEK_SET) != 0) {
        util_set_error("could not read \"%s\": %s", c->path, strerror(errno));
        *w = *h = 0;
        return 0;
    }

    /* stb's out-parameter is the number of channels the *file* has; the pixel
       count is what req_comp asked for, so 4 bytes per pixel is guaranteed. */
    int channels_in_file = 0;
    unsigned char* px = stbi_load_from_file(c->file, w, h, &channels_in_file, 4);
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

    if (c->file) fclose(c->file);
    free(c->path);
    free(c);
}
