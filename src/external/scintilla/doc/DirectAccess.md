# Direct access

[`SCI_GETDIRECTFUNCTION → pointer`](#SCI_GETDIRECTFUNCTION) \
[`SCI_GETDIRECTSTATUSFUNCTION → pointer`](#SCI_GETDIRECTSTATUSFUNCTION) \
[`SCI_GETDIRECTPOINTER → pointer`](#SCI_GETDIRECTPOINTER) \
[`SCI_GETCHARACTERPOINTER → pointer`](#SCI_GETCHARACTERPOINTER) \
[`SCI_GETRANGEPOINTER(position start, position lengthRange) → pointer`](#SCI_GETRANGEPOINTER) \
[`SCI_GETGAPPOSITION → position`](#SCI_GETGAPPOSITION)

On Windows, the message-passing scheme used to communicate between the container and Scintilla is mediated by the operating system `SendMessage` function and can lead to bad performance when calling intensively. To avoid this overhead, Scintilla provides messages that allow you to call the Scintilla message function directly. The code to do this in C/C++ is of the form:

```
#include "Scintilla.h"
SciFnDirect pSciMsg = (SciFnDirect)SendMessage(hSciWnd, SCI_GETDIRECTFUNCTION, 0, 0);
sptr_t pSciWndData = (sptr_t)SendMessage(hSciWnd, SCI_GETDIRECTPOINTER, 0, 0);

// now a wrapper to call Scintilla directly
sptr_t CallScintilla(unsigned int iMessage, uptr_t wParam, sptr_t lParam){
    return pSciMsg(pSciWndData, iMessage, wParam, lParam);
}
```

`SciFnDirect`, `SciFnDirectStatus`, `sptr_t` and `uptr_t` are declared in `Scintilla.h`. `hSciWnd` is the window handle returned when you created the Scintilla window.

While faster, this direct calling will cause problems if performed from a different thread to the native thread of the Scintilla window in which case `SendMessage(hSciWnd, SCI_*, wParam, lParam)` should be used to synchronize with the window's thread.

This feature also works on other platforms but has less impact on speed.

On Windows, Scintilla exports a function called `Scintilla_DirectFunction` that can be used the same as the function returned by `SCI_GETDIRECTFUNCTION`. This saves you the call to `SCI_GETDIRECTFUNCTION` and the need to call Scintilla indirectly via the function pointer.

**SCI_GETDIRECTFUNCTION → pointer** \
This message returns the address of the function to call to handle Scintilla messages without the overhead of passing through the Windows messaging system. You need only call this once, regardless of the number of Scintilla windows you create.

**SCI_GETDIRECTSTATUSFUNCTION → pointer** \
This is similar to `SCI_GETDIRECTFUNCTION` but the returned function is of type `SciFnDirectStatus` which also returns the status to the caller through a pointer to an int. This saves performing an extra call to retrieve the status in many situations so can be faster.

**SCI_GETDIRECTPOINTER → pointer** \
This returns a pointer to data that identifies which Scintilla window is in use. You must call this once for each Scintilla window you create. When you call the direct function, you must pass in the direct pointer associated with the target window.

**SCI_GETCHARACTERPOINTER → pointer** \
**SCI_GETRANGEPOINTER(position start, position lengthRange) → pointer** \
**SCI_GETGAPPOSITION → position** \
Grant temporary direct read-only access to the memory used by Scintilla to store the document.

`SCI_GETCHARACTERPOINTER` moves the gap within Scintilla so that the text of the document is stored consecutively and ensure there is a NUL character after the text, then returns a pointer to the first character. Applications may then pass this to a function that accepts a character pointer such as a regular expression search or a parser. The pointer should *not* be written to as that may desynchronize the internal state of Scintilla.

Since any action in Scintilla may change its internal state this pointer becomes invalid after any call or by allowing user interface activity. The application should reacquire the pointer after making any call to Scintilla or performing any user-interface calls such as modifying a progress indicator.

This call takes similar time to inserting a character at the end of the document and this may include moving the document contents. Specifically, all the characters after the document gap are moved to before the gap. This compacted state should persist over calls and user interface actions that do not change the document contents so reacquiring the pointer afterwards is very quick. If this call is used to implement a global replace operation, then each replacement will move the gap so if `SCI_GETCHARACTERPOINTER` is called after each replacement then the operation will become O(n^2) rather than O(n). Instead, all matches should be found and remembered, then all the replacements performed.

`SCI_GETRANGEPOINTER` provides direct access to just the range requested. The gap is not moved unless it is within the requested range so this call can be faster than `SCI_GETCHARACTERPOINTER`. This can be used by application code that is able to act on blocks of text or ranges of lines.

`SCI_GETGAPPOSITION` returns the current gap position. This is a hint that applications can use to avoid calling `SCI_GETRANGEPOINTER` with a range that contains the gap and consequent costs of moving the gap.
