# Player appearance

**UI-01 and UI-02 · Local Windows preview.** The dock, URL dialog, settings and playback menus, camera chooser, decoder options, shortcut editor, playlist and information panels use a shared palette and type scale. Amber identifies the primary action, keyboard focus or active choice. Windows owns the file pickers and system prompts. [Independent acceptance criteria](../../../tests/acceptance/UI-LOCAL-CONSISTENCY.md)

## Visual checks

The earlier build used a light dialog for Open URL and white options menus. An intermediate build revealed a duplicate submenu arrow and bright scrollbars in dark panels. The updated drawing uses the native submenu indicator and the existing scroll positions, thumb and hit regions. The URL footer places Clear on the left and groups Open and Cancel on the right.

The captured windows show the checked early-playback option, its keyboard focus outline and the selected Open URL menu row. The address in the capture is a placeholder. [Open URL screenshot](open-url.png) · [Options menu screenshot](options-menu.png)

| Case | Surface and behavior |
|---|---|
| VIS-URL | Input, checked and unchecked states, enabled and disabled actions, editing, clearing, cancellation and compact layout. [Isolated dialog checks](dialogs.json) |
| VIS-MENU | Main menu, settings and other submenus, decoder, component status and camera chooser. Windows menu item strings, roles, checked states and keyboard dispatch remain available through the native menu. [Windows owner-drawn menu API](https://learn.microsoft.com/en-us/windows/win32/menurc/using-menus#creating-owner-drawn-menu-items) |
| VIS-PANELS | Empty and populated playlist controls, compact and detailed information, Windows Live Captions guidance and shortcut editing. |
| VIS-LAYOUT | Device-scaled layout, menu row measurements, keyboard focus and compact bounds. High-contrast handling uses the system palette and delegates native button and scrollbar drawing to Windows. |

All four cases passed on the XPS at 175% scaling. Resizing initially let the video cover an open URL card. The corrected build kept the address, checkbox and all three buttons above the video and reachable. Menu rows measured 29.1 DIPs with the mouse and 44 DIPs with Windows-injected touch. Keyboard navigation reached the nested menus, the H/W decoder choice and the camera chooser. The shortcut list also scrolled using an actual thumb drag. [GUI results and screenshot identities](gui.json)

The project shortcut now opens the verified release build `66de79885f1cdccc`. Each of the Release and AddressSanitizer configurations passed 29 CTest cases. Both skipped the case requiring an isolated clipboard. The additional populated-playlist and video-information checks passed in both configurations. In the visible player, generated-media tests passed for URL entry, early-playback completion, audio-track switching and source integrity. [Machine-readable results and log checksums](report.json)

| Gate | Status | Evidence or dependency |
|---|---|---|
| G0 | PASS | Warnings-as-errors builds, L1 tests, formatting and static analysis. [Engineering checks](checks.json) |
| G1 | BLOCKED | Scoped interaction, build and sanitizer checks passed. The external renderer still needs D3D11 debug-layer and DXGI shutdown evidence. An isolated Windows clipboard session is also outstanding. |
| G2 | NOT_TESTED | This change was verified as a local appearance issue. |
| G3 | BLOCKED | Project release gates and owner approval remain open. [Independent local preview review](REVIEW.md) |

## Engineering verification

1. The change covers the player's own interface. Playback, decoder selection and networking continue through their existing command handlers.
2. Physical touchscreen use, a human screen-reader evaluation and visual signoff in Windows high contrast require separate observations. The local preview does not establish release approval.
3. High contrast uses the system's selection, text and disabled colors. If a requested font cannot be created, controls use the Windows GUI font.
4. Panels draw on ordinary Win32 paint and interaction messages. There is no added animation timer, media read or synchronous network operation in these controls.
5. Each popup owns its fonts, brushes and row data for the duration of its native menu loop. Layout limits menu width to the monitor work area and uses the existing touch mode to choose row height.
6. Destroying a popup releases its native menu tree and drawing resources. Closing a panel preserves its established cancellation or focus-return behavior. The URL panel clears entered addresses on dismissal.
7. The independent reviewer added the visual acceptance criteria before production edits. Native control roles, command IDs and existing protected checks were retained.
8. Windows display configurations and assistive technology can differ from this XPS. Reproduction uses the normal player with a disposable settings resolver and an empty or generated source. [Builds, test identities and gate status](report.json)
