#ifndef APP_VIEWORDER_EXPLORER_H
#define APP_VIEWORDER_EXPLORER_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>
#include "config.h"   /* Config: the name filter the walk applies */

/* --------------------------------------------------------------------------
   vieworder_explorer.c - read the order an Explorer window displays, on the
   STA view-order thread. Entries of the view owning initial_path are handed to
   `sink` in display order; the view's window goes to `origin`. The self-test
   walks a list given to vo_start instead. doc/vieworder.md.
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

bool vo_explorer_order(Config* cfg, const char* initial_path, HWND foreground_window,
                       VoOrderSink sink, void* sink_ctx,
                       VoCancelCheck cancelled, void* cancelled_ctx,
                       VoOriginSink origin, void* origin_ctx);

/* Select `file` in the Explorer view `view_window` and bring it to the front.
   false when that window is no longer a shell view. The view is restored from a
   minimized state before the item is selected. */
bool vo_explorer_select(HWND view_window, const char* file);

#ifndef WITHOUT_TESTS
/* Restore a minimized `window`; false when it was not minimized or is no
   longer a window. Seam for the restore select_item performs. */
bool test_vo_explorer_restore(HWND window);
#endif // !WITHOUT_TESTS

#endif
