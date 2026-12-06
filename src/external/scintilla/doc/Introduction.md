# Introduction

The Windows version of Scintilla is a Windows Control. As such, its primary programming interface is through Windows messages. Early versions of Scintilla emulated much of the API defined by the standard Windows Edit and RichEdit controls but those APIs are now deprecated in favour of Scintilla's own, more consistent API. In addition to messages performing the actions of a normal Edit control, Scintilla allows control of syntax styling, folding, markers, autocompletion and call tips.

The GTK version also uses messages in a similar way to the Windows version. This is different to normal GTK practice but made it easier to implement rapidly.

Scintilla also builds with Cocoa on macOS and with Qt, and follows the conventions of those platforms.

Scintilla provides only limited experimental support on Windows for right-to-left languages like Arabic and Hebrew. While text in these languages may appear correct, interaction with this text may not work correctly as occurs with other editors.

This documentation describes the individual messages and notifications used by Scintilla. It does not describe how to link them together to form a useful editor. For now, the best way to work out how to develop using Scintilla is to see how SciTE uses it. SciTE exercises most of Scintilla's facilities.

There is a more type-safe binding of this API that can be used from C++. It is implemented in the ScintillaTypes.h, ScintillaMessages.h, ScintillaStructures.h, and ScintillaCall.h headers and call/ScintillaCall.cxx. The ScintillaTypes.h, ScintillaMessages.h, and ScintillaStructures.h headers can be used without ScintillaCall but ScintillaCall makes it easier to use the other headers by wrapping the messages in methods which also avoids much type casting. ScintillaCall throws Scintilla::Failure exceptions when a call fails.

In the descriptions that follow, the messages are described as function calls with zero, one or two arguments. These two arguments are the standard `wParam` and `lParam` familiar to Windows programmers. These parameters are integers that are large enough to hold pointers, and the return value is also an integer large enough to contain a pointer. Although the commands only use the arguments described, because all messages have two arguments whether Scintilla uses them or not, it is strongly recommended that any unused arguments are set to 0. This allows future enhancement of messages without the risk of breaking existing code. Common argument types are:

| | |
|---|---|
| `bool` | Arguments expect the values 0 for `false` and 1 for `true`. |
| `int` | Arguments are 32-bit or 64-bit signed integers depending on the platform. Equivalent to `intptr_t`. |
| `position` | Positions and lengths in document. Equivalent to `intptr_t`. |
| `line` | A line number in the document. Equivalent to `intptr_t`. |
| `pixels` | A graphical position or dimension in pixels. Equivalent to `int`, Depending on platform and settings, may be physical pixels or scaled logical pixels. |
| `const char *` | Arguments point at text that is being passed to Scintilla but not modified. The text may be zero terminated or another argument may specify the character count, the description will make this clear. |
| `char *` | Arguments point at text buffers that Scintilla will fill with text. In some cases, another argument will tell Scintilla the buffer size. In others, you must make sure that the buffer is big enough to hold the requested text. If a NULL pointer (0) is passed then, for SCI_* calls, the length that should be allocated, not including any terminating NUL, is returned. Some calls (marked "NUL-terminated") add a NUL character to the result but other calls do not: to generically handle both types, allocate one more byte than indicated and set it to NUL. |
| `pointer` | A memory address. In some cases this is a pointer to a sequence of char inside Scintilla that will only be available for a limited period. Equivalent to void *. |
| `colour` | Colours are set using the RGB format (Red, Green, Blue). The intensity of each colour is set in the range 0 to 255. If you have three such intensities, they are combined as: red \| (green << 8) \| (blue << 16). If you set all intensities to 255, the colour is white. If you set all intensities to 0, the colour is black. When you set a colour, you are making a request. What you will get depends on the capabilities of the system and the current screen mode. |
| `colouralpha` | Colours are set using the RGBA format (Red, Green, Blue, Alpha). This is similar to [colour](#colour) but with a byte of [alpha](#alpha) added. They are combined as: red \| (green << 8) \| (blue << 16) \| (alpha << 24). Fully opaque uses an alpha of 255. |
| `alpha` | Translucency is set using an alpha value. Alpha ranges from 0 (`SC_ALPHA_TRANSPARENT`) which is completely transparent to 255 (`SC_ALPHA_OPAQUE`) which is opaque. Previous versions used the value 256 (`SC_ALPHA_NOALPHA`) to indicate that drawing was to be performed opaquely on the base layer. This is now discouraged and code should use the `…LAYER…` methods to choose the layer. |
| `<unused>` | This is an unused argument. Setting it to 0 will ensure compatibility with future enhancements. |
