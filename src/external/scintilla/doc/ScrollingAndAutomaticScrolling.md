# Scrolling and automatic scrolling

[`SCI_SETFIRSTVISIBLELINE(line displayLine)`](#SCI_SETFIRSTVISIBLELINE) \
[`SCI_GETFIRSTVISIBLELINE → line`](#SCI_GETFIRSTVISIBLELINE) \
[`SCI_SETXOFFSET(pixels xOffset)`](#SCI_SETXOFFSET) \
[`SCI_GETXOFFSET → pixels`](#SCI_GETXOFFSET) \
[`SCI_SCROLLVERTICAL(line docLine, line subLine)`](#SCI_SCROLLVERTICAL) \
[`SCI_LINESCROLL(position columns, line lines)`](#SCI_LINESCROLL) \
[`SCI_SCROLLCARET`](#SCI_SCROLLCARET) \
[`SCI_SCROLLRANGE(position secondary, position primary)`](#SCI_SCROLLRANGE) \
[`SCI_SETXCARETPOLICY(int caretPolicy, pixels caretSlop)`](#SCI_SETXCARETPOLICY) \
[`SCI_SETYCARETPOLICY(int caretPolicy, int caretSlop)`](#SCI_SETYCARETPOLICY) \
[`SCI_SETVISIBLEPOLICY(int visiblePolicy, int visibleSlop)`](#SCI_SETVISIBLEPOLICY) \
[`SCI_SETHSCROLLBAR(bool visible)`](#SCI_SETHSCROLLBAR) \
[`SCI_GETHSCROLLBAR → bool`](#SCI_GETHSCROLLBAR) \
[`SCI_SETVSCROLLBAR(bool visible)`](#SCI_SETVSCROLLBAR) \
[`SCI_GETVSCROLLBAR → bool`](#SCI_GETVSCROLLBAR) \
[`SCI_SETSCROLLWIDTH(pixels pixelWidth)`](#SCI_SETSCROLLWIDTH) \
[`SCI_GETSCROLLWIDTH → pixels`](#SCI_GETSCROLLWIDTH) \
[`SCI_SETSCROLLWIDTHTRACKING(bool tracking)`](#SCI_SETSCROLLWIDTHTRACKING) \
[`SCI_GETSCROLLWIDTHTRACKING → bool`](#SCI_GETSCROLLWIDTHTRACKING) \
[`SCI_SETENDATLASTLINE(bool endAtLastLine)`](#SCI_SETENDATLASTLINE) \
[`SCI_GETENDATLASTLINE → bool`](#SCI_GETENDATLASTLINE)

**SCI_SETFIRSTVISIBLELINE(line displayLine)** \
**SCI_GETFIRSTVISIBLELINE → line** \
These messages retrieve and set the line number of the first visible line in the Scintilla view. The first line in the document is numbered 0. The value is a visible line rather than a document line.

**SCI_SETXOFFSET(pixels xOffset)** \
**SCI_GETXOFFSET → pixels** \
The `xOffset` is the horizontal scroll position in pixels of the start of the text view. A value of 0 is the normal position with the first text column visible at the left of the view.

**SCI_SCROLLVERTICAL(line docLine, line subLine)** \
Sets the vertical scroll position to be the display line for the `subLine` of the `docLine`, similar to \
`SCI_SETFIRSTVISIBLELINE(SCI_VISIBLEFROMDOCLINE(docLine) + subLine)`.

The `subLine` is capped to the maximum number of sublines for that document line which may change because of styling and wrapping. It is ignored when line wrapping is off.

If line wrapping is on, then that `docLine`/`subLine` is remembered and reapplied as lines are wrapped. This ensures that when wrapping is completed, which may take some time, the line at the top of the view is that requested by the application and the view range is stable during the wrapping process. It is forgotten once the document is fully wrapped or the user performs scrolling manually such as by dragging the scroll bar.

This method is a good way for applications to restore the user's positional context when re-selecting a document as it is robust to changes in window width and styles.

**SCI_LINESCROLL(position columns, line lines)** \
This will attempt to scroll the display by the number of columns and lines that you specify. Positive line values increase the line number at the top of the screen (i.e. they move the text upwards as far as the user is concerned), Negative line values do the reverse.

The column measure is the width of a space in the default style. Positive values increase the column at the left edge of the view (i.e. they move the text leftwards as far as the user is concerned). Negative values do the reverse.

See also: [`SCI_SETXOFFSET`](#SCI_SETXOFFSET)

**SCI_SCROLLCARET** \
If the current position (this is the caret if there is no selection) is not visible, the view is scrolled to make it visible according to the current caret policy.

**SCI_SCROLLRANGE(position secondary, position primary)** \
Scroll the argument positions and the range between them into view giving priority to the primary position then the secondary position. The behaviour is similar to [`SCI_SCROLLCARET`](#SCI_SCROLLCARET) with the primary position used instead of the caret. An effort is then made to ensure that the secondary position and range between are also visible. This may be used to make a search match visible.

**SCI_SETXCARETPOLICY(int caretPolicy, pixels caretSlop)** \
**SCI_SETYCARETPOLICY(int caretPolicy, int caretSlop)** \
These set the caret policy. The value of `caretPolicy` is a combination of `CARET_SLOP`, `CARET_STRICT`, `CARET_JUMPS` and `CARET_EVEN`.

| | |
|---|---|
| `CARET_SLOP` | If set, we can define a slop value: `caretSlop`. This value defines an unwanted zone (UZ) where the caret is... unwanted. This zone is defined as a number of pixels near the vertical margins, and as a number of lines near the horizontal margins. By keeping the caret away from the edges, it is seen within its context. This makes it likely that the identifier that the caret is on can be completely seen, and that the current line is seen with some of the lines following it, which are often dependent on that line. |
| `CARET_STRICT` | If set, the policy set by `CARET_SLOP` is enforced... strictly. The caret is centred on the display if `caretSlop` is not set, and cannot go in the UZ if `caretSlop` is set. |
| `CARET_JUMPS` | If set, the display is moved more energetically so the caret can move in the same direction longer before the policy is applied again. '3UZ' notation is used to indicate three time the size of the UZ as a distance to the margin. |
| `CARET_EVEN` | If not set, instead of having symmetrical UZs, the left and bottom UZs are extended up to right and top UZs respectively. This way, we favour the displaying of useful information: the beginning of lines, where most code reside, and the lines after the caret, for example, the body of a function. |

| slop | strict | jumps | even | Caret can go to the margin | On reaching limit (going out of visibility<br> or going into the UZ) display is... |
|---|---|---|---|---|---|
| 0 | 0 | 0 | 0 | Yes | moved to put caret on top/on right |
| 0 | 0 | 0 | 1 | Yes | moved by one position |
| 0 | 0 | 1 | 0 | Yes | moved to put caret on top/on right |
| 0 | 0 | 1 | 1 | Yes | centred on the caret |
| 0 | 1 | - | 0 | Caret is always on top/on right of display | - |
| 0 | 1 | - | 1 | No, caret is always centred | - |
| 1 | 0 | 0 | 0 | Yes | moved to put caret out of the asymmetrical UZ |
| 1 | 0 | 0 | 1 | Yes | moved to put caret out of the UZ |
| 1 | 0 | 1 | 0 | Yes | moved to put caret at 3UZ of the top or right margin |
| 1 | 0 | 1 | 1 | Yes | moved to put caret at 3UZ of the margin |
| 1 | 1 | - | 0 | Caret is always at UZ of top/right margin | - |
| 1 | 1 | 0 | 1 | No, kept out of UZ | moved by one position |
| 1 | 1 | 1 | 0 | No, kept out of UZ | moved to put caret at 3UZ of the margin |

**SCI_SETVISIBLEPOLICY(int visiblePolicy, int visibleSlop)** \
This determines how the vertical positioning is determined when [`SCI_ENSUREVISIBLEENFORCEPOLICY`](Folding.md#SCI_ENSUREVISIBLEENFORCEPOLICY) is called. It takes `VISIBLE_SLOP` and `VISIBLE_STRICT` flags for the `visiblePolicy` parameter. It is similar in operation to [`SCI_SETYCARETPOLICY(int caretPolicy, int caretSlop)`](#SCI_SETYCARETPOLICY).

**SCI_SETHSCROLLBAR(bool visible)** \
**SCI_GETHSCROLLBAR → bool** \
The horizontal scroll bar is only displayed if it is needed for the assumed width. If you never wish to see it, call `SCI_SETHSCROLLBAR(0)`. Use `SCI_SETHSCROLLBAR(1)` to enable it again. `SCI_GETHSCROLLBAR` returns the current state. The default state is to display it when needed.

See also: [SCI_SETSCROLLWIDTH](#SCI_SETSCROLLWIDTH).

**SCI_SETVSCROLLBAR(bool visible)** \
**SCI_GETVSCROLLBAR → bool** \
By default, the vertical scroll bar is always displayed when required. You can choose to hide or show it with `SCI_SETVSCROLLBAR` and get the current state with `SCI_GETVSCROLLBAR`.

See also: [`SCI_LINESCROLL`](#SCI_LINESCROLL)

**SCI_SETSCROLLWIDTH(pixels pixelWidth)** \
**SCI_GETSCROLLWIDTH → pixels** \
For performance, Scintilla does not measure the display width of the document to determine the properties of the horizontal scroll bar. Instead, an assumed width is used. These messages set and get the document width in pixels assumed by Scintilla. The default value is 2000. To ensure the width of the currently visible lines can be scrolled use [`SCI_SETSCROLLWIDTHTRACKING`](#SCI_SETSCROLLWIDTHTRACKING)

**SCI_SETSCROLLWIDTHTRACKING(bool tracking)** \
**SCI_GETSCROLLWIDTHTRACKING → bool** \
If scroll width tracking is enabled then the scroll width is adjusted to ensure that all of the lines currently displayed can be completely scrolled. This mode never adjusts the scroll width to be narrower.

**SCI_SETENDATLASTLINE(bool endAtLastLine)** \
**SCI_GETENDATLASTLINE → bool** \
`SCI_SETENDATLASTLINE` sets the scroll range so that maximum scroll position has the last line at the bottom of the view (default). Setting this to `false` allows scrolling one page below the last line.
