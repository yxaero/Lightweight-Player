# Picture drag, touch brightness and volume, and taskbar controls

Acceptance for the owner's 29 November request. The owner asked for:
- moving the window by dragging a playing picture with a mouse;
- Bilibili-style vertical touch swipes, with brightness on the left half and volume on the right half;
- hints that work with touch;
- playback buttons in the Windows taskbar thumbnail.

For brightness the owner chose the system display brightness: the same setting as the Windows brightness slider, kept after the player closes. The implementer drafted these criteria after the owner's request. **They have not had an independent review.** All cases start as NOT_TESTED.

| Case | Required observation |
| --- | --- |
| MOUSE-DRAG-PICTURE | In a restored window with a loaded, playing video, press the left mouse button on the picture and move by more than the Windows drag distance. The window follows the pointer by the pointer's displacement and keeps its size. Play/pause does not change. Releasing ends the move. With the picture zoomed in, a drag does not move the window; plain drags stay reserved for panning (KEYBOARD_SHORTCUTS 4.3). |
| MOUSE-CLICK-KEPT | A click without movement on the loaded picture still toggles play/pause. A double-click still enters fullscreen and restores the original pause state. The empty-canvas drag (DRAG-EMPTY) is unchanged. |
| MOUSE-DRAG-FULLSCREEN | In fullscreen, a drag on the picture does not move or resize the window and does not toggle playback. |
| TOUCH-VOLUME | With a video on screen, a single finger that starts in the right half of the picture and moves mostly vertically changes the player's volume, higher when moving up and lower when moving down. The dock's volume slider and the engine-reported volume follow it. A hint shows the level while the finger moves. Volume locked by passthrough shows the existing receiver notice and does not change. |
| TOUCH-BRIGHTNESS | The same swipe in the left half changes the Windows brightness of the display showing the player when that display supports it. The hint shows the level Windows confirmed. On a display without brightness control, the hint says so and nothing else changes. The level stays after the player closes. The test restores the machine's original brightness afterwards. |
| TOUCH-GESTURES-KEPT | Swipes never trigger tap, double-tap seek, fullscreen or the long-press menu. A mostly horizontal swipe changes neither level. Pinch zoom, tap, double-tap and long press behave as before. The empty-canvas touch drag still moves the window. Brightness requests never block the interface thread. |
| TASKBAR-BUTTONS | The taskbar thumbnail shows Previous file, Back 5 seconds, Play/Pause, Forward 5 seconds and Next file. Each button runs the same registry command as the matching keyboard shortcut and is unavailable exactly when that command is. Play/Pause shows Play when paused, at the end or with nothing loaded, and Pause while playing. The buttons return after Explorer restarts. |

Use the normal command and input paths: real or injected Windows mouse and touch input, and the window's taskbar messages. Record the build and machine identity. Physical-finger feel, multiple monitors, external-monitor brightness and high contrast need separate owner checks if they are not run. Do not edit existing protected tests to make these pass.
