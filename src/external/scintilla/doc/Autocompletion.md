# Autocompletion

Autocompletion displays a list box showing likely identifiers based upon the user's typing. The user chooses the currently selected item by pressing the tab character or another character that is a member of the fillup character set defined with `SCI_AUTOCSETFILLUPS`. Autocompletion is triggered by your application. For example, in C if you detect that the user has just typed `fred.` you could look up `fred`, and if it has a known list of members, you could offer them in an autocompletion list. Alternatively, you could monitor the user's typing and offer a list of likely items once their typing has narrowed down the choice to a reasonable list. As yet another alternative, you could define a key code to activate the list.

When the user makes a selection from the list the container is sent a [`SCN_AUTOCSELECTION`](Notifications.md#SCN_AUTOCSELECTION) [notification message](Notifications.md#Notifications). On return from the notification Scintilla will insert the selected text and the container is sent a [`SCN_AUTOCCOMPLETED`](Notifications.md#SCN_AUTOCCOMPLETED) [notification message](Notifications.md#Notifications) unless the autocompletion list has been cancelled, for example by the container sending [`SCI_AUTOCCANCEL`](#SCI_AUTOCCANCEL).

To make use of autocompletion you must monitor each character added to the document. See `SciTEBase::CharAdded()` in SciTEBase.cxx for an example of autocompletion.

[`SCI_AUTOCSHOW(position lengthEntered, const char *itemList)`](#SCI_AUTOCSHOW) \
[`SCI_AUTOCCANCEL`](#SCI_AUTOCCANCEL) \
[`SCI_AUTOCACTIVE → bool`](#SCI_AUTOCACTIVE) \
[`SCI_AUTOCPOSSTART → position`](#SCI_AUTOCPOSSTART) \
[`SCI_AUTOCCOMPLETE`](#SCI_AUTOCCOMPLETE) \
[`SCI_AUTOCSTOPS(<unused>, const char *characterSet)`](#SCI_AUTOCSTOPS) \
[`SCI_AUTOCSETSEPARATOR(int separatorCharacter)`](#SCI_AUTOCSETSEPARATOR) \
[`SCI_AUTOCGETSEPARATOR → int`](#SCI_AUTOCGETSEPARATOR) \
[`SCI_AUTOCSELECT(<unused>, const char *select)`](#SCI_AUTOCSELECT) \
[`SCI_AUTOCGETCURRENT → int`](#SCI_AUTOCGETCURRENT) \
[`SCI_AUTOCGETCURRENTTEXT(<unused>, char *text) → int`](#SCI_AUTOCGETCURRENTTEXT) \
[`SCI_AUTOCSETCANCELATSTART(bool cancel)`](#SCI_AUTOCSETCANCELATSTART) \
[`SCI_AUTOCGETCANCELATSTART → bool`](#SCI_AUTOCGETCANCELATSTART) \
[`SCI_AUTOCSETFILLUPS(<unused>, const char *characterSet)`](#SCI_AUTOCSETFILLUPS) \
[`SCI_AUTOCSETCHOOSESINGLE(bool chooseSingle)`](#SCI_AUTOCSETCHOOSESINGLE) \
[`SCI_AUTOCGETCHOOSESINGLE → bool`](#SCI_AUTOCGETCHOOSESINGLE) \
[`SCI_AUTOCSETIGNORECASE(bool ignoreCase)`](#SCI_AUTOCSETIGNORECASE) \
[`SCI_AUTOCGETIGNORECASE → bool`](#SCI_AUTOCGETIGNORECASE) \
[`SCI_AUTOCSETCASEINSENSITIVEBEHAVIOUR(int behaviour)`](#SCI_AUTOCSETCASEINSENSITIVEBEHAVIOUR) \
[`SCI_AUTOCGETCASEINSENSITIVEBEHAVIOUR → int`](#SCI_AUTOCGETCASEINSENSITIVEBEHAVIOUR) \
[`SCI_AUTOCSETMULTI(int multi)`](#SCI_AUTOCSETMULTI) \
[`SCI_AUTOCGETMULTI → int`](#SCI_AUTOCGETMULTI) \
[`SCI_AUTOCSETORDER(int order)`](#SCI_AUTOCSETORDER) \
[`SCI_AUTOCGETORDER → int`](#SCI_AUTOCGETORDER) \
[`SCI_AUTOCSETAUTOHIDE(bool autoHide)`](#SCI_AUTOCSETAUTOHIDE) \
[`SCI_AUTOCGETAUTOHIDE → bool`](#SCI_AUTOCGETAUTOHIDE) \
[`SCI_AUTOCSETDROPRESTOFWORD(bool dropRestOfWord)`](#SCI_AUTOCSETDROPRESTOFWORD) \
[`SCI_AUTOCGETDROPRESTOFWORD → bool`](#SCI_AUTOCGETDROPRESTOFWORD) \
[`SCI_AUTOCSETOPTIONS(int options)`](#SCI_AUTOCSETOPTIONS) \
[`SCI_AUTOCGETOPTIONS → int`](#SCI_AUTOCGETOPTIONS) \
[`SCI_REGISTERIMAGE(int type, const char *xpmData)`](#SCI_REGISTERIMAGE) \
[`SCI_REGISTERRGBAIMAGE(int type, const char *pixels)`](#SCI_REGISTERRGBAIMAGE) \
[`SCI_CLEARREGISTEREDIMAGES`](#SCI_CLEARREGISTEREDIMAGES) \
[`SCI_AUTOCSETTYPESEPARATOR(int separatorCharacter)`](#SCI_AUTOCSETTYPESEPARATOR) \
[`SCI_AUTOCGETTYPESEPARATOR → int`](#SCI_AUTOCGETTYPESEPARATOR) \
[`SCI_AUTOCSETMAXHEIGHT(int rowCount)`](#SCI_AUTOCSETMAXHEIGHT) \
[`SCI_AUTOCGETMAXHEIGHT → int`](#SCI_AUTOCGETMAXHEIGHT) \
[`SCI_AUTOCSETMAXWIDTH(int characterCount)`](#SCI_AUTOCSETMAXWIDTH) \
[`SCI_AUTOCGETMAXWIDTH → int`](#SCI_AUTOCGETMAXWIDTH) \
[`SCI_AUTOCSETSTYLE(int style)`](#SCI_AUTOCSETSTYLE) \
[`SCI_AUTOCGETSTYLE → int`](#SCI_AUTOCGETSTYLE) \
[`SCI_AUTOCSETIMAGESCALE(int scalePercent)`](#SCI_AUTOCSETIMAGESCALE) \
[`SCI_AUTOCGETIMAGESCALE → int`](#SCI_AUTOCGETIMAGESCALE) \
[`SC_ELEMENT_LIST : colouralpha`](#SC_ELEMENT_LIST) \
[`SC_ELEMENT_LIST_BACK : colouralpha`](#SC_ELEMENT_LIST_BACK) \
[`SC_ELEMENT_LIST_SELECTED : colouralpha`](#SC_ELEMENT_LIST_SELECTED) \
[`SC_ELEMENT_LIST_SELECTED_BACK : colouralpha`](#SC_ELEMENT_LIST_SELECTED_BACK)

**SCI_AUTOCSHOW(position lengthEntered, const char *itemList)** \
This message causes a list to be displayed. `lengthEntered` is the number of characters of the word already entered and `itemList` is the list of words separated by separator characters. The initial separator character is a space but this can be set or got with [`SCI_AUTOCSETSEPARATOR`](#SCI_AUTOCSETSEPARATOR) and [`SCI_AUTOCGETSEPARATOR`](#SCI_AUTOCGETSEPARATOR).

With default settings, the list of words should be in sorted order. If set to ignore case mode with [`SCI_AUTOCSETIGNORECASE`](#SCI_AUTOCSETIGNORECASE), then strings are matched after being converted to upper case. One result of this is that the list should be sorted with the punctuation characters '[', '\', ']', '^', '_', and '`' sorted after letters. Alternative handling of list order may be specified with [SCI_AUTOCSETORDER](#SCI_AUTOCSETORDER)

**SCI_AUTOCCANCEL** \
This message cancels any displayed autocompletion list. When in autocompletion mode, the list should disappear when the user types a character that can not be part of the autocompletion, such as '.', '(' or '[' when typing an identifier. A set of characters that will cancel autocompletion can be specified with [`SCI_AUTOCSTOPS`](#SCI_AUTOCSTOPS).

**SCI_AUTOCACTIVE → bool** \
This message returns non-zero if there is an active autocompletion list and zero if there is not.

**SCI_AUTOCPOSSTART → position** \
This returns the value of the current position when `SCI_AUTOCSHOW` started display of the list.

**SCI_AUTOCCOMPLETE** \
This message triggers autocompletion. This has the same effect as the tab key.

**SCI_AUTOCSTOPS(<unused>, const char *characterSet)** \
The `characterSet` argument is a string containing a list of characters that will automatically cancel the autocompletion list. When you start the editor, this list is empty.

**SCI_AUTOCSETSEPARATOR(int separatorCharacter)** \
**SCI_AUTOCGETSEPARATOR → int** \
These two messages set and get the separator character used to separate words in the `SCI_AUTOCSHOW` list. The default is the space character.

**SCI_AUTOCSELECT(<unused>, const char *select)** \
**SCI_AUTOCGETCURRENT → int** \
This message selects an item in the autocompletion list. It searches the list of words for the first that matches `select`. By default, comparisons are case sensitive, but you can change this with [`SCI_AUTOCSETIGNORECASE`](#SCI_AUTOCSETIGNORECASE). The match is character by character for the length of the `select` string. That is, if select is "Fred" it will match "Frederick" if this is the first item in the list that begins with "Fred". If an item is found, it is selected. If the item is not found, the autocompletion list closes if auto-hide is true (see [`SCI_AUTOCSETAUTOHIDE`](#SCI_AUTOCSETAUTOHIDE)). \
The current selection index can be retrieved with `SCI_AUTOCGETCURRENT`.

**SCI_AUTOCGETCURRENTTEXT(<unused>, char *text NUL-terminated) → int** \
This message retrieves the current selected text in the autocompletion list. Normally the [`SCN_AUTOCSELECTION`](Notifications.md#SCN_AUTOCSELECTION) notification is used instead.

The value is copied to the `text` buffer, returning the length (not including the terminating 0). If not found, an empty string is copied to the buffer and 0 is returned.

If the value argument is 0 then the length that should be allocated to store the value is returned; again, the terminating 0 is not included.

**SCI_AUTOCSETCANCELATSTART(bool cancel)** \
**SCI_AUTOCGETCANCELATSTART → bool** \
The default behaviour is for the list to be cancelled if the caret moves to the location it was at when the list was displayed. By calling this message with a `false` argument, the list is not cancelled until the caret moves at least one character before the word being completed.

**SCI_AUTOCSETFILLUPS(<unused>, const char *characterSet)** \
If a fillup character is typed with an autocompletion list active, the currently selected item in the list is added into the document, then the fillup character is added. Common fillup characters are '(', '[' and '.' but others are possible depending on the language. By default, no fillup characters are set.

**SCI_AUTOCSETCHOOSESINGLE(bool chooseSingle)** \
**SCI_AUTOCGETCHOOSESINGLE → bool** \
If you use `SCI_AUTOCSETCHOOSESINGLE(1)` and a list has only one item, it is automatically added and no list is displayed. The default is to display the list even if there is only a single item.

**SCI_AUTOCSETIGNORECASE(bool ignoreCase)** \
**SCI_AUTOCGETIGNORECASE → bool** \
By default, matching of characters to list members is case sensitive. These messages let you set and get case sensitivity.

**SCI_AUTOCSETCASEINSENSITIVEBEHAVIOUR(int behaviour)** \
**SCI_AUTOCGETCASEINSENSITIVEBEHAVIOUR → int** \
When autocompletion is set to ignore case (`SCI_AUTOCSETIGNORECASE`), by default it will nonetheless select the first list member that matches in a case sensitive way to entered characters. This corresponds to a behaviour property of `SC_CASEINSENSITIVEBEHAVIOUR_RESPECTCASE` (0). If you want autocompletion to ignore case at all, choose `SC_CASEINSENSITIVEBEHAVIOUR_IGNORECASE` (1).

**SCI_AUTOCSETMULTI(int multi)** \
**SCI_AUTOCGETMULTI → int** \
When autocompleting with multiple selections present, the autocompleted text can go into just the main selection with `SC_MULTIAUTOC_ONCE` (0) or into each selection with `SC_MULTIAUTOC_EACH` (1). The default is `SC_MULTIAUTOC_ONCE`.

**SCI_AUTOCSETORDER(int order)** \
**SCI_AUTOCGETORDER → int** \
The default setting `SC_ORDER_PRESORTED` (0) requires that the list be provided in alphabetical sorted order.

Sorting the list can be done by Scintilla instead of the application with `SC_ORDER_PERFORMSORT` (1). This will take additional time.

Applications that wish to prioritize some values and show the list in order of priority instead of alphabetical order can use `SC_ORDER_CUSTOM` (2). This requires extra processing in [SCI_AUTOCSHOW](#SCI_AUTOCSHOW) to create a sorted index.

Setting the order should be done before calling [SCI_AUTOCSHOW](#SCI_AUTOCSHOW).

**SCI_AUTOCSETAUTOHIDE(bool autoHide)** \
**SCI_AUTOCGETAUTOHIDE → bool** \
By default, the list is cancelled if there are no viable matches (the user has typed characters that no longer match a list entry). If you want to keep displaying the original list, set `autoHide` to `false`. This also effects [`SCI_AUTOCSELECT`](#SCI_AUTOCSELECT).

**SCI_AUTOCSETDROPRESTOFWORD(bool dropRestOfWord)** \
**SCI_AUTOCGETDROPRESTOFWORD → bool** \
When an item is selected, any word characters following the caret are first erased if `dropRestOfWord` is set `true`. The default is `false`.

**SCI_AUTOCSETOPTIONS(int options)** \
**SCI_AUTOCGETOPTIONS → int** \
Set options for autocompletion from the following list.

| Symbol | Value | Purpose |
|---|---|---|
| `SC_AUTOCOMPLETE_NORMAL` | 0 | Display autocompletion using default settings. |
| `SC_AUTOCOMPLETE_FIXED_SIZE` | 1 | On Win32 only, use a fixed size list instead of one that can be resized by the user. This also avoids a header rectangle above the list. |
| `SC_AUTOCOMPLETE_SELECT_FIRST_ITEM` | 2 | Always select the first item from the autocompletion list regardless of the value entered in the editor. Useful when the autocompletion logic of the application sorts autocompletion entries so that the best match is always at the top of the list. Without this option, Scintilla selects the item from the autocompletion list matching the value entered in the editor. |

**SCI_REGISTERIMAGE(int type, const char *xpmData)** \
**SCI_REGISTERRGBAIMAGE(int type, const char *pixels)** \
**SCI_CLEARREGISTEREDIMAGES** \
**SCI_AUTOCSETTYPESEPARATOR(int separatorCharacter)** \
**SCI_AUTOCGETTYPESEPARATOR → int** \
Autocompletion list items may display an image as well as text. Each image is first registered with an integer type. Then this integer is included in the text of the list separated by a '?' from the text. For example, "fclose?2 fopen" displays image 2 before the string "fclose" and no image before "fopen". The images are in either the [XPM format](#XPM) (`SCI_REGISTERIMAGE`) or [RGBA format](#RGBA) (`SCI_REGISTERRGBAIMAGE`). For `SCI_REGISTERRGBAIMAGE` the width and height must previously been set with the [`SCI_RGBAIMAGESETWIDTH`](Markers.md#SCI_RGBAIMAGESETWIDTH) and [`SCI_RGBAIMAGESETHEIGHT`](Markers.md#SCI_RGBAIMAGESETHEIGHT) messages. The set of registered images can be cleared with `SCI_CLEARREGISTEREDIMAGES` and the '?' separator changed with `SCI_AUTOCSETTYPESEPARATOR`.

**SCI_AUTOCSETMAXHEIGHT(int rowCount)** \
**SCI_AUTOCGETMAXHEIGHT → int** \
Get or set the maximum number of rows that will be visible in an autocompletion list. If there are more rows in the list, then a vertical scrollbar is shown. The default is 5.

**SCI_AUTOCSETMAXWIDTH(int characterCount)** \
**SCI_AUTOCGETMAXWIDTH → int** \
Get or set the maximum width of an autocompletion list expressed as the number of characters in the longest item that will be totally visible. If zero (the default) then the list's width is calculated to fit the item with the most characters. Any items that cannot be fully displayed within the available width are indicated by the presence of ellipsis.

**SCI_AUTOCSETSTYLE(int style)** \
**SCI_AUTOCGETSTYLE → int** \
Get or set the style used by autocompletion lists to determine the font facename, size and character set used to display characters. Defaults to [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition). Always call [SCI_ALLOCATEEXTENDEDSTYLES(1)](TextRetrievalAndModification.md#SCI_ALLOCATEEXTENDEDSTYLES) before `SCI_AUTOCSETSTYLE` and use the result as the argument to `SCI_AUTOCSETSTYLE` and `SCI_STYLESETFONT` and others.

**SCI_AUTOCSETIMAGESCALE(int scalePercent)** \
**SCI_AUTOCGETIMAGESCALE → int** \
Get or set the scale factor in percent for *all* autocompletion list images. This is useful on macOS with a retina display where each display unit is 2 pixels: use a factor of 200 so that each image pixel is displayed using a screen pixel. The default scale, 100, will stretch each image pixel to cover 4 screen pixels on a retina display.

This is currently only implemented for the Qt and GTK platforms.

**SC_ELEMENT_LIST : colouralpha** \
**SC_ELEMENT_LIST_BACK : colouralpha** \
**SC_ELEMENT_LIST_SELECTED : colouralpha** \
**SC_ELEMENT_LIST_SELECTED_BACK : colouralpha** \
The colours used for autocompletion lists may be customised on Win32 using [`SCI_SETELEMENTCOLOUR`](ElementColours.md#SCI_SETELEMENTCOLOUR).
