#ifndef APP_VIEWORDER_EXPLORER_H
#define APP_VIEWORDER_EXPLORER_H

#include "definc.h"

#include <stdbool.h>
#include <windows.h>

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

bool vo_explorer_order(const char* initial_path, HWND foreground_window,
                       VoOrderSink sink, void* sink_ctx,
                       VoCancelCheck cancelled, void* cancelled_ctx,
                       VoOriginSink origin, void* origin_ctx);

/* Select `file` in the Explorer view `view_window` and bring it to the front.
   false when that window is no longer a shell view. */
bool vo_explorer_select(HWND view_window, const char* file);

#endif
