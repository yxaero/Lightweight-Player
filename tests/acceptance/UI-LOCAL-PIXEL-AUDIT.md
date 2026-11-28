# Player-wide UI pixel audit

Independent local acceptance for UI-01/02/03. Use the real player or its matching disposable settings observer, empty state and generated media. Keep original media, private paths and the owner's settings outside the audit. All cases start NOT_TESTED.

| ID | Expected behavior and proof |
|---|---|
| PX-INVENTORY | Map each distinct app-owned drawing surface and control family to a real observation or an explicit verification limit. Include idle and playing title/transport, decoder, badges, hint, seek preview, menu families and submenu states, direct URL, shortcut editor, playlist, compact/detailed information, caption guidance, controls and scrollbars. Distinguish system-owned windows and device-dependent states. |
| PX-EDGES | Inspect real compositions using known backgrounds. Measure fractional edge coverage on curved surfaces and sloped glyphs, including at least one previously one-bit interactive panel perimeter over video. Comparable corners within the same surface must share radius and inset through scaling and have no conspicuous halo, cut-off stroke, bright square or seam. Rounding can vary with surface role. Check outer corners separately from inset decorative borders. |
| PX-ALIGN | At ordinary and compact restored sizes inspect titles, controls, text, focus outlines, menus and popups for clipping, unintended scrollbars, misalignment, blocked inputs or displaced hit targets. Include resize/return, Tab, mouse and injected touch. Distinguish physical DPI on this machine from offscreen/native multi-DPI samples. |
| PX-REGRESSION | Preserve normal click, menu, keyboard, scroll, accessible names and editing paths and the previously measured clean video/overlay behavior. Re-run applicable protected visual tests. Verify printed screenshots separately from composed desktop pixels, test visible transient states where possible, and record exact source/build and observation limits. |

Review isolated generated-only screenshots at native resolution. Render a magnified comparison from exact pixel samples when relevant. A single matching pixel count or uniformly dark screenshot does not establish visual correctness across all surfaces. Source-only and unexercised items must be identified in the final matrix.

### Addendum frozen before notification changes

| ID | Expected behavior and proof |
|---|---|
| PX-NOTICES | Shortcut-job errors and codec update results open an owned, themed information dialog with their original title and complete, selectable or otherwise accessible message text. A named OK action keeps dialog ID 1. Enter, Escape and click dismiss once and return control to the invoking player. Preserve modality and accessibility. Check normal and long wrapped messages for clipped text/action, bounded work-area placement and access to overflow. Exercise the real codec result and shortcut-error routes in a disposable profile, or name any path only exercised in a controlled native fixture. |

The shell file, folder and font pickers and launcher failures before player startup are Windows-owned UI. Their appearance is outside PX-NOTICES.

### Supplemental native menu edge check

| ID | Expected behavior and proof |
|---|---|
| PX-MENU-FRAME | Keep native popup navigation, nesting, keyboard focus, touch/mouse hit geometry and Windows high contrast. Inspect the real desktop-composed nonclient frame separately from owner-drawn rows. A supported DWM corner preference may be applied on a best-effort basis. Record successful or unsuccessful attribute requests separately from visible pixel changes. A shell-owned square frame remains an explicit appearance limit when the desktop supplies it. |
