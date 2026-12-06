#include "definc.h"
//

#include "trash.h"

#include "render.h"
#include "split.h"
#include "vieworder.h"
#include "window.h"
#include "stubs.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The unit under the cursor goes to the Recycle Bin as a whole: its media file
   and, when the unit has one, the file of the other pane. The entries of the
   files that were moved stop being navigable in the view order, and the display
   steps to the next live unit - or shows the placeholder message when the order
   has none left.
   -------------------------------------------------------------------------- */

/* The two files of the unit on screen, media first; a side the unit has no file
   for is NULL. Returns how many files the unit has. */
static int unit_files(const MediaSplit* unit, const char* paths[2])
{
    const char* a = split_side_a_path(unit);
    const char* b = split_side_b_path(unit);

    paths[0] = (a && a[0]) ? a : NULL;
    paths[1] = (b && b[0]) ? b : NULL;
    return (paths[0] ? 1 : 0) + (paths[1] ? 1 : 0);
}

bool window_trash_current_unit(Window* win)
{
    app_assert(win != NULL);

    Render* render = window_render(win);
    const char* files[2];
    int count = unit_files(render_split(render), files);
    if (!count) return false;

    const char* question = (count == 2) ? "Move 2 files to the Recycle Bin?"
                                        : "Move 1 file to the Recycle Bin?";
    if (!confirm_yes_no(window_handle(win), "Move to trash", question)) return false;

    ViewOrder* order = window_view_order(win);
    int moved = 0;
    for (int i = 0; i < count; ++i) {
        if (!move_to_trash(files[i])) continue;
        vo_mark_deleted(order, files[i]);
        ++moved;
    }

    if (moved) {
        /* The next live unit takes the cursor's place; with nothing live ahead,
           the previous one. Nothing live at all empties the media area. */
        if (!render_step(render, +1) && !render_step(render, -1))
            render_clear_display(render);
        ui_invalidate(render);
    }

    return moved > 0;
}
