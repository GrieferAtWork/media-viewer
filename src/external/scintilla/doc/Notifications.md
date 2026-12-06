# Notifications

Notifications are sent (fired) from the Scintilla control to its container when an event has occurred that may interest the container.

Notifications are sent using the `WM_NOTIFY` message on Windows.

On GTK, the "sci-notify" signal is sent and the signal handler should have the signature `handler(GtkWidget *, gint, SCNotification *notification, gpointer userData)`.

On Cocoa, a delegate implementing the `ScintillaNotificationProtocol` may be set to receive notifications or the `ScintillaView` class may be subclassed and the `notification:` method overridden. Overriding `notification:` allows the subclass to control whether default handling is performed.

The container is passed a `SCNotification` structure containing information about the event.

```
struct Sci_NotifyHeader {   // This matches the Win32 NMHDR structure
    void *hwndFrom;     // environment specific window handle/pointer
    uptr_t idFrom;        // CtrlID of the window issuing the notification
    unsigned int code;  // The SCN_* notification code
};

struct SCNotification {
	struct Sci_NotifyHeader nmhdr;
	Sci_Position position;
	/* SCN_STYLENEEDED, SCN_DOUBLECLICK, SCN_MODIFIED, SCN_MARGINCLICK, */
	/* SCN_MARGINRIGHTCLICK, SCN_NEEDSHOWN, SCN_DWELLSTART, SCN_DWELLEND, */
	/* SCN_UPDATEUI, SCN_CALLTIPCLICK, */
	/* SCN_HOTSPOTCLICK, SCN_HOTSPOTDOUBLECLICK, SCN_HOTSPOTRELEASECLICK, */
	/* SCN_INDICATORCLICK, SCN_INDICATORRELEASE, */
	/* SCN_USERLISTSELECTION, SCN_AUTOCCOMPLETED, SCN_AUTOCSELECTION, */
	/* SCN_AUTOCSELECTIONCHANGE */

	int ch;
	/* SCN_CHARADDED, SCN_KEY, SCN_AUTOCCOMPLETED, SCN_AUTOCSELECTION, */
	/* SCN_USERLISTSELECTION */
	int modifiers;
	/* SCN_KEY, SCN_DOUBLECLICK, SCN_HOTSPOTCLICK, SCN_HOTSPOTDOUBLECLICK, */
	/* SCN_HOTSPOTRELEASECLICK, SCN_INDICATORCLICK, SCN_INDICATORRELEASE, */
	/* SCN_MARGINCLICK, SCN_MARGINRIGHTCLICK */

	int modificationType;	/* SCN_MODIFIED */
	const char *text;
	/* SCN_MODIFIED, SCN_USERLISTSELECTION, SCN_URIDROPPED, */
	/* SCN_AUTOCCOMPLETED, SCN_AUTOCSELECTION, SCN_AUTOCSELECTIONCHANGE */

	Sci_Position length;		/* SCN_MODIFIED */
	Sci_Position linesAdded;	/* SCN_MODIFIED */
	int message;	/* SCN_MACRORECORD */
	uptr_t wParam;	/* SCN_MACRORECORD */
	sptr_t lParam;	/* SCN_MACRORECORD */
	Sci_Position line;		/* SCN_MODIFIED */
	int foldLevelNow;	/* SCN_MODIFIED */
	int foldLevelPrev;	/* SCN_MODIFIED */
	int margin;		/* SCN_MARGINCLICK, SCN_MARGINRIGHTCLICK */
	int listType;	/* SCN_USERLISTSELECTION, SCN_AUTOCSELECTIONCHANGE */
	int x;			/* SCN_DWELLSTART, SCN_DWELLEND */
	int y;		/* SCN_DWELLSTART, SCN_DWELLEND */
	int token;		/* SCN_MODIFIED with SC_MOD_CONTAINER */
	Sci_Position annotationLinesAdded;	/* SCN_MODIFIED with SC_MOD_CHANGEANNOTATION */
	int updated;	/* SCN_UPDATEUI */
	int listCompletionMethod;
	/* SCN_AUTOCSELECTION, SCN_AUTOCCOMPLETED, SCN_USERLISTSELECTION */
	int characterSource;	/* SCN_CHARADDED */
};
```

