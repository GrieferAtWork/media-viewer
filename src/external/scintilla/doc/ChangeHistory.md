# Change history

Scintilla can display document changes (modified, saved, ...) in the margin or in the text.

The main states are original text that has not been modified, modified, and modified then saved. As it is possible to undo to before the save point, there are additional states for reverted from save and reverted back to original from save. The reverted states are different to the saved document on disk so some applications may want to display these states just like the main modified state.

![Change history markers and indicators.](../src/doc/ChangeHistory.png)

The image shows the default visuals which can be altered by the application. In the text, inserted characters appear with coloured underlines and points where characters were deleted are shown with small triangles. The margin shows a block indicating the overall state of the line, prioritizing the more consequential modified states. The states are modified (orange), saved (green), saved then reverted to modified (green-yellow), and saved then reverted to original (cyan).

This feature uses a moderate amount of memory proportional to the amount of modifications made. On huge documents, this could be significant so could be disabled when it would cause excessive memory use.

If the applications wants to display a simplified set of visuals without differentiating between modifications that have been reverted then assign the same attributes to multiple markers and indicators.

[`SCI_SETCHANGEHISTORY(int changeHistory)`](#SCI_SETCHANGEHISTORY) \
[`SCI_GETCHANGEHISTORY → int`](#SCI_GETCHANGEHISTORY)

**SCI_SETCHANGEHISTORY(int changeHistory)** \
**SCI_GETCHANGEHISTORY → int** \
`SCI_SETCHANGEHISTORY` turns this feature on and off and determines whether changes are visible in the margin or text or both.

Change history depends on the undo history and can only be enabled when undo history is enabled and empty. It should be enabled once when a file is loaded after calling [SCI_SETUNDOCOLLECTION(true)](UndoAndRedo.md#SCI_SETUNDOCOLLECTION) and [SCI_SETSAVEPOINT](TextRetrievalAndModification.md#SCI_SETSAVEPOINT).

The `changeHistory` argument can be a combination of:

| | | |
|---|---|---|
| `SC_CHANGE_HISTORY_DISABLED` | 0 | The default: change history turned off. |
| `SC_CHANGE_HISTORY_ENABLED` | 1 | Track changes to the document. |
| `SC_CHANGE_HISTORY_MARKERS` | 2 | Display changes in the margin using the `SC_MARKNUM_HISTORY` markers. |
| `SC_CHANGE_HISTORY_INDICATORS` | 4 | Display changes in the text using the `INDICATOR_HISTORY` indicators. |

There are default visuals assigned to each history marker and indicator but these may be overridden by the application.

Markers:

| | | | |
|---|---|---|---|
| `SC_MARKNUM_HISTORY_REVERTED_TO_ORIGIN` | 21 | A change was made to this line and saved but then reverted to its original state. | This line is different to its state on disk. |
| `SC_MARKNUM_HISTORY_SAVED` | 22 | This line was modified and saved. | This line is the same as its state on disk. |
| `SC_MARKNUM_HISTORY_MODIFIED` | 23 | This line was modified but not yet saved. | This line is different to its state on disk. |
| `SC_MARKNUM_HISTORY_REVERTED_TO_MODIFIED` | 24 | A change was made to this line and saved but then reverted but not to its original state. | This line is different to its state on disk. |

The bits used for change history markers are specified by `SC_MASK_HISTORY`, which is commonly used as an argument to `SCI_SETMARGINMASKN` when defining a margin to be used for change history.

Indicators:

| | | | |
|---|---|---|---|
| `INDICATOR_HISTORY_REVERTED_TO_ORIGIN_INSERTION` | 36 | Text was deleted and saved but then reverted to its original state. | This text has not been saved to disk. |
| `INDICATOR_HISTORY_REVERTED_TO_ORIGIN_DELETION` | 37 | Text was inserted and saved but then reverted to its original state. | There is text on disk that is missing. |
| `INDICATOR_HISTORY_SAVED_INSERTION` | 38 | Text was inserted and saved. | This text is the same as on disk. |
| `INDICATOR_HISTORY_SAVED_DELETION` | 39 | Text was deleted and saved. | This range is the same as on disk. |
| `INDICATOR_HISTORY_MODIFIED_INSERTION` | 40 | Text was inserted but not yet saved. | This text has not been saved to disk. |
| `INDICATOR_HISTORY_MODIFIED_DELETION` | 41 | Text was deleted but not yet saved. | There is text on disk that is missing. |
| `INDICATOR_HISTORY_REVERTED_TO_MODIFIED_INSERTION` | 42 | Text was deleted and saved but then reverted but not to its original state. | This text has not been saved to disk. |
| `INDICATOR_HISTORY_REVERTED_TO_MODIFIED_DELETION` | 43 | Text was inserted and saved but then reverted but not to its original state. | There is text on disk that is missing. |
