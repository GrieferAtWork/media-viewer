# Lexer Objects

Lexers are programmed as objects that implement the ILexer5 interface and that interact with the document they are lexing through the IDocument interface. Previously lexers were defined by providing lexing and folding functions but creating an object to handle the interaction of a lexer with a document allows the lexer to store state information that can be used during lexing. For example a C++ lexer may store a set of preprocessor definitions or variable declarations and style these depending on their role.

ILexer4 is extended with the ILexer5 interface to support use of Lexilla.

A set of helper classes allows older lexers defined by functions to be used in Scintilla.

### ILexer4

class ILexer4 { \
public: \
virtual int SCI_METHOD Version() const = 0; \
virtual void SCI_METHOD Release() = 0; \
virtual const char * SCI_METHOD PropertyNames() = 0; \
virtual int SCI_METHOD PropertyType(const char *name) = 0; \
virtual const char * SCI_METHOD DescribeProperty(const char *name) = 0; \
virtual Sci_Position SCI_METHOD PropertySet(const char *key, const char *val) = 0; \
virtual const char * SCI_METHOD DescribeWordListSets() = 0; \
virtual Sci_Position SCI_METHOD WordListSet(int n, const char *wl) = 0; \
virtual void SCI_METHOD Lex(Sci_PositionU startPos, Sci_Position lengthDoc, int initStyle, IDocument *pAccess) = 0; \
virtual void SCI_METHOD Fold(Sci_PositionU startPos, Sci_Position lengthDoc, int initStyle, IDocument *pAccess) = 0; \
virtual void * SCI_METHOD PrivateCall(int operation, void *pointer) = 0; \
virtual int SCI_METHOD LineEndTypesSupported() = 0; \
virtual int SCI_METHOD AllocateSubStyles(int styleBase, int numberStyles) = 0; \
virtual int SCI_METHOD SubStylesStart(int styleBase) = 0; \
virtual int SCI_METHOD SubStylesLength(int styleBase) = 0; \
virtual int SCI_METHOD StyleFromSubStyle(int subStyle) = 0; \
virtual int SCI_METHOD PrimaryStyleFromStyle(int style) = 0; \
virtual void SCI_METHOD FreeSubStyles() = 0; \
virtual void SCI_METHOD SetIdentifiers(int style, const char *identifiers) = 0; \
virtual int SCI_METHOD DistanceToSecondaryStyles() = 0; \
virtual const char * SCI_METHOD GetSubStyleBases() = 0; \
virtual int SCI_METHOD NamedStyles() = 0; \
virtual const char * SCI_METHOD NameOfStyle(int style) = 0; \
virtual const char * SCI_METHOD TagsOfStyle(int style) = 0; \
virtual const char * SCI_METHOD DescriptionOfStyle(int style) = 0; \
};

### ILexer5

class ILexer5 : public ILexer4 { \
public: \
virtual const char * SCI_METHOD GetName() = 0; \
virtual int SCI_METHOD  GetIdentifier() = 0; \
virtual const char * SCI_METHOD PropertyGet(const char *key) = 0; \
};

The types `Sci_Position` and `Sci_PositionU` are used for positions and line numbers in the document. 64-bit builds define these as 64-bit types to allow documents larger than 2 GB.

Methods that return strings as `const char *` are not required to maintain separate allocations indefinitely: lexer implementations may own a single buffer that is reused for each call. Callers should make an immediate copy of returned strings.

The return values from PropertySet and WordListSet are used to indicate whether the change requires performing lexing or folding over any of the document. It is the position at which to restart lexing and folding or -1 if the change does not require any extra work on the document. A simple approach is to return 0 if there is any possibility that a change requires lexing the document again while an optimisation could be to remember where a setting first affects the document and return that position.

`Version` returns an enumerated value specifying which version of the interface is implemented: `lvRelease5` for `ILexer5` and `lvRelease4` for `ILexer4`. `ILexer5` must be provided for Scintilla version 5.0 or later.

`Release` is called to destroy the lexer object.

`PrivateCall` allows for direct communication between the application and a lexer. An example would be where an application maintains a single large data structure containing symbolic information about system headers (like Windows.h) and provides this to the lexer where it can be applied to each document. This avoids the costs of constructing the system header information for each document. This is invoked with the `SCI_PRIVATELEXERCALL` API.

`Fold` is called with the exact range that needs folding. Previously, lexers were called with a range that started one line before the range that needs to be folded as this allowed fixing up the last line from the previous folding. The new approach allows the lexer to decide whether to backtrack or to handle this more efficiently.

`AllocateSubStyles` returns a negative number when more substyles are requested than is available.

