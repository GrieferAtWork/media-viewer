# Margins

There may be multiple margins to the left of the text display plus a gap either side of the text. 5 margins are allocated initially numbered from 0 to `SC_MAX_MARGIN` (4) but this may be changed by calling [`SCI_SETMARGINS`](#SCI_SETMARGINS). Each margin can be set to display only symbols, line numbers, or text with [`SCI_SETMARGINTYPEN`](#SCI_SETMARGINTYPEN). Textual margins may also display symbols. The markers that can be displayed in each margin are set with [`SCI_SETMARGINMASKN`](#SCI_SETMARGINMASKN). Any markers not associated with a visible margin will be displayed as changes in background colour in the text. A width in pixels can be set for each margin. Margins with a zero width are ignored completely. You can choose if a mouse click in a margin sends a [`SCN_MARGINCLICK`](Notifications.md#SCN_MARGINCLICK) or [`SCN_MARGINRIGHTCLICK`](Notifications.md#SCN_MARGINRIGHTCLICK) notification to the container or selects a line of text.

Using a margin number outside the valid range has no effect. By default, margin 0 is set to display line numbers, but is given a width of 0, so it is hidden. Margin 1 is set to display non-folding symbols and is given a width of 16 pixels, so it is visible. Margin 2 is a symbol margin that is given a width of 0, so it is hidden. Of course, you can set the margins to be whatever you wish.

Styled text margins used to show revision and blame information:

![Styled text margins used to show revision and blame information](../src/doc/styledmargin.png)

[`SCI_SETMARGINS(int margins)`](#SCI_SETMARGINS) \
[`SCI_GETMARGINS → int`](#SCI_GETMARGINS) \
[`SCI_SETMARGINTYPEN(int margin, int marginType)`](#SCI_SETMARGINTYPEN) \
[`SCI_GETMARGINTYPEN(int margin) → int`](#SCI_GETMARGINTYPEN) \
[`SCI_SETMARGINWIDTHN(int margin, pixels pixelWidth)`](#SCI_SETMARGINWIDTHN) \
[`SCI_GETMARGINWIDTHN(int margin) → pixels`](#SCI_GETMARGINWIDTHN) \
[`SCI_SETMARGINMASKN(int margin, int mask)`](#SCI_SETMARGINMASKN) \
[`SCI_GETMARGINMASKN(int margin) → int`](#SCI_GETMARGINMASKN) \
[`SCI_SETMARGINSENSITIVEN(int margin, bool sensitive)`](#SCI_SETMARGINSENSITIVEN) \
[`SCI_GETMARGINSENSITIVEN(int margin) → bool`](#SCI_GETMARGINSENSITIVEN) \
[`SCI_SETMARGINCURSORN(int margin, int cursor)`](#SCI_SETMARGINCURSORN) \
[`SCI_GETMARGINCURSORN(int margin) → int`](#SCI_GETMARGINCURSORN) \
[`SCI_SETMARGINBACKN(int margin, colour back)`](#SCI_SETMARGINBACKN) \
[`SCI_GETMARGINBACKN(int margin) → colour`](#SCI_GETMARGINBACKN) \
[`SCI_SETMARGINLEFT(<unused>, pixels pixelWidth)`](#SCI_SETMARGINLEFT) \
[`SCI_GETMARGINLEFT → pixels`](#SCI_GETMARGINLEFT) \
[`SCI_SETMARGINRIGHT(<unused>, pixels pixelWidth)`](#SCI_SETMARGINRIGHT) \
[`SCI_GETMARGINRIGHT → pixels`](#SCI_GETMARGINRIGHT) \
[`SCI_SETFOLDMARGINCOLOUR(bool useSetting, colour back)`](#SCI_SETFOLDMARGINCOLOUR) \
[`SCI_SETFOLDMARGINHICOLOUR(bool useSetting, colour fore)`](#SCI_SETFOLDMARGINHICOLOUR) \
[`SCI_MARGINSETTEXT(line line, const char *text)`](#SCI_MARGINSETTEXT) \
[`SCI_MARGINGETTEXT(line line, char *text) → int`](#SCI_MARGINGETTEXT) \
[`SCI_MARGINSETSTYLE(line line, int style)`](#SCI_MARGINSETSTYLE) \
[`SCI_MARGINGETSTYLE(line line) → int`](#SCI_MARGINGETSTYLE) \
[`SCI_MARGINSETSTYLES(line line, const char *styles)`](#SCI_MARGINSETSTYLES) \
[`SCI_MARGINGETSTYLES(line line, char *styles) → int`](#SCI_MARGINGETSTYLES) \
[`SCI_MARGINTEXTCLEARALL`](#SCI_MARGINTEXTCLEARALL) \
[`SCI_MARGINSETSTYLEOFFSET(int style)`](#SCI_MARGINSETSTYLEOFFSET) \
[`SCI_MARGINGETSTYLEOFFSET → int`](#SCI_MARGINGETSTYLEOFFSET) \
[`SCI_SETMARGINOPTIONS(int marginOptions)`](#SCI_SETMARGINOPTIONS) \
[`SCI_GETMARGINOPTIONS → int`](#SCI_GETMARGINOPTIONS)

**SCI_SETMARGINS(int margins)** \
**SCI_GETMARGINS → int** \
Allocate the number of margins or find the number of margins currently allocated.

**SCI_SETMARGINTYPEN(int margin, int marginType)** \
**SCI_GETMARGINTYPEN(int margin) → int** \
These two routines set and get the type of a margin. The margin argument should be 0, 1, 2, 3 or 4. You can use the predefined constants `SC_MARGIN_SYMBOL` (0) and `SC_MARGIN_NUMBER` (1) to set a margin as either a line number or a symbol margin. A margin with application defined text may use `SC_MARGIN_TEXT` (4) or `SC_MARGIN_RTEXT` (5) to right justify the text. By convention, margin 0 is used for line numbers and the next two are used for symbols. You can also use the constants `SC_MARGIN_BACK` (2), `SC_MARGIN_FORE` (3), and `SC_MARGIN_COLOUR` (6) for symbol margins that set their background colour to match the STYLE_DEFAULT background and foreground colours or a specified colour.

**SCI_SETMARGINWIDTHN(int margin, pixels pixelWidth)** \
**SCI_GETMARGINWIDTHN(int margin) → pixels** \
These routines set and get the width of a margin in pixels. A margin with zero width is invisible. By default, Scintilla sets margin 1 for symbols with a width of 16 pixels, so this is a reasonable guess if you are not sure what would be appropriate. Line number margins widths should take into account the number of lines in the document and the line number style. You could use something like [`SCI_TEXTWIDTH(STYLE_LINENUMBER, "_99999")`](Information.md#SCI_TEXTWIDTH) to get a suitable width.

**SCI_SETMARGINMASKN(int margin, int mask)** \
**SCI_GETMARGINMASKN(int margin) → int** \
The mask is a 32-bit value. Each bit corresponds to one of 32 logical symbols that can be displayed in a margin that is enabled for symbols. There is a useful constant, `SC_MASK_FOLDERS` (0xFE000000 or -33554432), that is a mask for the 7 logical symbols used to denote folding, and another, `SC_MASK_HISTORY` (0x01E00000 or 31457280), that is a mask for the 4 logical symbols used to denote change history. You can assign a wide range of symbols and colours to each of the 32 logical symbols, see [Markers](Markers.md#Markers) for more information. If `(mask & SC_MASK_FOLDERS)==0`, the margin background colour is controlled by style 33 ([`STYLE_LINENUMBER`](StyleDefinition.md#StyleDefinition)).

You add logical markers to a line with [`SCI_MARKERADD`](Markers.md#SCI_MARKERADD). If a line has an associated marker that does not appear in the mask of any margin with a non-zero width, the marker changes the background colour of the line. For example, suppose you decide to use logical marker 10 to mark lines with a syntax error and you want to show such lines by changing the background colour. The mask for this marker is 1 shifted left 10 times (1<<10) which is 0x400. If you make sure that no symbol margin includes 0x400 in its mask, any line with the marker gets the background colour changed.

To set a non-folding margin 1 use `SCI_SETMARGINMASKN(1, ~SC_MASK_FOLDERS)` which is the default set by Scintilla. To set a folding margin 2 use `SCI_SETMARGINMASKN(2, SC_MASK_FOLDERS)`. `~SC_MASK_FOLDERS` is 0x1FFFFFF in hexadecimal or 33554431 decimal. Of course, you may need to display all 32 symbols in a margin, in which case use `SCI_SETMARGINMASKN(margin, -1)`.

**SCI_SETMARGINSENSITIVEN(int margin, bool sensitive)** \
**SCI_GETMARGINSENSITIVEN(int margin) → bool** \
Each of the five margins can be set sensitive or insensitive to mouse clicks. A click in a sensitive margin sends a [`SCN_MARGINCLICK`](Notifications.md#SCN_MARGINCLICK) or [`SCN_MARGINRIGHTCLICK`](Notifications.md#SCN_MARGINRIGHTCLICK) [notification](Notifications.md#Notifications) to the container. Margins that are not sensitive act as selection margins which make it easy to select ranges of lines. By default, all margins are insensitive.

**SCI_SETMARGINCURSORN(int margin, int cursor)** \
**SCI_GETMARGINCURSORN(int margin) → int** \
A reversed arrow cursor is normally shown over all margins. This may be changed to a normal arrow with `SCI_SETMARGINCURSORN(margin, SC_CURSORARROW)` or restored to a reversed arrow with `SCI_SETMARGINCURSORN(margin, SC_CURSORREVERSEARROW)`.

**SCI_SETMARGINBACKN(int margin, [colour](Introduction.md#colour) back)** \
**SCI_GETMARGINBACKN(int margin) → colour** \
A margin of type `SC_MARGIN_COLOUR` may have its colour set with `SCI_SETMARGINBACKN`.

**SCI_SETMARGINLEFT(<unused>, pixels pixelWidth)** \
**SCI_GETMARGINLEFT → pixels** \
**SCI_SETMARGINRIGHT(<unused>, pixels pixelWidth)** \
**SCI_GETMARGINRIGHT → pixels** \
These messages set and get the width of the blank margin on both sides of the text in pixels. The default is to one pixel on each side.

**SCI_SETFOLDMARGINCOLOUR(bool useSetting, [colour](Introduction.md#colour) back)** \
**SCI_SETFOLDMARGINHICOLOUR(bool useSetting, [colour](Introduction.md#colour) fore)** \
These messages allow changing the colour of the fold margin and fold margin highlight. On Windows the fold margin colour defaults to ::GetSysColor(COLOR_3DFACE) and the fold margin highlight colour to ::GetSysColor(COLOR_3DHIGHLIGHT).

**SCI_MARGINSETTEXT(line line, const char *text)** \
**SCI_MARGINGETTEXT(line line, char *text) → int** \
**SCI_MARGINSETSTYLE(line line, int style)** \
**SCI_MARGINGETSTYLE(line line) → int** \
**SCI_MARGINSETSTYLES(line line, const char *styles)** \
**SCI_MARGINGETSTYLES(line line, char *styles) → int** \
**SCI_MARGINTEXTCLEARALL** \
Text margins are created with the type SC_MARGIN_TEXT or SC_MARGIN_RTEXT. A different string may be set for each line with `SCI_MARGINSETTEXT`. The whole of the text margin on a line may be displayed in a particular style with `SCI_MARGINSETSTYLE` or each character may be individually styled with `SCI_MARGINSETSTYLES` which uses an array of bytes with each byte setting the style of the corresponding text byte similar to `SCI_SETSTYLINGEX`. Setting a text margin will cause a [`SC_MOD_CHANGEMARGIN`](Notifications.md#SC_MOD_CHANGEMARGIN) notification to be sent.

Only some style attributes are active in text margins: font, size/sizeFractional, bold/weight, italics, fore, back, and characterSet.

**SCI_MARGINSETSTYLEOFFSET(int style)** \
**SCI_MARGINGETSTYLEOFFSET → int** \
Margin styles may be completely separated from standard text styles by setting a style offset. For example, `SCI_MARGINSETSTYLEOFFSET(256)` would allow the margin styles to be numbered from 256 up to 511 so they do not overlap styles set by lexers. Each style number set with `SCI_MARGINSETSTYLE` or `SCI_MARGINSETSTYLES` has the offset added before looking up the style.

Always call [SCI_ALLOCATEEXTENDEDSTYLES](TextRetrievalAndModification.md#SCI_ALLOCATEEXTENDEDSTYLES) before `SCI_MARGINSETSTYLEOFFSET` and use the result as the argument to `SCI_MARGINSETSTYLEOFFSET`.

**SCI_SETMARGINOPTIONS(int marginOptions)** \
**SCI_GETMARGINOPTIONS → int** \
Define margin options by enabling appropriate bit flags. At the moment, only one flag is available `SC_MARGINOPTION_SUBLINESELECT`=1, which controls how wrapped lines are selected when clicking on margin in front of them. If `SC_MARGINOPTION_SUBLINESELECT` is set only sub line of wrapped line is selected, otherwise whole wrapped line is selected. Margin options are set to `SC_MARGINOPTION_NONE`=0 by default.
