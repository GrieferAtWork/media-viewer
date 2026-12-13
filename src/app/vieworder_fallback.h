#ifndef APP_VIEWORDER_FALLBACK_H
#define APP_VIEWORDER_FALLBACK_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "config.h"               /* Config: the fallback mode and the name filter */
#include "vieworder_explorer.h"   /* VoOrderSink, VoCancelCheck */

/* --------------------------------------------------------------------------
   vieworder_fallback.c - the view order built by walking the folder that holds
   the launched file, used when no Explorer view order is available. Entries are
   handed to the sink one at a time. doc/vieworder.md.
   -------------------------------------------------------------------------- */

/* Add every folder entry that passes the name filter to `sink`, sorted by the
    view-order-fallback mode. `initial_path` decides the folder, and its own
    basename joins the order whatever it matches. false when the mode is "none",
    the folder cannot be read or it holds no admitted entry. */
bool vo_fallback_order(Config* cfg, const char* initial_path,
                      VoOrderSink sink, void* sink_ctx,
                      VoCancelCheck cancelled, void* cancelled_ctx);

#endif
