# Words

There is support for selecting, navigating by, and searching for words.

Words are contiguous sequences of characters from a particular set of characters. 4 categories define words: word, whitespace, punctuation, and line ends with each category having a role in word functions. Double clicking selects the word at that point, which may be a sequence of word, punctuation, or whitespace bytes. Line ends are not selected by double clicking but do act as word separators.

Words are defined in terms of characters and the sets of characters in each category can be customised to an extent. The NUL character (0) is always a space as the APIs to set categories use NUL-terminated strings. For single-byte encodings a category may be assigned to any character (1 to 0xFF). For multi-byte encodings a category may be assigned to characters from 1 to 0x7F with static behaviour from 0x80. For UTF-8, characters from 0x80 will use a category based on their Unicode general category. For Asian encodings, code pages 932, 936, 949, 950, and 1361, characters from 0x80 are treated as word characters.

Identifiers in programming languages are often sequences of words with capitalisation (aCamelCaseIdentifier) or underscores (an_under_bar_ident) used to mark word boundaries. The `SCI_WORDPART*` commands are used for moving between word parts: [`SCI_WORDPARTLEFT`](#SCI_WORDPARTLEFT), [`SCI_WORDPARTLEFTEXTEND`](#SCI_WORDPARTLEFTEXTEND), [`SCI_WORDPARTRIGHT`](#SCI_WORDPARTRIGHT), and [`SCI_WORDPARTRIGHTEXTEND`](#SCI_WORDPARTRIGHTEXTEND).

[SCI_WORDENDPOSITION(position pos, bool onlyWordCharacters) → position](#SCI_WORDENDPOSITION)

[SCI_WORDSTARTPOSITION(position pos, bool onlyWordCharacters) → position](#SCI_WORDSTARTPOSITION)

[SCI_ISRANGEWORD(position start, position end) → bool](#SCI_ISRANGEWORD)

[SCI_SETWORDCHARS(<unused>, const char *characters)](#SCI_SETWORDCHARS)

[SCI_GETWORDCHARS(<unused>, char *characters) → int](#SCI_GETWORDCHARS)

[SCI_SETWHITESPACECHARS(<unused>, const char *characters)](#SCI_SETWHITESPACECHARS)

[SCI_GETWHITESPACECHARS(<unused>, char *characters) → int](#SCI_GETWHITESPACECHARS)

[SCI_SETPUNCTUATIONCHARS(<unused>, const char *characters)](#SCI_SETPUNCTUATIONCHARS)

[SCI_GETPUNCTUATIONCHARS(<unused>, char *characters) → int](#SCI_GETPUNCTUATIONCHARS)

[SCI_SETCHARSDEFAULT](#SCI_SETCHARSDEFAULT)

[SCI_SETCHARACTERCATEGORYOPTIMIZATION(int countCharacters)](#SCI_SETCHARACTERCATEGORYOPTIMIZATION)

[SCI_GETCHARACTERCATEGORYOPTIMIZATION → int](#SCI_GETCHARACTERCATEGORYOPTIMIZATION)

**SCI_WORDENDPOSITION(position pos, bool onlyWordCharacters) → position** \
**SCI_WORDSTARTPOSITION(position pos, bool onlyWordCharacters) → position** \
These messages return the start and end of words using the same definition of words as used internally within Scintilla. You can set your own list of characters that count as words with [`SCI_SETWORDCHARS`](#SCI_SETWORDCHARS). The position sets the start or the search, which is forwards when searching for the end and backwards when searching for the start.

**SCI_ISRANGEWORD(position start, position end) → bool** \
Is the range start..end a word or set of words? This message checks that start is at a word start transition and that end is at a word end transition. It does not check whether there are any spaces inside the range.

[SCI_ISRANGEWORD(position start, position end) → bool](#SCI_ISRANGEWORD)

Set `onlyWordCharacters` to `true` (1) to stop searching at the first non-word character in the search direction. If `onlyWordCharacters` is `false` (0), the first character in the search direction sets the type of the search as word or non-word and the search stops at the first non-matching character. Searches are also terminated by the start or end of the document.

If "w" represents word characters and "." represents non-word characters and "|" represents the position and `true` or `false` is the state of `onlyWordCharacters`:

| Initial state | end, true | end, false | start, true | start, false |
|---|---|---|---|---|
| ..ww..\|..ww.. | ..ww..\|..ww.. | ..ww....\|ww.. | ..ww..\|..ww.. | ..ww\|....ww.. |
| ....ww\|ww.... | ....wwww\|.... | ....wwww\|.... | ....\|wwww.... | ....\|wwww.... |
| ..ww\|....ww.. | ..ww\|....ww.. | ..ww....\|ww.. | ..\|ww....ww.. | ..\|ww....ww.. |
| ..ww....\|ww.. | ..ww....ww\|.. | ..ww....ww\|.. | ..ww....\|ww.. | ..ww\|....ww.. |

**SCI_SETWORDCHARS(<unused>, const char *characters)** \
This message defines which characters are members of the word category. The character categories are set to default values before processing this function. For example, if you don't allow '_' in your set of characters use: \
`SCI_SETWORDCHARS(0, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")`;

**SCI_GETWORDCHARS(<unused>, char *characters) → int** \
This fills the `characters` parameter with all the characters included in words. The `characters` parameter must be large enough to hold all of the characters. If the `characters` parameter is 0 then the length that should be allocated to store the entire set is returned.

For multi-byte encodings, this API will not return meaningful values for 0x80 and above.

**SCI_SETWHITESPACECHARS(<unused>, const char *characters)** \
**SCI_GETWHITESPACECHARS(<unused>, char *characters) → int** \
Similar to `SCI_SETWORDCHARS`, this message allows the user to define which chars Scintilla considers as whitespace. Setting the whitespace chars allows the user to fine-tune Scintilla's behaviour doing such things as moving the cursor to the start or end of a word; for example, by defining punctuation chars as whitespace, they will be skipped over when the user presses ctrl+left or ctrl+right. This function should be called after `SCI_SETWORDCHARS` as it will reset the whitespace characters to the default set. `SCI_GETWHITESPACECHARS` behaves similarly to `SCI_GETWORDCHARS`.

**SCI_SETPUNCTUATIONCHARS(<unused>, const char *characters)** \
**SCI_GETPUNCTUATIONCHARS(<unused>, char *characters) → int** \
Similar to `SCI_SETWORDCHARS` and `SCI_SETWHITESPACECHARS`, this message allows the user to define which chars Scintilla considers as punctuation. `SCI_GETPUNCTUATIONCHARS` behaves similarly to `SCI_GETWORDCHARS`.

**SCI_SETCHARSDEFAULT** \
Use the default sets of word and whitespace characters. This sets whitespace to space, tab and other characters with codes less than 0x20, with word characters set to alphanumeric and '_'.

**SCI_SETCHARACTERCATEGORYOPTIMIZATION(int countCharacters)** \
**SCI_GETCHARACTERCATEGORYOPTIMIZATION → int** \
Optimize speed of character category features like determining whether a character is a space or number at the expense of memory. Mostly used for Unicode documents. The `countCharacters` parameter determines how many character starting from 0 are added to a look-up table with one byte used for each character. It is reasonable to cover the set of characters likely to be used in a document so 0x100 for simple Roman text, 0x1000 to cover most simple alphabets, 0x10000 to cover most of East Asian languages, and 0x110000 to cover all possible characters.

Word keyboard commands are:

- SCI_WORDLEFT
- SCI_WORDLEFTEXTEND
- SCI_WORDRIGHT
- SCI_WORDRIGHTEXTEND
- SCI_WORDLEFTEND
- SCI_WORDLEFTENDEXTEND
- SCI_WORDRIGHTEND
- SCI_WORDRIGHTENDEXTEND
- SCI_WORDPARTLEFT
- SCI_WORDPARTLEFTEXTEND
- SCI_WORDPARTRIGHT
- SCI_WORDPARTRIGHTEXTEND
- SCI_DELWORDLEFT
- SCI_DELWORDRIGHT
- SCI_DELWORDRIGHTEND
