# Indicators

Indicators are used to display additional information over the top of styling. They can be used to show, for example, syntax errors, deprecated names and bad indentation by drawing underlines under text or boxes around text.

Indicators may have a different "hover" colour and style when the mouse is over them or the caret is moved into them. This may be used, for example, to indicate that a URL can be clicked.

Indicators may be displayed as simple underlines, squiggly underlines, a line of small 'T' shapes, a line of diagonal hatching, a strike-out or a rectangle around the text. They may also be invisible when used to track pieces of content for the application as `INDIC_HIDDEN`.

The `SCI_INDIC*` messages allow you to get and set the visual appearance of the indicators. They all use an `indicator` argument in the range 0 to `INDICATOR_MAX`(43) to set the indicator to style. To prevent interference the set of indicators is divided up into a range for use by lexers (0..7) a range for use by containers (8=`INDICATOR_CONTAINER` .. 31=`INDICATOR_IME-1`) a range for IME indicators (32=`INDICATOR_IME` .. 35=`INDICATOR_IME_MAX`) and a range for [Change history](ChangeHistory.md#ChangeHistory) (36=`INDICATOR_HISTORY_REVERTED_TO_ORIGIN_INSERTION` .. 43=`INDICATOR_HISTORY_REVERTED_TO_MODIFIED_DELETION`).

The `INDICATOR_*` values used for dividing up indicators were previously `INDIC_CONTAINER`, `INDIC_IME`, `INDIC_IME_MAX`, and `INDIC_MAX` but these were confused with indicator styles so the new names should be used.

Indicators are stored in a format similar to run length encoding which is efficient in both speed and storage for sparse information.

An indicator may store different values for each range but normally all values are drawn the same. The [SCI_INDICSETFLAGS](#SCI_INDICSETFLAGS) API may be used to display different colours for different values.

Originally, Scintilla used a different technique for indicators but this has been [removed](RemovedFeatures.md#RemovedFeatures) and the APIs perform [no action](#StyleByteIndicators). While both techniques were supported, the term "modern indicators" was used for the newer implementation.

[`SCI_INDICSETSTYLE(int indicator, int indicatorStyle)`](#SCI_INDICSETSTYLE) \
[`SCI_INDICGETSTYLE(int indicator) → int`](#SCI_INDICGETSTYLE) \
[`SCI_INDICSETFORE(int indicator, colour fore)`](#SCI_INDICSETFORE) \
[`SCI_INDICGETFORE(int indicator) → colour`](#SCI_INDICGETFORE) \
[`SCI_INDICSETSTROKEWIDTH(int indicator, pixels hundredths)`](#SCI_INDICSETSTROKEWIDTH) \
[`SCI_INDICGETSTROKEWIDTH(int indicator) → pixels`](#SCI_INDICGETSTROKEWIDTH) \
[`SCI_INDICSETALPHA(int indicator, alpha alpha)`](#SCI_INDICSETALPHA) \
[`SCI_INDICGETALPHA(int indicator) → int`](#SCI_INDICGETALPHA) \
[`SCI_INDICSETOUTLINEALPHA(int indicator, alpha alpha)`](#SCI_INDICSETOUTLINEALPHA) \
[`SCI_INDICGETOUTLINEALPHA(int indicator) → int`](#SCI_INDICGETOUTLINEALPHA) \
[`SCI_INDICSETUNDER(int indicator, bool under)`](#SCI_INDICSETUNDER) \
[`SCI_INDICGETUNDER(int indicator) → bool`](#SCI_INDICGETUNDER) \
[`SCI_INDICSETHOVERSTYLE(int indicator, int indicatorStyle)`](#SCI_INDICSETHOVERSTYLE) \
[`SCI_INDICGETHOVERSTYLE(int indicator) → int`](#SCI_INDICGETHOVERSTYLE) \
[`SCI_INDICSETHOVERFORE(int indicator, colour fore)`](#SCI_INDICSETHOVERFORE) \
[`SCI_INDICGETHOVERFORE(int indicator) → colour`](#SCI_INDICGETHOVERFORE) \
[`SCI_INDICSETFLAGS(int indicator, int flags)`](#SCI_INDICSETFLAGS) \
[`SCI_INDICGETFLAGS(int indicator) → int`](#SCI_INDICGETFLAGS) \
\
[`SCI_SETINDICATORCURRENT(int indicator)`](#SCI_SETINDICATORCURRENT) \
[`SCI_GETINDICATORCURRENT → int`](#SCI_GETINDICATORCURRENT) \
[`SCI_SETINDICATORVALUE(int value)`](#SCI_SETINDICATORVALUE) \
[`SCI_GETINDICATORVALUE → int`](#SCI_GETINDICATORVALUE) \
[`SCI_INDICATORFILLRANGE(position start, position lengthFill)`](#SCI_INDICATORFILLRANGE) \
[`SCI_INDICATORCLEARRANGE(position start, position lengthClear)`](#SCI_INDICATORCLEARRANGE) \
[`SCI_INDICATORALLONFOR(position pos) → int`](#SCI_INDICATORALLONFOR) \
[`SCI_INDICATORVALUEAT(int indicator, position pos) → int`](#SCI_INDICATORVALUEAT) \
[`SCI_INDICATORSTART(int indicator, position pos) → position`](#SCI_INDICATORSTART) \
[`SCI_INDICATOREND(int indicator, position pos) → position`](#SCI_INDICATOREND) \
[`SCI_FINDINDICATORSHOW(position start, position end)`](#SCI_FINDINDICATORSHOW) \
[`SCI_FINDINDICATORFLASH(position start, position end)`](#SCI_FINDINDICATORFLASH) \
[`SCI_FINDINDICATORHIDE`](#SCI_FINDINDICATORHIDE)

**SCI_INDICSETSTYLE(int indicator, int indicatorStyle)** \
**SCI_INDICGETSTYLE(int indicator) → int** \
These two messages set and get the style for a particular indicator. The indicator styles currently available are: \
![Indicator samples](../src/doc/Indicators.png)

| Symbol | Value | Visual effect |
|---|---|---|
| `INDIC_PLAIN` | 0 | Underlined with a single, straight line. |
| `INDIC_SQUIGGLE` | 1 | A squiggly underline. Requires 3 pixels of descender space. |
| `INDIC_TT` | 2 | A line of small T shapes. |
| `INDIC_DIAGONAL` | 3 | Diagonal hatching. |
| `INDIC_STRIKE` | 4 | Strike out. |
| `INDIC_HIDDEN` | 5 | An indicator with no visual effect. |
| `INDIC_BOX` | 6 | A rectangle around the text. |
| `INDIC_ROUNDBOX` | 7 | A rectangle with rounded corners around the text using translucent drawing with the interior usually more transparent than the border. You can use [SCI_INDICSETALPHA](#SCI_INDICSETALPHA) and [SCI_INDICSETOUTLINEALPHA](#SCI_INDICSETOUTLINEALPHA) to control the alpha transparency values. The default alpha values are 30 for fill colour and 50 for outline colour. |
| `INDIC_STRAIGHTBOX` | 8 | A rectangle around the text using translucent drawing with the interior usually more transparent than the border. You can use [SCI_INDICSETALPHA](#SCI_INDICSETALPHA) and [SCI_INDICSETOUTLINEALPHA](#SCI_INDICSETOUTLINEALPHA) to control the alpha transparency values. The default alpha values are 30 for fill colour and 50 for outline colour. This indicator does not colour the top pixel of the line so that indicators on contiguous lines are visually distinct and disconnected. |
| `INDIC_FULLBOX` | 16 | A rectangle around the text using translucent drawing similar to `INDIC_STRAIGHTBOX` but covering the entire character area. |
| `INDIC_DASH` | 9 | A dashed underline. |
| `INDIC_DOTS` | 10 | A dotted underline. |
| `INDIC_SQUIGGLELOW` | 11 | Similar to `INDIC_SQUIGGLE` but only using 2 vertical pixels so will fit under small fonts. |
| `INDIC_DOTBOX` | 12 | A dotted rectangle around the text using translucent drawing. Translucency alternates between the alpha and outline alpha settings with the top-left pixel using the alpha setting. [SCI_INDICSETALPHA](#SCI_INDICSETALPHA) and [SCI_INDICSETOUTLINEALPHA](#SCI_INDICSETOUTLINEALPHA) control the alpha transparency values. The default values are 30 for alpha and 50 for outline alpha. To avoid excessive memory allocation the maximum width of a dotted box is 4000 pixels. |
| `INDIC_GRADIENT` | 20 | A vertical gradient between a colour and alpha at top to fully transparent at bottom. |
| `INDIC_GRADIENTCENTRE` | 21 | A vertical gradient with the specified colour and alpha in the middle fading to fully transparent at top and bottom. |
| `INDIC_SQUIGGLEPIXMAP` | 13 | A version of `INDIC_SQUIGGLE` that draws using a pixmap instead of as a series of line segments for performance. Measured to be between 3 and 6 times faster than `INDIC_SQUIGGLE` on GTK. Appearance will not be as good as `INDIC_SQUIGGLE` on macOS in HiDPI mode. |
| `INDIC_COMPOSITIONTHICK` | 14 | A 2-pixel thick underline located at the bottom of the line to try to avoid touching the character base. Each side is inset 1 pixel so that different indicators in this style covering a range appear isolated. This is similar to an appearance used for the target in Asian language input composition. The translucency of this indicator can be changed with [SCI_INDICSETOUTLINEALPHA](#SCI_INDICSETOUTLINEALPHA). |
| `INDIC_COMPOSITIONTHIN` | 15 | A 1-pixel thick underline located just before the bottom of the line. Each side is inset 1 pixel so that different indicators in this style covering a range appear isolated. This is similar to an appearance used for non-target ranges in Asian language input composition. |
| `INDIC_TEXTFORE` | 17 | Change the colour of the text to the indicator's fore colour. |
| `INDIC_POINT` | 18 | Draw a triangle below the start of the indicator range. |
| `INDIC_POINTCHARACTER` | 19 | Draw a triangle below the centre of the first character of the indicator range. |
| `INDIC_POINT_TOP` | 22 | Draw a triangle above the start of the indicator range.. |

The default indicator styles are equivalent to: \
`SCI_INDICSETSTYLE(0, INDIC_SQUIGGLE);` \
`SCI_INDICSETSTYLE(1, INDIC_TT);` \
`SCI_INDICSETSTYLE(2, INDIC_PLAIN);`

**SCI_INDICSETFORE(int indicator, [colour](Introduction.md#colour) fore)** \
**SCI_INDICGETFORE(int indicator) → colour** \
These two messages set and get the colour used to draw an indicator. The default indicator colours are equivalent to: \
`SCI_INDICSETFORE(0, 0x007f00);` (dark green) \
`SCI_INDICSETFORE(1, 0xff0000);` (light blue) \
`SCI_INDICSETFORE(2, 0x0000ff);` (light red)

[SCI_INDICSETSTROKEWIDTH(int indicator, pixels hundredths)](#SCI_INDICSETSTROKEWIDTH)

[SCI_INDICGETSTROKEWIDTH(int indicator) → pixels](#SCI_INDICGETSTROKEWIDTH)

**SCI_INDICSETSTROKEWIDTH(int indicator, pixels hundredths)** \
**SCI_INDICGETSTROKEWIDTH(int indicator) → pixels** \
These two messages set and get the stroke width used to draw an indicator in hundredths of a pixel. The default value is 100 indicating a width of one pixel. Some indicator styles do not support setting stroke width, generally where it makes no sense (`INDIC_POINT`) or wasn't simple (`INDIC_SQUIGGLEPIXMAP`). The indicators supporting stroke width are: `INDIC_PLAIN`, `INDIC_SQUIGGLE`, `INDIC_TT`, `INDIC_DIAGONAL`, `INDIC_STRIKE`, `INDIC_BOX`, `INDIC_ROUNDBOX`, `INDIC_STRAIGHTBOX`, `INDIC_FULLBOX`, `INDIC_DASH`, `INDIC_DOTS`, `INDIC_SQUIGGLELOW`.

Fractional pixel widths are possible such as 50 for half a pixel wide. On many systems a half pixel value will appear as a fainter line but it allows drawing very thin lines on systems with multiple physical pixels per logical pixel. Half (logical) pixel lines are available on macOS with 'retina' displays, see [SCI_SUPPORTSFEATURE(SC_SUPPORTS_PIXEL_DIVISIONS)](OtherSettings.md#SCI_SUPPORTSFEATURE).

**SCI_INDICSETALPHA(int indicator, [alpha](Introduction.md#alpha) alpha)** \
**SCI_INDICGETALPHA(int indicator) → int** \
These two messages set and get the alpha transparency used for drawing the fill colour of the INDIC_ROUNDBOX and INDIC_STRAIGHTBOX rectangle. The alpha value can range from 0 (completely transparent) to 255 (no transparency).

**SCI_INDICSETOUTLINEALPHA(int indicator, [alpha](Introduction.md#alpha) alpha)** \
**SCI_INDICGETOUTLINEALPHA(int indicator) → int** \
These two messages set and get the alpha transparency used for drawing the outline colour of the INDIC_ROUNDBOX and INDIC_STRAIGHTBOX rectangle. The alpha value can range from 0 (completely transparent) to 255 (no transparency).

**SCI_INDICSETUNDER(int indicator, bool under)** \
**SCI_INDICGETUNDER(int indicator) → bool** \
These two messages set and get whether an indicator is drawn under text or over(default). Drawing under text does not work with the deprecated [single phase drawing](OtherSettings.md#SCI_SETPHASESDRAW) mode.

**SCI_INDICSETHOVERSTYLE(int indicator, int indicatorStyle)** \
**SCI_INDICGETHOVERSTYLE(int indicator) → int** \
**SCI_INDICSETHOVERFORE(int indicator, [colour](Introduction.md#colour) fore)** \
**SCI_INDICGETHOVERFORE(int indicator) → colour** \
These messages set and get the colour and style used to draw indicators when the mouse is over them or the caret moved into them. The mouse cursor also changes when an indicator is drawn in hover style. The default is for the hover appearance to be the same as the normal appearance and calling [SCI_INDICSETFORE](#SCI_INDICSETFORE) or [SCI_INDICSETSTYLE](#SCI_INDICSETSTYLE) will also reset the hover attribute.

**SCI_INDICSETFLAGS(int indicator, int flags)** \
**SCI_INDICGETFLAGS(int indicator) → int** \
These messages set and get the flags associated with an indicator. There is currently one flag defined, `SC_INDICFLAG_VALUEFORE`: when this flag is set the colour used by the indicator is not from the indicator's fore setting but instead from the value of the indicator at that point in the file. `SC_INDICFLAG_NONE` is the default. This allows many colours to be displayed for a single indicator. The value is an [RGB integer colour](Introduction.md#colour) that has been ored with `SC_INDICVALUEBIT`(0x1000000) when calling [SCI_SETINDICATORVALUE](#SCI_SETINDICATORVALUE). To find the colour from the value, and the value with `SC_INDICVALUEMASK`(0xFFFFFF).

**SCI_SETINDICATORCURRENT(int indicator)** \
**SCI_GETINDICATORCURRENT → int** \
These two messages set and get the indicator that will be affected by calls to [SCI_INDICATORFILLRANGE(position start, position lengthFill)](#SCI_INDICATORFILLRANGE) and [SCI_INDICATORCLEARRANGE(position start, position lengthClear)](#SCI_INDICATORCLEARRANGE).

**SCI_SETINDICATORVALUE(int value)** \
**SCI_GETINDICATORVALUE → int** \
These two messages set and get the value that will be set by calls to [SCI_INDICATORFILLRANGE](#SCI_INDICATORFILLRANGE).

**SCI_INDICATORFILLRANGE(position start, position lengthFill)** \
**SCI_INDICATORCLEARRANGE(position start, position lengthClear)** \
These two messages fill or clear a range for the current indicator. `SCI_INDICATORFILLRANGE` fills with the current value.

**SCI_INDICATORALLONFOR(position pos) → int** \
Retrieve a bitmap value representing which indicators are non-zero at a position. Only the first 32 indicators are represented in the result so no IME indicators are included.

**SCI_INDICATORVALUEAT(int indicator, position pos) → int** \
Retrieve the value of a particular indicator at a position.

**SCI_INDICATORSTART(int indicator, position pos) → position** \
**SCI_INDICATOREND(int indicator, position pos) → position** \
Find the start or end of a range with one value from a position within the range. Can be used to iterate through the document to discover all the indicator positions.

## macOS Find Indicator

On macOS search matches are highlighted with an animated gold rounded rectangle. The indicator shows, then briefly grows 25% and shrinks to the original size to draw the user's attention. While this feature is currently only implemented on macOS, it may be implemented on other platforms in the future.

**SCI_FINDINDICATORSHOW(position start, position end)** \
**SCI_FINDINDICATORFLASH(position start, position end)** \
These two messages show and animate the find indicator. The indicator remains visible with `SCI_FINDINDICATORSHOW` and fades out after showing for half a second with `SCI_FINDINDICATORFLASH`. `SCI_FINDINDICATORSHOW` behaves similarly to the macOS TextEdit and Safari applications and is best suited to editing documentation where the search target is often a word. `SCI_FINDINDICATORFLASH` is similar to Xcode and is suited to editing source code where the match will often be located next to operators which would otherwise be hidden under the indicator's padding.

**SCI_FINDINDICATORHIDE** \
This message hides the find indicator.

Earlier versions of Scintilla allowed [partitioning style bytes](#StyleByteIndicators) between style numbers and indicators and provided APIs for setting and querying this.