`NamedStyles`, `NameOfStyle`, `TagsOfStyle`, and `DescriptionOfStyle` are used to provide information on the set of styles used by this lexer. `NameOfStyle` is the C-language identifier like "`SCE_LUA_COMMENT`". `TagsOfStyle` is a set of tags describing the style in a standardized way like "`literal string multiline raw`". A set of common tags and conventions for combining them is [described here](StyleMetadata.html). `DescriptionOfStyle` is an English description of the style like "`Function or method name definition`".

`GetName` and `GetIdentifier` may be called to discover the identity of a lexer and be used to implement [SCI_GETLEXERLANGUAGE](Lexer.md#SCI_GETLEXERLANGUAGE) and [SCI_GETLEXER](Lexer.md#SCI_GETLEXER).

`PropertyGet` may be called to discover the value of a property stored by a lexer and be used to implement [SCI_GETPROPERTY](Lexer.md#SCI_GETPROPERTY).

### IDocument

class IDocument { \
public: \
virtual int SCI_METHOD Version() const = 0; \
virtual void SCI_METHOD SetErrorStatus(int status) = 0; \
virtual Sci_Position SCI_METHOD Length() const = 0; \
virtual void SCI_METHOD GetCharRange(char *buffer, Sci_Position position, Sci_Position lengthRetrieve) const = 0; \
virtual char SCI_METHOD StyleAt(Sci_Position position) const = 0; \
virtual Sci_Position SCI_METHOD LineFromPosition(Sci_Position position) const = 0; \
virtual Sci_Position SCI_METHOD LineStart(Sci_Position line) const = 0; \
virtual int SCI_METHOD GetLevel(Sci_Position line) const = 0; \
virtual int SCI_METHOD SetLevel(Sci_Position line, int level) = 0; \
virtual int SCI_METHOD GetLineState(Sci_Position line) const = 0; \
virtual int SCI_METHOD SetLineState(Sci_Position line, int state) = 0; \
virtual void SCI_METHOD StartStyling(Sci_Position position) = 0; \
virtual bool SCI_METHOD SetStyleFor(Sci_Position length, char style) = 0; \
virtual bool SCI_METHOD SetStyles(Sci_Position length, const char *styles) = 0; \
virtual void SCI_METHOD DecorationSetCurrentIndicator(int indicator) = 0; \
virtual void SCI_METHOD DecorationFillRange(Sci_Position position, int value, Sci_Position fillLength) = 0; \
virtual void SCI_METHOD ChangeLexerState(Sci_Position start, Sci_Position end) = 0; \
virtual int SCI_METHOD CodePage() const = 0; \
virtual bool SCI_METHOD IsDBCSLeadByte(char ch) const = 0; \
virtual const char * SCI_METHOD BufferPointer() = 0; \
virtual int SCI_METHOD GetLineIndentation(Sci_Position line) = 0; \
virtual Sci_Position SCI_METHOD LineEnd(Sci_Position line) const = 0; \
virtual Sci_Position SCI_METHOD GetRelativePosition(Sci_Position positionStart, Sci_Position characterOffset) const = 0; \
virtual int SCI_METHOD GetCharacterAndWidth(Sci_Position position, Sci_Position *pWidth) const = 0; \
};

Scintilla tries to minimize the consequences of modifying text to only relex and redraw the line of the change where possible. Lexer objects contain their own private extra state which can affect later lines. For example, if the C++ lexer is greying out inactive code segments then changing the statement `#define BEOS 0` to `#define BEOS 1` may require restyling and redisplaying later parts of the document. The lexer can call `ChangeLexerState` to signal to the document that it should relex and display more.

For `StartStyling` the mask argument has no effect. It was used in version 3.4.2 and earlier.

`SetErrorStatus` is used to notify the document of exceptions. Exceptions should not be thrown over build boundaries as the two sides may be built with different compilers or incompatible exception options.

To allow lexers to determine the end position of a line and thus more easily support Unicode line ends `IDocument` includes `LineEnd` which should be used rather than testing for specific line end characters.

`GetRelativePosition` navigates the document by whole characters, returning `INVALID_POSITION` for movement beyond the start and end of the document.

`GetCharacterAndWidth` provides a standard conversion from UTF-8 bytes to a UTF-32 character or from DBCS to a 16 bit value. Bytes in invalid UTF-8 are reported individually with values 0xDC80+byteValue, which are not valid Unicode code points. The `pWidth` argument can be NULL if the caller does not need to know the number of bytes in the character.

The `ILexer5` and `IDocument` interfaces may be expanded in the future with extended versions (`ILexer6`...). The `Version` method indicates which interface is implemented and thus which methods may be called.
