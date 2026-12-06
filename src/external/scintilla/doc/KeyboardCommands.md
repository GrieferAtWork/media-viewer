# Keyboard commands

To allow the container application to perform any of the actions available to the user with keyboard, all the keyboard actions are messages. They do not take any parameters. These commands are also used when redefining the key bindings with the [`SCI_ASSIGNCMDKEY`](KeyBindings.md#SCI_ASSIGNCMDKEY) message.

| | | | |
|---|---|---|---|
| `SCI_LINEDOWN` | `SCI_LINEDOWNEXTEND` | `SCI_LINEDOWNRECTEXTEND` | `SCI_LINESCROLLDOWN` |
| `SCI_LINEUP` | `SCI_LINEUPEXTEND` | `SCI_LINEUPRECTEXTEND` | `SCI_LINESCROLLUP` |
| `SCI_PARADOWN` | `SCI_PARADOWNEXTEND` | `SCI_PARAUP` | `SCI_PARAUPEXTEND` |
| `SCI_CHARLEFT` | `SCI_CHARLEFTEXTEND` | `SCI_CHARLEFTRECTEXTEND` |  |
| `SCI_CHARRIGHT` | `SCI_CHARRIGHTEXTEND` | `SCI_CHARRIGHTRECTEXTEND` |  |
| `SCI_WORDLEFT` | `SCI_WORDLEFTEXTEND` | `SCI_WORDRIGHT` | `SCI_WORDRIGHTEXTEND` |
| `SCI_WORDLEFTEND` | `SCI_WORDLEFTENDEXTEND` | `SCI_WORDRIGHTEND` | `SCI_WORDRIGHTENDEXTEND` |
| `SCI_WORDPARTLEFT` | `SCI_WORDPARTLEFTEXTEND` | `SCI_WORDPARTRIGHT` | `SCI_WORDPARTRIGHTEXTEND` |
| `SCI_HOME` | `SCI_HOMEEXTEND` | `SCI_HOMERECTEXTEND` |  |
| `SCI_HOMEDISPLAY` | `SCI_HOMEDISPLAYEXTEND` | `SCI_HOMEWRAP` | `SCI_HOMEWRAPEXTEND` |
| `SCI_VCHOME` | `SCI_VCHOMEEXTEND` | `SCI_VCHOMERECTEXTEND` |  |
| `SCI_VCHOMEWRAP` | `SCI_VCHOMEWRAPEXTEND` | `SCI_VCHOMEDISPLAY` | `SCI_VCHOMEDISPLAYEXTEND` |
| `SCI_LINEEND` | `SCI_LINEENDEXTEND` | `SCI_LINEENDRECTEXTEND` |  |
| `SCI_LINEENDDISPLAY` | `SCI_LINEENDDISPLAYEXTEND` | `SCI_LINEENDWRAP` | `SCI_LINEENDWRAPEXTEND` |
| `SCI_DOCUMENTSTART` | `SCI_DOCUMENTSTARTEXTEND` | `SCI_DOCUMENTEND` | `SCI_DOCUMENTENDEXTEND` |
| `SCI_PAGEUP` | `SCI_PAGEUPEXTEND` | `SCI_PAGEUPRECTEXTEND` |  |
| `SCI_PAGEDOWN` | `SCI_PAGEDOWNEXTEND` | `SCI_PAGEDOWNRECTEXTEND` |  |
| `SCI_STUTTEREDPAGEUP` | `SCI_STUTTEREDPAGEUPEXTEND` |  |  |
| `SCI_STUTTEREDPAGEDOWN` | `SCI_STUTTEREDPAGEDOWNEXTEND` |  |  |
| `SCI_DELETEBACK` | `SCI_DELETEBACKNOTLINE` |  |  |
| `SCI_DELWORDLEFT` | `SCI_DELWORDRIGHT` | `SCI_DELWORDRIGHTEND` |  |
| `SCI_DELLINELEFT` | `SCI_DELLINERIGHT` | `SCI_LINEDELETE` | `SCI_LINECUT` |
| `SCI_LINECOPY` | `SCI_LINETRANSPOSE` | `SCI_LINEREVERSE` | `SCI_LINEDUPLICATE` |
| `SCI_LOWERCASE` | `SCI_UPPERCASE` | `SCI_CANCEL` | `SCI_EDITTOGGLEOVERTYPE` |
| `SCI_NEWLINE` | `SCI_FORMFEED` | `SCI_TAB` | `SCI_BACKTAB` |
| `SCI_SELECTIONDUPLICATE` | `SCI_VERTICALCENTRECARET` | `SCI_LINEINDENT` | `SCI_LINEDEDENT` |
| `SCI_MOVESELECTEDLINESUP` | `SCI_MOVESELECTEDLINESDOWN` |  |  |
| `SCI_SCROLLTOSTART` | `SCI_SCROLLTOEND` |  |  |

The `SCI_*EXTEND` messages extend the selection.

The `SCI_*RECTEXTEND` messages extend the rectangular selection (and convert regular selection to rectangular one, if any).

The `SCI_WORDPART*` commands are used to move between word segments marked by capitalisation (aCamelCaseIdentifier) or underscores (an_under_bar_ident).

The `SCI_WORD[LEFT|RIGHT]END*` commands are similar to `SCI_WORD[LEFT|RIGHT]*` but move between word ends instead of word starts.

The `SCI_HOME*` commands move the caret to the start of the line, while the `SCI_VCHOME*` commands move the caret to the first non-blank character of the line (ie. just after the indentation) unless it is already there; in this case, it acts as SCI_HOME*.

The `SCI_[HOME|LINEEND]DISPLAY*` commands are used when in line wrap mode to allow movement to the start or end of display lines as opposed to the normal `SCI_[HOME|LINEEND]` commands which move to the start or end of document lines.

The `SCI_[[VC]HOME|LINEEND]WRAP*` commands are like their namesakes `SCI_[[VC]HOME|LINEEND]*` except they behave differently when word-wrap is enabled: They go first to the start / end of the display line, like `SCI_[HOME|LINEEND]DISPLAY*`, but if the cursor is already at the point, it goes on to the start or end of the document line, as appropriate for `SCI_[[VC]HOME|LINEEND]*`.

The `SCI_LINE[INDENT|DEDENT]` commands are like `SCI_[BACK]TAB` but force the multiline behaviour of the second.

The `SCI_SCROLLTO[START|END]` commands scroll the document to the start or end without changing the selection. These commands match macOS platform conventions for the behaviour of the `home` and `end` keys. Scintilla can be made to match macOS applications by binding the `home` and `end` keys to these commands.

The `SCI_CANCEL` command cancels autocompletion and calltip display and drops any additional selections.
