#ifndef APP_SPLIT_CACHE_H
#define APP_SPLIT_CACHE_H

#include "definc.h"

#include <stdbool.h>
#include "media.h"        /* Media */
#include "split.h"        /* MediaSplit */

/* --------------------------------------------------------------------------
   split_cache.c - the preload cache of a pipeline: the view-order entries
   around the cursor, decoded ahead of time. The functions here belong to the
   split component and are private to it.
   -------------------------------------------------------------------------- */

/* Bring both caches to the cursor. `retired` - the side A object a navigation
   left behind, NULL otherwise - takes the slot its own entry sits in. The
   return value is how many decodes the pass started. The UI thread is the only
   caller. */
int    split_cache_sync(MediaSplit* split, Media* retired);
Media* split_cache_take(MediaSplit* split, const char* path);
Media* split_cache_backdrop(const MediaSplit* split);
void   split_cache_poll(MediaSplit* split);
void   split_cache_clear(MediaSplit* split);
#endif /* APP_SPLIT_CACHE_H */
