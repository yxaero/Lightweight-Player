# Preferred subtitle language and image subtitles

**Status: DRAFT. Written by the implementer and awaiting independent review and owner approval.** It may not count as acceptance until a reviewer approves or rewrites it. Scope: the open MEDIA-002 items in the [roadmap](../../docs/ROADMAP.md): preferred languages, language-named sidecars, and image subtitle coverage. Existing subtitle acceptance files remain in force.

Use generated media and a disposable settings profile. Record the build and runtime hashes, and restore the per-user preference afterwards.

| Check | Action and observation |
| --- | --- |
| SL-01 | Use a source with an English default subtitle track and a Japanese track. Without a preference, the default track shows. With Japanese preferred, the Japanese track shows when the source opens. |
| SL-02 | A preference matches equivalent ISO 639 codes: `en` matches an `eng` track and `ja` matches a `jpn` track. A preference with no matching track leaves the file's default. |
| SL-03 | Use a video with `<name>.srt` and `<name>.ja.srt` beside it. With Japanese preferred, the language-named sidecar shows. The player opens only the exact names derived from the video and the validated preference, and never lists the folder. Empty, oversized or redirected files are rejected as before. |
| SL-04 | Without a preference, or with a preferred language that has no named sidecar, `<name>.srt` behaves exactly as before. |
| SL-05 | Subtitles → Preferred language lists **File default**, the Windows display language and the languages tagged in the open source. Choosing one persists across restarts. It selects a matching track in the open source at once, or says it applies to the next file. A manual track choice still overrides the preference for that source. |
| SL-06 | Image subtitles: PGS, DVD and DVB tracks in Matroska render at their authored position and time, matching ffmpeg's reference decoder. Their menu label says "image" and includes "forced" when the track is flagged forced. Text style and position controls stay unavailable for them. |
| SL-07 | Malformed or oversized language tags from a source or the saved preference are ignored and cannot reach a runtime option or a file name. |

Record injected or generated-media results as L2. Real discs, real-world forced-track behaviour, and how a human reads the language list remain owner checks.
