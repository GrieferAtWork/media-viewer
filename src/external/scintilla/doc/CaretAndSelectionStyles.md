# Selection, caret, and hotspot styles

The selection is shown by changing the text and/or background colours. If the selected text colour is not set then that attribute is not changed for the selection. The default is to show the selection by changing the background and leaving the foreground the same as when it was not selected. When there is no selection, the current insertion point is marked by the text caret. This is a vertical line that is normally blinking on and off to attract the users attention.

On most platforms, a default grey selection background is used but, on macOS, the system-defined selection background is used. The application can call APIs to change the colours used.

[`SC_ELEMENT_SELECTION_TEXT : colouralpha`](#SC_ELEMENT_SELECTION_TEXT) \
[`SCI_SETSELFORE(bool useSetting, colour fore)`](#SCI_SETSELFORE) \
[`SC_ELEMENT_SELECTION_BACK : colouralpha`](#SC_ELEMENT_SELECTION_BACK) \
[`SCI_SETSELBACK(bool useSetting, colour back)`](#SCI_SETSELBACK) \
[`SCI_SETSELECTIONLAYER(int layer)`](#SCI_SETSELECTIONLAYER) \
[`SCI_GETSELECTIONLAYER → int`](#SCI_GETSELECTIONLAYER) \
[`SCI_SETSELALPHA(alpha alpha)`](#SCI_SETSELALPHA) \
[`SCI_GETSELALPHA → int`](#SCI_GETSELALPHA) \
[`SCI_SETSELEOLFILLED(bool filled)`](#SCI_SETSELEOLFILLED) \
[`SCI_GETSELEOLFILLED → bool`](#SCI_GETSELEOLFILLED) \
\
[`SC_ELEMENT_CARET : colouralpha`](#SC_ELEMENT_CARET) \
[`SCI_SETCARETFORE(colour fore)`](#SCI_SETCARETFORE) \
[`SCI_GETCARETFORE → colour`](#SCI_GETCARETFORE) \
\
[`SC_ELEMENT_SELECTION_SECONDARY_TEXT : colouralpha`](#SC_ELEMENT_SELECTION_SECONDARY_TEXT) \
[`SC_ELEMENT_SELECTION_SECONDARY_BACK : colouralpha`](#SC_ELEMENT_SELECTION_SECONDARY_BACK) \
\
[`SC_ELEMENT_SELECTION_INACTIVE_TEXT : colouralpha`](#SC_ELEMENT_SELECTION_INACTIVE_TEXT) \
[`SC_ELEMENT_SELECTION_INACTIVE_BACK : colouralpha`](#SC_ELEMENT_SELECTION_INACTIVE_BACK) \
[`SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_TEXT : colouralpha`](#SC_ELEMENT_SELECTION_INACTIVE_TEXT) \
[`SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_BACK : colouralpha`](#SC_ELEMENT_SELECTION_INACTIVE_BACK) \
\
[`SC_ELEMENT_CARET_LINE_BACK : colouralpha`](#SC_ELEMENT_CARET_LINE_BACK) \
[`SCI_SETCARETLINELAYER(int layer)`](#SCI_SETCARETLINELAYER) \
[`SCI_GETCARETLINELAYER → int`](#SCI_GETCARETLINELAYER) \
[`SCI_SETCARETLINEVISIBLE(bool show)`](#SCI_SETCARETLINEVISIBLE) \
[`SCI_GETCARETLINEVISIBLE → bool`](#SCI_GETCARETLINEVISIBLE) \
[`SCI_SETCARETLINEBACK(colour back)`](#SCI_SETCARETLINEBACK) \
[`SCI_GETCARETLINEBACK → colour`](#SCI_GETCARETLINEBACK) \
[`SCI_SETCARETLINEBACKALPHA(alpha alpha)`](#SCI_SETCARETLINEBACKALPHA) \
[`SCI_GETCARETLINEBACKALPHA → int`](#SCI_GETCARETLINEBACKALPHA) \
[`SCI_SETCARETLINEFRAME(pixels width)`](#SCI_SETCARETLINEFRAME) \
[`SCI_GETCARETLINEFRAME → pixels`](#SCI_GETCARETLINEFRAME) \
[`SCI_SETCARETLINEVISIBLEALWAYS(bool alwaysVisible)`](#SCI_SETCARETLINEVISIBLEALWAYS) \
[`SCI_GETCARETLINEVISIBLEALWAYS → bool`](#SCI_GETCARETLINEVISIBLEALWAYS) \
[`SCI_SETCARETLINEHIGHLIGHTSUBLINE(bool subLine)`](#SCI_SETCARETLINEHIGHLIGHTSUBLINE) \
[`SCI_GETCARETLINEHIGHLIGHTSUBLINE → bool`](#SCI_GETCARETLINEHIGHLIGHTSUBLINE) \
\
[`SCI_SETCARETPERIOD(int periodMilliseconds)`](#SCI_SETCARETPERIOD) \
[`SCI_GETCARETPERIOD → int`](#SCI_GETCARETPERIOD) \
[`SCI_SETCARETSTYLE(int caretStyle)`](#SCI_SETCARETSTYLE) \
[`SCI_GETCARETSTYLE → int`](#SCI_GETCARETSTYLE) \
[`SCI_SETCARETWIDTH(pixels pixelWidth)`](#SCI_SETCARETWIDTH) \
[`SCI_GETCARETWIDTH → pixels`](#SCI_GETCARETWIDTH) \
[`SCI_SETCARETSTICKY(int useCaretStickyBehaviour)`](#SCI_SETCARETSTICKY) \
[`SCI_GETCARETSTICKY → int`](#SCI_GETCARETSTICKY) \
[`SCI_TOGGLECARETSTICKY`](#SCI_TOGGLECARETSTICKY) \
\
[`SC_ELEMENT_HOT_SPOT_ACTIVE : colouralpha`](#SC_ELEMENT_HOT_SPOT_ACTIVE) \
[`SCI_SETHOTSPOTACTIVEFORE(bool useSetting, colour fore)`](#SCI_SETHOTSPOTACTIVEFORE) \
[`SCI_GETHOTSPOTACTIVEFORE → colour`](#SCI_GETHOTSPOTACTIVEFORE) \
[`SC_ELEMENT_HOT_SPOT_ACTIVE_BACK : colouralpha`](#SC_ELEMENT_HOT_SPOT_ACTIVE_BACK) \
[`SCI_SETHOTSPOTACTIVEBACK(bool useSetting, colour back)`](#SCI_SETHOTSPOTACTIVEBACK) \
[`SCI_GETHOTSPOTACTIVEBACK → colour`](#SCI_GETHOTSPOTACTIVEBACK) \
[`SCI_SETHOTSPOTACTIVEUNDERLINE(bool underline)`](#SCI_SETHOTSPOTACTIVEUNDERLINE) \
[`SCI_GETHOTSPOTACTIVEUNDERLINE → bool`](#SCI_GETHOTSPOTACTIVEUNDERLINE) \
[`SCI_SETHOTSPOTSINGLELINE(bool singleLine)`](#SCI_SETHOTSPOTSINGLELINE) \
[`SCI_GETHOTSPOTSINGLELINE → bool`](#SCI_GETHOTSPOTSINGLELINE)

**SC_ELEMENT_SELECTION_TEXT : colouralpha** \
**SCI_SETSELFORE(bool useSetting, [colour](Introduction.md#colour) fore)** \
**SC_ELEMENT_SELECTION_BACK : colouralpha** \
**SCI_SETSELBACK(bool useSetting, [colour](Introduction.md#colour) back)** \
You can choose to override the default selection colouring with these elements and messages. The [element APIs](ElementColours.md#ElementColours) are now preferred as they handle translucency + layering and cooperation with defaults better. With the messages, the colour you provide is used if you set `useSetting` to `true`. If it is set to `false`, the default styled colouring is used and the `fore` or `back` argument has no effect.

**SCI_SETSELECTIONLAYER(int layer)** \
**SCI_GETSELECTIONLAYER → int** \
The selection background can be drawn translucently over the text or opaquely on the base layer. The `layer` argument can be one of:

| | | |
|---|---|---|
| `SC_LAYER_BASE` | 0 | Draw the selection background opaquely on the base layer |
| `SC_LAYER_UNDER_TEXT` | 1 | Draw the selection background translucently under the text.<br> This will not work in single phase drawing mode (`SC_PHASES_ONE`) as there is no under-text phase. |
| `SC_LAYER_OVER_TEXT` | 2 | Draw the selection background translucently over the text. |

**SCI_SETSELALPHA([alpha](Introduction.md#alpha) alpha)** \
**SCI_GETSELALPHA → int** \
These APIs are now discouraged and should be replaced with a combination of setting the layer with SCI_SETSELECTIONLAYER and setting translucency through the SC_ELEMENT_SELECTION_BACK element.

**SCI_SETSELEOLFILLED(bool filled)** \
**SCI_GETSELEOLFILLED → bool** \
The selection can be drawn up to the right hand border by setting this property.

**SC_ELEMENT_CARET : colouralpha** \
**SCI_SETCARETFORE([colour](Introduction.md#colour) fore)** \
**SCI_GETCARETFORE → colour** \
The colour of the caret can be set with [`SCI_SETELEMENTCOLOUR(SC_ELEMENT_CARET)`](ElementColours.md#SCI_SETELEMENTCOLOUR) or `SCI_SETCARETFORE` and retrieved with [`SCI_GETELEMENTCOLOUR(SC_ELEMENT_CARET)`](ElementColours.md#SCI_GETELEMENTCOLOUR) or `SCI_GETCARETFORE`. The element APIs are preferred and allow setting the translucency of carets.

**SC_ELEMENT_SELECTION_SECONDARY_TEXT : colouralpha** \
**SC_ELEMENT_SELECTION_SECONDARY_BACK : colouralpha** \
On Unix systems running with the X window system or Wayland there is a 'primary selection' which is the text most recently selected in any application and which can be pasted by a middle button click. When working with a selection, it is commonly the primary selection so Scintilla draws the primary selection with the main and additional colours defined earlier. When another application takes over the primary selection, these `_SECONDARY` colours are used. They are commonly defined as grey to highlight that it is the selection in the other application that is now available as primary.

**SC_ELEMENT_SELECTION_INACTIVE_TEXT : colouralpha** \
**SC_ELEMENT_SELECTION_INACTIVE_BACK : colouralpha** \
**SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_TEXT : colouralpha** \
**SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_BACK : colouralpha** \
When a window no longer has the keyboard focus, it is customary to make its selection less noticeable by colouring it grey. These elements define the colours to be used for selections without focus. When the `ADDITIONAL` elements are not set then the standard values are used: `SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_TEXT`→`SC_ELEMENT_SELECTION_INACTIVE_TEXT` and `SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_BACK`→`SC_ELEMENT_SELECTION_INACTIVE_BACK`.

**SC_ELEMENT_CARET_LINE_BACK : colouralpha** \
**SCI_SETCARETLINELAYER(int layer)** \
**SCI_GETCARETLINELAYER → int** \
You can choose to make the background colour of the line containing the caret different by setting the `SC_ELEMENT_CARET_LINE_BACK` element with [`SCI_SETELEMENTCOLOUR(SC_ELEMENT_CARET_LINE_BACK)`](ElementColours.md#SCI_SETELEMENTCOLOUR). This effect may be drawn translucently over the text or opaquely on the base layer with `SCI_SETCARETLINELAYER`. Background colouring has highest priority when a line has markers that would otherwise change the background colour. When drawn translucently other background colours can show through. The `layer` argument can be one of:

| | | |
|---|---|---|
| `SC_LAYER_BASE` | 0 | Draw the selection background opaquely on the base layer |
| `SC_LAYER_UNDER_TEXT` | 1 | Draw the selection background translucently under the text.<br> This will not work in single phase drawing mode (`SC_PHASES_ONE`) as there is no under-text phase. |
| `SC_LAYER_OVER_TEXT` | 2 | Draw the selection background translucently over the text. |

**SCI_SETCARETLINEVISIBLE(bool show)** \
**SCI_GETCARETLINEVISIBLE → bool** \
**SCI_SETCARETLINEBACK([colour](Introduction.md#colour) back)** \
**SCI_GETCARETLINEBACK → colour** \
**SCI_SETCARETLINEBACKALPHA([alpha](Introduction.md#alpha) alpha)** \
**SCI_GETCARETLINEBACKALPHA → int** \
These APIs are discouraged. It is better to use the `SC_ELEMENT_CARET_LINE_BACK` element mentioned in the previous section. \
You can choose to make the background colour of the line containing the caret different with these messages. To do this, set the desired background colour with `SCI_SETCARETLINEBACK`, then use `SCI_SETCARETLINEVISIBLE(true)` to enable the effect. You can cancel the effect with `SCI_SETCARETLINEVISIBLE(false)`. The two `SCI_GETCARET*` functions return the state and the colour. This form of background colouring has highest priority when a line has markers that would otherwise change the background colour. The caret line may also be drawn translucently which allows other background colours to show through. This is done by setting the alpha (translucency) value by calling SCI_SETCARETLINEBACKALPHA. When the alpha is not SC_ALPHA_NOALPHA, the caret line is drawn after all other features so will affect the colour of all other features.

**SCI_SETCARETLINEFRAME(pixels width)** \
**SCI_GETCARETLINEFRAME → pixels** \
`SCI_SETCARETLINEFRAME` can be used to display the caret line framed instead of filling the whole background. Set width != 0 to enable this option and width = 0 to disable it.

**SCI_SETCARETLINEVISIBLEALWAYS(bool alwaysVisible)** \
**SCI_GETCARETLINEVISIBLEALWAYS → bool** \
Choose to make the caret line always visible even when the window is not in focus. Default behaviour `SCI_SETCARETLINEVISIBLEALWAYS(false)` the caret line is only visible when the window is in focus.

**SCI_SETCARETLINEHIGHLIGHTSUBLINE(bool subLine)** \
**SCI_GETCARETLINEHIGHLIGHTSUBLINE → bool** \
Choose to highlight only the subline containing the caret instead of the whole line. Default behaviour `SCI_SETCARETLINEHIGHLIGHTSUBLINE(false)` the whole caret line is highlighted.

**SCI_SETCARETPERIOD(int periodMilliseconds)** \
**SCI_GETCARETPERIOD → int** \
The rate at which the caret blinks can be set with `SCI_SETCARETPERIOD` which determines the time in milliseconds that the caret is visible or invisible before changing state. Setting the period to 0 stops the caret blinking. The default value is 500 milliseconds. `SCI_GETCARETPERIOD` returns the current setting.

**SCI_SETCARETSTYLE(int caretStyle)** \
**SCI_GETCARETSTYLE → int** \
The style of the caret can be set with `SCI_SETCARETSTYLE`. There are separate styles for insert mode (lower 4-bits, `CARETSTYLE_INS_MASK`), overtype mode (bit 4), and curses mode (bit 5).

| | | |
|---|---|---|
| `CARETSTYLE_INVISIBLE` | 0 | Carets are not drawn at all. |
| `CARETSTYLE_LINE` | 1 | Draws insertion carets as lines. This is the default. |
| `CARETSTYLE_BLOCK` | 2 | Draws insertion carets as blocks. |
| `CARETSTYLE_OVERSTRIKE_BAR` | 0 | Draws an overstrike caret as a bar. This is the default. |
| `CARETSTYLE_OVERSTRIKE_BLOCK` | 16 | Draws an overstrike caret as a block. This should be ored with one of the first three styles. |
| `CARETSTYLE_CURSES` | 32 | Draws carets that cannot be drawn in a curses (terminal) environment (such as additional carets), and draws them as blocks. The main caret is left to be drawn by the terminal itself. This setting is typically a standalone setting. |
| `CARETSTYLE_BLOCK_AFTER` | 256 | When the caret end of a range is at the end and a block caret style is chosen, draws the block outside the selection instead of inside. This can be ored with `CARETSTYLE_BLOCK` or `CARETSTYLE_CURSES`. |

The block caret draws most combining and multibyte character sequences successfully, though some fonts like Thai Fonts (and possibly others) can sometimes appear strange when the cursor is positioned at these characters, which may result in only drawing a part of the cursor character sequence. This is most notable on Windows platforms.

**SCI_SETCARETWIDTH(pixels pixelWidth)** \
**SCI_GETCARETWIDTH → pixels** \
The width of the line caret can be set with `SCI_SETCARETWIDTH` to a value of between 0 and 20 pixels. The default width is 1 pixel. You can read back the current width with `SCI_GETCARETWIDTH`. A width of 0 makes the caret invisible, similar to setting the caret style to CARETSTYLE_INVISIBLE (though not interchangeable). This setting only affects the width of the cursor when the cursor style is set to line caret mode, it does not affect the width for a block caret.

**SCI_SETCARETSTICKY(int useCaretStickyBehaviour)** \
**SCI_GETCARETSTICKY → int** \
**SCI_TOGGLECARETSTICKY** \
These messages set, get or toggle the caretSticky setting which controls when the last position of the caret on the line is saved.

When set to `SC_CARETSTICKY_OFF` (0), the sticky flag is off; all text changes (and all caret position changes) will remember the caret's new horizontal position when moving to different lines. This is the default.

When set to `SC_CARETSTICKY_ON` (1), the sticky flag is on, and the only thing which will cause the editor to remember the horizontal caret position is moving the caret with mouse or keyboard (left/right arrow keys, home/end keys, etc).

When set to `SC_CARETSTICKY_WHITESPACE` (2), the caret acts like mode 0 (sticky off) except under one special case; when space or tab characters are inserted. (Including pasting **only space/tabs** -- undo, redo, etc. do not exhibit this behaviour..).

`SCI_TOGGLECARETSTICKY` switches from `SC_CARETSTICKY_ON` and `SC_CARETSTICKY_WHITESPACE` to `SC_CARETSTICKY_OFF` and from `SC_CARETSTICKY_OFF` to `SC_CARETSTICKY_ON`.

**SC_ELEMENT_HOT_SPOT_ACTIVE : colouralpha** \
**SCI_SETHOTSPOTACTIVEFORE(bool useSetting, [colour](Introduction.md#colour) fore)** \
**SCI_GETHOTSPOTACTIVEFORE → colour** \
**SC_ELEMENT_HOT_SPOT_ACTIVE_BACK : colouralpha** \
**SCI_SETHOTSPOTACTIVEBACK(bool useSetting, [colour](Introduction.md#colour) back)** \
**SCI_GETHOTSPOTACTIVEBACK → colour** \
**SCI_SETHOTSPOTACTIVEUNDERLINE(bool underline)** \
**SCI_GETHOTSPOTACTIVEUNDERLINE → bool** \
**SCI_SETHOTSPOTSINGLELINE(bool singleLine)** \
**SCI_GETHOTSPOTSINGLELINE → bool** \
While the cursor hovers over text in a style with the hotspot attribute set, the default colouring can be modified and an underline drawn with these settings. Single line mode stops a hotspot from wrapping onto next line.
