# Line endings

Scintilla can handle the major line end conventions and, depending on settings and the current lexer also support additional Unicode line ends.

Scintilla can interpret any of the Macintosh (\r), Unix (\n) and Windows (\r\n) line ends. When the user presses the Enter key, one of these line end strings is inserted into the buffer. The default is \r\n in Windows and \n in Unix, but this can be changed with the `SCI_SETEOLMODE` message. You can also convert the entire document to one of these line endings with `SCI_CONVERTEOLS`. Finally, you can choose to display the line endings with `SCI_SETVIEWEOL`.

For the UTF-8 encoding, three additional Unicode line ends, Next Line (`NEL=U+0085`), Line Separator (`LS=U+2028`), and Paragraph Separator (`PS=U+2029`) may optionally be interpreted when Unicode line ends is turned on and the current lexer also supports Unicode line ends.

[SCI_SETEOLMODE(int eolMode)](#SCI_SETEOLMODE)

[SCI_GETEOLMODE → int](#SCI_GETEOLMODE)

[SCI_CONVERTEOLS(int eolMode)](#SCI_CONVERTEOLS)

[SCI_SETVIEWEOL(bool visible)](#SCI_SETVIEWEOL)

[SCI_GETVIEWEOL → bool](#SCI_GETVIEWEOL)

[SCI_GETLINEENDTYPESSUPPORTED → int](#SCI_GETLINEENDTYPESSUPPORTED)

[SCI_SETLINEENDTYPESALLOWED(int lineEndBitSet)](#SCI_SETLINEENDTYPESALLOWED)

[SCI_GETLINEENDTYPESALLOWED → int](#SCI_GETLINEENDTYPESALLOWED)

[SCI_GETLINEENDTYPESACTIVE → int](#SCI_GETLINEENDTYPESACTIVE)

**SCI_SETEOLMODE(int eolMode)** \
**SCI_GETEOLMODE → int** \
`SCI_SETEOLMODE` sets the characters that are added into the document when the user presses the Enter key. You can set `eolMode` to one of `SC_EOL_CRLF` (0), `SC_EOL_CR` (1), or `SC_EOL_LF` (2). The `SCI_GETEOLMODE` message retrieves the current state.

**SCI_CONVERTEOLS(int eolMode)** \
This message changes all the end of line characters in the document to match `eolMode`. Valid values are: `SC_EOL_CRLF` (0), `SC_EOL_CR` (1), or `SC_EOL_LF` (2).

**SCI_SETVIEWEOL(bool visible)** \
**SCI_GETVIEWEOL → bool** \
Normally, the end of line characters are hidden, but `SCI_SETVIEWEOL` allows you to display (or hide) them by setting `visible` `true` (or `false`). The visible rendering of the end of line characters is similar to `(CR)`, `(LF)`, or `(CR)(LF)`. `SCI_GETVIEWEOL` returns the current state.

**SCI_GETLINEENDTYPESSUPPORTED → int** \
`SCI_GETLINEENDTYPESSUPPORTED` reports the different types of line ends supported by the current lexer. This is a bit set although there is currently only a single choice with either `SC_LINE_END_TYPE_DEFAULT` (0) or `SC_LINE_END_TYPE_UNICODE` (1). These values are also used by the other messages concerned with Unicode line ends.

**SCI_SETLINEENDTYPESALLOWED(int lineEndBitSet)** \
**SCI_GETLINEENDTYPESALLOWED → int** \
By default, only the ASCII line ends are interpreted. Unicode line ends may be requested with `SCI_SETLINEENDTYPESALLOWED(SC_LINE_END_TYPE_UNICODE)` but this will be ineffective unless the lexer also allows you Unicode line ends. `SCI_GETLINEENDTYPESALLOWED` returns the current state.

**SCI_GETLINEENDTYPESACTIVE → int** \
`SCI_GETLINEENDTYPESACTIVE` reports the set of line ends currently interpreted by Scintilla. It is `SCI_GETLINEENDTYPESSUPPORTED & SCI_GETLINEENDTYPESALLOWED`.
