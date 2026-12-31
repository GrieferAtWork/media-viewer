#ifndef APP_SPLIT_CACHE_H
#define APP_SPLIT_CACHE_H

#include "definc.h"

#include <stdbool.h>
#include "media.h"        /* Media */
#include "split.h"        /* MediaSplit */

/* --------------------------------------------------------------------------
 * split_cache.c - the preload cache of a pipeline: the view-order entries
 * around the cursor, decoded ahead of time. The functions here belong to the
 * split component and are private to it.
 * -------------------------------------------------------------------------- */

/* Bring both caches to the cursor. `retired` - the side A object a navigation
 * left behind, NULL otherwise - takes the slot its own entry sits in. The
 * return value is how many decodes the pass started. The UI thread is the only
 * caller. */
int    split_cache_sync(MediaSplit* split, Media* retired);
Media* split_cache_take(MediaSplit* split, const char* path);
Media* split_cache_backdrop(const MediaSplit* split);
void   split_cache_poll(MediaSplit* split);
void   split_cache_clear(MediaSplit* split);

/* The view-order entry the next navigation in `dir` lands on: the nearest entry
 * `dir` steps from the cursor that is not one of the unit's own sides. NULL when
 * there is none. */
const char* split_cache_neighbour(const MediaSplit* split, int dir);

/* The media object either cache decodes for `path`, left where it sits. NULL when
 * no slot holds it. */
Media* split_cache_find(const MediaSplit* split, const char* path);

/* Put `media` into the free slot whose entry is `path`: false when no cache has
 * such a slot. */
bool split_cache_put(MediaSplit* split, const char* path, Media* media);

/* Hold `media` for the navigation that lands on `path`: it goes to the slot of that
 * entry when one is free, and to the pipeline otherwise. false when `path` is empty. */
bool split_cache_stage(MediaSplit* split, const char* path, Media* media);
#endif /* APP_SPLIT_CACHE_H */
