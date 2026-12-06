# Call tips

Call tips are small windows displaying the arguments to a function and are displayed after the user has typed the name of the function. They normally display characters using the font facename, size and character set defined by [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition). You can choose to use [`STYLE_CALLTIP`](StyleDefinition.md#StyleDefinition) to define the facename, size, foreground and background colours and character set with [`SCI_CALLTIPUSESTYLE`](#SCI_CALLTIPUSESTYLE). This also enables support for Tab characters. There is some interaction between call tips and autocompletion lists in that showing a call tip cancels any active autocompletion list, and vice versa.

Call tips can highlight part of the text within them. You could use this to highlight the current argument to a function by counting the number of commas (or whatever separator your language uses). See `SciTEBase::CharAdded()` in `SciTEBase.cxx` for an example of call tip use.

The mouse may be clicked on call tips and this causes a [`SCN_CALLTIPCLICK`](Notifications.md#SCN_CALLTIPCLICK) notification to be sent to the container. Small up and down arrows may be displayed within a call tip by, respectively, including the characters '\001', or '\002'. This is useful for showing that there are overloaded variants of one function name and that the user can click on the arrows to cycle through the overloads.

Alternatively, call tips can be displayed when you leave the mouse pointer for a while over a word in response to the [`SCN_DWELLSTART`](Notifications.md#SCN_DWELLSTART) [notification](Notifications.md#Notifications) and cancelled in response to [`SCN_DWELLEND`](Notifications.md#SCN_DWELLEND). This method could be used in a debugger to give the value of a variable, or during editing to give information about the word under the pointer.

[`SCI_CALLTIPSHOW(position pos, const char *definition)`](#SCI_CALLTIPSHOW) \
[`SCI_CALLTIPCANCEL`](#SCI_CALLTIPCANCEL) \
[`SCI_CALLTIPACTIVE → bool`](#SCI_CALLTIPACTIVE) \
[`SCI_CALLTIPPOSSTART → position`](#SCI_CALLTIPPOSSTART) \
[`SCI_CALLTIPSETPOSSTART(position posStart)`](#SCI_CALLTIPSETPOSSTART) \
[`SCI_CALLTIPSETHLT(position highlightStart, position highlightEnd)`](#SCI_CALLTIPSETHLT) \
[`SCI_CALLTIPSETBACK(colour back)`](#SCI_CALLTIPSETBACK) \
[`SCI_CALLTIPSETFORE(colour fore)`](#SCI_CALLTIPSETFORE) \
[`SCI_CALLTIPSETFOREHLT(colour fore)`](#SCI_CALLTIPSETFOREHLT) \
[`SCI_CALLTIPUSESTYLE(pixels tabSize)`](#SCI_CALLTIPUSESTYLE) \
[`SCI_CALLTIPSETPOSITION(bool above)`](#SCI_CALLTIPSETPOSITION)

**SCI_CALLTIPSHOW(position pos, const char *definition)** \
This message starts the process by displaying the call tip window. If a call tip is already active, this has no effect. \
`pos` is the position in the document at which to align the call tip. The call tip text is aligned to start 1 line below this character unless you have included up and/or down arrows in the call tip text in which case the tip is aligned to the right-hand edge of the rightmost arrow. The assumption is that you will start the text with something like "\001 1 of 3 \002". \
`definition` is the call tip text. This can contain multiple lines separated by '\n' (Line Feed, ASCII code 10) characters. Do not include '\r' (Carriage Return, ASCII code 13), as this will most likely print as an empty box. '\t' (Tab, ASCII code 9) is supported if you set a tabsize with [`SCI_CALLTIPUSESTYLE`](#SCI_CALLTIPUSESTYLE). \
The position of the caret is remembered here so that the call tip can be cancelled automatically if subsequent deletion moves the caret before this position.

**SCI_CALLTIPCANCEL** \
This message cancels any displayed call tip. Scintilla will also cancel call tips for you if you use any keyboard commands that are not compatible with editing the argument list of a function. Call tips are cancelled if you delete back past the position where the caret was when the tip was triggered.

**SCI_CALLTIPACTIVE → bool** \
This returns 1 if a call tip is active and 0 if it is not active.

**SCI_CALLTIPPOSSTART → position** \
**SCI_CALLTIPSETPOSSTART(position posStart)** \
This message returns or sets the value of the current position when `SCI_CALLTIPSHOW` started to display the tip.

**SCI_CALLTIPSETHLT(position highlightStart, position highlightEnd)** \
This sets the region of the call tips text to display in a highlighted style. `highlightStart` is the zero-based index into the string of the first character to highlight and `highlightEnd` is the index of the first character after the highlight. `highlightEnd` must be greater than `highlightStart`; `highlightEnd-highlightStart` is the number of characters to highlight. Highlights can extend over line ends if this is required.

Unhighlighted text is drawn in a mid grey. Selected text is drawn in a dark blue. The background is white. These can be changed with `SCI_CALLTIPSETBACK`, `SCI_CALLTIPSETFORE`, and `SCI_CALLTIPSETFOREHLT`.

**SCI_CALLTIPSETBACK([colour](Introduction.md#colour) back)** \
The background colour of call tips can be set with this message; the default colour is white. It is not a good idea to set a dark colour as the background as the default colour for normal calltip text is mid grey and the default colour for highlighted text is dark blue. This also sets the background colour of `STYLE_CALLTIP`.

**SCI_CALLTIPSETFORE([colour](Introduction.md#colour) fore)** \
The colour of call tip text can be set with this message; the default colour is mid grey. This also sets the foreground colour of `STYLE_CALLTIP`.

**SCI_CALLTIPSETFOREHLT([colour](Introduction.md#colour) fore)** \
The colour of highlighted call tip text can be set with this message; the default colour is dark blue.

**SCI_CALLTIPUSESTYLE(pixels tabSize)** \
This message changes the style used for call tips from `STYLE_DEFAULT` to `STYLE_CALLTIP` and sets a tab size in screen pixels. If `tabsize` is less than 1, Tab characters are not treated specially. Once this call has been used, the call tip foreground and background colours are also taken from the style.

**SCI_CALLTIPSETPOSITION(bool above)** \
By default the calltip is displayed below the text, setting above to `true` (1) will display it above the text.
