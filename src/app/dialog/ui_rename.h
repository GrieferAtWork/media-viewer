#ifndef APP_DIALOG_UI_RENAME_H
#define APP_DIALOG_UI_RENAME_H

#include "../definc.h"

#include <windows.h>
#include <stdbool.h>

#ifndef APP_WINDOW_FWD
#define APP_WINDOW_FWD
typedef struct Window Window;   /* opaque: the object window.c defines */
#endif /* APP_WINDOW_FWD */

/* --------------------------------------------------------------------------
 * ui_rename.c - the rename popup: the name of the unit under the cursor in one
 * edit box, Confirm and Cancel. A paired unit is renamed as a whole: both files
 * take the typed stem and keep their own extensions, so the Confirm button is
 * disabled while the typed extension differs from the media file's. Geometry and
 * colours: doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* Each window has its own rename popup; the `RenameDialog` object is that popup's
 * window user data and lives as long as the popup window does. */
typedef struct RenameDialog RenameDialog;

/* The popup of the unit under the cursor of `owner`: created the first time it is
 * asked for, kept while it is open. NULL when the window shows no unit or the
 * popup could not be created; the reason is then in util_last_error(). */
RenameDialog* rename_dialog_open(Window* owner);

/* The popup of `owner`, NULL while it has none open. */
RenameDialog* rename_dialog_of(Window* owner);

/* true when this popup is open and its Confirm button can be clicked. */
bool rename_dialog_can_confirm(const RenameDialog* dialog);

/* Confirm: rename the unit's files, update the view order and show the unit again.
 * false when the name was refused (the popup stays open and carries the reason).
 * Cancel and closing the popup throw the typed name away. */
bool rename_dialog_confirm(RenameDialog* dialog);
void rename_dialog_close(RenameDialog* dialog);

/* true when this popup has a description file beside its media file. */
bool rename_dialog_paired(const RenameDialog* dialog);

#ifndef WITHOUT_TESTS
/* The name edit and the two buttons. */
HWND  test_rename_field(const RenameDialog* dialog);
HWND  test_rename_button(const RenameDialog* dialog, const char* which);  /* "confirm", "cancel" */

/* The typed name, as a heap copy the caller frees. */
char* test_rename_field_text(const RenameDialog* dialog);

/* The selected range in the edit: `start` and the position just past it. */
void  test_rename_selection(const RenameDialog* dialog, int* start, int* end);

/* Type a name the way the edit control would: the Confirm button follows it. */
void  test_rename_type(RenameDialog* dialog, const char* name);

/* Whether Confirm is clickable right now. */
bool  test_rename_confirm_enabled(const RenameDialog* dialog);

/* The reason the last Confirm was refused, "" when there is none. Heap copy. */
char* test_rename_error_text(const RenameDialog* dialog);

/* The rectangle of the heading, the name edit, one button, or the error line, in
 * device pixels ("heading", "field", "confirm", "cancel", "error"). */
bool  test_rename_rect(const RenameDialog* dialog, const char* which,
                       int* x, int* y, int* w, int* h);
#endif // !WITHOUT_TESTS
#endif
