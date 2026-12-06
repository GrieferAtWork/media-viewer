# GTK

On GTK, the following functions create a Scintilla widget, communicate with it and allow resources to be released after all Scintilla widgets have been destroyed.

[`GtkWidget *scintilla_new()`](#scintilla_new) \
[`void scintilla_set_id(ScintillaObject *sci, uptr_t id)`](#scintilla_set_id) \
[`sptr_t scintilla_send_message(ScintillaObject *sci,unsigned int iMessage, uptr_t wParam, sptr_t lParam)`](#scintilla_send_message) \
[`void scintilla_release_resources()`](#scintilla_release_resources)

**GtkWidget *scintilla_new()** \
Create a new Scintilla widget. The returned pointer can be added to a container and displayed in the same way as other widgets.

**void scintilla_set_id(ScintillaObject *sci, uptr_t id)** \
Set the control ID which will be used in the idFrom field of the Sci_NotifyHeader structure of all notifications for this instance. This is equivalent to [SCI_SETIDENTIFIER](Notifications.md#SCI_SETIDENTIFIER).

**sptr_t scintilla_send_message(ScintillaObject *sci,unsigned int iMessage, uptr_t wParam, sptr_t lParam)** \
The main entry point allows sending any of the messages described in this document.

**void scintilla_release_resources()** \
Call this to free any remaining resources after all the Scintilla widgets have been destroyed.
