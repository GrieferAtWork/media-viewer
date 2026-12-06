#ifndef APP_REFERENCE_H
#define APP_REFERENCE_H

#include "definc.h"
//

#include <stdbool.h>

#include "media.h"    /* Media   */
#include "render.h"   /* Render  */

/* --------------------------------------------------------------------------
   reference.c - the text a "copy reference" puts on the clipboard.

   An item's reference is its absolute path in double quotes, followed by the
   position inside it.

   | item               | reference                              |
   |--------------------|----------------------------------------|
   | still image        | "<path>"                               |
   | animation, video   | "<path>":<S>s   or   "<path>":<M>m<S>s |
   | text, selection    | "<path>":<l1>:<c1>-<l2>:<c2>           |
   | text, caret shown  | "<path>":<lno>                         |
   | text, no caret     | "<path>"                               |

   Lines and columns are 1-based and ordered: the first pair is the earlier end
   of the selection. The frame time is the offset of the frame on screen from
   the first frame of the current pass. A caret counts as shown when the text
   pane is visible, holds a document and has focus.

   A split-screen unit reports both of its files: "<media>, <text>".
   -------------------------------------------------------------------------- */

/* The reference of one media item. NULL when the item holds no path. */
char* item_reference(Media* item);

/* The reference of the unit on screen: "<media>, <text>" when a split pair is
   shown side by side, otherwise the reference of the item in the media pane.
   NULL when there is nothing on screen. Heap-allocated; the caller frees it. */
char* screen_reference(Render* render);

#endif /* APP_REFERENCE_H */
