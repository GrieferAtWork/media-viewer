# Deprecated and discouraged messages and notifications

The following messages are currently supported to emulate existing Windows controls, but they will be removed in future versions of Scintilla. If you use these messages you should replace them with the Scintilla equivalent.

```
WM_GETTEXT(int length, char *text)
WM_SETTEXT(<unused>, const char *text)
EM_GETLINE(int line, char *text)
EM_REPLACESEL(<unused>, const char *text)
EM_SETREADONLY
EM_GETTEXTRANGE(<unused>, TEXTRANGE *tr)
WM_CUT
WM_COPY
WM_PASTE
WM_CLEAR
WM_UNDO
EM_CANUNDO
EM_EMPTYUNDOBUFFER
WM_GETTEXTLENGTH
EM_GETFIRSTVISIBLELINE
EM_GETLINECOUNT
EM_GETMODIFY
EM_SETMODIFY(bool isModified)
EM_GETRECT(RECT *rect)
EM_GETSEL(int *start, int *end)
EM_EXGETSEL(<unused>, CHARRANGE *cr)
EM_SETSEL(int start, int end)
EM_EXSETSEL(<unused>, CHARRANGE *cr)
EM_GETSELTEXT(<unused>, char *text)
EM_LINEFROMCHAR(int position)
EM_EXLINEFROMCHAR(int position)
EM_LINEINDEX(int line)
EM_LINELENGTH(int position)
EM_SCROLL(int line)
EM_LINESCROLL(int column, int line)
EM_SCROLLCARET()
EM_CANPASTE
EM_CHARFROMPOS(<unused>, POINT *location)
EM_POSFROMCHAR(int position, POINT *location)
EM_SELECTIONTYPE
EM_HIDESELECTION(bool hide)
EM_FINDTEXT(int flags, FINDTEXTEX *ft)
EM_FINDTEXTEX(int flags, FINDTEXTEX *ft)
EM_GETMARGINS
EM_SETMARGINS(EC_LEFTMARGIN or EC_RIGHTMARGIN or EC_USEFONTINFO, int val)
EM_FORMATRANGE
```

The following are features that are only included if you define `INCLUDE_DEPRECATED_FEATURES` in `Scintilla.h`. To ensure future compatibility you should change them as indicated.

[`SCI_SETKEYSUNICODE(bool keysUnicode)`](#SCI_SETKEYSUNICODE) \
[`SCI_GETKEYSUNICODE → bool`](#SCI_GETKEYSUNICODE) \
[`SCI_SETTWOPHASEDRAW(bool twoPhase)`](#SCI_SETTWOPHASEDRAW) \
[`SCI_GETTWOPHASEDRAW → bool`](#SCI_GETTWOPHASEDRAW) \
[`SCI_SETSTYLEBITS(int bits)`](#SCI_SETSTYLEBITS) \
[`SCI_GETSTYLEBITS → int`](#SCI_GETSTYLEBITS) \
[`SCI_GETSTYLEBITSNEEDED → int`](#SCI_GETSTYLEBITSNEEDED)

**SCI_SETKEYSUNICODE(bool keysUnicode)** Deprecated \
**SCI_GETKEYSUNICODE → bool** Deprecated \
On Windows, Scintilla no longer supports narrow character windows so input is always treated as Unicode.

**SCI_SETTWOPHASEDRAW(bool twoPhase)** \
**SCI_GETTWOPHASEDRAW → bool** \
This property has been replaced with the preceding PHASESDRAW property which is more general, allowing multiple phase drawing as well as one and two phase drawing.

Single phase drawing `SC_PHASES_ONE`, is deprecated and should be replaced with 2-phase `SC_PHASES_TWO` or multi-phase `SC_PHASES_MULTIPLE` drawing.

The following are features that should be removed from calling code but are still defined to avoid breaking callers.

**SCI_SETSTYLEBITS(int bits)** Deprecated \
**SCI_GETSTYLEBITS → int** Deprecated \
**SCI_GETSTYLEBITSNEEDED → int** Deprecated \
`INDIC0_MASK`, `INDIC1_MASK`, `INDIC2_MASK`, `INDICS_MASK` Deprecated \
Scintilla no longer supports style byte indicators. The last version to support style byte indicators was 3.4.2. Any use of these symbols should be removed and replaced with [standard indicators](Indicators.md#Indicators). `SCI_GETSTYLEBITS` and `SCI_GETSTYLEBITSNEEDED` always return 8, indicating that 8 bits are used for styling and there are 256 styles.

Discouraged APIs are a step before deprecation. A new preferred API has been implemented that new code should use but the old API is unlikely to be removed. Discouraged APIs are marked with a orange strikethrough and their documentation mentions the preferred API.
