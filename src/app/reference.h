#ifndef APP_REFERENCE_H
#define APP_REFERENCE_H

#include "definc.h"

#include <stdbool.h>

#include "media.h"    /* Media   */
#include "render.h"   /* Render  */

/* --------------------------------------------------------------------------
   reference.c - the text a "copy reference" puts on the clipboard: the quoted
   absolute path, then the position inside it (frame time for animation/video,
   line/column range for text). A split-screen unit reports both files.
   Shapes: doc/rendering.md.
   -------------------------------------------------------------------------- */

/* The reference of one media item. NULL when the item holds no path. */
char* item_reference(Media* item);

/* The reference of the unit on screen: "<media>, <text>" when a split pair is
   shown side by side, otherwise the reference of the item in the media pane.
   NULL when there is nothing on screen. Heap-allocated; the caller frees it. */
char* screen_reference(Render* render);

#endif /* APP_REFERENCE_H */
