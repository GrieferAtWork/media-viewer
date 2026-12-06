# Other settings

[`SCI_SETBUFFEREDDRAW(bool buffered)`](#SCI_SETBUFFEREDDRAW) \
[`SCI_GETBUFFEREDDRAW → bool`](#SCI_GETBUFFEREDDRAW) \
[`SCI_SETPHASESDRAW(int phases)`](#SCI_SETPHASESDRAW) \
[`SCI_GETPHASESDRAW → int`](#SCI_GETPHASESDRAW) \
[`SCI_SETTECHNOLOGY(int technology)`](#SCI_SETTECHNOLOGY) \
[`SCI_GETTECHNOLOGY → int`](#SCI_GETTECHNOLOGY) \
[`SCI_SETFONTQUALITY(int fontQuality)`](#SCI_SETFONTQUALITY) \
[`SCI_GETFONTQUALITY → int`](#SCI_GETFONTQUALITY) \
[`SCI_SETCODEPAGE(int codePage)`](#SCI_SETCODEPAGE) \
[`SCI_GETCODEPAGE → int`](#SCI_GETCODEPAGE) \
[`SCI_SETIMEINTERACTION(int imeInteraction)`](#SCI_SETIMEINTERACTION) \
[`SCI_GETIMEINTERACTION → int`](#SCI_GETIMEINTERACTION)

[`SCI_SETSCALETECHNIQUE(int technique)`](#SCI_SETSCALETECHNIQUE) \
[`SCI_GETSCALETECHNIQUE → int`](#SCI_GETSCALETECHNIQUE) \
[`SCI_SETBIDIRECTIONAL(int bidirectional)`](#SCI_SETBIDIRECTIONAL) \
[`SCI_GETBIDIRECTIONAL → int`](#SCI_GETBIDIRECTIONAL)

[`SCI_GRABFOCUS`](#SCI_GRABFOCUS) \
[`SCI_SETFOCUS(bool focus)`](#SCI_SETFOCUS) \
[`SCI_GETFOCUS → bool`](#SCI_GETFOCUS) \
[`SCI_SUPPORTSFEATURE(int feature) → bool`](#SCI_SUPPORTSFEATURE)

To forward a message `(WM_XXXX, WPARAM, LPARAM)` to Scintilla, you can use `SendMessage(hScintilla, WM_XXXX, WPARAM, LPARAM)` where `hScintilla` is the handle to the Scintilla window you created as your editor.

On Windows, the top level window should forward any `WM_SETTINGCHANGE`, `WM_SYSCOLORCHANGE`, and `WM_DPICHANGED` messages to Scintilla as this allows Scintilla to respond to changes to mouse settings, monitor resolution, colour scheme and similar system properties.

**SCI_SETBUFFEREDDRAW(bool buffered)** \
**SCI_GETBUFFEREDDRAW → bool** \
These messages turn buffered drawing on or off and report the buffered drawing state. Buffered drawing draws each line into a bitmap rather than directly to the screen and then copies the bitmap to the screen. This avoids flickering although it does take longer. The default is for drawing to be buffered on Win32 and GTK and to not be buffered on Cocoa and Qt. Buffered drawing is not supported on Cocoa.

Current platforms perform window buffering so it is almost always better for this option to be turned off. For Win32 and GTK, client code should turn off buffering at initialisation. There are some older platforms and unusual modes where buffering may still be useful.

**SCI_SETPHASESDRAW(int phases)** \
**SCI_GETPHASESDRAW → int** \
There are several orders in which the text area may be drawn offering a trade-off between speed and allowing all pixels of text to be seen even when they overlap other elements.

In single phase drawing (`SC_PHASES_ONE`) each run of characters in one style is drawn along with its background. If a character overhangs the end of a run, such as in "*V*_" where the "*V*" is in a different style from the "_", then this can cause the right hand side of the "*V*" to be overdrawn by the background of the "_" which cuts it off.

Single phase drawing is deprecated and should not be used by applications.

Two phase drawing (`SC_PHASES_TWO`) fixes this by drawing all the backgrounds of a line first and then drawing the text in transparent mode. Lines are drawn separately and no line will overlap another so any pixels that overlap into another line such as extreme ascenders and descenders on characters will be cut off. Two phase drawing may flicker more than single phase unless buffered drawing is on or the platform is naturally buffered. The default is for drawing to be two phase.

Multiple phase drawing (`SC_PHASES_MULTIPLE`) draws the whole area multiple times, once for each feature, building up the appearance in layers or phases. The coloured backgrounds for all lines are drawn before any text and then all the text is drawn in transparent mode over this combined background without clipping text to the line boundaries. This allows extreme ascenders and descenders to overflow into the adjacent lines. This mode is incompatible with buffered drawing and will act as `SC_PHASES_TWO` if buffered drawing is turned on. Multiple phase drawing is slower than two phase drawing. Setting the layout cache with [`SCI_SETLAYOUTCACHE(SC_CACHE_PAGE)`](LineWrapping.md#SCI_SETLAYOUTCACHE) or higher can ensure that multiple phase drawing is not significantly slower.

**SCI_SETTECHNOLOGY(int technology)** \
**SCI_GETTECHNOLOGY → int** \
The technology property allows choosing between different drawing APIs and options. On most platforms, the only choice is `SC_TECHNOLOGY_DEFAULT` (0). On Windows 7 or later, `SC_TECHNOLOGY_DIRECTWRITE` (1) performs higher quality antialiased drawing. The other choices in the following table are similar to `SC_TECHNOLOGY_DIRECTWRITE` but may work or be more efficient in some situations where `SC_TECHNOLOGY_DIRECTWRITE` fails or is slow.

| | | |
|---|---|---|
| `SC_TECHNOLOGY_DEFAULT` | 0 | Use older GDI API which is compatible with all versions of Windows including Windows Vista and XP. |
| `SC_TECHNOLOGY_DIRECTWRITE` | 1 | Use the Direct2D and DirectWrite APIs for higher quality antialiased drawing. |
| `SC_TECHNOLOGY_DIRECTWRITERETAIN` | 2 | Request that the frame is retained after being presented which may prevent drawing failures on some cards and drivers. |
| `SC_TECHNOLOGY_DIRECTWRITEDC` | 3 | Use DirectWrite to draw into a GDI DC. This mode may work for remote access sessions. |
| `SC_TECHNOLOGY_DIRECT_WRITE_1` | 4 | Use DirectWrite in a lower level way that manages graphics state more explicitly. |

On Win32, buffered drawing is set to a reasonable value for the technology: on for GDI and off for Direct2D as Direct2D performs its own buffering. This can be changed after setting technology with [SCI_SETBUFFEREDDRAW](#SCI_SETBUFFEREDDRAW).

When using DirectWrite, you can use [`SCI_SETFONTLOCALE`](StyleDefinition.md#SCI_SETFONTLOCALE) to set an appropriate font locale to draw text with expected language-dependent glyphs.

**SCI_SETFONTQUALITY(int fontQuality)** \
**SCI_GETFONTQUALITY → int** \
Manage font quality (antialiasing method). Currently, the following values are available on Windows: `SC_EFF_QUALITY_DEFAULT` (backward compatible), `SC_EFF_QUALITY_NON_ANTIALIASED`, `SC_EFF_QUALITY_ANTIALIASED`, `SC_EFF_QUALITY_LCD_OPTIMIZED`.

In case it is necessary to squeeze more options into this property, only a limited number of bits defined by `SC_EFF_QUALITY_MASK` (0xF) will be used for quality.

**SCI_SETCODEPAGE(int codePage)** \
**SCI_GETCODEPAGE → int** \
Scintilla supports UTF-8, Japanese, Chinese and Korean DBCS along with single byte encodings like Latin-1. UTF-8 (`SC_CP_UTF8`) is the default. Use this message with `codePage` set to the code page number to set Scintilla to use code page information to ensure multiple byte characters are treated as one character rather than multiple. This also stops the caret from moving between the bytes in a multi-byte character. Do not use this message to choose between different single byte character sets - use [SCI_STYLESETCHARACTERSET](StyleDefinition.md#SCI_STYLESETCHARACTERSET). Call with `codePage` set to zero to disable multi-byte support.

Code page `SC_CP_UTF8` (65001) sets Scintilla into Unicode mode with the document treated as a sequence of characters expressed in UTF-8. The text is converted to the platform's normal Unicode encoding before being drawn by the OS and thus can display Hebrew, Arabic, Cyrillic, and Han characters. Languages which can use two characters stacked vertically in one horizontal space, such as Thai, will mostly work but there are some issues where the characters are drawn separately leading to visual glitches. Bi-directional text is not supported.

Code page can be set to 65001 (UTF-8), 932 (Japanese Shift-JIS), 936 (Simplified Chinese GBK), 949 (Korean Unified Hangul Code), 950 (Traditional Chinese Big5), or 1361 (Korean Johab).

**SCI_SETIMEINTERACTION(int imeInteraction)** \
**SCI_GETIMEINTERACTION → int** \
When entering text in Chinese, Japanese, or Korean an Input Method Editor (IME) may be displayed. The IME may be an extra window appearing above Scintilla or may be displayed by Scintilla itself as text. On some platforms there is a choice between the two techniques. A windowed IME `SC_IME_WINDOWED` (0) may be more similar in appearance and behaviour to the IME in other applications. An inline IME `SC_IME_INLINE` (1) may work better with some Scintilla features such as rectangular and multiple selection, with IME interactions such as retrieve-surrounding or reconversion feature.

IME input method support

| IME input method | Windows | GTK | Qt | macOS |
|---|---|---|---|---|
| `SC_IME_WINDOWED` | ✓ | ✓ |  |  |
| `SC_IME_INLINE` | ✓ | ✓ | ✓ | ✓ |

IME interaction support

| IME interaction | Windows | GTK | Qt | macOS |
|---|---|---|---|---|
| Retrieve Surrounding | ✓ | ✓ | ✓ | ✓ |
| Reconversion | ✓ | ✓ | ✓ | ✓ |
| Delete Surrounding | ✓ | ✓ | ✓ | ✓ |

The windowed behaviour can be chosen with `SCI_SETIMEINTERACTION(SC_IME_WINDOWED)` and the inline behaviour with `SCI_SETIMEINTERACTION(SC_IME_INLINE)`. Scintilla may ignore this call in some cases. For example, the inline behaviour might only be supported for some languages.

When the inline IME mode is active, characters are added tentatively before being finalised and an [SCN_CHARADDED](Notifications.md#SCN_CHARADDED) notification (with `characterSource` set to `SC_CHARACTERSOURCE_TENTATIVE_INPUT`) is sent for each character.

**SCI_SETSCALETECHNIQUE(int technique)** \
**SCI_GETSCALETECHNIQUE → int** \
This setting changes the implementation of display scaling on some platforms.

| | | |
|---|---|---|
| `SCALE_TECHNIQUE_DEFAULT` | 0 | Default behaviour for the platform. |
| `SCALE_TECHNIQUE_PIXEL_ALIGNED` | 1 | Align top and bottom of lines to physical pixels and avoid 'seams' between background rectangles for fractional scaling. Implemented on Qt. This mode may be slower than the default. |

[These bidirectional features are experimental and incomplete.](ProvisionalMessages.md#ProvisionalMessages)

**SCI_SETBIDIRECTIONAL(int bidirectional)** \
**SCI_GETBIDIRECTIONAL → int** \
Some languages, like Arabic and Hebrew, are written from right to left instead of from left to right as English is. Documents that use multiple languages may contain both directions and this is termed "bidirectional". The default text direction may be right to left or left to right. Scintilla only correctly displays bidirectional text on some platforms. Currently, there is experimental support for bidirectional text on Win32 using DirectWrite and on macOS using Cocoa. Only UTF-8 documents will show bidirectional behaviour and only in `SC_BIDIRECTIONAL_L2R` mode. Some features, such as virtual space may not work with bidirectional text or may work only in some circumstances. `SC_BIDIRECTIONAL_R2L` may be implemented in the future.

There are additional processing and storage costs to bidirectional text. As some applications may not want to pay the costs, bidirectional support must be explicitly enabled by calling `SCI_SETBIDIRECTIONAL(SC_BIDIRECTIONAL_L2R)` (1) which chooses left to right as the default direction or `SCI_SETBIDIRECTIONAL(SC_BIDIRECTIONAL_R2L)` (2) for default right to left. On Win32, this should be done after setting the technology to `SC_TECHNOLOGY_DIRECTWRITE`, `SC_TECHNOLOGY_DIRECTWRITERETAIN`, or `SC_TECHNOLOGY_DIRECTWRITEDC`.

If the call succeeded `SCI_GETBIDIRECTIONAL` will return the same value otherwise `SC_BIDIRECTIONAL_DISABLED` (0) is returned.

Opaque selection drawing ([SCI_SETSELECTIONLAYER(SC_LAYER_BASE)](CaretAndSelectionStyles.md#SCI_SETSELECTIONLAYER)) is not supported in bidirectional mode. Use `SC_LAYER_UNDER_TEXT` or `SC_LAYER_OVER_TEXT` instead.

**SCI_GRABFOCUS** \
**SCI_SETFOCUS(bool focus)** \
**SCI_GETFOCUS → bool** \
Scintilla can be told to grab the focus with `SCI_GRABFOCUS`. This is needed more on GTK where focus handling is more complicated than on Windows.

The internal focus flag can be set with `SCI_SETFOCUS`. This is used by clients that have complex focus requirements such as having their own window that gets the real focus but with the need to indicate that Scintilla has the logical focus.

**SCI_SUPPORTSFEATURE(int feature) → bool** \
Different platforms support different features and `SCI_SUPPORTSFEATURE` can be used to check which are currently available. For example, on Win32, Direct2D supports drawing translucent lines but GDI does not so `SCI_SUPPORTSFEATURE(SC_SUPPORTS_TRANSLUCENT_STROKE)` will return 1 for Direct2D and 0 for GDI. Its possible that translucent line drawing will be implemented in a future revision to the GDI platform layer or will be implemented on particular Windows versions. This call allows applications to tailor their settings: perhaps displaying a box with translucent coloured fill on Direct2D but a hollow box on GDI.

The features that can be queried are:

| | | |
|---|---|---|
| `SC_SUPPORTS_LINE_DRAWS_FINAL` | 0 | Whether drawing a line draws its final position.<br> Only false on Win32 GDI. |
| `SC_SUPPORTS_PIXEL_DIVISIONS` | 1 | Are logical pixels larger than physical pixels?<br> Currently only true for macOS Cocoa with 'retina' displays.<br> When true, creating pixmaps at twice the resolution can produce clearer output with less blur. |
| `SC_SUPPORTS_FRACTIONAL_STROKE_WIDTH` | 2 | Can lines be drawn with fractional widths like 1.5 or 0.5 pixels? |
| `SC_SUPPORTS_TRANSLUCENT_STROKE` | 3 | Can translucent lines, polygons, ellipses, and text be drawn? |
| `SC_SUPPORTS_PIXEL_MODIFICATION` | 4 | Can individual pixels be modified? This is false for character cell platforms like curses. |
| `SC_SUPPORTS_THREAD_SAFE_MEASURE_WIDTHS` | 5 | Can text measurement be safely performed concurrently on multiple threads?<br> Currently only true for macOS Cocoa, DirectWrite on Win32, and GTK on X or Wayland. |
