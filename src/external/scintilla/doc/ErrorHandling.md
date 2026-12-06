# Error handling

[`SCI_SETSTATUS(int status)`](#SCI_SETSTATUS) \
[`SCI_GETSTATUS → int`](#SCI_GETSTATUS)

**SCI_SETSTATUS(int status)** \
**SCI_GETSTATUS → int** \
If an error occurs, Scintilla may set an internal error number that can be retrieved with `SCI_GETSTATUS`. To clear the error status call `SCI_SETSTATUS(0)`. Status values from 1 to 999 are errors and status `SC_STATUS_WARN_START` (1000) and above are warnings. The currently defined statuses are:

| | | |
|---|---|---|
| `SC_STATUS_OK` | 0 | No failures |
| `SC_STATUS_FAILURE` | 1 | Generic failure |
| `SC_STATUS_BADALLOC` | 2 | Memory is exhausted |
| `SC_STATUS_OUTSIDE_DOCUMENT` | 3 | An operation was attempted on a position that is outside the document |
| `SC_STATUS_WARN_REGEX` | 1001 | Regular expression is invalid |

To more easily check the status of APIs, applications should call the direct status function using [`SCI_GETDIRECTSTATUSFUNCTION`](DirectAccess.md#SCI_GETDIRECTSTATUSFUNCTION).
