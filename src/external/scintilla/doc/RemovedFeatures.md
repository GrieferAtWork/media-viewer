# Removed features

These features have now been removed completely.

**SC_CP_DBCS** Removed in 2016 with release 3.7.1 \
This was used to set a DBCS (Double Byte Character Set) mode on GTK. An explicit DBCS code page should be used when calling [SCI_SETCODEPAGE](OtherSettings.md#SCI_SETCODEPAGE)

**SCI_SETUSEPALETTE(bool usePalette)** Removed in 2016 with release 3.7.1 \
**SCI_GETUSEPALETTE → bool** Removed in 2016 with release 3.7.1 \
Scintilla no longer supports palette mode. The last version to support palettes was 2.29. Any calls to these methods must be removed.

Previous versions of Scintilla allowed indicators to be stored in bits of each style byte. This was deprecated in 2007 and removed in 2014 with release 3.4.3. All uses of style byte indicators should be replaced with [standard indicators](Indicators.md#Indicators).
