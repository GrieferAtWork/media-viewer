# Brace highlighting

[`SCI_BRACEHIGHLIGHT(position posA, position posB)`](#SCI_BRACEHIGHLIGHT) \
[`SCI_BRACEBADLIGHT(position pos)`](#SCI_BRACEBADLIGHT) \
[`SCI_BRACEHIGHLIGHTINDICATOR(bool useSetting, int indicator)`](#SCI_BRACEHIGHLIGHTINDICATOR) \
[`SCI_BRACEBADLIGHTINDICATOR(bool useSetting, int indicator)`](#SCI_BRACEBADLIGHTINDICATOR) \
[`SCI_BRACEMATCH(position pos, int maxReStyle) → position`](#SCI_BRACEMATCH) \
[`SCI_BRACEMATCHNEXT(position pos, position startPos) → position`](#SCI_BRACEMATCHNEXT)

**SCI_BRACEHIGHLIGHT(position posA, position posB)** \
Up to two characters can be highlighted in a 'brace highlighting style', which is defined as style number [`STYLE_BRACELIGHT`](StyleDefinition.md#StyleDefinition) (34). If you have enabled indent guides, you may also wish to highlight the indent that corresponds with the brace. You can locate the column with [`SCI_GETCOLUMN`](Information.md#SCI_GETCOLUMN) and highlight the indent with [`SCI_SETHIGHLIGHTGUIDE`](TabsAndIndentationGuides.md#SCI_SETHIGHLIGHTGUIDE).

**SCI_BRACEBADLIGHT(position pos)** \
If there is no matching brace then the [brace badlighting style](StyleDefinition.md#StyleDefinition), style `STYLE_BRACEBAD` (35), can be used to show the brace that is unmatched. Using a position of `INVALID_POSITION` (-1) removes the highlight.

**SCI_BRACEHIGHLIGHTINDICATOR(bool useSetting, int indicator)** \
Use specified indicator to highlight matching braces instead of changing their style.

**SCI_BRACEBADLIGHTINDICATOR(bool useSetting, int indicator)** \
Use specified indicator to highlight non matching brace instead of changing its style.

**SCI_BRACEMATCH(position pos, int maxReStyle) → position** \
The `SCI_BRACEMATCH` message finds a corresponding matching brace given `pos`, the position of one brace. The brace characters handled are '(', ')', '[', ']', '{', '}', '<', and '>'. The search is forwards from an opening brace and backwards from a closing brace. If the character at position is not a brace character, or a matching brace cannot be found, the return value is -1. Otherwise, the return value is the position of the matching brace.

A match only occurs if the style of the matching brace is the same as the starting brace or the matching brace is beyond the end of styling. Nested braces are handled correctly. The `maxReStyle` parameter must currently be 0 - it may be used in the future to limit the length of brace searches.

**SCI_BRACEMATCHNEXT(position pos, position startPos) → position** \
Similar to `SCI_BRACEMATCH`, but matching starts at the explicit start position `startPos` instead of the implicitly next position `pos ± 1`.
