# Document interface

Applications may want to manipulate documents that are not visible and the provisional `IDocumentEditable` interface can be used for this.

`IDocumentEditable` allows more direct access to functionality and is faster than calling Scintilla APIs.

`IDocumentEditable` pointers are returned by [SCI_CREATEDOCUMENT](MultipleViews.md#SCI_CREATEDOCUMENT), [SCI_GETDOCPOINTER](MultipleViews.md#SCI_GETDOCPOINTER), and [ILoader::ConvertToDocument](#ILoader).

They may be passed to [SCI_ADDREFDOCUMENT](MultipleViews.md#SCI_ADDREFDOCUMENT), [SCI_RELEASEDOCUMENT](MultipleViews.md#SCI_RELEASEDOCUMENT), and [SCI_SETDOCPOINTER](MultipleViews.md#SCI_SETDOCPOINTER), .

### IDocumentEditable

class IDocumentEditable { \
public: \
// Allow this interface to add methods over time and discover whether new methods available. \
virtual int SCI_METHOD DEVersion() const noexcept = 0; \
\
// Lifetime control \
virtual int SCI_METHOD AddRef() noexcept = 0; \
virtual int SCI_METHOD Release() = 0; \
};

The `IDocumentEditable` interface is being developed and more methods will be added in the future. Its also possible that methods will change signatures or be removed. Thus the feature is provisional and users should be aware that they may have to modify client code in response to these changes.

`DEVersion` will return 0 while `IDocumentEditable` is provisional and will return 1 for the first stable release. After that, it will be incremented when new methods are added.
