# Undo Save and Restore

This feature is unfinished and has limitations. When change history is active, it may show different changes than the previous session as undo actions performed in that session are discarded in some circumstances such as when detaching from a save point. A future version may add an API for archiving change history alongside undo history. The operation sequences discussed here are a 'golden path' that has been tested to some extent and calling the APIs in other circumstances or with out-of-bounds values may fail.

The behaviour of tentative actions in save and restore is uncertain as these are meant to be short-term states in language input and which need to synchronize with a language IME (input method editor). For now, restore the tentative point to -1 as it seems safest to regard the tentative change as committed.

Scintilla stores each change in an undo stack. Various inter-action points play roles in undo behaviour: actions count, save point, detach point, tentative point, and current action. Just like positions in documents, these points are between actions in the undo stack. Thus the current action specifies the number of actions that led to the current document state and actions after this are for redo. The save point specifies that the actions before this point are in the most recent save and actions after this are not yet saved.

When the user undoes from a save point and then performs a new change, the save point can no longer be reached and is -1. The detach point is the point at which the undo stack branched away from the saved state and is used by change history.

It is possible to retrieve the undo stack from Scintilla and subsequently restore the state of the stack.

An application may save both the document and its save stack between sessions to enable the user to return to the same state the next time they edit. For this to work, the loaded file must be exactly the same as when the undo stack was saved. If the file was changed, even in minor ways like converting line ends from Windows to Unix style then the undo actions will not line up so undo may fail completely and will produce unexpected results.

[`SCI_GETUNDOACTIONS → int`](#SCI_GETUNDOACTIONS) \
[`SCI_SETUNDOSAVEPOINT(int action)`](#SCI_SETUNDOSAVEPOINT) \
[`SCI_GETUNDOSAVEPOINT → int`](#SCI_GETUNDOSAVEPOINT) \
[`SCI_SETUNDODETACH(int action)`](#SCI_SETUNDODETACH) \
[`SCI_GETUNDODETACH → int`](#SCI_GETUNDODETACH) \
[`SCI_SETUNDOTENTATIVE(int action)`](#SCI_SETUNDOTENTATIVE) \
[`SCI_GETUNDOTENTATIVE → int`](#SCI_GETUNDOTENTATIVE) \
[`SCI_SETUNDOCURRENT(int action)`](#SCI_SETUNDOCURRENT) \
[`SCI_GETUNDOCURRENT → int`](#SCI_GETUNDOCURRENT) \
[`SCI_PUSHUNDOACTIONTYPE(int type, position pos)`](#SCI_PUSHUNDOACTIONTYPE) \
[`SCI_CHANGELASTUNDOACTIONTEXT(position length, const char *text)`](#SCI_CHANGELASTUNDOACTIONTEXT) \
[`SCI_GETUNDOACTIONTYPE(int action) → int`](#SCI_GETUNDOACTIONTYPE) \
[`SCI_GETUNDOACTIONPOSITION(int action) → position`](#SCI_GETUNDOACTIONPOSITION) \
[`SCI_GETUNDOACTIONTEXT(int action, char *text) → int`](#SCI_GETUNDOACTIONTEXT )

## Save

The retrieval APIs are the 'GET*' ones: `SCI_GETUNDOACTIONS`, `SCI_GETUNDOSAVEPOINT`, `SCI_GETUNDODETACH`, `SCI_GETUNDOTENTATIVE`, `SCI_GETUNDOCURRENT`, `SCI_GETUNDOACTIONTYPE`, `SCI_GETUNDOACTIONPOSITION`, and `SCI_GETUNDOACTIONTEXT`.

The `SCI_GETUNDOACTIONS`, `SCI_GETUNDOSAVEPOINT`, `SCI_GETUNDODETACH`, `SCI_GETUNDOTENTATIVE`, and `SCI_GETUNDOCURRENT` APIs each return a single value and may be called in any order.

The `SCI_GETUNDOACTIONTYPE`, `SCI_GETUNDOACTIONPOSITION`, and `SCI_GETUNDOACTIONTEXT` APIs take an action index and should be called with indices from 0 to one less than the result of `SCI_GETUNDOACTIONS`. The actions should only be iterated in the positive direction and should start from 0. That is because undo stack data is not all randomly accessible and iterating in other orders may take O(n^2) time. Data may also be inaccurate if a cursor is not initialised first with 0 index calls.

## Restore

Restoration is only possible when the undo state is empty so `SCI_EMPTYUNDOBUFFER` should be called first if there may already be some undo actions.

The restore APIs are the 'SET*' and others: `SCI_SETUNDOSAVEPOINT`, `SCI_SETUNDODETACH`, `SCI_SETUNDOTENTATIVE`, `SCI_SETUNDOCURRENT`, `SCI_PUSHUNDOACTIONTYPE`, and `SCI_CHANGELASTUNDOACTIONTEXT`.

The history should first be set up with `SCI_PUSHUNDOACTIONTYPE` and `SCI_CHANGELASTUNDOACTIONTEXT` then the save, detach, tentative, and current points set with `SCI_SETUNDOSAVEPOINT`, `SCI_SETUNDODETACH`, `SCI_SETUNDOTENTATIVE`, and `SCI_SETUNDOCURRENT`.

`SCI_PUSHUNDOACTIONTYPE(int type, position pos)` appends an action to the undo stack with a particular type and position then the text and length of that action are set with `SCI_CHANGELASTUNDOACTIONTEXT(position length, const char *text)`.

The last restoration API called should be `SCI_SETUNDOCURRENT` as this validates the restored history and values against the document. For example, an undo history that could cause a negative document length or insert / remove text outside the document is invalid. If the restored undo state is invalid then a failure status is set and the undo history cleared. Check for failure with [SCI_GETSTATUS](ErrorHandling.md#SCI_GETSTATUS).

The current implementation may only work when there is no tentative point.
