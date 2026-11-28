# Player interface and pixel audit

This records the preceding UI build. The current portable EXE and its package identity are recorded in the [network-share playback update](../Local-nas-playback/VERIFICATION.md).

The [portable Windows player](../../../../Portable/Lightweight%20Player.exe) is one 37,907,456-byte EXE. Its SHA-256 is `7C55553E6CF1D9AE98199C2CF52FDA7016F971E44F3931228B672AB706EFF58F`. Both independently built packages and the delivered file matched. The project shortcut opens the verified native player, `77A9ACA86A385B81CF721DF79DE67AF3A1D6675F6E63EB401BC1050E939253BD`, with the pinned codec runtime. The packaged player showed the expected generated colors and recovered from missing and altered extracted files. [Package record](package.json)

The local Windows preview uses the same corner geometry for each family of controls. The URL card, playlist, media information, caption guide and shortcut editor blend their outer edges over the actual video. The playback controls use inset strokes and concentric focus rings. The playlist and the scrollable information fields now share the editor’s rounded wells. Codec results and shortcut errors use an owned player dialog with a named OK button and a selectable, scrollable message.

[Before and after at the pixel level](corners-before-after.png) · [Native menu comparison](menu-corners.png) · [Interface gallery](player-surfaces.png) · [Playback on the XPS](player.png)

## What was measured

| Area | Evidence |
|---|---|
| Panel edges | The original six panel views had zero partially blended pixels at every inspected corner. In the corrected views, all four corners of each panel had 24. The URL panel was also measured after shrinking and restoring the window. The comparison used two generated video colors to distinguish real transparency from painted outlines. [Original](previous-corners.json) · [Measurements](measured-corners.json) |
| Playback controls | Production paint tests checked transparency and keyboard focus for all 13 actions, title islands, dock and rate badge. Mouse and touch layouts were rendered at 96, 120, 144, 168, 192 and 288 DPI. A 125% scale error in the title was corrected by aligning its painted perimeter to its physical rectangle. [Native results](native.json) |
| Interior surfaces | Native checks covered exact thumbnail color and orientation, all four image corners, focus and scroll wells, long hints near window boundaries, and long messages with working scrolling and dismissal. [Interior results](interiors.json) |
| Menus | The menu row and shortcut columns, selection, checkmarks and arrows share the player palette. The player asks the Windows compositor to round the actual popup frame. The XPS showed exposed video at all four decoder-menu corners and rounded submenu corners. Windows retains menu tracking, hit testing and shadows. [Independent review](REVIEW.md) · [Microsoft’s popup corner API](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/ui/apply-rounded-corners) |
| Player notices and accessibility | The actual shortcut-error and codec dialogs passed with native UI Automation. Their body exposed the complete read-only text and OK exposed the standard Button role and Invoke action. Click, Enter, Escape and Invoke returned focus to the owner. The shipping executable also passed both installing a valid pinned runtime into a disposable stage and rejecting an invalid one while keeping video playing. [Notice checks](notices.json) · [Codec and playback checks](interaction.json) |
| Application icon | All nine original icon sizes, from 16 to 256 pixels, contained intermediate alpha values. The smallest had 76 partially transparent pixels and the largest had 863. [Icon measurements](icon.json) |

## Scope and checks

The XPS ran Windows 11 build 26300 at 175% display scaling. Other scale factors were tested in the Windows drawing pipeline. Input checks used real keyboard and pointer paths and injected touch. The complete [surface inventory and independent review](REVIEW.md) distinguishes composed desktop screenshots, printed Windows controls and offscreen renders. Physical touch, another monitor, the previously reported second PC and live Windows high contrast require separate observation. Windows owns the shell file, folder and font pickers. System policy controls compositor rounding and preferences such as high contrast.

The panel compositor holds four radius-sized corner tiles for a visible sheet. It retains native hit regions, editable text, focus ordering and scrollbar handling. Allocation or compositor failure uses the native window shape. The compositor reads no video frames, runs no animation timer and needs no playback-engine changes. In the 80-cycle lifetime test, GDI handles stayed at 6 and USER handles stayed at 4. [Source and resource verification](native-static.json)

The protected URL test originally read the edit before Windows dispatched a queued mouse-up. An independent reviewer approved waiting up to one second for the same single click to empty the same field. The complete test then passed, including URL entry, checkbox toggling, keyboard menu navigation, the camera chooser, native scrollbar dragging and touch menu height. Generated video also passed all 16 aspect checks, five window presets and live dragging. [Protected UI results](regressions.json) · [Interaction results](interaction.json)

G0 passed on the Release build. Release and Debug with AddressSanitizer each passed 35 CTest cases and both additional panel executables. The clipboard-isolation case was skipped because the runner could not create the isolated window station. G1 remains blocked on isolated clipboard and the external renderer’s debug-layer and shutdown verification. G2 was not run as a milestone gate. G3 requires the outstanding project evidence and owner approval. [Native test record](native.json)

## Reproduction

1. Use the pinned Windows toolchain to configure `fixes` with CMake. Build `lightweight_player`, `resume_ui_observer` and the native test targets. Run CTest for Release and Debug/AddressSanitizer, plus `test_player_playlist_panel` and `test_player_inspector_panel`.
2. Stage the matching observer and the runtime identified by `scripts/stock-mpv-lock.json` with `tests/native/New-LocalSettingsObserver.ps1`. Keep its settings, generated inputs and captures in a private local directory.
3. Run `Test-LocalPixelAudit.ps1`, `Test-LocalPixelMenus.ps1` and `Test-LocalPixelNotices.ps1` from `fixes/tests/native` on an unlocked interactive desktop. The scripts declare the required local paths. Run foreground suites sequentially.
4. Use `fixes/scripts/New-SingleFilePlayer.ps1` with the matching Release, pinned runtime and verification receipt. `fixes/tests/native/Test-LocalSingleFile.ps1` checks the actual EXE using generated video and an isolated extraction cache.

The [independent acceptance criteria](../../../tests/acceptance/UI-LOCAL-PIXEL-AUDIT.md) cover UI-01, UI-02 and UI-03. No new engine, codec or operating-system dependency was introduced.
