# Printing

`SCI_FORMATRANGE` can be used to draw the text onto a display surface which can include a printer display surface. Printed output shows text styling as on the screen, but it hides all margins except a line number margin. Markers do not appear in a margin but will change line background colour. The selection and caret are hidden.

Different platforms use different display surface ID types to print on. On Windows, these are `HDC`s., on GTK 3.x `cairo_t *`, and on Cocoa `CGContextRef` is used.

[`SCI_FORMATRANGE(bool draw, Sci_RangeToFormat *fr) → position`](#SCI_FORMATRANGE) \
[`SCI_FORMATRANGEFULL(bool draw, Sci_RangeToFormatFull *fr) → position`](#SCI_FORMATRANGEFULL) \
[`SCI_SETPRINTMAGNIFICATION(int magnification)`](#SCI_SETPRINTMAGNIFICATION) \
[`SCI_GETPRINTMAGNIFICATION → int`](#SCI_GETPRINTMAGNIFICATION) \
[`SCI_SETPRINTCOLOURMODE(int mode)`](#SCI_SETPRINTCOLOURMODE) \
[`SCI_GETPRINTCOLOURMODE → int`](#SCI_GETPRINTCOLOURMODE) \
[`SCI_SETPRINTWRAPMODE(int wrapMode)`](#SCI_SETPRINTWRAPMODE) \
[`SCI_GETPRINTWRAPMODE → int`](#SCI_GETPRINTWRAPMODE)

**SCI_FORMATRANGE(bool draw, Sci_RangeToFormat *fr) → position** \
**SCI_FORMATRANGEFULL(bool draw, Sci_RangeToFormatFull *fr) → position** \
This call renders a range of text into a device context. If you use this for printing, you will probably want to arrange a page header and footer; Scintilla does not do this for you. See `SciTEWin::Print()` in `SciTEWinDlg.cxx` for an example. Each use of this message renders a range of text into a rectangular area and returns the position in the document of the next character to print.

`draw` controls if any output is done. Set this to false if you are paginating (for example, if you use this with MFC you will need to paginate in `OnBeginPrinting()` before you output each page. On 64-bit Win32, `SCI_FORMATRANGE` is limited to the first 2G of text and `SCI_FORMATRANGEFULL` removes this limitation.

```
struct Sci_Rectangle { int left; int top; int right; int bottom; };

struct Sci_RangeToFormat {
    Sci_SurfaceID hdc;        // The Surface ID we print to
    Sci_SurfaceID hdcTarget;  // The Surface ID we use for measuring (may be same as hdc)
    Sci_Rectangle rc;         // Rectangle in which to print
    Sci_Rectangle rcPage;     // Physically printable page size
    Sci_CharacterRange chrg;  // Range of characters to print
};

struct Sci_RangeToFormatFull {
    Sci_SurfaceID hdc;        // The Surface ID we print to
    Sci_SurfaceID hdcTarget;  // The Surface ID we use for measuring (may be same as hdc)
    Sci_Rectangle rc;         // Rectangle in which to print
    Sci_Rectangle rcPage;     // Physically printable page size
    Sci_CharacterRangeFull chrg;  // Range of characters to print
};
```

On Windows, `hdc` and `hdcTarget` should both be set to the device context handle of the output device (usually a printer). If you print to a metafile these will not be the same as Windows metafiles (unlike extended metafiles) do not implement the full API for returning information. In this case, set `hdcTarget` to the screen DC. \
`rcPage` is the rectangle `{0, 0, maxX, maxY}` where `maxX+1` and `maxY+1` are the number of physically printable pixels in x and y. \
`rc` is the rectangle to render the text in (which will, of course, fit within the rectangle defined by rcPage). \
`chrg.cpMin` and `chrg.cpMax` define the start position and maximum position of characters to output. All of each line within this character range is drawn.

On Cocoa, the surface IDs for printing (`draw=1`) should be the graphics port of the current context (`(CGContextRef) [[NSGraphicsContext currentContext] graphicsPort]`) when the view's drawRect method is called. The Surface IDs are not really used for measurement (`draw=0`) but can be set to a bitmap context (created with `CGBitmapContextCreate`) to avoid runtime warnings.

On GTK, the surface IDs to use can be found from the printing context with `gtk_print_context_get_cairo_context(context)`.

`chrg.cpMin` and `chrg.cpMax` define the start position and maximum position of characters to output. All of each line within this character range is drawn.

When printing, the most tedious part is always working out what the margins should be to allow for the non-printable area of the paper and printing a header and footer. If you look at the printing code in SciTE, you will find that most of it is taken up with this. The loop that causes Scintilla to render text is quite simple if you strip out all the margin, non-printable area, header and footer code.

**SCI_SETPRINTMAGNIFICATION(int magnification)** \
**SCI_GETPRINTMAGNIFICATION → int** \
`SCI_GETPRINTMAGNIFICATION` lets you to print at a different size than the screen font. `magnification` is the number of points to add to the size of each screen font. A value of -3 or -4 gives reasonably small print. You can get this value with `SCI_GETPRINTMAGNIFICATION`.

**SCI_SETPRINTCOLOURMODE(int mode)** \
**SCI_GETPRINTCOLOURMODE → int** \
These two messages set and get the method used to render coloured text on a printer that is probably using white paper. It is especially important to consider the treatment of colour if you use a dark or black screen background. Printing white on black uses up toner and ink very many times faster than the other way around. You can set the mode to one of:

| Symbol | Value | Purpose |
|---|---|---|
| `SC_PRINT_NORMAL` | 0 | Print using the current screen colours with the exception of line number margins which print on a white background. This is the default. |
| `SC_PRINT_INVERTLIGHT` | 1 | If you use a dark screen background this saves ink by inverting the light value of all colours and printing on a white background. |
| `SC_PRINT_BLACKONWHITE` | 2 | Print all text as black on a white background. |
| `SC_PRINT_COLOURONWHITE` | 3 | Everything prints in its own colour on a white background. |
| `SC_PRINT_COLOURONWHITEDEFAULTBG` | 4 | Everything prints in its own foreground colour but all styles up to and including STYLE_LINENUMBER will print on a white background. |
| `SC_PRINT_SCREENCOLOURS` | 5 | Print using the current screen colours for both foreground and background. This is the only mode that does not set the background colour of the line number margin to white. |

**SCI_SETPRINTWRAPMODE(int wrapMode)** \
**SCI_GETPRINTWRAPMODE → int** \
These two functions get and set the printer wrap mode. `wrapMode` can be set to `SC_WRAP_NONE` (0) or `SC_WRAP_WORD` (1). The default is `SC_WRAP_WORD`, which wraps printed output so that all characters fit into the print rectangle. If you set `SC_WRAP_NONE`, each line of text generates one line of output and the line is truncated if it is too long to fit into the print area. \
`SC_WRAP_WORD` tries to wrap only between words as indicated by white space or style changes although if a word is longer than a line, it will be wrapped before the line end.  \
`SC_WRAP_CHAR` is not supported for printing.
