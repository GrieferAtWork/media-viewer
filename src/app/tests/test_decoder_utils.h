#ifndef APP_TESTS_TEST_DECODER_UTILS_H
#define APP_TESTS_TEST_DECODER_UTILS_H

#include <stdbool.h>

#include "../loader.h"    /* LoadStatus, LoaderCtx, LoaderInfo, CancelCheckFn, Loader */
#include "../mediatype.h" /* MediaFormat */

/* --------------------------------------------------------------------------
 * test_decoder_utils.c - opening a file through a handler: the probe, the byte
 * source and the open, in one place. Nothing here asserts: a failure leaves the
 * reason in util_last_error(), which the caller's expect() reports.
 * -------------------------------------------------------------------------- */

/* The handler registered for `fmt`. NULL when there is none or it has no
 * decoder; util_last_error() then says which. */
const Loader* test_decoder_for(MediaFormat fmt);

/* Probe `path` - a fixture, a reference file, a private copy - and open it
 * through the handler `fmt` routes to. `*ctx` and `*info` are cleared before the
 * call; the byte source is released after open, whether the handler adopted it
 * or not. Every failure returns LOAD_ERROR with the reason in util_last_error();
 * LOAD_CANCELLED comes from the predicate and sets no error. */
LoadStatus test_open_path(const char* path, MediaFormat fmt, bool streaming,
                          CancelCheckFn cancel, void* cookie,
                          LoaderCtx** ctx, LoaderInfo* info);

/* The same for a file in build\selftest\media. */
LoadStatus test_open_fixture(const char* fixture, MediaFormat fmt, bool streaming,
                             CancelCheckFn cancel, void* cookie,
                             LoaderCtx** ctx, LoaderInfo* info);

/* The same, but the handler is the one the probe's own format routes to. `loader`
 * (may be NULL) receives it. */
LoadStatus test_open_probe(const char* path, bool streaming,
                           CancelCheckFn cancel, void* cookie,
                           LoaderCtx** ctx, LoaderInfo* info, const Loader** loader);

/* The same for a file in build\selftest\media. */
LoadStatus test_open_probe_fixture(const char* fixture, bool streaming,
                                   CancelCheckFn cancel, void* cookie,
                                   LoaderCtx** ctx, LoaderInfo* info, const Loader** loader);

#endif
