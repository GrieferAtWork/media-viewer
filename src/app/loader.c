#include "definc.h"
//

#include <stddef.h>
#include <string.h>

#include "loader.h"
#include "image.h"
#include "mediatype.h"
#include "dec_stb.h"
#include "dec_png.h"
#include "dec_jpeg.h"

/* --------------------------------------------------------------------------
   One struct per handler. This table is the whole loader: routing, the "which
   formats exist" answer and the decoder entry points all come from it, and
   capability is which pointers are present rather than a flag - so a handler
   that cannot animate has no `next`, and a handler that decodes nothing has
   nothing at all. stb is split into one handler per decoder, because the
   entry points are shared while the format families are not.

   A handler whose decoder is not compiled in yet has NULL entry points; the
   media engine reports it as "no decoder yet" and shows a technical message
   instead of pixels.
   -------------------------------------------------------------------------- */

static const Loader g_loaders[] = {
    /* name        kind        formats              preload  open          load          first         next  seek  raster close */
    { "stb bmp",   KIND_IMAGE, { FMT_BMP,  FMT_UNKNOWN },
      1, dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, dec_stb_close },

    { "libjpeg jpg", KIND_IMAGE, { FMT_JPG,  FMT_UNKNOWN },
      1, dec_jpeg_open, dec_jpeg_load, dec_jpeg_first, NULL, NULL, NULL, dec_jpeg_close },

    { "stb tga",   KIND_IMAGE, { FMT_TGA,  FMT_UNKNOWN },
      1, dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, dec_stb_close },

    { "stb psd",   KIND_IMAGE, { FMT_PSD,  FMT_UNKNOWN },
      1, dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, dec_stb_close },

    { "stb ppm",   KIND_IMAGE, { FMT_PPM,  FMT_UNKNOWN },
      1, dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, dec_stb_close },

    { "stb pgm",   KIND_IMAGE, { FMT_PGM,  FMT_UNKNOWN },
      1, dec_stb_open, dec_stb_load, dec_stb_first, NULL, NULL, NULL, dec_stb_close },

    { "libpng",    KIND_IMAGE, { FMT_PNG,  FMT_UNKNOWN },
      1, dec_png_open, dec_png_load, dec_png_first, NULL, NULL, NULL, dec_png_close },

    { "stb gif",   KIND_IMAGE, { FMT_GIF,  FMT_UNKNOWN },
      1, NULL, NULL, NULL, NULL, NULL, NULL, NULL },

    { "nanosvg",   KIND_IMAGE, { FMT_SVG,  FMT_UNKNOWN },
      0, NULL, NULL, NULL, NULL, NULL, NULL, NULL },

    { "ffmpeg",    KIND_VIDEO, { FMT_MP4, FMT_MKV, FMT_AVI, FMT_FLV, FMT_UNKNOWN },
      0, NULL, NULL, NULL, NULL, NULL, NULL, NULL },

    { "gdi textbox", KIND_TEXT, { FMT_TXT, FMT_UNKNOWN },
      0, NULL, NULL, NULL, NULL, NULL, NULL, NULL }
};

static const int g_loader_count = (int)(sizeof(g_loaders) / sizeof(g_loaders[0]));

int loader_count(void) { return g_loader_count; }

const Loader* loader_at(int index)
{
    if (index < 0 || index >= g_loader_count) return NULL;
    return &g_loaders[index];
}

const Loader* loader_find_format(MediaFormat fmt)
{
    if (fmt == FMT_UNKNOWN) return NULL;

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            if (l->formats[j] == FMT_UNKNOWN) break;
            if (l->formats[j] == fmt) return l;
        }
    }
    return NULL;
}

const Loader* loader_find_kind(MediaKind kind)
{
    for (int i = 0; i < g_loader_count; ++i)
        if (g_loaders[i].kind == kind) return &g_loaders[i];
    return NULL;
}

const Loader* loader_for_probe(const MediaProbe* p)
{
    if (!p) return NULL;
    return loader_find_format(p->format);
}

int loader_is_animated(const Loader* l) { return l && l->next   ? 1 : 0; }
int loader_can_seek(const Loader* l)    { return l && l->seek   ? 1 : 0; }
int loader_rasterizes(const Loader* l)  { return l && l->raster ? 1 : 0; }

int loader_decoder_ready(const Loader* l)
{
    return l && l->open && l->close && (l->first || l->raster) ? 1 : 0;
}

int loader_hand_over_frame(Image* out, Image* frame0, int last_call, int streaming)
{
    if (!out || !image_is_valid(frame0)) return 0;

    if (last_call || !streaming) {
        /* Frame 0 belongs to the caller now: either no further call will come
           from this context, or the caller caches frames itself because the
           stream cannot be re-parsed. */
        image_free(out);
        out->w      = frame0->w;
        out->h      = frame0->h;
        out->rgba   = frame0->rgba;
        frame0->rgba = NULL;
        frame0->w   = frame0->h = 0;
        return 1;
    }

    /* The context keeps frame 0 for the loop; the caller's buffer is refilled. */
    if (!image_reuse(out, frame0->w, frame0->h)) return 0;
    memcpy(out->rgba, frame0->rgba, image_byte_count(frame0));
    return 1;
}

int loader_formats_covered(void)
{
    int seen[FMT_COUNT];
    memset(seen, 0, sizeof(seen));

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            MediaFormat f = l->formats[j];
            if (f == FMT_UNKNOWN) break;
            if (f > FMT_UNKNOWN && f < FMT_COUNT) ++seen[f];
        }
    }

    int n = 0;
    for (int f = 1; f < FMT_COUNT; ++f)
        if (seen[f]) ++n;
    return n;
}

/* The registry is consistent when every supported format is claimed by
   exactly one handler and every handler's kind matches the kinds of the
   formats it claims. A gap or a double claim is a bug in the table. */
int loader_registry_consistent(void)
{
    int claims[FMT_COUNT];
    memset(claims, 0, sizeof(claims));

    for (int i = 0; i < g_loader_count; ++i) {
        const Loader* l = &g_loaders[i];
        int claimed = 0;

        for (int j = 0; j < LOADER_FORMATS_PER_HANDLER; ++j) {
            MediaFormat f = l->formats[j];
            if (f == FMT_UNKNOWN) break;
            if (f <= FMT_UNKNOWN || f >= FMT_COUNT) return 0;
            if (mediatype_kind_of_format(f) != l->kind) return 0;
            ++claims[f];
            ++claimed;
        }
        if (claimed == 0) return 0;
    }

    for (int f = 1; f < FMT_COUNT; ++f) {
        if (!mediatype_format_is_supported((MediaFormat)f)) {
            if (claims[f]) return 0;   /* a handler claims a format nothing detects */
            continue;
        }
        if (claims[f] != 1) return 0;  /* gap or double claim */
    }
    return 1;
}
