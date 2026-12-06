# Popup edit menu

[`SCI_USEPOPUP(int popUpMode)`](#SCI_USEPOPUP)

**SCI_USEPOPUP(int popUpMode)** \
Clicking the wrong button on the mouse pops up a short default editing menu. This may be turned off with `SCI_USEPOPUP(SC_POPUP_NEVER)`. If you turn it off, context menu commands (in Windows, `WM_CONTEXTMENU`) will not be handled by Scintilla, so the parent of the Scintilla window will have the opportunity to handle the message.

| Symbol | Value | Meaning |
|---|---|---|
| `SC_POPUP_NEVER` | 0 | Never show default editing menu. |
| `SC_POPUP_ALL` | 1 | Show default editing menu if clicking on scintilla. |
| `SC_POPUP_TEXT` | 2 | Show default editing menu only if clicking on text area. |
