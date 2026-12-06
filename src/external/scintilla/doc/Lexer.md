# Lexer

To style files in different languages, different 'lexers' are used. These are objects that are called by Scintilla with a range of text and some context information and which then set styles and folding information for that range. Lexers for Scintilla are now provided by the [Lexilla](Lexilla.html) project. Before 5.0, lexers were built into most versions of Scintilla.

[SCI_GETLEXER → int](#SCI_GETLEXER)

[SCI_GETLEXERLANGUAGE(<unused>, char *language) → int](#SCI_GETLEXERLANGUAGE)

[SCI_SETILEXER(<unused>, pointer ilexer)](#SCI_SETILEXER)

[SCI_COLOURISE(position start, position end)](#SCI_COLOURISE)

[SCI_CHANGELEXERSTATE(position start, position end) → int](#SCI_CHANGELEXERSTATE)

[SCI_PROPERTYNAMES(<unused>, char *names) → int](#SCI_PROPERTYNAMES)

[SCI_PROPERTYTYPE(const char *name) → int](#SCI_PROPERTYTYPE)

[SCI_DESCRIBEPROPERTY(const char *name, char *description) → int](#SCI_DESCRIBEPROPERTY)

[SCI_SETPROPERTY(const char *key, const char *value)](#SCI_SETPROPERTY)

[SCI_GETPROPERTY(const char *key, char *value) → int](#SCI_GETPROPERTY)

[SCI_GETPROPERTYEXPANDED(const char *key, char *value) → int](#SCI_GETPROPERTYEXPANDED)

[SCI_GETPROPERTYINT(const char *key, int defaultValue) → int](#SCI_GETPROPERTYINT)

[SCI_DESCRIBEKEYWORDSETS(<unused>, char *descriptions) → int](#SCI_DESCRIBEKEYWORDSETS)

[SCI_SETKEYWORDS(int keyWordSet, const char *keyWords)](#SCI_SETKEYWORDS)

[SCI_GETSUBSTYLEBASES(<unused>, char *styles) → int](#SCI_GETSUBSTYLEBASES)

[SCI_DISTANCETOSECONDARYSTYLES → int](#SCI_DISTANCETOSECONDARYSTYLES)

[SCI_ALLOCATESUBSTYLES(int styleBase, int numberStyles) → int](#SCI_ALLOCATESUBSTYLES)

[SCI_FREESUBSTYLES](#SCI_FREESUBSTYLES)

[SCI_GETSUBSTYLESSTART(int styleBase) → int](#SCI_GETSUBSTYLESSTART)

[SCI_GETSUBSTYLESLENGTH(int styleBase) → int](#SCI_GETSUBSTYLESLENGTH)

[SCI_GETSTYLEFROMSUBSTYLE(int subStyle) → int](#SCI_GETSTYLEFROMSUBSTYLE)

[SCI_GETPRIMARYSTYLEFROMSTYLE(int style) → int](#SCI_GETPRIMARYSTYLEFROMSTYLE)

[SCI_SETIDENTIFIERS(int style, const char *identifiers)](#SCI_SETIDENTIFIERS)

[SCI_PRIVATELEXERCALL(int operation, pointer pointer) → pointer](#SCI_PRIVATELEXERCALL)

[SCI_GETNAMEDSTYLES → int](#SCI_GETNAMEDSTYLES)

[SCI_NAMEOFSTYLE(int style, char *name) → int](#SCI_NAMEOFSTYLE)

[SCI_TAGSOFSTYLE(int style, char *tags) → int](#SCI_TAGSOFSTYLE)

[SCI_DESCRIPTIONOFSTYLE(int style, char *description) → int](#SCI_DESCRIPTIONOFSTYLE)

**SCI_GETLEXER → int** \
You can retrieve an integer lexer ID for the current lexer from the `SCLEX_*` enumeration in `SciLexer.h`. Some lexers may not have a lexer ID, just a lexer name in which case 0 is returned.

**SCI_GETLEXERLANGUAGE(<unused>, char *language NUL-terminated) → int** \
`SCI_GETLEXERLANGUAGE` returns the name of the current lexer which must be set with `SCI_SETILEXER`. To locate the name for a lexer, open the relevant `lexilla/lexers/Lex*.cxx` file and search for `LexerModule`. The third argument in the `LexerModule` constructor is the name to use.

**SCI_SETILEXER(<unused>, pointer ilexer)** \
`SCI_SETILEXER` allows setting a lexer as an `ILexer5*`. The lexer may be implemented by an application or a shared library such as Lexilla.

To test if your lexer assignment worked, use [`SCI_GETLEXER`](#SCI_GETLEXER) before and after setting the new lexer to see if the lexer number changed.

`SCI_GETLEXERLANGUAGE` retrieves the name of the lexer.

**SCI_COLOURISE(position start, position end)** \
This requests the current lexer or the container (if the lexer is set to `NULL`) to style the document between `start` and `end`. If `end` is -1, the document is styled from `start` to the end. If the `"fold"` property is set to `"1"` and your lexer or container supports folding, fold levels are also set. This message causes a redraw.

**SCI_CHANGELEXERSTATE(position start, position end) → int** \
Indicate that the internal state of a lexer has changed over a range and therefore there may be a need to redraw.

**SCI_PROPERTYNAMES(<unused>, char *names NUL-terminated) → int** \
**SCI_PROPERTYTYPE(const char *name) → int** \
**SCI_DESCRIBEPROPERTY(const char *name, char *description NUL-terminated) → int** \
Information may be retrieved about the properties that can be set for the current lexer. This information is only available for newer lexers. `SCI_PROPERTYNAMES` returns a string with all of the valid properties separated by "\n". If the lexer does not support this call then an empty string is returned. Properties may be boolean (`SC_TYPE_BOOLEAN`), integer (`SC_TYPE_INTEGER`), or string (`SC_TYPE_STRING`) and this is found with `SCI_PROPERTYTYPE`. A description of a property in English is returned by `SCI_DESCRIBEPROPERTY`.

**SCI_SETPROPERTY(const char *key, const char *value)** \
You can communicate settings to lexers with keyword:value string pairs. There is no limit to the number of keyword pairs you can set, other than available memory. `key` is a case sensitive keyword, `value` is a string that is associated with the keyword. If there is already a value string associated with the keyword, it is replaced. If you pass a zero length string, the message does nothing. Both `key` and `value` are used without modification; extra spaces at the beginning or end of `key` are significant.

The `value` string can no longer refer to other keywords as was possible in older releases of Scintilla.

Lexers may only store values for keywords they support.

Currently the "fold" property is defined for most of the lexers to set the fold structure if set to "1". `SCLEX_PYTHON` understands `"tab.timmy.whinge.level"` as a setting that determines how to indicate bad indentation. Most keywords have values that are interpreted as integers. Search the lexer sources for `GetPropertyInt` to see how properties are used.

There is a convention for naming properties used by lexers so that the set of properties can be found by scripts. Property names should start with "lexer.<lexer>." or "fold.<lexer>." when they apply to one lexer or start with "lexer." or "fold." if they apply to multiple lexers.

Applications may discover the set of properties used by searching the source code of lexers for lines that contain `GetProperty` or `DefineProperty` and a double quoted string and extract the value of the double quoted string as the property name. The `lexilla/scripts/LexillaData.py` script does this and can be used as an example. Documentation for the property may be located above the call as a multi-line comment starting with  \
`// property <property-name>`

**SCI_GETPROPERTY(const char *key, char *value NUL-terminated) → int** \
Lookup a keyword:value pair using the specified key; if found, copy the value to the user-supplied buffer and return the length (not including the terminating 0). If not found, copy an empty string to the buffer and return 0.

If the value argument is 0 then the length that should be allocated to store the value is returned; again, the terminating 0 is not included.

**SCI_GETPROPERTYEXPANDED(const char *key, char *value NUL-terminated) → int** \
This is now the same as [`SCI_GETPROPERTY`](#SCI_GETPROPERTY) - no expansion is performed.

Lookup a keyword:value pair using the specified key; if found, copy the value to the user-supplied buffer and return the length (not including the terminating 0). If not found, copy an empty string to the buffer and return 0.

If the value argument is 0 then the length that should be allocated to store the value is returned; again, the terminating 0 is not included.

**SCI_GETPROPERTYINT(const char *key, int defaultValue) → int** \
Lookup a keyword:value pair using the specified key; if found, interpret the value as an integer and return it. If not found (or the value is an empty string) then return the supplied default. If the keyword:value pair is found but is not a number, then return 0.

**SCI_SETKEYWORDS(int keyWordSet, const char *keyWords)** \
You can set up to 9 lists of keywords for use by the current lexer. `keyWordSet` can be 0 to 8 (actually 0 to `KEYWORDSET_MAX`) and selects which keyword list to replace. `keyWords` is a list of keywords separated by spaces, tabs, `"\n"` or `"\r"` or any combination of these. It is expected that the keywords will be composed of standard ASCII printing characters, but there is nothing to stop you using any non-separator character codes from 1 to 255 (except common sense).

How these keywords are used is entirely up to the lexer. Some languages, such as HTML may contain embedded languages, VBScript and JavaScript are common for HTML. For HTML, key word set 0 is for HTML, 1 is for JavaScript and 2 is for VBScript, 3 is for Python, 4 is for PHP and 5 is for SGML and DTD keywords. Review the lexer code to see examples of keyword list. A fully conforming lexer sets the fourth argument of the `LexerModule` constructor to be a list of strings that describe the uses of the keyword lists.

Alternatively, you might use set 0 for general keywords, set 1 for keywords that cause indentation and set 2 for keywords that cause unindentation. Yet again, you might have a simple lexer that colours keywords and you could change languages by changing the keywords in set 0. There is nothing to stop you building your own keyword lists into the lexer, but this means that the lexer must be rebuilt if more keywords are added.

**SCI_DESCRIBEKEYWORDSETS(<unused>, char *descriptions NUL-terminated) → int** \
A description of all of the keyword sets separated by "\n" is returned by `SCI_DESCRIBEKEYWORDSETS`.

## Substyles

Lexers may support several different sublanguages and each sublanguage may want to style some number of sets of identifiers (or similar lexemes such as documentation keywords) uniquely. Preallocating a large number for each purpose would exhaust the number of allowed styles quickly. This is alleviated by substyles which allow the application to determine how many sets of identifiers to allocate for each purpose. Lexers have to explicitly support this feature by implementing particular methods.

**SCI_GETSUBSTYLEBASES(<unused>, char *styles NUL-terminated) → int** \
Fill `styles` with a byte for each style that can be split into substyles.

**SCI_DISTANCETOSECONDARYSTYLES → int** \
Returns the distance between a primary style and its corresponding secondary style.

**SCI_ALLOCATESUBSTYLES(int styleBase, int numberStyles) → int** \
Allocate some number of substyles for a particular base style returning the first substyle number allocated. A failure, such as requesting more substyles than available, is indicated by returning a negative number. Lexers that support substyles will commonly allow allocating 64 substyles. Substyles are allocated contiguously.

**SCI_FREESUBSTYLES** \
Free all allocated substyles.

**SCI_GETSUBSTYLESSTART(int styleBase) → int** \
**SCI_GETSUBSTYLESLENGTH(int styleBase) → int** \
Return the start and length of the substyles allocated for a base style.

**SCI_GETSTYLEFROMSUBSTYLE(int subStyle) → int** \
For a sub style, return the base style, else return the argument.

**SCI_GETPRIMARYSTYLEFROMSTYLE(int style) → int** \
For a secondary style, return the primary style, else return the argument.

**SCI_SETIDENTIFIERS(int style, const char *identifiers)** \
Similar to `SCI_SETKEYWORDS` but for substyles. The prefix feature available with `SCI_SETKEYWORDS` is not implemented for `SCI_SETIDENTIFIERS`.

**SCI_PRIVATELEXERCALL(int operation, pointer pointer) → pointer** \
Call into a lexer in a way not understood by Scintilla.

## Style Metadata

Lexers may provide information on the styles they use. Lexers have to explicitly support this feature by implementing particular methods.

**SCI_GETNAMEDSTYLES → int** \
Retrieve the number of named styles for the lexer.

**SCI_NAMEOFSTYLE(int style, char *name NUL-terminated) → int** \
Retrieve the name of a style. This is a C preprocessor symbol like "SCE_C_COMMENTDOC".

**SCI_TAGSOFSTYLE(int style, char *tags NUL-terminated) → int** \
Retrieve the tags of a style. This is a space-separated set of words like "comment documentation".

**SCI_DESCRIPTIONOFSTYLE(int style, char *description NUL-terminated) → int** \
Retrieve an English-language description of a style which may be suitable for display in a user interface. This looks like "Doc comment: block comments beginning with /** or /*!".
