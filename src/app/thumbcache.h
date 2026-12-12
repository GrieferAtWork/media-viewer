#ifndef APP_THUMBCACHE_H
#define APP_THUMBCACHE_H

#include "definc.h"

#include <stdbool.h>

#include "image.h"
#include "config.h"   /* Config: the switch that turns the cache on */

/* --------------------------------------------------------------------------
   thumbcache.c - the shell thumbnail cache (IThumbnailCache): the picture the
   shell already stored for a file. Nothing is extracted - the cache is only
   asked whether it holds one, and the largest cached entry is taken.
   -------------------------------------------------------------------------- */

/* Ask the cache for a stored thumbnail of a UTF-8 path. `sta` is the calling
   thread's COM-context flag: it is raised the first time a context is created
   on that thread. Returns true when `out` holds pixels; false on any failure,
   including a file the cache knows nothing about. */
bool thumbcache_lookup(Application* app, const char* path, bool* sta, Image* out);

/* End the COM context this thread created through thumbcache_lookup(). A
   thread calls it once, right before it ends. */
void thumbcache_thread_release(bool* sta);
#endif
