# Tabs and Indentation Guides

Indentation (the white space at the start of a line) is often used by programmers to clarify program structure and in some languages, for example Python, it may be part of the language syntax. Tabs are normally used in editors to insert a tab character or to pad text with spaces up to the next tab.

When Scintilla is laying out a section of text, text after a tab character will usually be displayed at the next multiple of TABWIDTH columns from the left. However, it is also possible to explicitly set tabstops in pixels for each line.

Scintilla can be set to treat tab and backspace in the white space at the start of a line in a special way: inserting a tab indents the line to the next indent position rather than just inserting a tab at the current character position and backspace unindents the line rather than deleting a character. Scintilla can also display indentation guides (vertical lines) to help you to generate code.

[`SCI_SETTABWIDTH(int tabWidth)`](#SCI_SETTABWIDTH) \
[`SCI_GETTABWIDTH → int`](#SCI_GETTABWIDTH) \
[`SCI_SETTABMINIMUMWIDTH(pixels pixels)`](#SCI_SETTABMINIMUMWIDTH) \
[`SCI_GETTABMINIMUMWIDTH → pixels`](#SCI_GETTABMINIMUMWIDTH) \
[`SCI_CLEARTABSTOPS(line line)`](#SCI_CLEARTABSTOPS) \
[`SCI_ADDTABSTOP(line line, int x)`](#SCI_ADDTABSTOP) \
[`SCI_GETNEXTTABSTOP(line line, int x) → int`](#SCI_GETNEXTTABSTOP) \
[`SCI_SETUSETABS(bool useTabs)`](#SCI_SETUSETABS) \
[`SCI_GETUSETABS → bool`](#SCI_GETUSETABS) \
[`SCI_SETINDENT(int indentSize)`](#SCI_SETINDENT) \
[`SCI_GETINDENT → int`](#SCI_GETINDENT) \
[`SCI_SETTABINDENTS(bool tabIndents)`](#SCI_SETTABINDENTS) \
[`SCI_GETTABINDENTS → bool`](#SCI_GETTABINDENTS) \
[`SCI_SETBACKSPACEUNINDENTS(bool bsUnIndents)`](#SCI_SETBACKSPACEUNINDENTS) \
[`SCI_GETBACKSPACEUNINDENTS → bool`](#SCI_GETBACKSPACEUNINDENTS) \
[`SCI_SETLINEINDENTATION(line line, int indentation)`](#SCI_SETLINEINDENTATION) \
[`SCI_GETLINEINDENTATION(line line) → int`](#SCI_GETLINEINDENTATION) \
[`SCI_GETLINEINDENTPOSITION(line line) → position`](#SCI_GETLINEINDENTPOSITION) \
[`SCI_SETINDENTATIONGUIDES(int indentView)`](#SCI_SETINDENTATIONGUIDES) \
[`SCI_GETINDENTATIONGUIDES → int`](#SCI_GETINDENTATIONGUIDES) \
[`SCI_SETHIGHLIGHTGUIDE(position column)`](#SCI_SETHIGHLIGHTGUIDE) \
[`SCI_GETHIGHLIGHTGUIDE → position`](#SCI_GETHIGHLIGHTGUIDE)

**SCI_SETTABMINIMUMWIDTH(pixels pixels)** \
**SCI_GETTABMINIMUMWIDTH → pixels** \
`SCI_SETTABMINIMUMWIDTH` sets the minimum size of a tab in pixels to ensure that the tab can be seen. The default value is 2. This is particularly useful with proportional fonts with fractional widths where the character before the tab may end a fraction of a pixel before a tab stop, causing the tab to only be a fraction of a pixel wide without this setting. Where displaying a miniaturized version of the document, setting this to 0 may make the miniaturized version lay out more like the normal size version.

**SCI_SETTABWIDTH(int tabWidth)** \
**SCI_GETTABWIDTH → int** \
`SCI_SETTABWIDTH` sets the size of a tab as a multiple of the size of a space character in `STYLE_DEFAULT`. The default tab width is 8 characters. There are no limits on tab sizes, but values less than 1 or large values may have undesirable effects.

**SCI_CLEARTABSTOPS(line line)** \
**SCI_ADDTABSTOP(line line, int x)** \
**SCI_GETNEXTTABSTOP(line line, int x) → int** \
`SCI_CLEARTABSTOPS` clears explicit tabstops on a line. `SCI_ADDTABSTOP` adds an explicit tabstop at the specified distance from the left (in pixels), and `SCI_GETNEXTTABSTOP` gets the next explicit tabstop position set after the given x position, or zero if there aren't any. Changing tab stops produces a [SC_MOD_CHANGETABSTOPS](Notifications.md#SC_MOD_CHANGETABSTOPS) notification.

**SCI_SETUSETABS(bool useTabs)** \
**SCI_GETUSETABS → bool** \
`SCI_SETUSETABS` determines whether indentation should be created out of a mixture of tabs and spaces or be based purely on spaces. Set `useTabs` to `false` (0) to create all tabs and indents out of spaces. The default is `true`. You can use [`SCI_GETCOLUMN`](Information.md#SCI_GETCOLUMN) to get the column of a position taking the width of a tab into account.

**SCI_SETINDENT(int indentSize)** \
**SCI_GETINDENT → int** \
`SCI_SETINDENT` sets the size of indentation in terms of the width of a space in [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition). If you set a width of 0, the indent size is the same as the tab size. There are no limits on indent sizes, but values less than 0 or large values may have undesirable effects.

**SCI_SETTABINDENTS(bool tabIndents)** \
**SCI_GETTABINDENTS → bool** \
**SCI_SETBACKSPACEUNINDENTS(bool bsUnIndents)** \
**SCI_GETBACKSPACEUNINDENTS → bool**

Inside indentation white space, the tab and backspace keys can be made to indent and unindent rather than insert a tab character or delete a character with the `SCI_SETTABINDENTS` and `SCI_SETBACKSPACEUNINDENTS` functions.

**SCI_SETLINEINDENTATION(line line, int indentation)** \
**SCI_GETLINEINDENTATION(line line) → int** \
The amount of indentation on a line can be discovered and set with `SCI_GETLINEINDENTATION` and `SCI_SETLINEINDENTATION`. The indentation is measured in character columns, which correspond to the width of space characters.

**SCI_GETLINEINDENTPOSITION(line line) → position** \
This returns the position at the end of indentation of a line.

**SCI_SETINDENTATIONGUIDES(int indentView)** \
**SCI_GETINDENTATIONGUIDES → int** \
Indentation guides are dotted vertical lines that appear within indentation white space every indent size columns. They make it easy to see which constructs line up especially when they extend over multiple pages. Style [`STYLE_INDENTGUIDE`](StyleDefinition.md#StyleDefinition) (37) is used to specify the foreground and background colour of the indentation guides.

There are 4 indentation guide views. SC_IV_NONE turns the feature off but the other 3 states determine how far the guides appear on empty lines.

| | |
|---|---|
| `SC_IV_NONE` | No indentation guides are shown. |
| `SC_IV_REAL` | Indentation guides are shown inside real indentation white space. |
| `SC_IV_LOOKFORWARD` | Indentation guides are shown beyond the actual indentation up to the level of the next non-empty line. If the previous non-empty line was a fold header then indentation guides are shown for one more level of indent than that line. This setting is good for Python. |
| `SC_IV_LOOKBOTH` | Indentation guides are shown beyond the actual indentation up to the level of the next non-empty line or previous non-empty line whichever is the greater. This setting is good for most languages. |

**SCI_SETHIGHLIGHTGUIDE(position column)** \
**SCI_GETHIGHLIGHTGUIDE → position** \
When brace highlighting occurs, the indentation guide corresponding to the braces may be highlighted with the brace highlighting style, [`STYLE_BRACELIGHT`](StyleDefinition.md#StyleDefinition) (34). Set `column` to 0 to cancel this highlight.