The notification messages that your container can choose to handle and the messages associated with them are:

[`SCN_STYLENEEDED`](#SCN_STYLENEEDED) \
[`SCN_CHARADDED`](#SCN_CHARADDED) \
[`SCN_SAVEPOINTREACHED`](#SCN_SAVEPOINTREACHED) \
[`SCN_SAVEPOINTLEFT`](#SCN_SAVEPOINTLEFT) \
[`SCN_MODIFYATTEMPTRO`](#SCN_MODIFYATTEMPTRO) \
[`SCN_KEY`](#SCN_KEY) \
[`SCN_DOUBLECLICK`](#SCN_DOUBLECLICK) \
[`SCN_UPDATEUI`](#SCN_UPDATEUI) \
[`SCN_MODIFIED`](#SCN_MODIFIED) \
[`SCN_MACRORECORD`](#SCN_MACRORECORD) \
[`SCN_MARGINCLICK`](#SCN_MARGINCLICK) \
[`SCN_NEEDSHOWN`](#SCN_NEEDSHOWN) \
[`SCN_PAINTED`](#SCN_PAINTED) \
[`SCN_USERLISTSELECTION`](#SCN_USERLISTSELECTION) \
[`SCN_URIDROPPED`](#SCN_URIDROPPED) \
[`SCN_DWELLSTART`](#SCN_DWELLSTART) \
[`SCN_DWELLEND`](#SCN_DWELLEND) \
[`SCN_ZOOM`](#SCN_ZOOM) \
[`SCN_HOTSPOTCLICK`](#SCN_HOTSPOTCLICK) \
[`SCN_HOTSPOTDOUBLECLICK`](#SCN_HOTSPOTDOUBLECLICK) \
[`SCN_HOTSPOTRELEASECLICK`](#SCN_HOTSPOTRELEASECLICK) \
[`SCN_INDICATORCLICK`](#SCN_INDICATORCLICK) \
[`SCN_INDICATORRELEASE`](#SCN_INDICATORRELEASE) \
[`SCN_CALLTIPCLICK`](#SCN_CALLTIPCLICK) \
[`SCN_AUTOCSELECTION`](#SCN_AUTOCSELECTION) \
[`SCN_AUTOCCANCELLED`](#SCN_AUTOCCANCELLED) \
[`SCN_AUTOCCHARDELETED`](#SCN_AUTOCCHARDELETED) \
[`SCN_FOCUSIN`](#SCN_FOCUSIN) \
[`SCN_FOCUSOUT`](#SCN_FOCUSOUT) \
[`SCN_AUTOCCOMPLETED`](#SCN_AUTOCCOMPLETED) \
[`SCN_MARGINRIGHTCLICK`](#SCN_MARGINRIGHTCLICK) \
[`SCN_AUTOCSELECTIONCHANGE`](#SCN_AUTOCSELECTIONCHANGE)

The following `SCI_*` messages are associated with these notifications:

[`SCI_SETMODEVENTMASK(int eventMask)`](#SCI_SETMODEVENTMASK) \
[`SCI_GETMODEVENTMASK → int`](#SCI_GETMODEVENTMASK) \
[`SCI_SETCOMMANDEVENTS(bool commandEvents)`](#SCI_SETCOMMANDEVENTS) \
[`SCI_GETCOMMANDEVENTS → bool`](#SCI_GETCOMMANDEVENTS) \
[`SCI_SETMOUSEDWELLTIME(int periodMilliseconds)`](#SCI_SETMOUSEDWELLTIME) \
[`SCI_GETMOUSEDWELLTIME → int`](#SCI_GETMOUSEDWELLTIME) \
[`SCI_SETIDENTIFIER(int identifier)`](#SCI_SETIDENTIFIER) \
[`SCI_GETIDENTIFIER → int`](#SCI_GETIDENTIFIER)

The following additional notifications are sent using a secondary "command" method and should be avoided in new code as the primary "notification" method provides all the same events with richer information. The `WM_COMMAND` message is used on Windows. This emulates the Windows Edit control. Only the lower 16 bits of the control's ID is passed in these notifications.

On GTK, the "command" signal is sent and the signal handler should have the signature `handler(GtkWidget *, gint wParam, gpointer lParam, gpointer userData)`.

[`SCEN_CHANGE`](#SCEN_CHANGE) \
[`SCEN_SETFOCUS`](#SCEN_SETFOCUS) \
[`SCEN_KILLFOCUS`](#SCEN_KILLFOCUS)

**SCI_SETIDENTIFIER(int identifier)** \
**SCI_GETIDENTIFIER → int** \
These two messages set and get the identifier of the Scintilla instance which is included in notifications as the `idFrom` field. When an application creates multiple Scintilla widgets, this allows the source of each notification to be found. On Windows, this value is initialised in the `CreateWindow` call and stored as the `GWLP_ID` attribute of the window. The value should be small, preferably less than 16 bits, rather than a pointer as some of the functions will only transmit 16 or 32 bits.

**SCN_STYLENEEDED** \
If you used [`SCI_SETILEXER`](Lexer.md#SCI_SETILEXER)(NULL) to make the container act as the lexer, you will receive this notification when Scintilla is about to display or print text that requires styling. You are required to style the text from the line that contains the position returned by [`SCI_GETENDSTYLED`](Styling.md#SCI_GETENDSTYLED) up to the position passed in `SCNotification.position`. Symbolically, you need code of the form:

```
    startPos = SCI_GETENDSTYLED()
    lineNumber = SCI_LINEFROMPOSITION(startPos);
    startPos = SCI_POSITIONFROMLINE(lineNumber);
    MyStyleRoutine(startPos, SCNotification.position);
```

**SCN_CHARADDED** \
This is sent when the user types an ordinary text character (as opposed to a command character) that is entered into the text. The container can use this to decide to display a [call tip](CallTips.md#CallTips) or an [auto completion list](Autocompletion.md#Autocompletion). The character is in `SCNotification::ch`. For single byte character sets, this is the byte value of the character; for UTF-8, it is the Unicode code point; for DBCS, it is (first byte * 256 + second byte) for 2 byte characters and the byte value for 1 byte characters. This notification is sent before the character has been styled so processing that depends on styling should instead be performed in the SCN_UPDATEUI notification.

The `SCNotification::characterSource` field is the source of the character.

| Symbol | Value | Meaning |
|---|---|---|
| `SC_CHARACTERSOURCE_DIRECT_INPUT` | 0 | Direct input characters, including characters generated by calling keyboard commands like [SCI_NEWLINE](#SCI_NEWLINE). |
| `SC_CHARACTERSOURCE_TENTATIVE_INPUT` | 1 | Tentative input characters. They are used by IME (inline mode, see [SCI_SETIMEINTERACTION](OtherSettings.md#SCI_SETIMEINTERACTION)) to composite final string, normally different from final composited string (which is the string that has been truly added into current document), and may be withdrawn when the user cancels typing (e.g. by pressing Esc key). Some system (at least Cocoa) also use tentative input for non-IME features like using dead key to composite diacritical marks (grave accent, etc.). These characters are not added to macro recording. Most applications can simply ignore the notification when this value is set. |
| `SC_CHARACTERSOURCE_IME_RESULT` | 2 | IME (either inline or windowed mode) full composited string. Modern IME is able to composite English word or sentence, when this value is set, current character may not a Chinese, Japanese or Korean character. Currently, this is only set on Windows. |

**SCN_SAVEPOINTREACHED** \
**SCN_SAVEPOINTLEFT** \
Sent to the container when the save point is entered or left, allowing the container to display a "document dirty" indicator and change its menus. \
See also: [`SCI_SETSAVEPOINT`](TextRetrievalAndModification.md#SCI_SETSAVEPOINT), [`SCI_GETMODIFY`](Information.md#SCI_GETMODIFY)

**SCN_MODIFYATTEMPTRO** \
When in read-only mode, this notification is sent to the container if the user tries to change the text. This can be used to check the document out of a version control system. You can set the read-only state of a document with [`SCI_SETREADONLY`](TextRetrievalAndModification.md#SCI_SETREADONLY).

**SCN_KEY** \
Reports all keys pressed but not consumed by Scintilla. Used on GTK because of some problems with keyboard focus and is not sent by the Windows version. `SCNotification::ch` holds the key code and `SCNotification::modifiers` holds the modifiers. This notification is sent if the modifiers include `SCMOD_ALT` or `SCMOD_CTRL` and the key code is less than 256.

**SCN_DOUBLECLICK** \
The mouse button was double clicked in editor. The `position` field is set to the text position of the double click, the `line` field is set to the line of the double click, and the `modifiers` field is set to the key modifiers held down in a similar manner to [SCN_KEY](#SCN_KEY).

**SCN_UPDATEUI** \
Either the text or styling of the document has changed or the selection range or scroll position may have changed. Now would be a good time to update any container UI elements that depend on document or view state. As it is sometimes difficult to determine whether a change has occurred, these events may also fire when there has been no actual change. The `updated` field is set to the bit set of things changed since the previous notification. For `SC_UPDATE_TEXT`, `position` holds the start position of any changes.

| Symbol | Value | Meaning |
|---|---|---|
| `SC_UPDATE_NONE` | 0x00 | Value without any changes. |
| `SC_UPDATE_CONTENT` | 0x01 | Contents, styling or markers may have been changed. |
| `SC_UPDATE_SELECTION` | 0x02 | Selection may have been changed. |
| `SC_UPDATE_V_SCROLL` | 0x04 | May have scrolled vertically. |
| `SC_UPDATE_H_SCROLL` | 0x08 | May have scrolled horizontally. |
| `SC_UPDATE_TEXT` | 0x10 | Contents may have changed. |
| `SC_UPDATE_LINE_COUNT` | 0x20 | Number of lines may have changed. |

**SCN_MODIFIED** \
This notification is sent when the text or styling of the document changes or is about to change. You can set a mask for the notifications that are sent to the container with [`SCI_SETMODEVENTMASK`](#SCI_SETMODEVENTMASK). The notification structure contains information about what changed, how the change occurred and whether this changed the number of lines in the document. No modifications may be performed while in a `SCN_MODIFIED` event. The `SCNotification` fields used are:

| Field | Usage |
|---|---|
| `modificationType` | A set of flags that identify the change(s) made. See the next table. |
| `position` | Start position of a text or styling change. Set to 0 if not used. |
| `length` | Length of the change in bytes when the text or styling changes. Set to 0 if not used. |
| `linesAdded` | Number of added lines. If negative, the number of deleted lines. Set to 0 if not used or no lines added or deleted. |
| `text` | Valid for text changes, not for style changes. If we are collecting undo information this holds a pointer to the text that is handed to the Undo system, otherwise it is zero. For user performed SC_MOD_BEFOREDELETE the text field is 0. |
| `line` | The line number at which a fold level or marker change occurred. This is 0 if unused and may be -1 if more than one line changed. |
| `foldLevelNow` | The new fold level applied to the line or 0 if this field is unused. |
| `foldLevelPrev` | The previous folding level of the line or 0 if this field is unused. |

The `SCNotification.modificationType` field has bits set to tell you what has been done. The `SC_MOD_*` bits correspond to actions. The `SC_PERFORMED_*` bits tell you if the action was done by the user, or the result of Undo or Redo of a previous action.

| Symbol | Value | Meaning | SCNotification fields |
|---|---|---|---|
| `SC_MOD_NONE` | 0x00 | Base value with no fields valid. Will not occur but is useful in tests. |  |
| `SC_MOD_INSERTTEXT` | 0x01 | Text has been inserted into the document. | `position, length, text, linesAdded` |
| `SC_MOD_DELETETEXT` | 0x02 | Text has been removed from the document. | `position, length, text, linesAdded` |
| `SC_MOD_CHANGESTYLE` | 0x04 | A style change has occurred. | `position, length` |
| `SC_MOD_CHANGEFOLD` | 0x08 | A folding change has occurred. | `line, foldLevelNow, foldLevelPrev` |
| `SC_PERFORMED_USER` | 0x10 | Information: the operation was done by the user. | None |
| `SC_PERFORMED_UNDO` | 0x20 | Information: this was the result of an Undo. | None |
| `SC_PERFORMED_REDO` | 0x40 | Information: this was the result of a Redo. | None |
| `SC_MULTISTEPUNDOREDO` | 0x80 | This is part of a multi-step Undo or Redo transaction. | None |
| `SC_LASTSTEPINUNDOREDO` | 0x100 | This is the final step in an Undo or Redo transaction. | None |
| `SC_MOD_CHANGEMARKER` | 0x200 | One or more markers has changed in a line. | `line` |
| `SC_MOD_BEFOREINSERT` | 0x400 | Text is about to be inserted into the document. | `position, if performed by user then text in bytes, length in bytes` |
| `SC_MOD_BEFOREDELETE` | 0x800 | Text is about to be deleted from the document. | `position, length` |
| `SC_MOD_CHANGEINDICATOR` | 0x4000 | An indicator has been added or removed from a range of text. | `position, length` |
| `SC_MOD_CHANGELINESTATE` | 0x8000 | A line state has changed because [SCI_SETLINESTATE](Styling.md#SCI_SETLINESTATE) was called. | `line` |
| `SC_MOD_CHANGETABSTOPS` | 0x200000 | The explicit tab stops on a line have changed because [SCI_CLEARTABSTOPS](TabsAndIndentationGuides.md#SCI_CLEARTABSTOPS) or [SCI_ADDTABSTOP](TabsAndIndentationGuides.md#SCI_ADDTABSTOP) was called. | `line` |
| `SC_MOD_LEXERSTATE` | 0x80000 | The internal state of a lexer has changed over a range. | `position, length` |
| `SC_MOD_CHANGEMARGIN` | 0x10000 | A text margin has changed. | `line` |
| `SC_MOD_CHANGEANNOTATION` | 0x20000 | An annotation has changed. | `line` |
| `SC_MOD_CHANGEEOLANNOTATION` | 0x400000 | An EOL annotation has changed. | `line` |
| `SC_MOD_INSERTCHECK` | 0x100000 | Text is about to be inserted. The handler may change the text being inserted by calling [SCI_CHANGEINSERTION](TextRetrievalAndModification.md#SCI_CHANGEINSERTION). No other modifications may be made in this handler. | `position, length, text` |
| `SC_MULTILINEUNDOREDO` | 0x1000 | This is part of an Undo or Redo with multi-line changes. | None |
| `SC_STARTACTION` | 0x2000 | This is set on a SC_PERFORMED_USER action when it is the first or only step in an undo transaction. This can be used to integrate the Scintilla undo stack with an undo stack in the container application by adding a Scintilla action to the container's stack for the currently opened container transaction or to open a new container transaction if there is no open container transaction. | None |
| `SC_MOD_CONTAINER` | 0x40000 | This is set on for actions that the container stored into the undo stack with [`SCI_ADDUNDOACTION`](UndoAndRedo.md#SCI_ADDUNDOACTION). | token |
| `SC_MODEVENTMASKALL` | 0x7FFFFF | This is a mask for all valid flags. This is the default mask state set by [`SCI_SETMODEVENTMASK`](#SCI_SETMODEVENTMASK). | None |

**SCEN_CHANGE** \
`SCEN_CHANGE` (768) is fired when the text (not the style) of the document changes. This notification is sent using the `WM_COMMAND` message on Windows and the "command" signal on GTK as this is the behaviour of the standard Edit control (`SCEN_CHANGE` has the same value as the Windows Edit control `EN_CHANGE`). No other information is sent. If you need more detailed information use [`SCN_MODIFIED`](#SCN_MODIFIED). You can filter the types of changes you are notified about with [`SCI_SETMODEVENTMASK`](#SCI_SETMODEVENTMASK) and [`SCI_SETCOMMANDEVENTS`](#SCI_SETCOMMANDEVENTS).

**SCI_SETMODEVENTMASK(int eventMask)** \
**SCI_GETMODEVENTMASK → int** \
These messages set and get an event mask that determines which document change events are notified to the container with [`SCN_MODIFIED`](#SCN_MODIFIED) and [`SCEN_CHANGE`](#SCEN_CHANGE). For example, a container may decide to see only notifications about changes to text and not styling changes by calling `SCI_SETMODEVENTMASK(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)`.

The possible notification types are the same as the `modificationType` bit flags used by `SCN_MODIFIED`: `SC_MOD_INSERTTEXT`, `SC_MOD_DELETETEXT`, `SC_MOD_CHANGESTYLE`, `SC_MOD_CHANGEFOLD`, `SC_PERFORMED_USER`, `SC_PERFORMED_UNDO`, `SC_PERFORMED_REDO`, `SC_MULTISTEPUNDOREDO`, `SC_LASTSTEPINUNDOREDO`, `SC_MOD_CHANGEMARKER`, `SC_MOD_BEFOREINSERT`, `SC_MOD_BEFOREDELETE`, `SC_MULTILINEUNDOREDO`, and `SC_MODEVENTMASKALL`.

**SCI_SETCOMMANDEVENTS(bool commandEvents)** \
**SCI_GETCOMMANDEVENTS → bool** \
These messages set and get whether `SCEN_*` command events are sent to the container. For `SCEN_CHANGE` this acts as an additional filter over [`SCI_SETMODEVENTMASK`](#SCI_SETMODEVENTMASK). Most applications should set this off to avoid overhead and only use [`SCN_MODIFIED`](#SCN_MODIFIED).

**SCEN_SETFOCUS** \
**SCEN_KILLFOCUS** \
`SCEN_SETFOCUS` (512) is fired when Scintilla receives focus and `SCEN_KILLFOCUS` (256) when it loses focus. These notifications are sent using the `WM_COMMAND` message on Windows and the "command" signal on GTK as this is the behaviour of the standard Edit control. Unfortunately, these codes do not match the Windows Edit notification codes `EN_SETFOCUS` (256) and `EN_KILLFOCUS` (512). It is now too late to change the Scintilla codes as clients depend on the current values.

**SCN_MACRORECORD** \
The [`SCI_STARTRECORD`](MacroRecording.md#SCI_STARTRECORD) and [`SCI_STOPRECORD`](MacroRecording.md#SCI_STOPRECORD) messages enable and disable macro recording. When enabled, each time a recordable change occurs, the `SCN_MACRORECORD` notification is sent to the container. It is up to the container to record the action. To see the complete list of `SCI_*` messages that are recordable, search the Scintilla source `Editor.cxx` for `Editor::NotifyMacroRecord`. The fields of `SCNotification` set in this notification are:

| Field | Usage |
|---|---|
| `message` | The `SCI_*` message that caused the notification. |
| `wParam` | The value of `wParam` in the `SCI_*` message. |
| `lParam` | The value of `lParam` in the `SCI_*` message. |

**SCN_MARGINCLICK** \
**SCN_MARGINRIGHTCLICK** \
These notifications tell the container that the mouse was clicked or right clicked inside a [margin](Margins.md#Margins) that was marked as sensitive (see [`SCI_SETMARGINSENSITIVEN`](Margins.md#SCI_SETMARGINSENSITIVEN)). This can be used to perform folding or to place breakpoints. The following `SCNotification` fields are used:

| Field | Usage |
|---|---|
| `modifiers` | The appropriate combination of `SCI_SHIFT`, `SCI_CTRL` and `SCI_ALT` to indicate the keys that were held down at the time of the margin click. |
| `position` | The position of the start of the line in the document that corresponds to the margin click. |
| `margin` | The margin number that was clicked. |

**SCN_NEEDSHOWN** \
Scintilla has determined that a range of lines that is currently invisible should be made visible. An example of where this may be needed is if the end of line of a contracted fold point is deleted. This message is sent to the container in case it wants to make the line visible in some unusual way such as making the whole document visible. Most containers will just ensure each line in the range is visible by calling [`SCI_ENSUREVISIBLE`](Folding.md#SCI_ENSUREVISIBLE). The `position` and `length` fields of `SCNotification` indicate the range of the document that should be made visible. The container code will be similar to the following code skeleton:

```
firstLine = SCI_LINEFROMPOSITION(scn.position)
lastLine = SCI_LINEFROMPOSITION(scn.position+scn.length-1)
for line = lineStart to lineEnd do SCI_ENSUREVISIBLE(line) next
```

**SCN_PAINTED** \
Painting has just been done. Useful when you want to update some other widgets based on a change in Scintilla, but want to have the paint occur first to appear more responsive. There is no other information in `SCNotification`.

**SCN_USERLISTSELECTION** \
The user has selected an item in a [user list](UserLists.md#UserLists). The `SCNotification` fields used are:

| Field | Usage |
|---|---|
| `listType` | This is set to the `listType` parameter from the [`SCI_USERLISTSHOW`](UserLists.md#SCI_USERLISTSHOW) message that initiated the list. |
| `text` | The text of the selection. |
| `position` | The position the list was displayed at. |
| `ch` | If a fillup character was the method of selection, the used character, otherwise 0. |
| `listCompletionMethod` | A value indicating the way in which the completion occurred. See the table below. |

See the
[`SCN_AUTOCCOMPLETED`](#SCN_AUTOCCOMPLETED)

notification for the possible values for
`listCompletionMethod.`

**SCN_URIDROPPED** \
Only on the GTK version. Indicates that the user has dragged a URI such as a file name or Web address onto Scintilla. The container could interpret this as a request to open the file. The `text` field of `SCNotification` points at the URI text.

**SCN_DWELLSTART** \
**SCN_DWELLEND** \
`SCN_DWELLSTART` is generated when the user keeps the mouse in one position for the dwell period (see [`SCI_SETMOUSEDWELLTIME`](#SCI_SETMOUSEDWELLTIME)). `SCN_DWELLEND` is generated after a `SCN_DWELLSTART` and the mouse is moved or other activity such as key press indicates the dwell is over. Both notifications set the same fields in `SCNotification`:

| Field | Usage |
|---|---|
| `position` | This is the nearest position in the document to the position where the mouse pointer was lingering. |
| `x, y` | Where the pointer lingered. The `position` field is set to [`SCI_POSITIONFROMPOINTCLOSE`](Information.md#SCI_POSITIONFROMPOINTCLOSE)(x, y). |

**SCI_SETMOUSEDWELLTIME(int periodMilliseconds)** \
**SCI_GETMOUSEDWELLTIME → int** \
These two messages set and get the time the mouse must sit still, in milliseconds, to generate a [`SCN_DWELLSTART`](#SCN_DWELLSTART) notification. If set to `SC_TIME_FOREVER`, the default, no dwell events are generated.

**SCN_ZOOM** \
This notification is generated when the user zooms the display using the keyboard or the [`SCI_SETZOOM`](Zooming.md#SCI_SETZOOM) method is called. This notification can be used to recalculate positions, such as the width of the line number margin to maintain sizes in terms of characters rather than pixels. `SCNotification` has no additional information.

**SCN_HOTSPOTCLICK** \
**SCN_HOTSPOTDOUBLECLICK** \
**SCN_HOTSPOTRELEASECLICK** \
These notifications are generated when the user clicks or double clicks on text that is in a style with the hotspot attribute set. This notification can be used to link to variable definitions or web pages. In the notification handler, you should avoid calling any function that modifies the current selection or caret position. The `position` field is set the text position of the click or double click and the `modifiers` field set to the key modifiers held down in a similar manner to [SCN_KEY](#SCN_KEY). Only the state of the Ctrl key is reported for `SCN_HOTSPOTRELEASECLICK`.

**SCN_INDICATORCLICK** \
**SCN_INDICATORRELEASE** \
These notifications are generated when the user clicks or releases the mouse on text that has an indicator. The `position` field is set the text position of the click or double click and the `modifiers` field set to the key modifiers held down in a similar manner to [SCN_KEY](#SCN_KEY).

**SCN_CALLTIPCLICK** \
This notification is generated when the user clicks on a calltip. This notification can be used to display the next function prototype when a function name is overloaded with different arguments. The `position` field is set to 1 if the click is in an up arrow, 2 if in a down arrow, and 0 if elsewhere.

**SCN_AUTOCSELECTION** \
The user has selected an item in an [autocompletion list](Autocompletion.md#Autocompletion). The notification is sent before the selection is inserted. Automatic insertion can be cancelled by sending a [`SCI_AUTOCCANCEL`](Autocompletion.md#SCI_AUTOCCANCEL) message before returning from the notification. The `SCNotification` fields used are:

| Field | Usage |
|---|---|
| `position` | The start position of the word being completed. |
| `text` | The text of the selection. |
| `ch` | If a fillup character was the method of selection, the used character, otherwise 0. |
| `listCompletionMethod` | A value indicating the way in which the completion occurred. See the table below. |

| Symbol | Value | Meaning |
|---|---|---|
| `SC_AC_FILLUP` | 1 | A fillup character triggered the completion. The character used is in ch. |
| `SC_AC_DOUBLECLICK` | 2 | A double-click triggered the completion. ch is 0. |
| `SC_AC_TAB` | 3 | The tab key or SCI_TAB triggered the completion. ch is 0. |
| `SC_AC_NEWLINE` | 4 | A new line or SCI_NEWLINE triggered the completion. ch is 0. |
| `SC_AC_COMMAND` | 5 | The [`SCI_AUTOCSELECT`](Autocompletion.md#SCI_AUTOCSELECT) message triggered the completion. ch is 0. |
| `SC_AC_SINGLE_CHOICE` | 6 | There was only a single choice in the list and 'choose single' mode was active as set by [`SCI_AUTOCSETCHOOSESINGLE`](Autocompletion.md#SCI_AUTOCSETCHOOSESINGLE). ch is 0. |

**SCN_AUTOCCANCELLED** \
The user has cancelled an [autocompletion list](Autocompletion.md#Autocompletion). There is no other information in SCNotification.

**SCN_AUTOCCHARDELETED** \
The user deleted a character while autocompletion list was active. There is no other information in SCNotification.

**SCN_AUTOCCOMPLETED \
**This notification is generated after an autocompletion has inserted its text. The fields are identical to the  [`SCN_AUTOCSELECTION`](#SCN_AUTOCSELECTION) notification.

**SCN_AUTOCSELECTIONCHANGE \
**This notification is sent when items are highlighted in an autocompletion or user list. The `SCNotification` fields used are:

| Field | Usage |
|---|---|
| `listType` | This is set to the `listType` parameter from the [`SCI_USERLISTSHOW`](UserLists.md#SCI_USERLISTSHOW) message or 0 for an autocompletion. |
| `text` | The text of the selection. |
| `position` | The position the list was displayed at. |

**SCN_FOCUSIN** \
**SCN_FOCUSOUT** \
`SCN_FOCUSIN` (2028) is fired when Scintilla receives focus and `SCN_FOCUSOUT` (2029) when it loses focus.
