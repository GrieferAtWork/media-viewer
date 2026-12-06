# Long lines

You can choose to mark lines that exceed a given length by drawing a vertical line or by colouring the background of characters that exceed the set length.

[`SCI_SETEDGEMODE(int edgeMode)`](#SCI_SETEDGEMODE) \
[`SCI_GETEDGEMODE → int`](#SCI_GETEDGEMODE) \
[`SCI_SETEDGECOLUMN(position column)`](#SCI_SETEDGECOLUMN) \
[`SCI_GETEDGECOLUMN → position`](#SCI_GETEDGECOLUMN) \
[`SCI_SETEDGECOLOUR(colour edgeColour)`](#SCI_SETEDGECOLOUR) \
[`SCI_GETEDGECOLOUR → colour`](#SCI_GETEDGECOLOUR) \
\
[`SCI_MULTIEDGEADDLINE(position column, colour edgeColour)`](#SCI_MULTIEDGEADDLINE) \
[`SCI_MULTIEDGECLEARALL`](#SCI_MULTIEDGECLEARALL) \
[`SCI_GETMULTIEDGECOLUMN(int which) → position`](#SCI_GETMULTIEDGECOLUMN)

**SCI_SETEDGEMODE(int edgeMode)** \
**SCI_GETEDGEMODE → int** \
These two messages set and get the mode used to display long lines. You can set one of the values in the table:

| Symbol | Value | Long line display mode |
|---|---|---|
| `EDGE_NONE` | 0 | Long lines are not marked. This is the default state. |
| `EDGE_LINE` | 1 | A vertical line is drawn at the column number set by `SCI_SETEDGECOLUMN`. This works well for monospaced fonts. The line is drawn at a position based on the width of a space character in [`STYLE_DEFAULT`](StyleDefinition.md#StyleDefinition), so it may not work very well if your styles use proportional fonts or if your style have varied font sizes or you use a mixture of bold, italic and normal text. |
| `EDGE_BACKGROUND` | 2 | The background colour of characters after the column limit is changed to the colour set by `SCI_SETEDGECOLOUR`. This is recommended for proportional fonts. |
| `EDGE_MULTILINE` | 3 | This is similar to `EDGE_LINE` but in contrary to showing only one single line a configurable set of vertical lines can be shown simultaneously. This `edgeMode` uses a completely independent dataset that can only be configured by using the `SCI_MULTIEDGE*` messages. |

**SCI_SETEDGECOLUMN(position column)** \
**SCI_GETEDGECOLUMN → position** \
These messages set and get the column number at which to display the long line marker. When drawing lines, the column sets a position in units of the width of a space character in `STYLE_DEFAULT`. When setting the background colour, the column is a character count (allowing for tabs) into the line.

**SCI_SETEDGECOLOUR([colour](Introduction.md#colour) edgeColour)** \
**SCI_GETEDGECOLOUR → colour** \
These messages set and get the colour of the marker used to show that a line has exceeded the length set by `SCI_SETEDGECOLUMN`.

**SCI_MULTIEDGEADDLINE(position column, [colour](Introduction.md#colour) edgeColour)** \
**SCI_MULTIEDGECLEARALL** \
**SCI_GETMULTIEDGECOLUMN(int which) → position** \
`SCI_MULTIEDGEADDLINE` adds a new vertical edge to the view. The edge will be displayed at the given column number. The resulting edge position depends on the metric of a space character in `STYLE_DEFAULT`. All the edges can be cleared with `SCI_MULTIEDGECLEARALL`. `SCI_GETMULTIEDGECOLUMN` returns the column of the Nth vertical edge (indexed from 0). If `which` is greater or equal to the number of vertical edges, this returns -1.
