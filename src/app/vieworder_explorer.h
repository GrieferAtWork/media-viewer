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
   then the contents of any Explorer window. Its entries are appended to the
   view-order one by one, in display order. Returns true when such a view was
   found.

   The self-test never calls this: it injects its own source with
   vo_set_test_source.
   -------------------------------------------------------------------------- */

bool vo_explorer_order(const char* initial_path, HWND foreground_window);

/* Select `file` in the Explorer view `view_window` and bring it to the front.
   false when that window is no longer a shell view. */
bool vo_explorer_select(HWND view_window, const char* file);

#endif
