# Lexilla

For Scintilla 5.0, lexers have been split off into a separate [Lexilla](Lexilla.html) library. Scintilla is responsible for the GUI and calling lexers with Lexilla providing the lexers.

Lexilla is built as both a shared library and static library and applications may choose to link to one or the other.

See the [Lexilla documentation](LexillaDoc.html) for instructions on building and using Lexilla.

Lexilla follows the external lexer protocol so can be loaded by applications that support this. As the protocol only supports object lexers, an additional function `CreateLexer(const char *name)` is exposed which will create a lexer object (ILexer5 *) for any object lexer or function lexer.

Lexer libraries that provide the same functions as Lexilla may provide lexers for use by Scintilla, augmenting or replacing those provided by Lexilla.

A lexer created by Lexilla may be used in Scintilla by calling [SCI_SETILEXER](Lexer.md#SCI_SETILEXER).
