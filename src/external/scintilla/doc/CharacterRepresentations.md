# Character representations

Some characters, such as control characters and invalid bytes, do not have a visual glyph or use a glyph that is hard to distinguish.

Control characters (characters with codes less than 32, or between 128 and 159 in some encodings) are displayed by Scintilla using their mnemonics inverted in a rounded rectangle. These mnemonics come from the early days of signalling, though some are still used (LF = Line Feed, BS = Back Space, CR = Carriage Return, for example).

For the low 'C0' values: "NUL", "SOH", "STX", "ETX", "EOT", "ENQ", "ACK", "BEL", "BS", "HT", "LF", "VT", "FF", "CR", "SO", "SI", "DLE", "DC1", "DC2", "DC3", "DC4", "NAK", "SYN", "ETB", "CAN", "EM", "SUB", "ESC", "FS", "GS", "RS", "US".

For the high 'C1' values: "PAD", "HOP", "BPH", "NBH", "IND", "NEL", "SSA", "ESA", "HTS", "HTJ", "VTS", "PLD", "PLU", "RI", "SS2", "SS3", "DCS", "PU1", "PU2", "STS", "CCH", "MW", "SPA", "EPA", "SOS", "SGCI", "SCI", "CSI", "ST", "OSC", "PM", "APC".

Invalid bytes are shown in a similar way with an 'x' followed by their value in hexadecimal, like "xFE".

[`SCI_SETREPRESENTATION(const char *encodedCharacter, const char *representation)`](#SCI_SETREPRESENTATION) \
[`SCI_GETREPRESENTATION(const char *encodedCharacter, char *representation) → int`](#SCI_GETREPRESENTATION) \
[`SCI_CLEARREPRESENTATION(const char *encodedCharacter)`](#SCI_CLEARREPRESENTATION) \
[`SCI_CLEARALLREPRESENTATIONS`](#SCI_CLEARALLREPRESENTATIONS) \
[`SCI_SETREPRESENTATIONAPPEARANCE(const char *encodedCharacter, int appearance)`](#SCI_SETREPRESENTATIONAPPEARANCE) \
[`SCI_GETREPRESENTATIONAPPEARANCE(const char *encodedCharacter) → int`](#SCI_GETREPRESENTATIONAPPEARANCE) \
[`SCI_SETREPRESENTATIONCOLOUR(const char *encodedCharacter, colouralpha colour)`](#SCI_SETREPRESENTATIONCOLOUR) \
[`SCI_GETREPRESENTATIONCOLOUR(const char *encodedCharacter) → colouralpha`](#SCI_GETREPRESENTATIONCOLOUR) \
[`SCI_SETCONTROLCHARSYMBOL(int symbol)`](#SCI_SETCONTROLCHARSYMBOL) \
[`SCI_GETCONTROLCHARSYMBOL → int`](#SCI_GETCONTROLCHARSYMBOL)

**SCI_SETREPRESENTATION(const char *encodedCharacter, const char *representation)** \
**SCI_GETREPRESENTATION(const char *encodedCharacter, char *representation NUL-terminated) → int** \
**SCI_CLEARREPRESENTATION(const char *encodedCharacter)** \
Any character, including those normally displayed as mnemonics may be represented by a Unicode string inverted in a rounded rectangle.

For example, the Ohm sign Ω U+2126 looks very similar to the Greek Omega character Ω U+03C9 so, for the UTF-8 encoding, to distinguish the Ohm sign as "U+2126 Ω" this call could be made: `SCI_SETREPRESENTATION("\xe2\x84\xa6", "U+2126 \xe2\x84\xa6")`

The `encodedCharacter` parameter is a NUL-terminated string of the bytes for one character in the current encoding. This can not be used to set a representation for multiple-character strings.

The `representation` parameter is a NUL-terminated UTF-8 string with a maximum length of 200 bytes.

One exception to the single character restriction is that the two character sequence "\r\n" (Carriage Return + Line Feed) can have a representation that is visible in line end viewing ([SCI_SETVIEWEOL](LineEndings.md#SCI_SETVIEWEOL)) mode. If there is no representation for "\r\n" then the individual '\r' and '\n' representations will be seen.

The NUL (0) character is a special case since the `encodedCharacter` parameter is NUL terminated, the NUL character is specified as an empty string.

For UTF-8 and DBCS code pages, clear representation for single byte ≥ 128 may cause unexpected behaviour.

**SCI_CLEARALLREPRESENTATIONS** \
Reset representations to defaults with `SCI_CLEARALLREPRESENTATIONS`.

**SCI_SETREPRESENTATIONAPPEARANCE(const char *encodedCharacter, int appearance)** \
**SCI_GETREPRESENTATIONAPPEARANCE(const char *encodedCharacter) → int** \
The appearance may be changed using these flags. If a colour is set and the appearance is set without `SC_REPRESENTATION_COLOUR` then the representation will show in the colour of the underlying text.

| | | |
|---|---|---|
| `SC_REPRESENTATION_PLAIN` | 0 | Draw the representation text with no decorations. |
| `SC_REPRESENTATION_BLOB` | 1 | Draw the representation text inverted in a rounded rectangle. This is the default appearance. |
| `SC_REPRESENTATION_COLOUR` | 0x10 | Draw the representation in the colour set with [SCI_SETREPRESENTATIONCOLOUR](#SCI_SETREPRESENTATIONCOLOUR) instead of in the colour of the style of the text being represented. |

**SCI_SETREPRESENTATIONCOLOUR(const char *encodedCharacter, colouralpha colour)** \
**SCI_GETREPRESENTATIONCOLOUR(const char *encodedCharacter) → colouralpha** \
The colour and translucency of a representation may be set.

**SCI_SETCONTROLCHARSYMBOL(int symbol)** \
**SCI_GETCONTROLCHARSYMBOL → int** \
The mnemonics may be replaced by a nominated symbol with an ASCII code in the range 32 to 255. If you set a symbol value less than 32, all control characters are displayed as mnemonics. The symbol you set is rendered in the font of the style set for the character. You can read back the current symbol with the `SCI_GETCONTROLCHARSYMBOL` message. The default symbol value is 0.
