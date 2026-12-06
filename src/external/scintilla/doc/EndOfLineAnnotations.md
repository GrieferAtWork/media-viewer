# End of Line Annotations

End of Line Annotations are read-only lines of text at the end of each line of editable text. End of Line Annotations can be used to display an assembler version of code for debugging or to show diagnostic messages inline or to line up different versions of text in a merge tool.

End of Line Annotations used to display an assembler version of code for debugging

![End of Line Annotations used to display an assembler version of code for debugging](../src/doc/eolannotation.png)

[`SCI_EOLANNOTATIONSETTEXT(line line, const char *text)`](#SCI_EOLANNOTATIONSETTEXT) \
[`SCI_EOLANNOTATIONGETTEXT(line line, char *text) → int`](#SCI_EOLANNOTATIONGETTEXT) \
[`SCI_EOLANNOTATIONSETSTYLE(line line, int style)`](#SCI_EOLANNOTATIONSETSTYLE) \
[`SCI_EOLANNOTATIONGETSTYLE(line line) → int`](#SCI_EOLANNOTATIONGETSTYLE) \
[`SCI_EOLANNOTATIONCLEARALL`](#SCI_EOLANNOTATIONCLEARALL) \
[`SCI_EOLANNOTATIONSETVISIBLE(int visible)`](#SCI_EOLANNOTATIONSETVISIBLE) \
[`SCI_EOLANNOTATIONGETVISIBLE → int`](#SCI_EOLANNOTATIONGETVISIBLE) \
[`SCI_EOLANNOTATIONSETSTYLEOFFSET(int style)`](#SCI_EOLANNOTATIONSETSTYLEOFFSET) \
[`SCI_EOLANNOTATIONGETSTYLEOFFSET → int`](#SCI_EOLANNOTATIONGETSTYLEOFFSET)

**SCI_EOLANNOTATIONSETTEXT(line line, const char *text)** \
**SCI_EOLANNOTATIONGETTEXT(line line, char *text) → int** \
**SCI_EOLANNOTATIONSETSTYLE(line line, int style)** \
**SCI_EOLANNOTATIONGETSTYLE(line line) → int** \
**SCI_EOLANNOTATIONCLEARALL** \
A different string may be set for each line with `SCI_EOLANNOTATIONSETTEXT`. The text argument is always in UTF-8, not the document encoding. To clear end of line annotations call `SCI_EOLANNOTATIONSETTEXT` with a NULL pointer. The whole of the text EOLANNOTATION on a line may be displayed in a particular style with `SCI_EOLANNOTATIONSETSTYLE`. Setting an end of line annotation will cause a [`SC_MOD_CHANGEEOLANNOTATION`](Notifications.md#SC_MOD_CHANGEEOLANNOTATION) notification to be sent.

All the lines can be cleared of end of line annotations with `SCI_EOLANNOTATIONCLEARALL` which is equivalent to clearing each line (setting to 0) and then deleting other memory used for this feature.

Only some style attributes are active in end of line annotations: font, size/sizeFractional, bold/weight, italics, fore, back, and characterSet.

**SCI_EOLANNOTATIONSETVISIBLE(int visible)** \
**SCI_EOLANNOTATIONGETVISIBLE → int** \
End of Line Annotations can be made visible in a view and there is a choice of display style when visible. The two messages set and get the annotation display mode. The `visible` argument can be one of:

| | | |
|---|---|---|
| `EOLANNOTATION_HIDDEN` | 0x0 | End of Line Annotations are not displayed. |
| `EOLANNOTATION_STANDARD` | 0x1 | End of Line Annotations are drawn left justified with no adornment. |
| `EOLANNOTATION_BOXED` | 0x2 | End of Line Annotations are indented to match the text and are surrounded by a box. |
| `EOLANNOTATION_STADIUM` | 0x100 | Surround with a ◖stadium◗ - a rectangle with rounded ends. |
| `EOLANNOTATION_FLAT_CIRCLE` | 0x101 | Surround with a \|shape◗ with flat left end and curved right end. |
| `EOLANNOTATION_ANGLE_CIRCLE` | 0x102 | Surround with a ◄shape◗ with angled left end and curved right end. |
| `EOLANNOTATION_CIRCLE_FLAT` | 0x110 | Surround with a ◖shape\| with curved left end and flat right end. |
| `EOLANNOTATION_FLATS` | 0x111 | Surround with a \|shape\| with flat ends. |
| `EOLANNOTATION_ANGLE_FLAT` | 0x112 | Surround with a ◄shape\| with angled left end and flat right end. |
| `EOLANNOTATION_CIRCLE_ANGLE` | 0x120 | Surround with a ◖shape▶ with curved left end and angled right end. |
| `EOLANNOTATION_FLAT_ANGLE` | 0x121 | Surround with a \|shape▶ with flat left end and angled right end. |
| `EOLANNOTATION_ANGLES` | 0x122 | Surround with a ◄shape▶ with angles on each end. |

Different shapes available for EOL annotations. Different shapes depend on drawing API so `SC_TECHNOLOGY_DEFAULT` on Win32 only draws a rectangle. Only one shape can currently be used for the whole document - this illustration was produced by trickery.

![Different shapes available for EOL annotations](../src/doc/StadiumVariants.png)

**SCI_EOLANNOTATIONSETSTYLEOFFSET(int style)** \
**SCI_EOLANNOTATIONGETSTYLEOFFSET → int** \
End of Line Annotation styles may be completely separated from standard text styles by setting a style offset. For example, `SCI_EOLANNOTATIONSETSTYLEOFFSET(512)` would allow the end of line annotation styles to be numbered from 512 up to 767 so they do not overlap styles set by lexers (or margins if margins offset is 256). Each style number set with `SCI_EOLANNOTATIONSETSTYLE` has the offset added before looking up the style.

Always call [SCI_ALLOCATEEXTENDEDSTYLES](TextRetrievalAndModification.md#SCI_ALLOCATEEXTENDEDSTYLES) before `SCI_EOLANNOTATIONSETSTYLEOFFSET` and use the result as the argument to `SCI_EOLANNOTATIONSETSTYLEOFFSET`.
