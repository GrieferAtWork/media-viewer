# Macro recording

Start and stop macro recording mode. In macro recording mode, actions are reported to the container through [`SCN_MACRORECORD`](Notifications.md#SCN_MACRORECORD) [notifications](Notifications.md#Notifications). It is then up to the container to record these actions for future replay.

[`SCI_STARTRECORD`](#SCI_STARTRECORD) \
[`SCI_STOPRECORD`](#SCI_STOPRECORD)

**SCI_STARTRECORD** \
**SCI_STOPRECORD** \
These two messages turn macro recording on and off.
