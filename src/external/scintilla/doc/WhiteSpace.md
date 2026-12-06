# White space

[`SCI_SETVIEWWS(int viewWS)`](#SCI_SETVIEWWS) \
[`SCI_GETVIEWWS → int`](#SCI_GETVIEWWS) \
[`SC_ELEMENT_WHITE_SPACE : colouralpha`](#SC_ELEMENT_WHITE_SPACE) \
[`SCI_SETWHITESPACEFORE(bool useSetting, colour fore)`](#SCI_SETWHITESPACEFORE) \
[`SC_ELEMENT_WHITE_SPACE_BACK : colouralpha`](#SC_ELEMENT_WHITE_SPACE_BACK) \
[`SCI_SETWHITESPACEBACK(bool useSetting, colour back)`](#SCI_SETWHITESPACEBACK) \
[`SCI_SETWHITESPACESIZE(pixels size)`](#SCI_SETWHITESPACESIZE) \
[`SCI_GETWHITESPACESIZE → pixels`](#SCI_GETWHITESPACESIZE) \
[`SCI_SETTABDRAWMODE(int tabDrawMode)`](#SCI_SETTABDRAWMODE) \
[`SCI_GETTABDRAWMODE → int`](#SCI_GETTABDRAWMODE) \
[`SCI_SETEXTRAASCENT(pixels extraAscent)`](#SCI_SETEXTRAASCENT) \
[`SCI_GETEXTRAASCENT → pixels`](#SCI_GETEXTRAASCENT) \
[`SCI_SETEXTRADESCENT(pixels extraDescent)`](#SCI_SETEXTRADESCENT) \
[`SCI_GETEXTRADESCENT → pixels`](#SCI_GETEXTRADESCENT)

**SCI_SETVIEWWS(int viewWS)** \
**SCI_GETVIEWWS → int** \
White space can be made visible which may be useful for languages in which white space is significant, such as Python. Space characters appear as small centred dots and tab characters as light arrows pointing to the right. There are also ways to control the display of [end of line characters](LineEndings.md#LineEndings). The two messages set and get the white space display mode. The `viewWS` argument can be one of:

| | | |
|---|---|---|
| `SCWS_INVISIBLE` | 0 | The normal display mode with white space displayed as an empty background colour. |
| `SCWS_VISIBLEALWAYS` | 1 | White space characters are drawn as dots and arrows, |
| `SCWS_VISIBLEAFTERINDENT` | 2 | White space used for indentation is displayed normally but after the first visible character, it is shown as dots and arrows. |
| `SCWS_VISIBLEONLYININDENT` | 3 | White space used for indentation is displayed as dots and arrows. |

The effect of using any other `viewWS` value is undefined.

**SC_ELEMENT_WHITE_SPACE : colouralpha** \
**SCI_SETWHITESPACEFORE(bool useSetting, [colour](Introduction.md#colour) fore)** \
**SC_ELEMENT_WHITE_SPACE_BACK : colouralpha** \
**SCI_SETWHITESPACEBACK(bool useSetting, [colour](Introduction.md#colour) back)** \
By default, the colour of visible white space is determined by the lexer in use. The foreground and/or background colour of all visible white space can be set globally, overriding the lexer's colours with [`SC_ELEMENT_WHITE_SPACE`](ElementColours.md#SCI_SETELEMENTCOLOUR) and [`SC_ELEMENT_WHITE_SPACE_BACK`](ElementColours.md#SCI_SETELEMENTCOLOUR). . \
`SCI_SETWHITESPACEFORE` and `SCI_SETWHITESPACEBACK` also change the white space colours but the element APIs are preferred with `SC_ELEMENT_WHITE_SPACE` allowing translucency.

**SCI_SETWHITESPACESIZE(pixels size)** \
**SCI_GETWHITESPACESIZE → pixels** \
`SCI_SETWHITESPACESIZE` sets the size of the dots used for mark space characters. The `SCI_GETWHITESPACESIZE` message retrieves the current size. The value 0 is valid and makes the dots invisible.

**SCI_SETTABDRAWMODE(int tabDrawMode)** \
**SCI_GETTABDRAWMODE → int** \
These two messages get and set how tab characters are drawn when white space is visible. The `tabDrawMode` argument can be one of:

| | | |
|---|---|---|
| `SCTD_LONGARROW` | 0 | The default mode of an arrow stretching until the tabstop. |
| `SCTD_STRIKEOUT` | 1 | A horizontal line stretching until the tabstop. |
| `SCTD_CONTROLCHAR` | 2 | Will be drawn as a control code according to the configured [character representation](CharacterRepresentations.md#CharacterRepresentations) without any indentation. |

The effect of using any other `tabDrawMode` value is undefined.

**SCI_SETEXTRAASCENT(pixels extraAscent)** \
**SCI_GETEXTRAASCENT → pixels** \
**SCI_SETEXTRADESCENT(pixels extraDescent)** \
**SCI_GETEXTRADESCENT → pixels** \
Text is drawn with the base of each character on a 'baseline'. The height of a line is found from the maximum that any style extends above the baseline (its 'ascent'), added to the maximum that any style extends below the baseline (its 'descent'). Space may be added to the maximum ascent (`SCI_SETEXTRAASCENT`) and the maximum descent (`SCI_SETEXTRADESCENT`) to allow for more space between lines. This may done to make the text easier to read or to accommodate underlines or highlights.

The extra ascent and descent values can be negative but that should be done with care as it may lead to unexpected interference when lines share space.
