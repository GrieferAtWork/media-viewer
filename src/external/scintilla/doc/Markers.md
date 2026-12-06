# Markers

There are 32 markers, numbered 0 to `MARKER_MAX` (31), and you can assign any combination of them to each line in the document. Markers appear in the [selection margin](Margins.md#Margins) to the left of the text. If the selection margin is set to zero width, the background colour of the whole line is changed instead. Marker numbers 25 to 31 are used by Scintilla in folding margins, and have symbolic names of the form `SC_MARKNUM_`*, for example `SC_MARKNUM_FOLDEROPEN`.

Marker numbers 21 to 24 are used for [Change history](ChangeHistory.md#ChangeHistory) if that is enabled but are otherwise free for application use.

Marker numbers 0 to 20 have no pre-defined function; you can use them to mark syntax errors or the current point of execution, break points, or whatever you need marking. If you do not need folding, you can use all 32 for any purpose you wish.

Each marker number has a symbol associated with it. You can also set the foreground and background colour for each marker number, so you can use the same symbol more than once with different colouring for different uses. Scintilla has a set of symbols you can assign (`SC_MARK_`*) or you can use characters. By default, all 32 markers are set to `SC_MARK_CIRCLE` with a black foreground and a white background.

The markers are drawn in the order of their numbers (except for `SC_MARK_BAR`), so higher numbered markers appear on top of lower numbered ones. `SC_MARK_BAR` markers are drawn first so they are underneath as they often cover multiple lines for change history and other markers mark individual lines. Markers try to move with their text by tracking where the start of their line moves. When a line is deleted, its markers are combined, by an `OR` operation, with the markers of the next line.

[`SCI_MARKERDEFINE(int markerNumber, int markerSymbol)`](#SCI_MARKERDEFINE) \
[`SCI_MARKERDEFINEPIXMAP(int markerNumber, const char *pixmap)`](#SCI_MARKERDEFINEPIXMAP) \
[`SCI_RGBAIMAGESETWIDTH(int width)`](#SCI_RGBAIMAGESETWIDTH) \
[`SCI_RGBAIMAGESETHEIGHT(int height)`](#SCI_RGBAIMAGESETHEIGHT) \
[`SCI_RGBAIMAGESETSCALE(int scalePercent)`](#SCI_RGBAIMAGESETSCALE) \
[`SCI_MARKERDEFINERGBAIMAGE(int markerNumber, const char *pixels)`](#SCI_MARKERDEFINERGBAIMAGE) \
[`SCI_MARKERSYMBOLDEFINED(int markerNumber) → int`](#SCI_MARKERSYMBOLDEFINED) \
[`SCI_MARKERSETFORE(int markerNumber, colour fore)`](#SCI_MARKERSETFORE) \
[`SCI_MARKERSETFORETRANSLUCENT(int markerNumber, colouralpha fore)`](#SCI_MARKERSETFORETRANSLUCENT) \
[`SCI_MARKERSETBACK(int markerNumber, colour back)`](#SCI_MARKERSETBACK) \
[`SCI_MARKERSETBACKTRANSLUCENT(int markerNumber, colouralpha back)`](#SCI_MARKERSETBACKTRANSLUCENT) \
[`SCI_MARKERSETBACKSELECTED(int markerNumber, colour back)`](#SCI_MARKERSETBACKSELECTED) \
[`SCI_MARKERSETBACKSELECTEDTRANSLUCENT(int markerNumber, colouralpha back)`](#SCI_MARKERSETBACKSELECTEDTRANSLUCENT) \
[`SCI_MARKERSETSTROKEWIDTH(int markerNumber, pixels hundredths)`](#SCI_MARKERSETSTROKEWIDTH) \
[`SCI_MARKERENABLEHIGHLIGHT(bool enabled)`](#SCI_MARKERENABLEHIGHLIGHT) \
[`SCI_MARKERSETLAYER(int markerNumber, int layer)`](#SCI_MARKERSETLAYER) \
[`SCI_MARKERGETLAYER(int markerNumber) → int`](#SCI_MARKERGETLAYER) \
[`SCI_MARKERSETALPHA(int markerNumber, alpha alpha)`](#SCI_MARKERSETALPHA) \
[`SCI_MARKERADD(line line, int markerNumber) → int`](#SCI_MARKERADD) \
[`SCI_MARKERADDSET(line line, int markerSet)`](#SCI_MARKERADDSET) \
[`SCI_MARKERDELETE(line line, int markerNumber)`](#SCI_MARKERDELETE) \
[`SCI_MARKERDELETEALL(int markerNumber)`](#SCI_MARKERDELETEALL) \
[`SCI_MARKERGET(line line) → int`](#SCI_MARKERGET) \
[`SCI_MARKERNEXT(line lineStart, int markerMask) → line`](#SCI_MARKERNEXT) \
[`SCI_MARKERPREVIOUS(line lineStart, int markerMask) → line`](#SCI_MARKERPREVIOUS) \
[`SCI_MARKERLINEFROMHANDLE(int markerHandle) → line`](#SCI_MARKERLINEFROMHANDLE) \
[`SCI_MARKERDELETEHANDLE(int markerHandle)`](#SCI_MARKERDELETEHANDLE) \
[`SCI_MARKERHANDLEFROMLINE(line line, int which) → int`](#SCI_MARKERHANDLEFROMLINE) \
[`SCI_MARKERNUMBERFROMLINE(line line, int which) → int`](#SCI_MARKERNUMBERFROMLINE)

**SCI_MARKERDEFINE(int markerNumber, int markerSymbol)** \
This message associates a marker number in the range 0 to 31 with one of the marker symbols or an ASCII character. The general-purpose marker symbols currently available are: \
`SC_MARK_CIRCLE`, `SC_MARK_ROUNDRECT`, `SC_MARK_ARROW`, `SC_MARK_SMALLRECT`, `SC_MARK_SHORTARROW`, `SC_MARK_EMPTY`, `SC_MARK_ARROWDOWN`, `SC_MARK_MINUS`, `SC_MARK_PLUS`, `SC_MARK_ARROWS`, `SC_MARK_DOTDOTDOT`, `SC_MARK_BACKGROUND`, `SC_MARK_LEFTRECT`, `SC_MARK_FULLRECT`, `SC_MARK_BOOKMARK`, `SC_MARK_VERTICALBOOKMARK`, `SC_MARK_UNDERLINE`, and `SC_MARK_BAR`.

The `SC_MARK_BACKGROUND` marker changes the background colour of the line only. The `SC_MARK_FULLRECT` symbol mirrors this, changing only the margin background colour. `SC_MARK_UNDERLINE` draws an underline across the text. The `SC_MARK_EMPTY` symbol is invisible, allowing client code to track the movement of lines. You would also use it if you changed the folding style and wanted one or more of the `SC_FOLDERNUM_`* markers to have no associated symbol.

Applications may use the marker symbol `SC_MARK_AVAILABLE` to indicate that plugins may allocate that marker number.

There are also marker symbols designed for use in the folding margin in a flattened tree style. \
`SC_MARK_BOXMINUS`, `SC_MARK_BOXMINUSCONNECTED`, `SC_MARK_BOXPLUS`, `SC_MARK_BOXPLUSCONNECTED`, `SC_MARK_CIRCLEMINUS`, `SC_MARK_CIRCLEMINUSCONNECTED`, `SC_MARK_CIRCLEPLUS`, `SC_MARK_CIRCLEPLUSCONNECTED`, `SC_MARK_LCORNER`, `SC_MARK_LCORNERCURVE`, `SC_MARK_TCORNER`, `SC_MARK_TCORNERCURVE`, and `SC_MARK_VLINE`.

Characters can be used as markers by adding the Unicode code point of the character to
`SC_MARK_CHARACTER`

(10000). For example, to use '
▥
' SQUARE WITH VERTICAL FILL (Unicode code point 9637) as marker number 1 use:
`SCI_MARKERDEFINE(1, SC_MARK_CHARACTER+9637)`

.
The marker numbers `SC_MARKNUM_FOLDER` and `SC_MARKNUM_FOLDEROPEN` are used for showing that a fold is present and open or closed. Any symbols may be assigned for this purpose although the (`SC_MARK_PLUS`, `SC_MARK_MINUS`) pair or the (`SC_MARK_ARROW`, `SC_MARK_ARROWDOWN`) pair are good choices. As well as these two, more assignments are needed for the flattened tree style: `SC_MARKNUM_FOLDEREND`, `SC_MARKNUM_FOLDERMIDTAIL`, `SC_MARKNUM_FOLDEROPENMID`, `SC_MARKNUM_FOLDERSUB`, and `SC_MARKNUM_FOLDERTAIL`. The bits used for folding are specified by `SC_MASK_FOLDERS`, which is commonly used as an argument to `SCI_SETMARGINMASKN` when defining a margin to be used for folding.

This table shows which `SC_MARK_`* symbols should be assigned to which `SC_MARKNUM_`* marker numbers to obtain four folding styles: Arrow (mimics Macintosh), plus/minus shows folded lines as '+' and opened folds as '-', Circle tree, Box tree.

| `SC_MARKNUM_`* | Arrow | Plus/minus | Circle tree | Box tree |
|---|---|---|---|---|
| `FOLDEROPEN` | `ARROWDOWN` | `MINUS` | `CIRCLEMINUS` | `BOXMINUS` |
| `FOLDER` | `ARROW` | `PLUS` | `CIRCLEPLUS` | `BOXPLUS` |
| `FOLDERSUB` | `EMPTY` | `EMPTY` | `VLINE` | `VLINE` |
| `FOLDERTAIL` | `EMPTY` | `EMPTY` | `LCORNERCURVE` | `LCORNER` |
| `FOLDEREND` | `EMPTY` | `EMPTY` | `CIRCLEPLUSCONNECTED` | `BOXPLUSCONNECTED` |
| `FOLDEROPENMID` | `EMPTY` | `EMPTY` | `CIRCLEMINUSCONNECTED` | `BOXMINUSCONNECTED` |
| `FOLDERMIDTAIL` | `EMPTY` | `EMPTY` | `TCORNERCURVE` | `TCORNER` |

![Marker samples](../src/doc/Markers.png)

**SCI_MARKERDEFINEPIXMAP(int markerNumber, const char *pixmap)** \
Markers can be set to pixmaps with this message. The [XPM format](#XPM) is used for the pixmap. Pixmaps use the `SC_MARK_PIXMAP` marker symbol.

**SCI_RGBAIMAGESETWIDTH(int width)** \
**SCI_RGBAIMAGESETHEIGHT(int height)** \
**SCI_RGBAIMAGESETSCALE(int scalePercent)** \
**SCI_MARKERDEFINERGBAIMAGE(int markerNumber, const char *pixels)** \
Markers can be set to translucent pixmaps with this message. The [RGBA format](#RGBA) is used for the pixmap. The width and height must previously been set with the `SCI_RGBAIMAGESETWIDTH` and `SCI_RGBAIMAGESETHEIGHT` messages.

A scale factor in percent may be set with `SCI_RGBAIMAGESETSCALE`. This is useful on macOS with a retina display where each display unit is 2 pixels: use a factor of 200 so that each image pixel is displayed using a screen pixel. The default scale, 100, will stretch each image pixel to cover 4 screen pixels on a retina display.

Pixmaps use the `SC_MARK_RGBAIMAGE` marker symbol.

**SCI_MARKERSYMBOLDEFINED(int markerNumber) → int** \
Returns the symbol defined for a markerNumber with `SCI_MARKERDEFINE` or `SC_MARK_PIXMAP` if defined with `SCI_MARKERDEFINEPIXMAP` or `SC_MARK_RGBAIMAGE` if defined with `SCI_MARKERDEFINERGBAIMAGE`.

**SCI_MARKERSETFORE(int markerNumber, [colour](Introduction.md#colour) fore)** \
**SCI_MARKERSETFORETRANSLUCENT(int markerNumber, [colouralpha](Introduction.md#colouralpha) fore)** \
**SCI_MARKERSETBACK(int markerNumber, [colour](Introduction.md#colour) back)** \
**SCI_MARKERSETBACKTRANSLUCENT(int markerNumber, [colouralpha](Introduction.md#colouralpha) back)** \
These messages set the foreground and background colour of a marker number. The `TRANSLUCENT` variants can define different degrees of opacity. \
**SCI_MARKERSETBACKSELECTED(int markerNumber, [colour](Introduction.md#colour) back)** \
**SCI_MARKERSETBACKSELECTEDTRANSLUCENT(int markerNumber, [colouralpha](Introduction.md#colouralpha) back)** \
This message sets the highlight background colour of a marker number when its folding block is selected. The default colour is #FF0000.

**SCI_MARKERSETSTROKEWIDTH(int markerNumber, pixels hundredths)** \
This message sets the stroke width used to draw the marker in hundredths of a pixel. The default value is 100 indicating a single pixel wide line.

**SCI_MARKERENABLEHIGHLIGHT(bool enabled)** \
This message allows to enable/disable the highlight folding block when it is selected. (i.e. block that contains the caret)

**SCI_MARKERSETLAYER(int markerNumber, int layer)** \
**SCI_MARKERGETLAYER(int markerNumber) → int** \
**SCI_MARKERSETALPHA(int markerNumber, [alpha](Introduction.md#alpha) alpha)** \
When markers are drawn in the content area, either because there is no margin for them or they are of `SC_MARK_BACKGROUND` or `SC_MARK_UNDERLINE` types, they may be drawn translucently over text or opaquely on the base layer. The layer to draw on is defined by `SCI_MARKERSETLAYER`. The degree of translucency can be chosen by setting an alpha value. This is only for the content area - in margins, translucency is achieved through the `SCI_MARKERSET…TRANSLUCENT` methods. The `layer` argument can be one of:

| | | |
|---|---|---|
| `SC_LAYER_BASE` | 0 | Draw the selection background opaquely on the base layer |
| `SC_LAYER_UNDER_TEXT` | 1 | Draw the selection background translucently under the text.<br> This will not work in single phase drawing mode (`SC_PHASES_ONE`) as there is no under-text phase. |
| `SC_LAYER_OVER_TEXT` | 2 | Draw the selection background translucently over the text. |

**SCI_MARKERADD(line line, int markerNumber) → int** \
This message adds marker number `markerNumber` to a line. The message returns -1 if this fails (illegal line number, out of memory) or it returns a marker handle number that identifies the added marker. You can use this returned handle with [`SCI_MARKERLINEFROMHANDLE`](#SCI_MARKERLINEFROMHANDLE) to find where a marker is after moving or combining lines and with [`SCI_MARKERDELETEHANDLE`](#SCI_MARKERDELETEHANDLE) to delete the marker based on its handle. The message does not check the value of markerNumber, nor does it check if the line already contains the marker.

**SCI_MARKERADDSET(line line, int markerSet)** \
This message can add one or more markers to a line with a single call, specified in the same "one-bit-per-marker" 32-bit integer format returned by [`SCI_MARKERGET`](#SCI_MARKERGET) (and used by the mask-based marker search functions [`SCI_MARKERNEXT`](#SCI_MARKERNEXT) and [`SCI_MARKERPREVIOUS`](#SCI_MARKERPREVIOUS)). As with [`SCI_MARKERADD`](#SCI_MARKERADD), no check is made to see if any of the markers are already present on the targeted line.

**SCI_MARKERDELETE(line line, int markerNumber)** \
This searches the given line number for the given marker number and deletes it if it is present. If you added the same marker more than once to the line, this will delete one copy each time it is used. If you pass in a marker number of -1, all markers are deleted from the line.

**SCI_MARKERDELETEALL(int markerNumber)** \
This removes markers of the given number from all lines. If markerNumber is -1, it deletes all markers from all lines.

**SCI_MARKERGET(line line) → int** \
This returns a 32-bit integer that indicates which markers were present on the line. Bit 0 is set if marker 0 is present, bit 1 for marker 1 and so on.

**SCI_MARKERNEXT(line lineStart, int markerMask) → line** \
**SCI_MARKERPREVIOUS(line lineStart, int markerMask) → line** \
These messages search efficiently for lines that include a given set of markers. The search starts at line number `lineStart` and continues forwards to the end of the file (`SCI_MARKERNEXT`) or backwards to the start of the file (`SCI_MARKERPREVIOUS`). The `markerMask` argument should have one bit set for each marker you wish to find. Set bit 0 to find marker 0, bit 1 for marker 1 and so on. The message returns the line number of the first line that contains one of the markers in `markerMask` or -1 if no marker is found.

**SCI_MARKERLINEFROMHANDLE(int markerHandle) → line** \
The `markerHandle` argument is an identifier for a marker returned by [`SCI_MARKERADD`](#SCI_MARKERADD). This function searches the document for the marker with this handle and returns the line number that contains it or -1 if it is not found.

**SCI_MARKERDELETEHANDLE(int markerHandle)** \
The `markerHandle` argument is an identifier for a marker returned by [`SCI_MARKERADD`](#SCI_MARKERADD). This function searches the document for the marker with this handle and deletes the marker if it is found.

**SCI_MARKERHANDLEFROMLINE(line line, int which) → int** \
**SCI_MARKERNUMBERFROMLINE(line line, int which) → int** \
These messages returns the Nth marker handle or marker number in a given `line`. Handles are returned by [`SCI_MARKERADD`](#SCI_MARKERADD). If `which` is greater or equal to the number of markers on a line, this returns -1;
