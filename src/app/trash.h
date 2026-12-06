#ifndef APP_TRASH_H
#define APP_TRASH_H

#include "definc.h"
//

#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
   trash.c - the unit on screen and the Recycle Bin.

   A unit is the entry the cursor is on plus the file paired with it, so a media
   file and its description are moved together. The user is asked first; the
   entries of the files that were moved are marked deleted in the view order and
   the display shows the next live unit. With no live unit left the media area
   shows the placeholder message.

   Moving to the Bin and the confirmation popup are external side effects and
   go through stubs.c, so the self-test records them instead of performing them.
   -------------------------------------------------------------------------- */

/* Move the unit currently on screen to the Recycle Bin, after the user
   confirms. true when at least one file was moved. */
bool window_trash_current_unit(Window* win);

#endif
