# Information

[SCI_GETTEXTLENGTH → position](#SCI_GETTEXTLENGTH)

[SCI_GETLENGTH → position](#SCI_GETLENGTH)

[SCI_GETLINECOUNT → line](#SCI_GETLINECOUNT)

[SCI_LINESONSCREEN → line](#SCI_LINESONSCREEN)

[SCI_GETMODIFY → bool](#SCI_GETMODIFY)

[SCI_LINEFROMPOSITION(position pos) → line](#SCI_LINEFROMPOSITION)

[SCI_POSITIONFROMLINE(line line) → position](#SCI_POSITIONFROMLINE)

[SCI_GETLINEENDPOSITION(line line) → position](#SCI_GETLINEENDPOSITION)

[SCI_LINELENGTH(line line) → position](#SCI_LINELENGTH)

[SCI_GETCOLUMN(position pos) → position](#SCI_GETCOLUMN)

[SCI_FINDCOLUMN(line line, position column) → position](#SCI_FINDCOLUMN)

[SCI_POSITIONBEFORE(position pos) → position](#SCI_POSITIONBEFORE)

[SCI_POSITIONAFTER(position pos) → position](#SCI_POSITIONAFTER)

[SCI_TEXTWIDTH(int style, const char *text) → pixels](#SCI_TEXTWIDTH)

[SCI_TEXTHEIGHT(line line) → pixels](#SCI_TEXTHEIGHT)

[SCI_POSITIONFROMPOINT(pixels x, pixels y) → position](#SCI_POSITIONFROMPOINT)

[SCI_POSITIONFROMPOINTCLOSE(pixels x, pixels y) → position](#SCI_POSITIONFROMPOINTCLOSE)

[SCI_CHARPOSITIONFROMPOINT(pixels x, pixels y) → position](#SCI_CHARPOSITIONFROMPOINT)

[SCI_CHARPOSITIONFROMPOINTCLOSE(pixels x, pixels y) → position](#SCI_CHARPOSITIONFROMPOINTCLOSE)

[SCI_POINTXFROMPOSITION(<unused>, position pos) → pixels](#SCI_POINTXFROMPOSITION)

[SCI_POINTYFROMPOSITION(<unused>, position pos) → pixels](#SCI_POINTYFROMPOSITION)

**SCI_GETTEXTLENGTH → position** \
**SCI_GETLENGTH → position** \
Both these messages return the length of the document in bytes.

**SCI_GETLINECOUNT → line** \
This returns the number of lines in the document. An empty document contains 1 line. A document holding only an end of line sequence has 2 lines.

**SCI_LINESONSCREEN → line** \
This returns the number of complete lines visible on the screen. With a constant line height, this is the vertical space available divided by the line separation. Unless you arrange to size your window to an integral number of lines, there may be a partial line visible at the bottom of the view.

**SCI_GETMODIFY → bool** \
This returns non-zero if the document is modified and 0 if it is unmodified. The modified status of a document is determined by the undo position relative to the save point. The save point is set by [`SCI_SETSAVEPOINT`](TextRetrievalAndModification.md#SCI_SETSAVEPOINT), usually when you have saved data to a file.

If you need to be notified when the document becomes modified, Scintilla notifies the container that it has entered or left the save point with the [`SCN_SAVEPOINTREACHED`](Notifications.md#SCN_SAVEPOINTREACHED) and [`SCN_SAVEPOINTLEFT`](Notifications.md#SCN_SAVEPOINTLEFT) [notification messages](Notifications.md#Notifications).

**SCI_LINEFROMPOSITION(position pos) → line** \
This message returns the line that contains the position `pos` in the document. The return value is 0 if `pos` <= 0. The return value is the last line if `pos` is beyond the end of the document.

**SCI_POSITIONFROMLINE(line line) → position** \
This returns the document position that corresponds with the start of the line. If `line` is negative, the position of the line holding the start of the selection is returned. If `line` is greater than the lines in the document, the return value is -1. If `line` is equal to the number of lines in the document (i.e. 1 line past the last line), the return value is the end of the document.

**SCI_GETLINEENDPOSITION(line line) → position** \
This returns the position at the end of the line, before any line end characters. If `line` is the last line in the document (which does not have any end of line characters) or greater, the result is the size of the document. If `line` is negative the result is undefined.

**SCI_LINELENGTH(line line) → position** \
This returns the length of the line, including any line end characters. If `line` is negative or beyond the last line in the document, the result is 0. If you want the length of the line not including any end of line characters, use [`SCI_GETLINEENDPOSITION(line)`](#SCI_GETLINEENDPOSITION) - [`SCI_POSITIONFROMLINE(line)`](#SCI_POSITIONFROMLINE).

**SCI_GETCOLUMN(position pos) → position** \
This message returns the column number of a position `pos` within the document taking the width of tabs into account. This returns the column number of the last tab on the line before `pos`, plus the number of characters between the last tab and `pos`. If there are no tab characters on the line, the return value is the number of characters up to the position on the line. In both cases, double byte characters count as a single character. This is probably only useful with monospaced fonts.

**SCI_FINDCOLUMN(line line, position column) → position** \
This message returns the position of a `column` on a `line` taking the width of tabs into account. It treats a multi-byte character as a single column. Column numbers, like lines start at 0.

**SCI_POSITIONBEFORE(position pos) → position** \
**SCI_POSITIONAFTER(position pos) → position** \
These messages return the position before and after another position in the document taking into account the current code page. The minimum position returned is 0 and the maximum is the last position in the document. If called with a position within a multi byte character will return the position of the start/end of that character.

**SCI_TEXTWIDTH(int style, const char *text) → pixels** \
This returns the pixel width of a string drawn in the given `style` which can be used, for example, to decide how wide to make the line number margin in order to display a given number of numerals.

**SCI_TEXTHEIGHT(line line) → pixels** \
This returns the height in pixels of a particular line. Currently all lines are the same height.

**SCI_POSITIONFROMPOINT(pixels x, pixels y) → position** \
**SCI_POSITIONFROMPOINTCLOSE(pixels x, pixels y) → position** \
`SCI_POSITIONFROMPOINT` finds the closest character position to a point and `SCI_POSITIONFROMPOINTCLOSE` is similar but returns -1 if the point is outside the window or not close to any characters.

**SCI_CHARPOSITIONFROMPOINT(pixels x, pixels y) → position** \
**SCI_CHARPOSITIONFROMPOINTCLOSE(pixels x, pixels y) → position** \
`SCI_CHARPOSITIONFROMPOINT` finds the closest character to a point and `SCI_CHARPOSITIONFROMPOINTCLOSE` is similar but returns -1 if the point is outside the window or not close to any characters. This is similar to the previous methods but finds characters rather than inter-character positions.

**SCI_POINTXFROMPOSITION(<unused>, position pos) → pixels** \
**SCI_POINTYFROMPOSITION(<unused>, position pos) → pixels** \
These messages return the x and y display pixel location of text at position `pos` in the document.
