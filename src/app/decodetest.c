#include "definc.h"

#ifndef WITHOUT_TESTS

#include <stdio.h>
#include <string.h>

#include "decodetest.h"
#include "application.h"
#include "config.h"
#include "image.h"
#include "loader.h"
#include "mediatype.h"
#include "stream.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * `--test-decode <file>`: the decode a media item goes through, walked step by
 * step on the calling thread with no window and no worker. Each step prints
 * what it is about to do and what it got back; the first step that does not
 * answer LOAD_OK prints its status and util_last_error() and ends the run.
 * doc/loader.md is the interface every step calls.
 * -------------------------------------------------------------------------- */

static const char* status_text(LoadStatus st)
{
    switch (st) {
        case LOAD_OK:        return "LOAD_OK";
        case LOAD_ERROR:     return "LOAD_ERROR";
        case LOAD_CANCELLED: return "LOAD_CANCELLED";
        case LOAD_END:       return "LOAD_END";
    }
    return "unknown status";
}

/* The reason a run stopped: the step, its status, and the thread's last error. */
static int report_failure(const char* step, LoadStatus st)
{
    const char* err = util_last_error();
    printf("  %s: %s\n", step, status_text(st));
    printf("  error: %s\n", err && err[0] ? err : "(no error text reported)");
    return 1;
}

static void print_pixels(const Image* im)
{
    printf(" %dx%d pixels, %s", im->w, im->h,
           image_has_alpha(im) ? "with alpha" : "opaque");
}

static void print_layers(const FrameInfo* f)
{
    for (int i = 0; i < f->layer_count; ++i) {
        printf("    layer %d: %s visible=%s file says %s\n", i,
               f->layers[i].name ? f->layers[i].name : "(unnamed)",
               f->layers[i].visible ? "yes" : "no",
               f->layers[i].file_visible ? "visible" : "hidden");
    }
}

/* A frame the handler delivered: its geometry, its delay and its layers. The
 * layer array the handler handed out is released here. */
static void print_frame(const char* step, const Image* im, FrameInfo* f)
{
    printf("  %s:", step);
    print_pixels(im);
    printf(", frame %d, delay %d ms, %d layer(s)\n", f->index, f->delay_ms, f->layer_count);
    print_layers(f);
    if (f->layers) {
        loader_layers_free(f->layers, f->layer_count);
        f->layers      = NULL;
        f->layer_count = 0;
    }
}

/* Every preview the handler hands over is reported and released: the sink owns
 * the buffer it is given. */
typedef struct PreviewSink {
    int count;           /* previews reported so far */
} PreviewSink;

static void preview_report(void* cookie, Image* thumb)
{
    PreviewSink* s = (PreviewSink*)cookie;
    app_assert(s != NULL);
    app_assert(thumb != NULL);

    if (!image_is_valid(thumb)) {
        image_fini(thumb);
        return;
    }
    printf("  load: preview %d:", ++s->count);
    print_pixels(thumb);
    printf("\n");
    image_fini(thumb);
}

static void print_entry_points(const Loader* l)
{
    printf("  handler: %s (kind %s):", l->name, mediatype_kind_name(l->kind));
    if (l->open)   printf(" open");
    if (l->load)   printf(" load");
    if (l->first)  printf(" first");
    if (l->next)   printf(" next");
    if (l->seek)   printf(" seek");
    if (l->raster) printf(" raster");
    if (l->text)   printf(" text");
    if (l->close)  printf(" close");
    printf("\n");
}

