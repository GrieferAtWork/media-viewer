#ifndef APP_TRASH_H
#define APP_TRASH_H

#include "definc.h"

#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   trash.c - the unit on screen and the Recycle Bin: a media file and its
   description move together, the entries are marked deleted and the display
   steps to the next live unit. Confirmation and the move go through stubs.c.
   doc/rendering.md.
   -------------------------------------------------------------------------- */

/* Move the unit currently on screen to the Recycle Bin, after the user
   confirms. true when at least one file was moved. */
bool window_trash_current_unit(Window* win);

#endif
