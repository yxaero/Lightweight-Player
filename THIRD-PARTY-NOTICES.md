# Third-party notices

The Lightweight Player source code in this repository is licensed under the GNU General Public License v3.0. See [LICENSE](LICENSE).

## Bundled playback engine (release downloads only)

This repository does not contain the playback engine. The portable executable on the Releases page embeds an unmodified Windows build of **mpv**. The player starts it as a separate process and controls it over a local pipe.

| Component | Version in the release | License | Source |
|---|---|---|---|
| mpv | v0.42.0-38-gbcde6b93c, built 11 Nov 2026 | GPL-2.0-or-later (built with the `gpl` feature) | https://github.com/mpv-player/mpv (commit `bcde6b93c`) |
| FFmpeg (statically linked into mpv) | N-128766-gcd4e96eb3 | GPL-2.0-or-later (GPL build) | https://git.ffmpeg.org/ffmpeg.git (commit `cd4e96eb3`) |
| Windows build recipe and other bundled libraries (libplacebo, libass, rubberband, zimg, lcms2 and others) | As pinned by the build recipe | Their respective licenses | https://github.com/shinchiro/mpv-winbuild-cmake |

The exact runtime file is `mpv.exe` with SHA-256 `3EA89FE7A4284B25DFF3C72E1BDE83E27324C90CFC4A074FE679293D19EE7C85`, as pinned in [scripts/stock-mpv-lock.json](scripts/stock-mpv-lock.json). The library list is printed by `mpv -v` under "List of enabled features".

This file lists the components and where their source can be found. It is not a legal review. The project's licensing and distribution decision (DECISIONS D11) is still open.