int test_decode_test_run(const char* path)
{
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    Application app;
    app_init(&app);
    config_load(app_config(&app));

    MediaProbe probe;
    memset(&probe, 0, sizeof probe);
    ByteSource src;
    memset(&src, 0, sizeof src);

    const Loader* l = NULL;
    LoaderCtx* ctx  = NULL;
    int rc = 1;

    printf("test-decode: %s\n", path);

    /* 1. the media type: the sniff opens the file and reads its header. */
    printf("  detect media type ...\n");
    if (!mediatype_probe_file(app_config(&app), path, &probe)) {
        printf("  detect media type: failed\n");
        printf("  error: %s\n", util_last_error());
        goto done;
    }
    printf("  detect media type: kind %s, format %s (%s)\n",
           mediatype_kind_name(probe.kind), mediatype_format_name(probe.format),
           probe.from_header ? "header" : "extension");
    if (probe.detail && probe.detail[0]) printf("    %s\n", probe.detail);

    /* 2. the handler that format routes to. */
    printf("  find the loader for that media type ...\n");
    l = loader_find_format(probe.format);
    if (!l) {
        printf("  find the loader: no handler covers format %s\n",
               mediatype_format_name(probe.format));
        printf("  error: %s\n", util_last_error());
        goto done;
    }
    print_entry_points(l);

    if (!probe.stream) {
        printf("  open: the file could not be read\n");
        printf("  error: %s\n", mediatype_error_text(&probe));
        goto done;
    }

    /* The probe's handle is the decoder's: the file is opened exactly once. */
    if (!source_open(&probe, &src)) {
        printf("  open: the stream could not be prepared\n");
        printf("  error: %s\n", util_last_error());
        goto done;
    }

    LoaderOptions opts;
    opts.app           = &app;
    opts.stream_frames = app_config(&app)->stream_animations;

    /* 3. open: the header, and nothing else. */
    LoaderInfo info;
    memset(&info, 0, sizeof info);
    if (l->open) {
        printf("  open ...\n");
        LoadStatus st = l->open(&src, &opts, NULL, NULL, &ctx, &info);
        if (st != LOAD_OK) { rc = report_failure("open", st); goto done; }
        printf("  open: %dx%d, %d frame(s), loops %d, can_seek %s\n",
               info.width, info.height, info.frames, info.loops,
               info.can_seek ? "yes" : "no");
    }

    if (!loader_decoder_ready(l)) {
        printf("  open: format %s has no decoder\n", mediatype_format_name(probe.format));
        printf("  error: handler %s provides no entry points\n", l->name);
        goto done;
    }

    /* 4. load: the embedded preview, when the format carries one. */
    if (l->load) {
        PreviewSink sink;
        sink.count = 0;

        printf("  load (embedded preview) ...\n");
        LoadStatus st = l->load(ctx, preview_report, &sink, NULL, NULL);
        if (st != LOAD_OK) { rc = report_failure("load", st); goto done; }
        printf("  load: %d embedded preview(s)\n", sink.count);
    }

    /* 5. frames: the first one, then every one `next` still has. */
    if (l->first) {
        Image img;
        image_init(&img, &app);

        bool streamed = loader_is_animated(l) && opts.stream_frames && info.can_seek;
        FrameInfo frame;
        memset(&frame, 0, sizeof frame);

        printf("  first ...\n");
        LoadStatus st = l->first(ctx, &img, streamed ? false : true, &frame, NULL, NULL);
        if (st != LOAD_OK) { image_fini(&img); rc = report_failure("first", st); goto done; }
        int frames = 1;
        print_frame("first", &img, &frame);

        if (l->next) {
            for (;;) {
                memset(&frame, 0, sizeof frame);
                st = l->next(ctx, &img, &frame, NULL, NULL);
                if (st == LOAD_END) break;
                if (st != LOAD_OK) { image_fini(&img); rc = report_failure("next", st); goto done; }
                ++frames;
                print_frame("next", &img, &frame);
            }
            printf("  next: LOAD_END - %d frame(s) read\n", frames);
        }

        image_fini(&img);
    }

    /* 6. raster: a paint-sized raster for a format that has no bitmap. */
    if (l->raster) {
        RasterRequest req;
        memset(&req, 0, sizeof req);
        req.zoom  = 1.0;
        req.dst_w = info.width  > 0 ? info.width  : 1;
        req.dst_h = info.height > 0 ? info.height : 1;
        req.sub_x = 0.0;
        req.sub_y = 0.0;

        Image img;
        image_init(&img, &app);

        printf("  raster at zoom 1.0 (whole picture, %dx%d) ...\n", req.dst_w, req.dst_h);
        LoadStatus st = l->raster(ctx, &img, &req, NULL, NULL);
        if (st != LOAD_OK) { image_fini(&img); rc = report_failure("raster", st); goto done; }
        printf("  raster:");
        print_pixels(&img);
        printf("\n");
        image_fini(&img);
    }

    /* 7. text: the stream as one UTF-8 document. */
    if (l->text) {
        TextDoc doc;
        memset(&doc, 0, sizeof doc);

        printf("  text ...\n");
        LoadStatus st = l->text(&src, &doc, NULL, NULL);
        if (st != LOAD_OK) { free(doc.data); rc = report_failure("text", st); goto done; }
        printf("  text: %llu bytes\n", (unsigned long long)doc.len);
        free(doc.data);
    }

    /* 8. close: whatever the context owns, the handle included. */
    if (ctx && l->close) {
        printf("  close ...\n");
        l->close(ctx);
        ctx = NULL;
        printf("  close: context released\n");
    }

    printf("test-decode: ok\n");
    rc = 0;

done:
    if (ctx && l && l->close) l->close(ctx);
    source_close(&src);
    mediatype_probe_fini(&probe);
    app_fini(&app);
    return rc;
}

#endif // !WITHOUT_TESTS
