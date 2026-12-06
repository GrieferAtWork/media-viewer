# User lists

User lists use the same internal mechanisms as autocompletion lists, and all the calls listed for autocompletion work on them; you cannot display a user list at the same time as an autocompletion list is active. They differ in the following respects:

[`SCI_USERLISTSHOW(int listType, const char *itemList)`](#SCI_USERLISTSHOW)

o The [`SCI_AUTOCSETCHOOSESINGLE`](Autocompletion.md#SCI_AUTOCSETCHOOSESINGLE) message has no effect. \
o When the user makes a selection you are sent a [`SCN_USERLISTSELECTION`](Notifications.md#SCN_USERLISTSELECTION) [notification message](Notifications.md#Notifications) rather than [`SCN_AUTOCSELECTION`](Notifications.md#SCN_AUTOCSELECTION).

BEWARE: if you have set fillup characters or stop characters, these will still be active with the user list, and may result in items being selected or the user list cancelled due to the user typing into the editor.

**SCI_USERLISTSHOW(int listType, const char *itemList)** \
The `listType` parameter is returned to the container as the `wParam` field of the [`SCNotification`](#SCNotification) structure. It must be greater than 0 as this is how Scintilla tells the difference between an autocompletion list and a user list. If you have different types of list, for example a list of buffers and a list of macros, you can use `listType` to tell which one has returned a selection.
