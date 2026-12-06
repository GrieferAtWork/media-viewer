# Line wrapping

[`SCI_SETWRAPMODE(int wrapMode)`](#SCI_SETWRAPMODE) \
[`SCI_GETWRAPMODE → int`](#SCI_GETWRAPMODE) \
[`SCI_SETWRAPVISUALFLAGS(int wrapVisualFlags)`](#SCI_SETWRAPVISUALFLAGS) \
[`SCI_GETWRAPVISUALFLAGS → int`](#SCI_GETWRAPVISUALFLAGS) \
[`SCI_SETWRAPVISUALFLAGSLOCATION(int wrapVisualFlagsLocation)`](#SCI_SETWRAPVISUALFLAGSLOCATION) \
[`SCI_GETWRAPVISUALFLAGSLOCATION → int`](#SCI_GETWRAPVISUALFLAGSLOCATION) \
[`SCI_SETWRAPINDENTMODE(int wrapIndentMode)`](#SCI_SETWRAPINDENTMODE) \
[`SCI_GETWRAPINDENTMODE → int`](#SCI_GETWRAPINDENTMODE) \
[`SCI_SETWRAPSTARTINDENT(pixels indent)`](#SCI_SETWRAPSTARTINDENT) \
[`SCI_GETWRAPSTARTINDENT → pixels`](#SCI_GETWRAPSTARTINDENT) \
[`SCI_SETLAYOUTCACHE(int cacheMode)`](#SCI_SETLAYOUTCACHE) \
[`SCI_GETLAYOUTCACHE → int`](#SCI_GETLAYOUTCACHE) \
[`SCI_SETPOSITIONCACHE(int size)`](#SCI_SETPOSITIONCACHE) \
[`SCI_GETPOSITIONCACHE → int`](#SCI_GETPOSITIONCACHE) \
[`SCI_SETLAYOUTTHREADS(int threads)`](#SCI_SETLAYOUTTHREADS) \
[`SCI_GETLAYOUTTHREADS → int`](#SCI_GETLAYOUTTHREADS) \
[`SCI_LINESSPLIT(pixels pixelWidth)`](#SCI_LINESSPLIT) \
[`SCI_LINESJOIN`](#SCI_LINESJOIN) \
[`SCI_WRAPCOUNT(line docLine) → line`](#SCI_WRAPCOUNT)

By default, Scintilla does not wrap lines of text. If you enable line wrapping, lines wider than the window width are continued on the following lines. Lines are broken after space or tab characters or between runs of different styles. If this is not possible because a word in one style is wider than the window then the break occurs after the last character that completely fits on the line. The horizontal scroll bar does not appear when wrap mode is on.

For wrapped lines Scintilla can draw visual flags (little arrows) at end of a a subline of a wrapped line and at begin of the next subline. These can be enabled individually, but if Scintilla draws the visual flag at the beginning of the next subline this subline will be indented by one char. Independent from drawing a visual flag at the begin the subline can have an indentation.

Much of the time used by Scintilla is spent on laying out and drawing text. The same text layout calculations may be performed many times even when the data used in these calculations does not change. To avoid these unnecessary calculations in some circumstances, the line layout cache can store the results of the calculations. The cache is invalidated whenever the underlying data, such as the contents or styling of the document changes. Caching the layout of the whole document has the most effect, making dynamic line wrap as much as 20 times faster but this requires 7 times the memory required by the document contents plus around 80 bytes per line.

Wrapping is not performed immediately there is a change but is delayed until the display is redrawn. This delay improves performance by allowing a set of changes to be performed and then wrapped and displayed once. Because of this, some operations may not occur as expected. If a file is read and the scroll position moved to a particular line in the text, such as occurs when a container tries to restore a previous editing session, then the scroll position will have been determined before wrapping so an unexpected range of text will be displayed. To scroll to the position correctly, delay the scroll until the wrapping has been performed by waiting for an initial [SCN_PAINTED](Notifications.md#SCN_PAINTED) notification.

**SCI_SETWRAPMODE(int wrapMode)** \
**SCI_GETWRAPMODE → int** \
Set wrapMode to `SC_WRAP_WORD` (1) to enable wrapping on word or style boundaries, `SC_WRAP_CHAR` (2) to enable wrapping between any characters, `SC_WRAP_WHITESPACE` (3) to enable wrapping on whitespace, and `SC_WRAP_NONE` (0) to disable line wrapping. `SC_WRAP_CHAR` is preferred for Asian languages where there is no white space between words.

**SCI_SETWRAPVISUALFLAGS(int wrapVisualFlags)** \
**SCI_GETWRAPVISUALFLAGS → int** \
You can enable the drawing of visual flags to indicate a line is wrapped. Bits set in wrapVisualFlags determine which visual flags are drawn.

| Symbol | Value | Effect |
|---|---|---|
| `SC_WRAPVISUALFLAG_NONE` | 0 | No visual flags |
| `SC_WRAPVISUALFLAG_END` | 1 | Visual flag at end of subline of a wrapped line. |
| `SC_WRAPVISUALFLAG_START` | 2 | Visual flag at begin of subline of a wrapped line.<br> Subline is indented by at least 1 to make room for the flag.<br> |
| `SC_WRAPVISUALFLAG_MARGIN` | 4 | Visual flag in line number margin. |

**SCI_SETWRAPVISUALFLAGSLOCATION(int wrapVisualFlagsLocation)** \
**SCI_GETWRAPVISUALFLAGSLOCATION → int** \
You can set whether the visual flags to indicate a line is wrapped are drawn near the border or near the text. Bits set in wrapVisualFlagsLocation set the location to near the text for the corresponding visual flag.

| Symbol | Value | Effect |
|---|---|---|
| `SC_WRAPVISUALFLAGLOC_DEFAULT` | 0 | Visual flags drawn near border |
| `SC_WRAPVISUALFLAGLOC_END_BY_TEXT` | 1 | Visual flag at end of subline drawn near text |
| `SC_WRAPVISUALFLAGLOC_START_BY_TEXT` | 2 | Visual flag at beginning of subline drawn near text |

**SCI_SETWRAPINDENTMODE(int wrapIndentMode)** \
**SCI_GETWRAPINDENTMODE → int** \
Wrapped sublines can be indented to the position of their first subline or one more indent level. The default is `SC_WRAPINDENT_FIXED`. The modes are:

| Symbol | Value | Effect |
|---|---|---|
| `SC_WRAPINDENT_FIXED` | 0 | Wrapped sublines aligned to left of window plus amount set by [SCI_SETWRAPSTARTINDENT](#SCI_SETWRAPSTARTINDENT) |
| `SC_WRAPINDENT_SAME` | 1 | Wrapped sublines are aligned to first subline indent |
| `SC_WRAPINDENT_INDENT` | 2 | Wrapped sublines are aligned to first subline indent plus one more level of indentation |
| `SC_WRAPINDENT_DEEPINDENT` | 3 | Wrapped sublines are aligned to first subline indent plus two more levels of indentation |

**SCI_SETWRAPSTARTINDENT(pixels indent)** \
**SCI_GETWRAPSTARTINDENT → pixels** \
`SCI_SETWRAPSTARTINDENT` sets the size of indentation of sublines for wrapped lines in terms of the average character width in [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition). There are no limits on indent sizes, but values less than 0 or large values may have undesirable effects. \
The indentation of sublines is independent of visual flags, but if `SC_WRAPVISUALFLAG_START` is set an indent of at least 1 is used.

**SCI_SETLAYOUTCACHE(int cacheMode)** \
**SCI_GETLAYOUTCACHE → int** \
You can set `cacheMode` to one of the symbols in the table:

| Symbol | Value | Layout cached for these lines |
|---|---|---|
| `SC_CACHE_NONE` | 0 | No lines are cached. |
| `SC_CACHE_CARET` | 1 | One line is cached. This is the default. |
| `SC_CACHE_PAGE` | 2 | Visible lines plus the line containing the caret. |
| `SC_CACHE_DOCUMENT` | 3 | All lines in the document. |

**SCI_SETPOSITIONCACHE(int size)** \
**SCI_GETPOSITIONCACHE → int** \
The position cache stores position information for short runs of text so that their layout can be determined more quickly if the run recurs. The size in entries of this cache can be set with `SCI_SETPOSITIONCACHE`.

**SCI_SETLAYOUTTHREADS(int threads)** \
**SCI_GETLAYOUTTHREADS → int** \
The time taken to measure text runs on wide lines or when wrapping can be improved by performing the task concurrently on multiple threads when [SCI_SUPPORTSFEATURE(SC_SUPPORTS_THREAD_SAFE_MEASURE_WIDTHS)](OtherSettings.md#SCI_SUPPORTSFEATURE) is available. This can be a dramatic improvement - a 4 core processor is often able to reduce text layout time to just over one quarter of the single-threaded time.

The default is to use just the main thread but applications may call `SCI_SETLAYOUTTHREADS` to specify the maximum number of threads to use. The number of threads is limited to the hardware concurrency of the system - for a 4 core processor with hyper-threading that would be 8. If an application just wants maximum concurrency then call with a large number `SCI_SETLAYOUTTHREADS(1000)` and that will be reduced to a reasonable value.

**SCI_LINESSPLIT(pixels pixelWidth)** \
Split a range of lines indicated by the target into lines that are at most pixelWidth wide. Splitting occurs on word boundaries wherever possible in a similar manner to line wrapping. When `pixelWidth` is 0 then the width of the window is used.

**SCI_LINESJOIN** \
Join a range of lines indicated by the target into one line by removing line end characters. Where this would lead to no space between words, an extra space is inserted.

**SCI_WRAPCOUNT(line docLine) → line** \
Document lines can occupy more than one display line if they wrap and this returns the number of display lines needed to wrap a document line.
