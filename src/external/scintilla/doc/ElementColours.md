# Element colours

The colours of some visual elements can be changed with these methods. The available elements often have a defined default colour, sometimes from the system but also from Scintilla. There may be a range of colours and setting an element colour overrides these colours.

[`SCI_SETELEMENTCOLOUR(int element, colouralpha colourElement)`](#SCI_SETELEMENTCOLOUR) \
[`SCI_GETELEMENTCOLOUR(int element) → colouralpha`](#SCI_GETELEMENTCOLOUR) \
[`SCI_RESETELEMENTCOLOUR(int element)`](#SCI_RESETELEMENTCOLOUR) \
[`SCI_GETELEMENTISSET(int element) → bool`](#SCI_GETELEMENTISSET) \
[`SCI_GETELEMENTALLOWSTRANSLUCENT(int element) → bool`](#SCI_GETELEMENTALLOWSTRANSLUCENT) \
[`SCI_GETELEMENTBASECOLOUR(int element) → colouralpha`](#SCI_GETELEMENTBASECOLOUR)

**SCI_SETELEMENTCOLOUR(int element, [colouralpha](Introduction.md#colouralpha) colourElement)** \
**SCI_GETELEMENTCOLOUR(int element) → colouralpha** \
This changes the colour of the indicated visual element overriding any current colour. If the element supports translucency, then the alpha portion of the value is used. An opaque alpha value (0xff) should always be included when an opaque colour is desired as the value 0 is completely transparent and thus invisible.

**SCI_RESETELEMENTCOLOUR(int element)** \
This removes the element colour returning to the default colour or set of colours.

**SCI_GETELEMENTISSET(int element) → bool** \
Returns true when an element colour has been set. When false indicates that a default colour or set of colours is displayed.

**SCI_GETELEMENTALLOWSTRANSLUCENT(int element) → bool** \
Returns true when the element currently allows translucent drawing when an alpha component is included. This may change based on circumstances - different platforms or graphics technologies may implement translucency and newer versions of Scintilla may implement translucency for elements that did not previously support it.

**SCI_GETELEMENTBASECOLOUR(int element) → colouralpha** \
Returns the default colour of an element. This may be a value defined by Scintilla or it may be derived from the operating system or platform. Which values are set from the operating system may differ between operating systems and operating system versions. When undefined the return value is 0 which is equivalent to completely transparent black. These colours may be useful when defining styles with similarities such as synthesizing dark mode styles that use the same colours as the system

On Win32, autocompletion list colours like `SC_ELEMENT_LIST` are currently provided by the platform layer and on Cocoa, selection background colours like `SC_ELEMENT_SELECTION_BACK` are provided.

| `SC_ELEMENT_`* | Value | Translucent? | Active | Base | Description |
|---|---|---|---|---|---|
| `SC_ELEMENT_LIST` | 0 | Opaque | Win32 | Win32 | Text colour in autocompletion lists |
| `SC_ELEMENT_LIST_BACK` | 1 | Opaque | Win32 | Win32 | Background colour of autocompletion lists |
| `SC_ELEMENT_LIST_SELECTED` | 2 | Opaque | Win32 | Win32 | Text colour of selected item in autocompletion lists |
| `SC_ELEMENT_LIST_SELECTED_BACK` | 3 | Opaque | Win32 | Win32 | Background colour of selected item in autocompletion lists |
| `SC_ELEMENT_SELECTION_TEXT` | 10 | Translucent | All |  | Text colour of main selection |
| `SC_ELEMENT_SELECTION_BACK` | 11 | Translucent | All | Cocoa | Background colour of main selection |
| `SC_ELEMENT_SELECTION_ADDITIONAL_TEXT` | 12 | Translucent | All |  | Text colour of additional selections |
| `SC_ELEMENT_SELECTION_ADDITIONAL_BACK` | 13 | Translucent | All | Cocoa | Background colour of additional selections |
| `SC_ELEMENT_SELECTION_SECONDARY_TEXT` | 14 | Translucent | All |  | Text colour of selections when another window contains the primary selection |
| `SC_ELEMENT_SELECTION_SECONDARY_BACK` | 15 | Translucent | All |  | Background colour of selections when another window contains the primary selection |
| `SC_ELEMENT_SELECTION_INACTIVE_TEXT` | 16 | Translucent | All |  | Text colour of selections when another window has focus |
| `SC_ELEMENT_SELECTION_INACTIVE_BACK` | 17 | Translucent | All | Cocoa | Background colour of selections when another window has focus |
| `SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_TEXT` | 18 | Translucent | All |  | Text colour of additional selections when another window has focus |
| `SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_BACK` | 19 | Translucent | All |  | Background colour of additional selections when another window has focus |
| `SC_ELEMENT_CARET` | 40 | Translucent | All |  | Colour of caret for main selection |
| `SC_ELEMENT_CARET_ADDITIONAL` | 41 | Translucent | All |  | Colour of caret for additional selections |
| `SC_ELEMENT_CARET_LINE_BACK` | 50 | Translucent | All |  | Colour of caret line background |
| `SC_ELEMENT_WHITE_SPACE` | 60 | Translucent | All |  | Colour of visible white space |
| `SC_ELEMENT_WHITE_SPACE_BACK` | 61 | Opaque | All |  | Colour of visible white space background |
| `SC_ELEMENT_HOT_SPOT_ACTIVE` | 70 | Translucent | All |  | Text colour of active hot spot |
| `SC_ELEMENT_HOT_SPOT_ACTIVE_BACK` | 71 | Opaque | All |  | Background colour of active hot spot |
| `SC_ELEMENT_FOLD_LINE` | 80 | Translucent | All |  | Colour of fold lines |
| `SC_ELEMENT_HIDDEN_LINE` | 81 | Translucent | All |  | Colour of line drawn to show there are lines hidden at that point |
