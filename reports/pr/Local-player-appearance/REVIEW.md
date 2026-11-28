# Independent appearance review

**APPROVE** for the local Windows preview. I reviewed the shared drawing code, Windows input and accessibility routes, the frozen visual criteria and the XPS observations. I found no remaining defect that blocks this change. [Acceptance criteria](../../../tests/acceptance/UI-LOCAL-CONSISTENCY.md)

## Findings

1. **Resolved URL occlusion on resize.** The player raises its video canvas during layout. An earlier build left that canvas above the open URL card even though the card's bounds still looked valid. The corrected layout restores the visible card's stacking order without moving focus. The final observer confirmed that the address, checkbox, Clear, Open and Cancel are exposed after resize. An isolated test also covered the unchanged-bounds path. [Player layout at main.cpp line 686](../../../src/player/main.cpp#L686) · [URL layout at url_panel.cpp line 76](../../../src/player/url_panel.cpp#L76) · [Dialog results](dialogs.json)
2. **Menu semantics and panel input are preserved.** The shared popup renderer retains Windows menu text, accessibility names, command IDs and checked and unavailable states. The native menu probe read the Open URL name and state markers. In the player, keyboard navigation opened a submenu, returned and activated Open URL. The foreground run also exercised pointer navigation, the shortcut list's scrollbar drag, URL dismissal and the camera chooser. Its menu rows measured 29.1 DIPs in mouse mode and 44 DIPs after injected touch. [Menu item construction at popup_menu.cpp line 183](../../../src/player/popup_menu.cpp#L183) · [Scrollbar painting at vertical_scroll.hpp line 78](../../../src/player/vertical_scroll.hpp#L78) · [Native menu results](checks.json)

## Evidence reviewed

- The shipping executable SHA-256 was `66DE79885F1CDCCC6CD100274EAA611AD9C0B4CD6BA277B7299CD726D9CD5FB5`. Both final UI runs used observer `7445888B5A2B903FBF494E27F0C9684AD39B76098B0B474B2BF766A9279DC47E` on the 168-DPI XPS. The final targeted result hash was `FCC1D7D7A1B957CA3E1DEC0CF58E6693FBF82437ED5843EDC7FC028E50E5A07F`. The foreground result hash was `5AD157A94FEDBB38F2BB3D4A494E6D4A022877EDEC4F94D8F1C7717D8FDD1638`. Both recorded `PASS`. [GUI observations and run identities](gui.json)
- The frozen contract hash matched both the standalone dialog report and the engineering checks. All ten reported dialog source digests matched the workspace. The standalone run passed 27 checks. I inspected the URL and menu screenshots and matched their digests to the final targeted run. [Dialog checks](dialogs.json) · [Open URL](open-url.png) · [Selected menu row](options-menu.png)
- The Release and AddressSanitizer native panel logs both showed three accessible playlist rows, distinct playing and selected items, working Enter and Escape, and preserved inspector scroll and selection. The protected generated-media result `F15164664E084C4AED6E655457AB9524EBB8F6CAE86677377DCFAF3A1E76BAB0` recorded `PASS` for `DIRECT-ENTRY`, `PROGRESS-FINISH`, `AUDIO-TRACK` and `SOURCE-INTEGRITY`. [Verification record](VERIFICATION.md)

## Owner decisions

Visual preference remains with the owner. Physical touchscreen use, a human screen-reader session and observation with Windows high contrast enabled remain `NOT_TESTED` in this review. Release approval and project-wide gates remain separate. [Verification methodology](../../../docs/SELF_CHECK_METHODOLOGY.md)
