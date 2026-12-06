# Style definition

While the style setting messages mentioned above change the style numbers associated with text, these messages define how those style numbers are interpreted visually. There are 256 lexer styles that can be set, numbered 0 to `STYLE_MAX` (255). There are also some predefined numbered styles starting at 32, The following `STYLE_`* constants are defined.

| | | |
|---|---|---|
| `STYLE_DEFAULT` | 32 | This style defines the attributes that all styles receive when the `SCI_STYLECLEARALL` message is used. |
| `STYLE_LINENUMBER` | 33 | This style sets the attributes of the text used to display line numbers in a line number margin. The background colour set for this style also sets the background colour for all margins that do not have any folding mask bits set. That is, any margin for which `mask & SC_MASK_FOLDERS` is 0. See [`SCI_SETMARGINMASKN`](Margins.md#SCI_SETMARGINMASKN) for more about masks. |
| `STYLE_BRACELIGHT` | 34 | This style sets the attributes used when highlighting braces with the [`SCI_BRACEHIGHLIGHT`](BraceHighlighting.md#BraceHighlighting) message and when highlighting the corresponding indentation with [`SCI_SETHIGHLIGHTGUIDE`](TabsAndIndentationGuides.md#SCI_SETHIGHLIGHTGUIDE). |
| `STYLE_BRACEBAD` | 35 | This style sets the display attributes used when marking an unmatched brace with the [`SCI_BRACEBADLIGHT`](BraceHighlighting.md#BraceHighlighting) message. |
| `STYLE_CONTROLCHAR` | 36 | This style sets the font used when drawing control characters. Only the font, size, bold, italics, and character set attributes are used and not the colour attributes. See also: [`SCI_SETCONTROLCHARSYMBOL`](CharacterRepresentations.md#SCI_SETCONTROLCHARSYMBOL). |
| `STYLE_INDENTGUIDE` | 37 | This style sets the foreground and background colours used when drawing the indentation guides. |
| `STYLE_CALLTIP` | 38 | Call tips normally use the font attributes defined by `STYLE_DEFAULT`. Use of [`SCI_CALLTIPUSESTYLE`](CallTips.md#SCI_CALLTIPUSESTYLE) causes call tips to use this style instead. Only the font face name, font size, foreground and background colours and character set attributes are used. |
| `STYLE_FOLDDISPLAYTEXT` | 39 | This is the style used for drawing text tags attached to folded text. |
| `STYLE_LASTPREDEFINED` | 39 | To make it easier for client code to discover the range of styles that are predefined, this is set to the style number of the last predefined style. |
| `STYLE_MAX` | 255 | This is not a style but is the number of the maximum style that can be set. Styles between `STYLE_LASTPREDEFINED` and `STYLE_MAX` may be used. |

For each style you can set the font name, size and use of bold, italic and underline, foreground and background colour and the character set. You can also choose to hide text with a given style, display all characters as upper or lower case and fill from the last character on a line to the end of the line (for embedded languages). There is also an experimental attribute to make text read-only.

It is entirely up to you how you use styles. If you want to use syntax colouring you might use style 0 for white space, style 1 for numbers, style 2 for keywords, style 3 for strings, style 4 for preprocessor, style 5 for operators, and so on.

[`SCI_STYLERESETDEFAULT`](#SCI_STYLERESETDEFAULT) \
[`SCI_STYLECLEARALL`](#SCI_STYLECLEARALL) \
[`SCI_STYLESETFONT(int style, const char *fontName)`](#SCI_STYLESETFONT) \
[`SCI_STYLEGETFONT(int style, char *fontName) → int`](#SCI_STYLEGETFONT) \
[`SCI_STYLESETSIZE(int style, int sizePoints)`](#SCI_STYLESETSIZE) \
[`SCI_STYLEGETSIZE(int style) → int`](#SCI_STYLEGETSIZE) \
[`SCI_STYLESETSIZEFRACTIONAL(int style, int sizeHundredthPoints)`](#SCI_STYLESETSIZEFRACTIONAL) \
[`SCI_STYLEGETSIZEFRACTIONAL(int style) → int`](#SCI_STYLEGETSIZEFRACTIONAL) \
[`SCI_STYLESETBOLD(int style, bool bold)`](#SCI_STYLESETBOLD) \
[`SCI_STYLEGETBOLD(int style) → bool`](#SCI_STYLEGETBOLD) \
[`SCI_STYLESETWEIGHT(int style, int weight)`](#SCI_STYLESETWEIGHT) \
[`SCI_STYLEGETWEIGHT(int style) → int`](#SCI_STYLEGETWEIGHT) \
[`SCI_STYLESETSTRETCH(int style, int stretch)`](#SCI_STYLESETSTRETCH) \
[`SCI_STYLEGETSTRETCH(int style) → int`](#SCI_STYLEGETSTRETCH) \
[`SCI_STYLESETITALIC(int style, bool italic)`](#SCI_STYLESETITALIC) \
[`SCI_STYLEGETITALIC(int style) → bool`](#SCI_STYLEGETITALIC) \
[`SCI_STYLESETUNDERLINE(int style, bool underline)`](#SCI_STYLESETUNDERLINE) \
[`SCI_STYLEGETUNDERLINE(int style) → bool`](#SCI_STYLEGETUNDERLINE) \
[`SCI_STYLESETFORE(int style, colour fore)`](#SCI_STYLESETFORE) \
[`SCI_STYLEGETFORE(int style) → colour`](#SCI_STYLEGETFORE) \
[`SCI_STYLESETBACK(int style, colour back)`](#SCI_STYLESETBACK) \
[`SCI_STYLEGETBACK(int style) → colour`](#SCI_STYLEGETBACK) \
[`SCI_STYLESETEOLFILLED(int style, bool eolFilled)`](#SCI_STYLESETEOLFILLED) \
[`SCI_STYLEGETEOLFILLED(int style) → bool`](#SCI_STYLEGETEOLFILLED) \
[`SCI_STYLESETCHARACTERSET(int style, int characterSet)`](#SCI_STYLESETCHARACTERSET) \
[`SCI_STYLEGETCHARACTERSET(int style) → int`](#SCI_STYLEGETCHARACTERSET) \
[`SCI_STYLESETCASE(int style, int caseVisible)`](#SCI_STYLESETCASE) \
[`SCI_STYLEGETCASE(int style) → int`](#SCI_STYLEGETCASE) \
[`SCI_STYLESETVISIBLE(int style, bool visible)`](#SCI_STYLESETVISIBLE) \
[`SCI_STYLEGETVISIBLE(int style) → bool`](#SCI_STYLEGETVISIBLE) \
[`SCI_STYLESETCHANGEABLE(int style, bool changeable)`](#SCI_STYLESETCHANGEABLE) \
[`SCI_STYLEGETCHANGEABLE(int style) → bool`](#SCI_STYLEGETCHANGEABLE) \
[`SCI_STYLESETHOTSPOT(int style, bool hotspot)`](#SCI_STYLESETHOTSPOT) \
[`SCI_STYLEGETHOTSPOT(int style) → bool`](#SCI_STYLEGETHOTSPOT) \
[`SCI_STYLESETCHECKMONOSPACED(int style, bool checkMonospaced)`](#SCI_STYLESETCHECKMONOSPACED) \
[`SCI_STYLEGETCHECKMONOSPACED(int style) → bool`](#SCI_STYLEGETCHECKMONOSPACED) \
[`SCI_STYLESETINVISIBLEREPRESENTATION(int style, const char *representation)`](#SCI_STYLESETINVISIBLEREPRESENTATION) \
[`SCI_STYLEGETINVISIBLEREPRESENTATION(int style, char *representation NUL-terminated) → int`](#SCI_STYLEGETINVISIBLEREPRESENTATION) \
[`SCI_SETFONTLOCALE(<unused>, const char *localeName)`](#SCI_SETFONTLOCALE) \
[`SCI_GETFONTLOCALE(<unused>, char *localeName) → int`](#SCI_GETFONTLOCALE)

**SCI_STYLERESETDEFAULT** \
This message resets `STYLE_DEFAULT` to its state when Scintilla was initialised.

**SCI_STYLECLEARALL** \
This message sets all styles to have the same attributes as `STYLE_DEFAULT`. If you are setting up Scintilla for syntax colouring, it is likely that the lexical styles you set will be very similar. One way to set the styles is to: \
1. Set `STYLE_DEFAULT` to the common features of all styles. \
2. Use `SCI_STYLECLEARALL` to copy this to all styles. \
3. Set the style attributes that make your lexical styles different.

**SCI_STYLESETFONT(int style, const char *fontName)** \
**SCI_STYLEGETFONT(int style, char *fontName NUL-terminated) → int** \
**SCI_STYLESETSIZE(int style, int sizePoints)** \
**SCI_STYLEGETSIZE(int style) → int** \
**SCI_STYLESETSIZEFRACTIONAL(int style, int sizeHundredthPoints)** \
**SCI_STYLEGETSIZEFRACTIONAL(int style) → int** \
**SCI_STYLESETBOLD(int style, bool bold)** \
**SCI_STYLEGETBOLD(int style) → bool** \
**SCI_STYLESETWEIGHT(int style, int weight)** \
**SCI_STYLEGETWEIGHT(int style) → int** \
**SCI_STYLESETSTRETCH(int style, int stretch)** \
**SCI_STYLEGETSTRETCH(int style) → int** \
**SCI_STYLESETITALIC(int style, bool italic)** \
**SCI_STYLEGETITALIC(int style) → bool** \
These messages (plus [`SCI_STYLESETCHARACTERSET`](#SCI_STYLESETCHARACTERSET)) set the font attributes that are used to match the fonts you request to those available.

The `fontName` is a zero terminated string holding the name of a font. Under Windows, only the first 32 characters of the name are used, the name is decoded as UTF-8, and the name is not case sensitive. For internal caching, Scintilla tracks fonts by name and does care about the casing of font names, so please be consistent. On GTK, Pango is used to display text and the name is sent directly to Pango without transformation. On Qt, the name is decoded as UTF-8. On Cocoa, the name is decoded as MacRoman.

Sizes can be set to a whole number of points with `SCI_STYLESETSIZE` or to a fractional point size in hundredths of a point with `SCI_STYLESETSIZEFRACTIONAL` by multiplying the size by 100 (`SC_FONT_SIZE_MULTIPLIER`). For example, a text size of 9.4 points is set with `SCI_STYLESETSIZEFRACTIONAL(<style>, 940)`.

The weight or boldness of a font can be set with `SCI_STYLESETBOLD` or `SCI_STYLESETWEIGHT`. The weight is a number between 1 and 999 with 1 being very light and 999 very heavy. While any value can be used, fonts often only support between 2 and 4 weights with three weights being common enough to have symbolic names: `SC_WEIGHT_NORMAL` (400), `SC_WEIGHT_SEMIBOLD` (600), and `SC_WEIGHT_BOLD` (700). The `SCI_STYLESETBOLD` message takes a boolean argument with 0 choosing `SC_WEIGHT_NORMAL` and 1 `SC_WEIGHT_BOLD`.

The stretch of a font can be set with `SCI_STYLESETSTRETCH` which can produce condensed or expanded text. The weight is a number between 1 and 9 which corresponds to a horizontal magnification between 50% and 200% with 1 being very condensed, 5 normal, and 9 very expanded. While any value can be used, fonts and platforms often only support between 2 and 3 stretches. The best supported and useful values are `SC_STRETCH_CONDENSED`, `SC_STRETCH_NORMAL`, and `SC_STRETCH_EXPANDED`. The Inconsolata variable font supports many stretch values and can be useful for experimenting. Condensed text can be used to display more text in a narrower window and expanded text may be used for clearer text that is easier to read. The API is based on the Cascading Style Sheets font-stretch property.

| | | |
|---|---|---|
| `SC_STRETCH_ULTRA_CONDENSED` | 1 | 50% |
| `SC_STRETCH_EXTRA_CONDENSED` | 2 | 62.5% |
| `SC_STRETCH_CONDENSED` | 3 | 75% |
| `SC_STRETCH_SEMI_CONDENSED` | 4 | 87.5% |
| `SC_STRETCH_NORMAL` | 5 | 100% |
| `SC_STRETCH_SEMI_EXPANDED` | 6 | 112.5% |
| `SC_STRETCH_EXPANDED` | 7 | 125% |
| `SC_STRETCH_EXTRA_EXPANDED` | 8 | 150% |
| `SC_STRETCH_ULTRA_EXPANDED` | 9 | 200% |

**SCI_STYLESETUNDERLINE(int style, bool underline)** \
**SCI_STYLEGETUNDERLINE(int style) → bool** \
You can set a style to be underlined. The underline is drawn in the foreground colour. All characters with a style that includes the underline attribute are underlined, even if they are white space.

**SCI_STYLESETFORE(int style, [colour](Introduction.md#colour) fore)** \
**SCI_STYLEGETFORE(int style) → colour** \
**SCI_STYLESETBACK(int style, [colour](Introduction.md#colour) back)** \
**SCI_STYLEGETBACK(int style) → colour** \
Text is drawn in the foreground colour. The space in each character cell that is not occupied by the character is drawn in the background colour.

**SCI_STYLESETEOLFILLED(int style, bool eolFilled)** \
**SCI_STYLEGETEOLFILLED(int style) → bool** \
If the last character in the line has a style with this attribute set, the remainder of the line up to the right edge of the window is filled with the background colour set for the last character. This is useful when a document contains embedded sections in another language such as HTML pages with embedded JavaScript. By setting `eolFilled` to `true` and a consistent background colour (different from the background colour set for the HTML styles) to all JavaScript styles then JavaScript sections will be easily distinguished from HTML.

**SCI_STYLESETCHARACTERSET(int style, int characterSet)** \
**SCI_STYLEGETCHARACTERSET(int style) → int** \
You can set a style to use a different character set than the default. The places where such characters sets are likely to be useful are comments and literal strings. For example, `SCI_STYLESETCHARACTERSET(SCE_C_STRING, SC_CHARSET_RUSSIAN)` would ensure that strings in Russian would display correctly in C and C++ (`SCE_C_STRING` is the style number used by the C and C++ lexer to display literal strings; it has the value 6). This feature works differently on Windows and GTK. \
The default character set is `SC_CHARSET_DEFAULT`.

`SC_CHARSET_ANSI` and `SC_CHARSET_DEFAULT` specify European Windows code page 1252 unless the code page is set.

| Character Set | Value | Windows | GTK | Cocoa |
|---|---|---|---|---|
| `SC_CHARSET_ANSI` | 0 | ✓ | ✓ | ✓ (8859-1) |
| `SC_CHARSET_ARABIC` | 178 | ✓ |  | ✓ |
| `SC_CHARSET_BALTIC` | 186 | ✓ |  | ✓ |
| `SC_CHARSET_CHINESEBIG5` | 136 | ✓ |  | ✓ |
| `SC_CHARSET_DEFAULT` | 1 | ✓ | ✓ (8859-1) | ✓ (8859-1) |
| `SC_CHARSET_EASTEUROPE` | 238 | ✓ | ✓ | ✓ |
| `SC_CHARSET_GB2312` | 134 | ✓ | ✓ | ✓ |
| `SC_CHARSET_GREEK` | 161 | ✓ |  | ✓ |
| `SC_CHARSET_HANGUL` | 129 | ✓ | ✓ | ✓ |
| `SC_CHARSET_HEBREW` | 177 | ✓ |  | ✓ |
| `SC_CHARSET_JOHAB` | 130 | ✓ |  | ✓ |
| `SC_CHARSET_MAC` | 77 | ✓ |  | ✓ |
| `SC_CHARSET_OEM` | 255 | ✓ |  | ✓ |
| `SC_CHARSET_RUSSIAN` | 204 | ✓ (cp1251) | ✓ (koi8-r) | ✓ (cp1251) |
| `SC_CHARSET_SHIFTJIS` | 128 | ✓ | ✓ | ✓ |
| `SC_CHARSET_SYMBOL` | 2 | ✓ |  | ✓ |
| `SC_CHARSET_THAI` | 222 | ✓ |  | ✓ |
| `SC_CHARSET_TURKISH` | 162 | ✓ |  | ✓ |
| `SC_CHARSET_VIETNAMESE` | 163 | ✓ |  | ✓ |
| `SC_CHARSET_OEM866` | 866 |  | ✓ (cp866) |  |
| `SC_CHARSET_CYRILLIC` | 1251 |  | ✓ (cp1251) | ✓ (cp1251) |
| `SC_CHARSET_8859_15` | 1000 |  | ✓ | ✓ |

**SCI_STYLESETCASE(int style, int caseVisible)** \
**SCI_STYLEGETCASE(int style) → int** \
The value of `caseVisible` determines how text is displayed. You can set upper case (`SC_CASE_UPPER`, 1) or lower case (`SC_CASE_LOWER`, 2) or camel case (`SC_CASE_CAMEL`, 3) or display normally (`SC_CASE_MIXED`, 0). This does not change the stored text, only how it is displayed.

**SCI_STYLESETVISIBLE(int style, bool visible)** \
**SCI_STYLEGETVISIBLE(int style) → bool** \
Text is normally visible. However, you can completely hide it by giving it a style with the `visible` set to 0. This could be used to hide embedded formatting instructions or hypertext keywords in HTML or XML. Invisible text may not be deleted by user actions but the application may delete invisible text by calling [SCI_DELETERANGE](TextRetrievalAndModification.md#SCI_DELETERANGE).

**SCI_STYLESETCHANGEABLE(int style, bool changeable)** \
**SCI_STYLEGETCHANGEABLE(int style) → bool** \
This is an experimental and incompletely implemented style attribute. The default setting is `changeable` set `true` but when set `false` it makes text read-only. The user can not move the caret within not-changeable text and not-changeable text may not be deleted by the user. The application may delete not-changeable text by calling [SCI_DELETERANGE](TextRetrievalAndModification.md#SCI_DELETERANGE).

**SCI_STYLESETHOTSPOT(int style, bool hotspot)** \
**SCI_STYLEGETHOTSPOT(int style) → bool** \
This style is used to mark ranges of text that can detect mouse clicks. The cursor changes to a hand over hotspots, and the foreground, and background colours may change and an underline appear to indicate that these areas are sensitive to clicking. This may be used to allow hyperlinks to other documents.

**SCI_STYLESETCHECKMONOSPACED(int style, bool checkMonospaced)** \
**SCI_STYLEGETCHECKMONOSPACED(int style) → bool** \
This attribute indicates that the font may be monospaced over the ASCII graphics characters (' ' … '~', including letters ('a'…'z', 'A'…'Z') and numbers ('0'…'9')). This allows optimizing speed and memory use for some common scenarios where documents are mostly composed from ASCII characters.

Fonts are rarely monospaced over all possible characters. Emoji '😃', Arabic characters 'ش' and Chinese ideographs '漢' are often different widths to Roman letters. Even when a font is designed as monospaced, not all characters may be present and platforms may substitute other fonts for any missing characters with the substitute characters taking more or less space. However, fonts are often reliably monospaced over ASCII text (disregarding control characters) and many documents contain mostly ASCII characters. This setting allows simplified position calculations for text runs that are purely ASCII graphics characters.

Before treating the font as monospaced, it is first checked over the ' ' … '~' range and for some known combinations of characters that may have different spacings because of kerning or ligatures. Applications may apply the 'check monospaced' attribute just to fonts known to be monospaced or on all fonts, leaving it to Scintilla to reject fonts that are proportional.

**SCI_STYLESETINVISIBLEREPRESENTATION(int style, const char *representation)** \
**SCI_STYLEGETINVISIBLEREPRESENTATION(int style, char *representation NUL-terminated) → int** \
When a style is made invisible with [SCI_STYLESETVISIBLE](#SCI_STYLESETVISIBLE), text is difficult to edit as the cursor can be at both sides of the invisible text segment. With these messages invisible text segments can be made visible with a single UTF8 character giving the user an indication if the cursor is left or right of the invisible text. The character is displayed using the current style.

The `representation` parameter is a zero terminated string holding the one character used to represent the invisible text segment. Only the first character is used, the character is decoded as UTF-8.

**SCI_SETFONTLOCALE(<unused>, const char *localeName)** \
**SCI_GETFONTLOCALE(<unused>, char *localeName NUL-terminated) → int** \
These messages set the locale used for font selection with language-dependent glyphs. It may, depending on platform and other circumstances influence the display of text, so setting "zh-Hant" may result in traditional Chinese display and "zh-Hans" may result in simplified Chinese display. It is currently only implemented for Win32 using DirectWrite where the value is passed as the localeName argument to CreateTextFormat. The default value is US English "en-us".
