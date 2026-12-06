# Background loading and saving

To ensure a responsive user interface, applications may decide to load and save documents using a separate thread from the user interface.

## Loading in the background

[`SCI_CREATELOADER(position bytes, int documentOptions) → pointer`](#SCI_CREATELOADER)

An application can load all of a file into a buffer it allocates on a background thread and then add the data in that buffer into a Scintilla document on the user interface thread. That technique uses extra memory to store a complete copy of the file and also means that the time that Scintilla takes to perform initial line end discovery blocks the user interface.

To avoid these issues, a loader object may be created and used to load the file. The loader object supports the ILoader interface.

**SCI_CREATELOADER(position bytes, int documentOptions) → pointer** \
Create an object that supports the `ILoader` interface which can be used to load data and then be turned into a Scintilla document object for attachment to a view object. The `bytes` argument determines the initial memory allocation for the document as it is more efficient to allocate once rather than rely on the buffer growing as data is added. If `SCI_CREATELOADER` fails then 0 is returned.

The `documentOptions` argument is described in the [`SCI_CREATEDOCUMENT`](#documentOptions) section.

### ILoader

class ILoader { \
public: \
virtual int SCI_METHOD Release() = 0; \
// Returns a status code from SC_STATUS_* \
virtual int SCI_METHOD AddData(const char *data, Sci_Position length) = 0; \
virtual void * SCI_METHOD ConvertToDocument() = 0; \
};

The application should call the `AddData` method with each block of data read from the file. `AddData` will return SC_STATUS_OK unless a failure, such as memory exhaustion occurs. If a failure occurs in `AddData` or in a file reading call then loading can be abandoned and the loader released with the `Release` call. When the whole file has been read, `ConvertToDocument` should be called to produce a Scintilla document pointer. This pointer can be treated as a `void*` cookie to pass to other APIs or cast to a [IDocumentEditable*](#IDocumentEditable) pointer. The newly created document will have a reference count of 1 in the same way as a document pointer returned from [SCI_CREATEDOCUMENT](MultipleViews.md#SCI_CREATEDOCUMENT). There is no need to call `Release` after `ConvertToDocument`.

## Saving in the background

An application that wants to save in the background should lock the document with `SCI_SETREADONLY(1)` to prevent modifications and retrieve a pointer to the unified document contents with [SCI_GETCHARACTERPOINTER](DirectAccess.md#SCI_GETCHARACTERPOINTER). The buffer of a locked document will not move so the pointer is valid until the application calls `SCI_SETREADONLY(0)`.

If the user tries to performs a modification while the document is locked then a [`SCN_MODIFYATTEMPTRO`](Notifications.md#SCN_MODIFYATTEMPTRO) notification is sent to the application. The application may then decide to ignore the modification or to terminate the background saving thread and reenable modification before returning from the notification.
