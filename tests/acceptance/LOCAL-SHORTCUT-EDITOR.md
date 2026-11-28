# Local shortcut editor

Independent preimplementation verdict **APPROVE** for the native M3 command search and editing surface. Initial status **NOT_TESTED**. The [keyboard specification](../../docs/KEYBOARD_SHORTCUTS.md) and [preset/import cases](LOCAL-SHORTCUT-PRESETS.md) own existing resolution and persistence behavior.

| Case | Procedure and expected result |
| --- | --- |
| EDITOR-FIND | Open the editor from the normal player menu. Search by displayed action name, stable command ID and current key. A selected command exposes its effective keys and preset defaults, including alternates. A query with no matches gives an empty result. Clearing search restores the available commands. |
| EDITOR-CHANGE | Assign an unoccupied supported chord to one selected command and apply. The menu and actual playback-surface dispatch reflect the edit. Clearing removes the selected command's bindings without changing others. Restore selected reinstates its current preset defaults. Confirm a changed binding survives normal close/relaunch in an isolated profile. |
| EDITOR-REJECT | Try an optional key alias already occupied in the same context, an invalid chord and a reserved system chord. Give a useful error for each and name the colliding commands when applicable. Cancel without saving and check that the previous keys still work, also after relaunch. An explicit assignment must never silently replace another command. |
| EDITOR-FOCUS | Type search text including space, C, J, K, L and bracket characters and use customary text-edit keys in the focused editor. No player shortcuts fire. Tab navigation, screen-reader-accessible edit controls, explicit confirmation and cancel work. Only an explicitly armed binding control may claim a candidate chord for assignment. Dismiss the editor and check that the original video and time remain available. |

Record the build and actual normal entry points. Distinguish real keyboard dispatch and saved state from a label. Full accessibility, locale variants, legacy migration and export each require their own evidence.
