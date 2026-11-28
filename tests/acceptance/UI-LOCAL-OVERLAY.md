# Local player hover controls and decoder label

An independent reviewer approves these additional criteria before implementation. Use a generated local clip with known codec, profile and visible frame markers. Operate a separate test window. Record the build, window size, actual playback state and observed results. The [original player checks](UI-LOCAL-PLAYER.md) remain applicable.

| Check | Action | Expected result |
| --- | --- | --- |
| OV-01 | Let the pointer rest in the center of the video, first playing and then paused after a pointer action. Inspect the entire top edge. | The clean picture has no persistent title bar, border strip, empty header or transport. The paused frame stays fixed. |
| OV-02 | Move through the center, hover the dock, then visit the top hit area and leave the controls. | Center motion briefly reveals a compact, horizontally centered bottom dock. The dock spans at most 560 DIP at the normal test size and leaves open picture on both sides. Hovering the dock keeps its controls usable. Only the top hit area reveals window controls during pointer operation. Returning to the center clears the top controls, and inactivity restores a clean picture without resizing the image. |
| OV-03 | Inspect the decoder control and switch between software and hardware-preferred playback of the independently identified clip. Repeat at a smaller supported window size. | The control clearly shows the observed H/W or S/W and the current input codec and known profile. The menu makes the complete label accessible if space is constrained. The preference remains distinct from active status. |
| OV-04 | Operate the controls using keyboard focus and the decoder menu, then dismiss them and return to pointer operation. Exercise seek or volume with a pointer. | Focus, an open menu and active scrubbing keep their controls available. Keyboard activation, dismissal, and reading or setting the actual state work. Hiding the overlays preserves the current source and transport state. |

Record isolated layout or accessibility checks at their own layers. Independent hardware transfer proof and owner sign-off remain separate from these visual and input checks.
