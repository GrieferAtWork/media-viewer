#ifndef APP_VIEWORDER_EXPLORER_H
#define APP_VIEWORDER_EXPLORER_H

#include "definc.h"
//

#include <stdbool.h>
#include <windows.h>

/* --------------------------------------------------------------------------
   vieworder_explorer.c - read the order an Explorer window displays.

   Runs on the view-order thread, which is an STA thread. The view that owns
   `initial_path` is found with the ladder from the explorer-items POC: the
   selection of `foreground_window`, then the selection of any Explorer window,
   then the contents of any Explorer window. Its entries are handed to `sink`
   one by one, in display order, and the window of that view is handed to
   `origin`. Returns true when such a view was found.

   The self-test never calls this: it walks a list given to vo_start.
   -------------------------------------------------------------------------- */

/* Called for every entry of the view that passes the name filter, in view
   order, with the context `vo_explorer_order` was given. */
typedef void (*VoOrderSink)(const char* path, void* ctx);

/* Asked before every Explorer window and every item of a view: true stops the
   walk. It receives the context `vo_explorer_order` was given. */
typedef bool (*VoCancelCheck)(void* ctx);

/* Called once with the window of the Explorer view holding the launched file,
   with the context `vo_explorer_order` was given. */
typedef void (*VoOriginSink)(HWND view_window, void* ctx);

bool vo_explorer_order(const char* initial_path, HWND foreground_window,
                       VoOrderSink sink, void* sink_ctx,
                       VoCancelCheck cancelled, void* cancelled_ctx,
                       VoOriginSink origin, void* origin_ctx);

/* Select `file` in the Explorer view `view_window` and bring it to the front.
   false when that window is no longer a shell view. */
bool vo_explorer_select(HWND view_window, const char* file);

#endif
