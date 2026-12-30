#include "../definc.h"
//

#include "test_decoder_utils.h"

#include <stdio.h>
#include <string.h>

#include "fixtures.h"        /* fixture_path */
#include "../test_context.h" /* test_app() */
#include "../loader.h"
#include "../mediatype.h"
#include "../stream.h"
#include "../util.h"

/* --------------------------------------------------------------------------
 * test_decoder_utils.c - opening a file through a handler: the probe, the byte
 * source and the open. Failures fill util_last_error(); the caller asserts on
 * the returned status.
 * -------------------------------------------------------------------------- */

const Loader* test_decoder_for(MediaFormat fmt)
{
    const Loader* l = loader_find_format(fmt);
    if (!l) {
        util_set_error("no handler is registered for %s", mediatype_format_name(fmt));
        return NULL;
    }
    if (!loader_decoder_ready(l)) {
        util_set_error("the %s handler has no decoder", l->name);
        return NULL;
    }
    return l;
}

/* Open an already-probed file through `l`. The byte source is released afterwards,
 * whether the handler adopted it or not. */
static LoadStatus open_probed(const Loader* l, MediaProbe* probe, const char* path,
                              bool streaming, CancelCheckFn cancel, void* cookie,
                              LoaderCtx** ctx, LoaderInfo* info)
{
    LoaderOptions opts;
    opts.stream_frames = streaming;
    opts.app = test_app();

    ByteSource src;
    if (!source_open(probe, &src)) {
        util_set_error("the stream of %s could not be opened: %s", path, util_last_error());
        return LOAD_ERROR;
    }

    LoadStatus st = l->open(&src, &opts, cancel, cookie, ctx, info);
    source_close(&src);   /* adopted by the context, or left here */

    /* A decoder that fails without naming the reason still leaves the open
     * explainable. */
    if (st == LOAD_ERROR && !util_last_error()[0]) {
        util_set_error("%s could not be opened through the %s handler", path, l->name);
    }
    return st;
}

LoadStatus test_open_path(const char* path, MediaFormat fmt, bool streaming,
                          CancelCheckFn cancel, void* cookie,
                          LoaderCtx** ctx, LoaderInfo* info)
{
    app_assert(path != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    memset(info, 0, sizeof(*info));
    *ctx = NULL;

    const Loader* l = test_decoder_for(fmt);
    if (!l) return LOAD_ERROR;

    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        util_set_error("the probe of %s failed: %s", path, mediatype_error_text(&probe));
        mediatype_probe_fini(&probe);
        return LOAD_ERROR;
    }

    LoadStatus st = open_probed(l, &probe, path, streaming, cancel, cookie, ctx, info);
    mediatype_probe_fini(&probe);
    return st;
}

LoadStatus test_open_fixture(const char* fixture, MediaFormat fmt, bool streaming,
                             CancelCheckFn cancel, void* cookie,
                             LoaderCtx** ctx, LoaderInfo* info)
{
    char* path = fixture_path(fixture);
    app_assert(path != NULL);

    LoadStatus st = test_open_path(path, fmt, streaming, cancel, cookie, ctx, info);
    free(path);
    return st;
}

LoadStatus test_open_probe(const char* path, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info, const Loader** loader)
{
    app_assert(path != NULL);
    app_assert(ctx != NULL);
    app_assert(info != NULL);

    memset(info, 0, sizeof(*info));
    *ctx = NULL;
    if (loader) *loader = NULL;

    MediaProbe probe;
    if (!test_mediatype_probe_file(path, &probe)) {
        util_set_error("the probe of %s failed: %s", path, mediatype_error_text(&probe));
        mediatype_probe_fini(&probe);
        return LOAD_ERROR;
    }

    const Loader* l = test_decoder_for(probe.format);
    if (!l) {
        mediatype_probe_fini(&probe);
        return LOAD_ERROR;
    }

    LoadStatus st = open_probed(l, &probe, path, streaming, cancel, cookie, ctx, info);
    if (st == LOAD_OK && loader) *loader = l;
    mediatype_probe_fini(&probe);
    return st;
}

LoadStatus test_open_probe_fixture(const char* fixture, bool streaming,
                                   CancelCheckFn cancel, void* cookie,
                                   LoaderCtx** ctx, LoaderInfo* info, const Loader** loader)
{
    char* path = fixture_path(fixture);
    app_assert(path != NULL);

    LoadStatus st = test_open_probe(path, streaming, cancel, cookie, ctx, info, loader);
    free(path);
    return st;
}
