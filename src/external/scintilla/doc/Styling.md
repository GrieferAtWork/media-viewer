# Styling

The styling messages allow you to assign styles to text. If your styling needs can be met by one of the standard lexers, or if you can write your own, then a lexer is probably the easiest way to style your document. If you choose to use the container to do the styling you can use the [`SCI_SETILEXER`](Lexer.md#SCI_SETILEXER) command to select `NULL`, in which case the container is sent a [`SCN_STYLENEEDED`](Notifications.md#SCN_STYLENEEDED) [notification](Notifications.md#Notifications) each time text needs styling for display. As another alternative, you might use idle time to style the document. Even if you use a lexer, you might use the styling commands to mark errors detected by a compiler. The following commands can be used.

[`SCI_GETENDSTYLED → position`](#SCI_GETENDSTYLED) \
[`SCI_STARTSTYLING(position start, int unused)`](#SCI_STARTSTYLING) \
[`SCI_SETSTYLING(position length, int style)`](#SCI_SETSTYLING) \
[`SCI_SETSTYLINGEX(position length, const char *styles)`](#SCI_SETSTYLINGEX) \
[`SCI_SETIDLESTYLING(int idleStyling)`](#SCI_SETIDLESTYLING) \
[`SCI_GETIDLESTYLING → int`](#SCI_GETIDLESTYLING) \
[`SCI_SETLINESTATE(line line, int state)`](#SCI_SETLINESTATE) \
[`SCI_GETLINESTATE(line line) → int`](#SCI_GETLINESTATE) \
[`SCI_GETMAXLINESTATE → int`](#SCI_GETMAXLINESTATE)

**SCI_GETENDSTYLED → position** \
Scintilla keeps a record of the last character that is likely to be styled correctly. This is moved forwards when characters after it are styled and moved backwards if changes are made to the text of the document before it. Before drawing text, this position is checked to see if any styling is needed and, if so, a [`SCN_STYLENEEDED`](Notifications.md#SCN_STYLENEEDED) notification message is sent to the container. The container can send `SCI_GETENDSTYLED` to work out where it needs to start styling. Scintilla will always ask to style whole lines.

**SCI_STARTSTYLING(position start, int unused)** \
This prepares for styling by setting the styling position `start` to start at. The unused argument was used in earlier versions but is now ignored. After `SCI_STARTSTYLING`, send multiple `SCI_SETSTYLING` messages for each lexical entity to style or send `SCI_SETSTYLINGEX` to style in blocks.

**SCI_SETSTYLING(position length, int style)** \
This message sets the style of `length` characters starting at the styling position and then increases the styling position by `length`, ready for the next call. `SCI_STARTSTYLING` should be called before the first call to this.

**SCI_SETSTYLINGEX(position length, const char *styles)** \
As an alternative to `SCI_SETSTYLING`, which applies the same style to each byte, you can use this message which specifies the styles for each of `length` bytes from the styling position and then increases the styling position by `length`, ready for the next call. `SCI_STARTSTYLING` should be called before the first call to this.

**SCI_SETIDLESTYLING(int idleStyling)** \
**SCI_GETIDLESTYLING → int** \
By default, `SC_IDLESTYLING_NONE` (0), syntax styling is performed for all the currently visible text before displaying it. On very large files, this may make scrolling down slow. With `SC_IDLESTYLING_TOVISIBLE` (1), a small amount of styling is performed before display and then further styling is performed incrementally in the background as an idle-time task. This may result in the text initially appearing uncoloured and then, some time later, it is coloured. Text after the currently visible portion may be styled in the background with `SC_IDLESTYLING_AFTERVISIBLE` (2). To style both before and after the visible text in the background use `SC_IDLESTYLING_ALL` (3).

Since wrapping also needs to perform styling and also uses idle time, this setting has no effect when the document is displayed wrapped.

**SCI_SETLINESTATE(line line, int state)** \
**SCI_GETLINESTATE(line line) → int** \
As well as the 8 bits of lexical state stored for each character there is also an integer stored for each line. This can be used for longer lived parse states such as what the current scripting language is in an ASP page. Use `SCI_SETLINESTATE` to set the integer value and `SCI_GETLINESTATE` to get the value. Changing the value produces a [SC_MOD_CHANGELINESTATE](Notifications.md#SC_MOD_CHANGELINESTATE) notification.

**SCI_GETMAXLINESTATE → int** \
This returns the last line that has any line state. This has been made less useful by an optimization that always allocates for all lines if any line's state was set. It can still distinguish cases where line state was never set for any lines.
