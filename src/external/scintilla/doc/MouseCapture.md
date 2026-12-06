# Mouse capture

[SCI_SETMOUSEDOWNCAPTURES(bool captures)](#SCI_SETMOUSEDOWNCAPTURES)

[SCI_GETMOUSEDOWNCAPTURES → bool](#SCI_GETMOUSEDOWNCAPTURES)

[SCI_SETMOUSEWHEELCAPTURES(bool captures)](#SCI_SETMOUSEWHEELCAPTURES)

[SCI_GETMOUSEWHEELCAPTURES → bool](#SCI_GETMOUSEWHEELCAPTURES)

**SCI_SETMOUSEDOWNCAPTURES(bool captures)** \
**SCI_GETMOUSEDOWNCAPTURES → bool** \
When the mouse is pressed inside Scintilla, it is captured so future mouse movement events are sent to Scintilla. This behaviour may be turned off with `SCI_SETMOUSEDOWNCAPTURES(0)`.

**SCI_SETMOUSEWHEELCAPTURES(bool captures)** \
**SCI_GETMOUSEWHEELCAPTURES → bool** \
On Windows, Scintilla captures all `WM_MOUSEWHEEL` messages if it has the focus, even if the mouse pointer is nowhere near the Scintilla editor window. This behaviour can be changed with `SCI_SETMOUSEWHEELCAPTURES(0)` so that Scintilla passes the `WM_MOUSEWHEEL` messages to its parent window. Scintilla will still react to the mouse wheel if the mouse pointer is over the editor window.
