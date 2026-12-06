# By character or UTF-16 code unit

Most Scintilla APIs use byte positions but some applications want to use positions based on counting (UTF-32) characters or (UTF-16) code units or need to communicate with other code written in terms of characters or code units. With only byte positions, this may require examining many bytes to count characters or code units in the document but this may be sped up in some cases by indexing the line starts by character or code unit.

[SCI_POSITIONRELATIVE(position pos, position relative) → position](#SCI_POSITIONRELATIVE)

[SCI_POSITIONRELATIVECODEUNITS(position pos, position relative) → position](#SCI_POSITIONRELATIVECODEUNITS)

[SCI_COUNTCHARACTERS(position start, position end) → position](#SCI_COUNTCHARACTERS)

[SCI_COUNTCODEUNITS(position start, position end) → position](#SCI_COUNTCODEUNITS)

[SCI_GETLINECHARACTERINDEX → int](#SCI_GETLINECHARACTERINDEX)

[SCI_ALLOCATELINECHARACTERINDEX(int lineCharacterIndex)](#SCI_ALLOCATELINECHARACTERINDEX)

[SCI_RELEASELINECHARACTERINDEX(int lineCharacterIndex)](#SCI_RELEASELINECHARACTERINDEX)

[SCI_LINEFROMINDEXPOSITION(position pos, int lineCharacterIndex) → line](#SCI_LINEFROMINDEXPOSITION)

[SCI_INDEXPOSITIONFROMLINE(line line, int lineCharacterIndex) → position](#SCI_INDEXPOSITIONFROMLINE)

**SCI_POSITIONRELATIVE(position pos, position relative) → position** \
Count a number of whole characters before or after the argument position and return that position. The minimum position returned is 0 and the maximum is the last position in the document. If the position goes past the document end then 0 is returned.

**SCI_COUNTCHARACTERS(position start, position end) → position** \
Returns the number of whole characters between two positions.

**SCI_POSITIONRELATIVECODEUNITS(position pos, position relative) → position** \
**SCI_COUNTCODEUNITS(position start, position end) → position** \
These are the UTF-16 versions of `SCI_POSITIONRELATIVE` and `SCI_COUNTCHARACTERS` working in terms of UTF-16 code units.

**SCI_GETLINECHARACTERINDEX → int** \
Returns which if any indexes are active. It may be `SC_LINECHARACTERINDEX_NONE` (0) or one or more of `SC_LINECHARACTERINDEX_UTF32` (1) if whole characters are indexed or `SC_LINECHARACTERINDEX_UTF16` (2) if UTF-16 code units are indexed. Character indexes are currently only supported for UTF-8 documents.

**SCI_ALLOCATELINECHARACTERINDEX(int lineCharacterIndex)** \
**SCI_RELEASELINECHARACTERINDEX(int lineCharacterIndex)** \
Allocate or release one or more indexes using same enumeration as `SCI_GETLINECHARACTERINDEX`. Different aspects of an application may need indexes for different periods and should allocate for those periods. Indexes use additional memory so releasing them can help minimize memory but they also take time to recalculate. Scintilla may also allocate indexes to support features like accessibility or input method editors. Only one index of each type is created for a document at a time.

**SCI_LINEFROMINDEXPOSITION(position pos, int lineCharacterIndex) → line** \
**SCI_INDEXPOSITIONFROMLINE(line line, int lineCharacterIndex) → position** \
The document line of a particular character or code unit may be found by calling `SCI_LINEFROMINDEXPOSITION` with one of `SC_LINECHARACTERINDEX_UTF32` (1) or `SC_LINECHARACTERINDEX_UTF16` (2). The inverse action, finds the starting position of a document line either in characters or code units from the document start by calling `SCI_INDEXPOSITIONFROMLINE` with the same `lineCharacterIndex` argument.
