# Folding

The fundamental operation in folding is making lines invisible or visible. Line visibility is a property of the view rather than the document so each view may be displaying a different set of lines. From the point of view of the user, lines are hidden and displayed using fold points. Generally, the fold points of a document are based on the hierarchical structure of the document contents. In Python, the hierarchy is determined by indentation and in C++ by brace characters. This hierarchy can be represented within a Scintilla document object by attaching a numeric "fold level" to each line. The fold level is most easily set by a lexer, but you can also set it with messages.

It is up to your code to set the connection between user actions and folding and unfolding. The best way to see how this is done is to search the SciTE source code for the messages used in this section of the documentation and see how they are used. You will also need to use markers and a folding margin to complete your folding implementation. The `"fold"` property should be set to `"1"` with `SCI_SETPROPERTY("fold", "1")` to enable folding.

[`SCI_VISIBLEFROMDOCLINE(line docLine) → line`](#SCI_VISIBLEFROMDOCLINE) \
[`SCI_DOCLINEFROMVISIBLE(line displayLine) → line`](#SCI_DOCLINEFROMVISIBLE) \
[`SCI_SHOWLINES(line lineStart, line lineEnd)`](#SCI_SHOWLINES) \
[`SCI_HIDELINES(line lineStart, line lineEnd)`](#SCI_HIDELINES) \
[`SC_ELEMENT_HIDDEN_LINE : colouralpha`](#SC_ELEMENT_HIDDEN_LINE) \
[`SCI_GETLINEVISIBLE(line line) → bool`](#SCI_GETLINEVISIBLE) \
[`SCI_GETALLLINESVISIBLE → bool`](#SCI_GETALLLINESVISIBLE) \
[`SCI_SETFOLDLEVEL(line line, int level)`](#SCI_SETFOLDLEVEL) \
[`SCI_GETFOLDLEVEL(line line) → int`](#SCI_GETFOLDLEVEL) \
[`SCI_SETAUTOMATICFOLD(int automaticFold)`](#SCI_SETAUTOMATICFOLD) \
[`SCI_GETAUTOMATICFOLD → int`](#SCI_GETAUTOMATICFOLD) \
[`SCI_SETFOLDFLAGS(int flags)`](#SCI_SETFOLDFLAGS) \
[`SC_ELEMENT_FOLD_LINE : colouralpha`](#SC_ELEMENT_FOLD_LINE) \
[`SCI_GETLASTCHILD(line line, int level) → line`](#SCI_GETLASTCHILD) \
[`SCI_GETFOLDPARENT(line line) → line`](#SCI_GETFOLDPARENT) \
[`SCI_SETFOLDEXPANDED(line line, bool expanded)`](#SCI_SETFOLDEXPANDED) \
[`SCI_GETFOLDEXPANDED(line line) → bool`](#SCI_GETFOLDEXPANDED) \
[`SCI_CONTRACTEDFOLDNEXT(line lineStart) → line`](#SCI_CONTRACTEDFOLDNEXT) \
[`SCI_TOGGLEFOLD(line line)`](#SCI_TOGGLEFOLD) \
[`SCI_TOGGLEFOLDSHOWTEXT(line line, const char *text)`](#SCI_TOGGLEFOLDSHOWTEXT) \
[`SCI_FOLDDISPLAYTEXTSETSTYLE(int style)`](#SCI_FOLDDISPLAYTEXTSETSTYLE) \
[`SCI_FOLDDISPLAYTEXTGETSTYLE → int`](#SCI_FOLDDISPLAYTEXTGETSTYLE) \
[`SCI_SETDEFAULTFOLDDISPLAYTEXT(<unused>, const char *text)`](#SCI_SETDEFAULTFOLDDISPLAYTEXT) \
[`SCI_GETDEFAULTFOLDDISPLAYTEXT(<unused>, char *text) → int`](#SCI_GETDEFAULTFOLDDISPLAYTEXT) \
[`SCI_FOLDLINE(line line, int action)`](#SCI_FOLDLINE) \
[`SCI_FOLDCHILDREN(line line, int action)`](#SCI_FOLDCHILDREN) \
[`SCI_FOLDALL(int action)`](#SCI_FOLDALL) \
[`SCI_EXPANDCHILDREN(line line, int level)`](#SCI_EXPANDCHILDREN) \
[`SCI_ENSUREVISIBLE(line line)`](#SCI_ENSUREVISIBLE) \
[`SCI_ENSUREVISIBLEENFORCEPOLICY(line line)`](#SCI_ENSUREVISIBLEENFORCEPOLICY)

**SCI_VISIBLEFROMDOCLINE(line docLine) → line** \
When some lines are hidden and/or annotations are displayed, then a particular line in the document may be displayed at a different position to its document position. If no lines are hidden and there are no annotations, this message returns `docLine`. Otherwise, this returns the display line (counting the very first visible line as 0). The display line of an invisible line is the same as the previous visible line. The display line number of the first line in the document is 0. If lines are hidden and `docLine` is outside the range of lines in the document, the return value is -1. Lines can occupy more than one display line if they wrap.

**SCI_DOCLINEFROMVISIBLE(line displayLine) → line** \
When some lines are hidden and/or annotations are displayed, then a particular line in the document may be displayed at a different position to its document position. This message returns the document line number that corresponds to a display line (counting the display line of the first line in the document as 0). If `displayLine` is less than or equal to 0, the result is 0. If `displayLine` is greater than or equal to the number of displayed lines, the result is the number of lines in the document.

**SCI_SHOWLINES(line lineStart, line lineEnd)** \
**SCI_HIDELINES(line lineStart, line lineEnd)** \
**SC_ELEMENT_HIDDEN_LINE : colouralpha** \
**SCI_GETLINEVISIBLE(line line) → bool** \
**SCI_GETALLLINESVISIBLE → bool** \
The first two messages mark a range of lines as visible or invisible and then redraw the display. If [`SC_ELEMENT_HIDDEN_LINE`](ElementColours.md#SCI_SETELEMENTCOLOUR) is set then a horizontal line is drawn in that colour to indicate that there are hidden lines. A fold line drawn in that position overrides the hidden line indicator. `SCI_GETLINEVISIBLE` reports on the visible state of a line and returns 1 if it is visible and 0 if it is not visible. `SCI_GETALLLINESVISIBLE` returns 1 if all lines are visible and 0 if some lines are hidden. These messages have no effect on fold levels or fold flags.

**SCI_SETFOLDLEVEL(line line, int level)** \
**SCI_GETFOLDLEVEL(line line) → int** \
These two messages set and get a 32-bit value that contains the fold level of a line and some flags associated with folding. The fold level is a number in the range 0 to `SC_FOLDLEVELNUMBERMASK` (0x0FFF). However, the initial fold level is set to `SC_FOLDLEVELBASE` (0x400) to allow unsigned arithmetic on folding levels. There are two addition flag bits. `SC_FOLDLEVELWHITEFLAG` indicates that the line is blank and allows it to be treated slightly different then its level may indicate. For example, blank lines should generally not be fold points and will be considered part of the preceding section even though they may have a lesser fold level. `SC_FOLDLEVELHEADERFLAG` indicates that the line is a header (fold point). `SC_FOLDLEVELNONE` is a default level that may occur before folding.

Use `SCI_GETFOLDLEVEL(line) & SC_FOLDLEVELNUMBERMASK` to get the fold level of a line. Likewise, use `SCI_GETFOLDLEVEL(line) & SC_FOLDLEVEL*FLAG` to get the state of the flags. To set the fold level you must or in the associated flags. For instance, to set the level to `thisLevel` and mark a line as being a fold point use: `SCI_SETFOLDLEVEL(line, thisLevel | SC_FOLDLEVELHEADERFLAG)`.

If you use a lexer, you should not need to use
`SCI_SETFOLDLEVEL`

as this is far better handled by the lexer. You will need to use
`SCI_GETFOLDLEVEL`

to decide how to handle user folding requests. If you do change the fold levels, the folding margin will update to match your changes.
**SCI_SETFOLDFLAGS(int flags)** \
**SC_ELEMENT_FOLD_LINE : colouralpha** \
In addition to showing markers in the folding margin, you can indicate folds to the user by drawing lines in the text area. The lines are drawn in the [`SC_ELEMENT_FOLD_LINE`](ElementColours.md#SCI_SETELEMENTCOLOUR) colour if set. If it is not set then the foreground colour set for [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition) is used. Bits set in `flags` determine where folding lines are drawn:

| Symbol | Value | Effect |
|---|---|---|
| SC_FOLDFLAG_NONE | 0 | Default value. |
|  | 1 | Experimental feature that has been removed. |
| SC_FOLDFLAG_LINEBEFORE_EXPANDED | 2 | Draw above if expanded |
| SC_FOLDFLAG_LINEBEFORE_CONTRACTED | 4 | Draw above if not expanded |
| SC_FOLDFLAG_LINEAFTER_EXPANDED | 8 | Draw below if expanded |
| SC_FOLDFLAG_LINEAFTER_CONTRACTED | 16 | Draw below if not expanded |
| SC_FOLDFLAG_LEVELNUMBERS | 64 | Display hexadecimal fold levels in line margin to aid debugging of folding. The appearance of this feature may change in the future. |
| SC_FOLDFLAG_LINESTATE | 128 | Display hexadecimal line state in line margin to aid debugging of lexing and folding. May not be used at the same time as `SC_FOLDFLAG_LEVELNUMBERS`. |

This message causes the display to redraw.

**SCI_GETLASTCHILD(line line, int level) → line** \
This message searches for the next line after `line`, that has a folding level that is less than or equal to `level` and then returns the previous line number. If you set `level` to -1, `level` is set to the folding level of line `line`. If `from` is a fold point, `SCI_GETLASTCHILD(from, -1)` returns the last line that would be in made visible or hidden by toggling the fold state.

**SCI_GETFOLDPARENT(line line) → line** \
This message returns the line number of the first line before `line` that is marked as a fold point with `SC_FOLDLEVELHEADERFLAG` and has a fold level less than the `line`. If no line is found, or if the header flags and fold levels are inconsistent, the return value is -1.

**SCI_TOGGLEFOLD(line line)** \
**SCI_TOGGLEFOLDSHOWTEXT(line line, const char *text)** \
Each fold point may be either expanded, displaying all its child lines, or contracted, hiding all the child lines. These messages toggle the folding state of the given line as long as it has the `SC_FOLDLEVELHEADERFLAG` set. These messages take care of folding or expanding all the lines that depend on the line. The display updates after this message.

An optional text tag may be shown to the right of the folded text with the `text` argument to `SCI_TOGGLEFOLDSHOWTEXT`. The default text for all header lines can be set with [`SCI_SETDEFAULTFOLDDISPLAYTEXT`](#SCI_SETDEFAULTFOLDDISPLAYTEXT). The text is drawn with the [`STYLE_FOLDDISPLAYTEXT`](StyleDefinition.md#StyleDefinition) style.

**SCI_FOLDDISPLAYTEXTSETSTYLE(int style)** \
**SCI_FOLDDISPLAYTEXTGETSTYLE → int** \
These message changes the appearance of fold text tags.

| Symbol | Value | Effect |
|---|---|---|
| SC_FOLDDISPLAYTEXT_HIDDEN | 0 | Do not display the text tags. This is the default. |
| SC_FOLDDISPLAYTEXT_STANDARD | 1 | Display the text tags. |
| SC_FOLDDISPLAYTEXT_BOXED | 2 | Display the text tags with a box drawn around them. |

**SCI_SETDEFAULTFOLDDISPLAYTEXT(<unused>, const char *text)** \
**SCI_GETDEFAULTFOLDDISPLAYTEXT(<unused>, char *text) → int** \
These messages set and get the default text displayed at the right of the folded text.

**SCI_SETFOLDEXPANDED(line line, bool expanded)** \
**SCI_GETFOLDEXPANDED(line line) → bool** \
These messages set and get the expanded state of a single line. The set message has no effect on the visible state of the line or any lines that depend on it. It does change the markers in the folding margin. If you ask for the expansion state of a line that is outside the document, the result is `false` (0).

If you just want to toggle the fold state of one line and handle all the lines that are dependent on it, it is much easier to use `SCI_TOGGLEFOLD`. You would use the `SCI_SETFOLDEXPANDED` message to process many folds without updating the display until you had finished. See `SciTEBase::FoldAll()` and `SciTEBase::Expand()` for examples of the use of these messages.

**SCI_FOLDLINE(line line, int action)** \
**SCI_FOLDCHILDREN(line line, int action)** \
**SCI_FOLDALL(int action)** \
These messages provide a higher-level approach to folding instead of setting expanded flags and showing or hiding individual lines.

An individual fold can be contracted/expanded/toggled with `SCI_FOLDLINE`. To affect all child folds as well call `SCI_FOLDCHILDREN`.

To affect the entire document call `SCI_FOLDALL`. With `SC_FOLDACTION_TOGGLE` the first fold header in the document is examined to decide whether to expand or contract.

| Symbol | Value | Effect |
|---|---|---|
| SC_FOLDACTION_CONTRACT | 0 | Contract. |
| SC_FOLDACTION_EXPAND | 1 | Expand. |
| SC_FOLDACTION_TOGGLE | 2 | Toggle between contracted and expanded. |
| SC_FOLDACTION_CONTRACT_EVERY_LEVEL | 4 | Used for SCI_FOLDALL only, can be combined with SC_FOLDACTION_CONTRACT or SC_FOLDACTION_TOGGLE to contract all levels instead of only top-level. |

**SCI_EXPANDCHILDREN(line line, int level)** \
This is used to respond to a change to a line causing its fold level or whether it is a header to change, perhaps when adding or removing a '{'.

By the time the container has received the notification that the line has changed, the fold level has already been set, so the container has to use the previous level in this call so that any range hidden underneath this line can be shown.

**SCI_SETAUTOMATICFOLD(int automaticFold)** \
**SCI_GETAUTOMATICFOLD → int** \
Instead of implementing all the logic for handling folding in the container, Scintilla can provide behaviour that is adequate for many applications. The `automaticFold` argument is a bit set defining which of the 3 pieces of folding implementation should be enabled. Most applications should be able to use the `SC_AUTOMATICFOLD_SHOW` and `SC_AUTOMATICFOLD_CHANGE` flags unless they wish to implement quite different behaviour such as defining their own fold structure. `SC_AUTOMATICFOLD_CLICK` is more likely to be set off when an application would like to add or change click behaviour such as showing method headers only when Shift+Alt is used in conjunction with a click.

| Symbol | Value | Effect |
|---|---|---|
| SC_AUTOMATICFOLD_NONE | 0 | Value with no automatic behaviour. |
| SC_AUTOMATICFOLD_SHOW | 1 | Automatically show lines as needed. This avoids sending the `SCN_NEEDSHOWN` notification. |
| SC_AUTOMATICFOLD_CLICK | 2 | Handle clicks in fold margin automatically. This avoids sending the `SCN_MARGINCLICK` notification for folding margins. |
| SC_AUTOMATICFOLD_CHANGE | 4 | Show lines as needed when fold structure is changed. The `SCN_MODIFIED` notification is still sent unless it is disabled by the container. |

**SCI_CONTRACTEDFOLDNEXT(line lineStart) → line** \
Search efficiently for lines that are contracted fold headers. This is useful when saving the user's folding when switching documents or saving folding with a file. The search starts at line number `lineStart` and continues forwards to the end of the file. `lineStart` is returned if it is a contracted fold header otherwise the next contracted fold header is returned. If there are no more contracted fold headers then -1 is returned.

**SCI_ENSUREVISIBLE(line line)** \
**SCI_ENSUREVISIBLEENFORCEPOLICY(line line)** \
A line may be hidden because more than one of its parent lines is contracted. Both these message travels up the fold hierarchy, expanding any contracted folds until they reach the top level. The line will then be visible. If you use `SCI_ENSUREVISIBLEENFORCEPOLICY`, the vertical caret policy set by [`SCI_SETVISIBLEPOLICY`](ScrollingAndAutomaticScrolling.md#SCI_SETVISIBLEPOLICY) is then applied.
