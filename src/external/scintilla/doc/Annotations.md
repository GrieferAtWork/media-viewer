# Annotations

Annotations are read-only lines of text underneath each line of editable text. An annotation may consist of multiple lines separated by '\n'. Annotations can be used to display an assembler version of code for debugging or to show diagnostic messages inline or to line up different versions of text in a merge tool.

Annotations count as display lines for the methods [`SCI_VISIBLEFROMDOCLINE`](Folding.md#SCI_VISIBLEFROMDOCLINE) and [`SCI_DOCLINEFROMVISIBLE`](Folding.md#SCI_DOCLINEFROMVISIBLE)

Annotations used for inline diagnostics:

![Annotations used for inline diagnostics](../src/doc/annotations.png)

[`SCI_ANNOTATIONSETTEXT(line line, const char *text)`](#SCI_ANNOTATIONSETTEXT) \
[`SCI_ANNOTATIONGETTEXT(line line, char *text) → int`](#SCI_ANNOTATIONGETTEXT) \
[`SCI_ANNOTATIONSETSTYLE(line line, int style)`](#SCI_ANNOTATIONSETSTYLE) \
[`SCI_ANNOTATIONGETSTYLE(line line) → int`](#SCI_ANNOTATIONGETSTYLE) \
[`SCI_ANNOTATIONSETSTYLES(line line, const char *styles)`](#SCI_ANNOTATIONSETSTYLES) \
[`SCI_ANNOTATIONGETSTYLES(line line, char *styles) → int`](#SCI_ANNOTATIONGETSTYLES) \
[`SCI_ANNOTATIONGETLINES(line line) → int`](#SCI_ANNOTATIONGETLINES) \
[`SCI_ANNOTATIONCLEARALL`](#SCI_ANNOTATIONCLEARALL) \
[`SCI_ANNOTATIONSETVISIBLE(int visible)`](#SCI_ANNOTATIONSETVISIBLE) \
[`SCI_ANNOTATIONGETVISIBLE → int`](#SCI_ANNOTATIONGETVISIBLE) \
[`SCI_ANNOTATIONSETSTYLEOFFSET(int style)`](#SCI_ANNOTATIONSETSTYLEOFFSET) \
[`SCI_ANNOTATIONGETSTYLEOFFSET → int`](#SCI_ANNOTATIONGETSTYLEOFFSET)

**SCI_ANNOTATIONSETTEXT(line line, const char *text)** \
**SCI_ANNOTATIONGETTEXT(line line, char *text) → int** \
**SCI_ANNOTATIONSETSTYLE(line line, int style)** \
**SCI_ANNOTATIONGETSTYLE(line line) → int** \
**SCI_ANNOTATIONSETSTYLES(line line, const char *styles)** \
**SCI_ANNOTATIONGETSTYLES(line line, char *styles) → int** \
**SCI_ANNOTATIONGETLINES(line line) → int** \
**SCI_ANNOTATIONCLEARALL** \
A different string may be set for each line with `SCI_ANNOTATIONSETTEXT`. To clear annotations call `SCI_ANNOTATIONSETTEXT` with a NULL pointer. The whole of the text ANNOTATION on a line may be displayed in a particular style with `SCI_ANNOTATIONSETSTYLE` or each character may be individually styled with `SCI_ANNOTATIONSETSTYLES` which uses an array of bytes with each byte setting the style of the corresponding text byte similar to `SCI_SETSTYLINGEX`. The text must be set first as it specifies how long the annotation is so how many bytes of styling to read. Setting an annotation will cause a [`SC_MOD_CHANGEANNOTATION`](Notifications.md#SC_MOD_CHANGEANNOTATION) notification to be sent.

The number of lines annotating a line can be retrieved with `SCI_ANNOTATIONGETLINES`. All the lines can be cleared of annotations with `SCI_ANNOTATIONCLEARALL` which is equivalent to clearing each line (setting to 0) and then deleting other memory used for this feature.

Only some style attributes are active in annotations: font, size/sizeFractional, bold/weight, italics, fore, back, and characterSet.

**SCI_ANNOTATIONSETVISIBLE(int visible)** \
**SCI_ANNOTATIONGETVISIBLE → int** \
Annotations can be made visible in a view and there is a choice of display style when visible. The two messages set and get the annotation display mode. The `visible` argument can be one of:

| | | |
|---|---|---|
| `ANNOTATION_HIDDEN` | 0 | Annotations are not displayed. |
| `ANNOTATION_STANDARD` | 1 | Annotations are drawn left justified with no adornment. |
| `ANNOTATION_BOXED` | 2 | Annotations are indented to match the text and are surrounded by a box. |
| `ANNOTATION_INDENTED` | 3 | Annotations are indented to match the text. |

**SCI_ANNOTATIONSETSTYLEOFFSET(int style)** \
**SCI_ANNOTATIONGETSTYLEOFFSET → int** \
Annotation styles may be completely separated from standard text styles by setting a style offset. For example, `SCI_ANNOTATIONSETSTYLEOFFSET(512)` would allow the annotation styles to be numbered from 512 up to 767 so they do not overlap styles set by lexers (or margins if margins offset is 256). Each style number set with `SCI_ANNOTATIONSETSTYLE` or `SCI_ANNOTATIONSETSTYLES` has the offset added before looking up the style.

Always call [SCI_ALLOCATEEXTENDEDSTYLES](TextRetrievalAndModification.md#SCI_ALLOCATEEXTENDEDSTYLES) before `SCI_ANNOTATIONSETSTYLEOFFSET` and use the result as the argument to `SCI_ANNOTATIONSETSTYLEOFFSET`.
