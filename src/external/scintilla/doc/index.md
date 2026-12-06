| | |
|---|---|
| ![Scintilla icon](../src/doc/SciTEIco.png) | [Scintilla](index.html) |

# Scintilla Documentation

Last edited 1 October 2026 NH

Scintilla 5 has moved the lexers from Scintilla into a new [Lexilla](Lexilla.html) project. \
There is [a guide to migrating to Lexilla](Scintilla5Migration.html).

There is [an overview of the internal design of Scintilla](Design.html). \
[Some notes on using Scintilla](ScintillaUsage.html). \
[How to use the Scintilla Edit Control on Windows](Steps.html). \
[A simple sample using Scintilla from C++ on Windows](https://www.scintilla.org/dmapp.zip). \
[A simple sample using Scintilla from Visual Basic](https://www.scintilla.org/SciTry.vb). \
[Bait is a tiny sample using Scintilla on GTK](https://www.scintilla.org/bait.zip). \
[ScintillaTest is a more complete GTK sample which can be used to find bugs or prototype new features.](https://www.scintilla.org/ScintillaTest.zip) \
[A detailed description of how to write a lexer, including a discussion of folding](Lexer.txt). \
[ Beginner's Guide to lexing and folding](https://github.com/geany/geany/files/5204338/Scintilla-var.aq-Tutorial.pdf). \
[ Video on writing a lexer with wxStyledTextCtrl](https://www.youtube.com/watch?v=M07iGUA07rY). \
The [coding style](SciCoding.html) used in Scintilla and SciTE is worth following if you want to contribute code to Scintilla but is not compulsory.

## Contents

| | | |
|---|---|---|
| ○ [Text retrieval and modification](TextRetrievalAndModification.md#TextRetrievalAndModification) | ○ [Information](Information.md#Information) | ○ [By character or UTF-16 code unit](ByCharacterOrCodeUnit.md#ByCharacterOrCodeUnit) |
| ○ [Error handling](ErrorHandling.md#ErrorHandling) | ○ [Selection](Selection.md#Selection) | ○ [Multiple Selection and Virtual Space](MultipleSelectionAndVirtualSpace.md#MultipleSelectionAndVirtualSpace) |
| ○ [Overtype](Overtype.md#Overtype) | ○ [Searching and replacing](Searching.md#Searching) | ○ [Cut, copy and paste](CutCopyAndPaste.md#CutCopyAndPaste) |
| ○ [Undo and Redo](UndoAndRedo.md#UndoAndRedo) | ○ [Undo save and restore](UndoSaveRestore.md#UndoSaveRestore) | ○ [Change history](ChangeHistory.md#ChangeHistory) |
| ○ [Scrolling and automatic scrolling](ScrollingAndAutomaticScrolling.md#ScrollingAndAutomaticScrolling) | ○ [White space](WhiteSpace.md#WhiteSpace) | ○ [Cursor](Cursor.md#Cursor) |
| ○ [Mouse capture](MouseCapture.md#MouseCapture) | ○ [Line endings](LineEndings.md#LineEndings) | ○ [Words](Words.md#Words) |
| ○ [Styling](Styling.md#Styling) | ○ [Style definition](StyleDefinition.md#StyleDefinition) | ○ [Element colours](ElementColours.md#ElementColours) |
| ○ [Selection, caret, and hotspot styles](CaretAndSelectionStyles.md#CaretAndSelectionStyles) | ○ [Character representations](CharacterRepresentations.md#CharacterRepresentations) | ○ [Margins](Margins.md#Margins) |
| ○ [Annotations](Annotations.md#Annotations) | ○ [End of Line Annotations](EndOfLineAnnotations.md#EndOfLineAnnotations) | ○ [Other settings](OtherSettings.md#OtherSettings) |
| ○ [Brace highlighting](BraceHighlighting.md#BraceHighlighting) | ○ [Tabs and Indentation Guides](TabsAndIndentationGuides.md#TabsAndIndentationGuides) | ○ [Markers](Markers.md#Markers) |
| ○ [Indicators](Indicators.md#Indicators) | ○ [Autocompletion](Autocompletion.md#Autocompletion) | ○ [User lists](UserLists.md#UserLists) |
| ○ [Call tips](CallTips.md#CallTips) | ○ [Keyboard commands](KeyboardCommands.md#KeyboardCommands) | ○ [Key bindings](KeyBindings.md#KeyBindings) |
| ○ [Popup edit menu](PopupEditMenu.md#PopupEditMenu) | ○ [Macro recording](MacroRecording.md#MacroRecording) | ○ [Printing](Printing.md#Printing) |
| ○ [Direct access](DirectAccess.md#DirectAccess) | ○ [Multiple views](MultipleViews.md#MultipleViews) | ○ [Background loading and saving](BackgroundLoadSave.md#BackgroundLoadSave) |
| ○ [Document interface](DocumentInterface.md#DocumentInterface) | ○ [Folding](Folding.md#Folding) | ○ [Line wrapping](LineWrapping.md#LineWrapping) |
| ○ [Zooming](Zooming.md#Zooming) | ○ [Long lines](LongLines.md#LongLines) | ○ [Accessibility](Accessibility.md#Accessibility) |
| ○ [Lexer](Lexer.md#Lexer) | ○ [Lexer objects](LexerObjects.md#LexerObjects) | ○ [Notifications](Notifications.md#Notifications) |
| ○ [Images](Images.md#Images) | ○ [GTK](GTK.md#GTK) | ○ [Provisional messages](ProvisionalMessages.md#ProvisionalMessages) |
| ○ [Deprecated messages](DeprecatedMessages.md#DeprecatedMessages) | ○ [Edit messages never supported by Scintilla](EditMessagesNeverSupportedByScintilla.md#EditMessagesNeverSupportedByScintilla) | ○ [Removed features](RemovedFeatures.md#RemovedFeatures) |
| ○ [Building Scintilla](BuildingScintilla.md#BuildingScintilla) |  |  |

Messages with names of the form `SCI_SETxxxxx` often have a companion `SCI_GETxxxxx`. To save tedious repetition, if the `SCI_GETxxxxx` message returns the value set by the `SCI_SETxxxxx` message, the `SET` routine is described and the `GET` routine is left to your imagination.
