# Architecture and engineering contracts
**Version:** 1.2 proposed | **Authority:** technical design, runtime boundaries, resource budgets
**Status:** No backend selected or validated. Phase 0 evidence and an approved ADR are mandatory.

## 1. Principles and constraints
Windows 11 x64, Intel Core Ultra 7 355 laptop first; RTX 3090 desktop second. C++20, RAII, CMake/CTest, pinned SDK/compiler/dependencies. Native Win32 shell with Direct2D/DirectWrite or validated equivalent. No Electron, no always-on WebView, no compulsory AI or network. PRODUCT_SPEC owns user-facing behavior and fidelity; KEYBOARD_SHORTCUTS owns input. The core must be portable and testable on Linux and Windows: no Win32, COM, D3D, libmpv or VPL headers in pure decision logic. Use injected clock, filesystem abstraction, engine command sink, availability and event interfaces. Do not build abstractions without a concrete consumer.

## 2. Playback strategy decision
| Option | Evidence needed | Consequence |
|---|---|---|
| A: libmpv / native D3D11VA | Real Sony samples decode and render correctly, honest hardware status, no steady CPU frame readback; acceptable energy/fidelity | First preference. Reuse libmpv/FFmpeg/libass/libplacebo as compatible. |
| B: narrow engine patch | Driver exposes a usable profile/surface but current engine lacks mapping/import; targeted patch demonstrated | Keep a reproducible patch with upstream tracking, regression tests and license review. |
| C: specialized FFmpeg/VPL (or verified narrow MF/vendor backend) | A/B cannot access verified hardware route; real decode + interop proof | Use same engine facade, demux/audio/timing from proven components as feasible. One playback session, no two full engines running in parallel. Separate ADR and estimate. |
| D: explicit fallback / scope decision | No working correct hardware route or blocker outside app | Reliable SW playback with honest state; owner decides whether to defer, investigate driver or narrow the product promise. |

A successful capability query is not actual decode; successful decode is not GPU-resident presentation. Evaluate by codec/profile and driver, not SKU alone. Do not presume stock libmpv supports a QSV backend. Probe D3D12 or Media Foundation only if informative. `PHASE_0.md` owns experiments.

## 3. System layout
```mermaid
flowchart TD
  Input[Keyboard pointer UIA] --> Core[Portable state and command registry]
  UI[Native in-canvas UI] --> Core
  Core --> Engine[Async playback facade]
  Engine --> MPV[libmpv adapter]
  Engine --> Special[Conditional specialized backend]
  MPV --> Render[GPU video presenter]
  Special --> Render
  Engine --> Audio[WASAPI]
  Engine --> Snap[Immutable snapshots / events]
  Snap --> UI
  Core --> Worker[Bounded capture / thumbnail / export workers]
  Audio -. opt-in media PCM .-> AI[Optional local ASR and translation]
  AI --> Core
```
Only one engine owns active media. Workers are independent of the main presentation clock. AI audio tap is not system microphone input. Export uses its own read-only input handle and is not a second interactive playback engine.

## 4. Presentation and energy candidates
- Candidate E (Eco): hardware decode -> compatible GPU surface -> fixed-function D3D video processor / VPP where supported -> DXGI/DirectComposition video visual -> display engine. UI is a separate visual in the same top-level client canvas. Evaluate MPO/independent flip with UI hidden/visible and subtitles on/off, not promise it.
- Candidate R (Reference): native GPU surface -> high precision shader transforms (chroma reconstruction, ICC where supported, LUT, HDR/tone map) -> flip-model presentation. UI can remain independently composed. Avoid a hidden CPU conversion.
- Candidate M: stock/embedded libmpv renderer and native engine presentation, with overlay via supported OSD or in-window compositor. Compare against E/R in same output conditions. An embedded render context can alter presentation eligibility.
- Never equate GPU video decode activity with zero-copy or low power. Log decode adapter LUID and render adapter LUID, actual negotiated surfaces and resource sharing, copy/compute/video processing, CPU map/readback/upload, GPU-side copies (when observable), presentation mode, color transform and actual output. Counters for unknown paths report unknown, not zero.
- Y210/Y216 are packed 4:2:2 candidates, not a requirement to force a specific output. Verify byte ordering, pitch, 10-bit placement, flags, view compatibility, synchronization, chroma siting and real decoded-frame fidelity. A conversion to RGB for display is legitimate; a hidden 4:2:0 loss is not.
- Correct HDR/SDR behavior and fidelity are gates even for Eco. Disable overlays or switch quality mode explicitly only when appropriate; no false claim of MPO. PresentMon/ETW can characterize presentation, not prove zero readbacks by itself.
- Hardware decode, hardware processing and scanout are distinct. If separately composed UI has measurable cost, pick architecture based on evidence; never force controls outside canvas.

## 5. Core contract and concurrency
```cpp
// Illustrative contract, not an implemented API.
struct RequestId { uint64_t generation, sequence; };
struct PlaybackSnapshot; // immutable published state
class IPlaybackEngine {
public:
  virtual void open(MediaRequest, RequestId) = 0;
  virtual void close(RequestId) = 0;
  virtual void setPaused(bool, RequestId) = 0;
  virtual void seek(MediaTime, SeekMode, RequestId) = 0;
  virtual void stepFrame(int, RequestId) = 0;
  virtual void setSpeed(double, RequestId) = 0;
  virtual void setLoop(std::optional<LoopRange>, RequestId) = 0;
  virtual void selectTrack(TrackKind, TrackId, RequestId) = 0;
  virtual void requestCapture(CaptureRequest, RequestId) = 0;
  virtual PlaybackSnapshot snapshot() const = 0;
  virtual ~IPlaybackEngine() = default;
};
```
Define strong media-time type (rational source time base or safe integer rescale; never float-only frame index), display-order PTS and duration, explicit non-seekable/DVR range, generation ID per source, monotonic command sequence. `Idle → Opening → Playing/Paused`, transitions for Seeking, Buffering, Ended, Error, Closing; opening and seeking may be superseded; late callbacks must not mutate newer session. Preserve paused state on ordinary seek. Frame stepping pauses first. Snapshot reports observed state, pending command state separately, actual decoder/backend/format, source vs output, errors and capabilities.

- UI thread: input, focus, geometry, immutable snapshots, light paint only. No decoding, network/file blocking, inference, capture encoding or waiting on GPU.
- Serialized engine executor: owns playback API control; async property/event notifications; backpressure and cancellation.
- Render executor: API thread affinity and D3D resource lifetime, fence/queue synchronization, event-driven pacing. Prevent device-reset use-after-free. No rendering while paused without relevant visual change.
- Audio callback: real-time safe; no locks with unbounded wait, filesystem, allocation bursts, export or UI calls. Engine owns sync clock where possible.
- Worker pool: bounded IO/CPU, cancellable previews/captures; trim jobs continue using their own handle after file switch unless canceled. Shut down cleanly.
- Command registry has one stable handler per action (see keyboard spec); accessibility action same handler. No global keyboard hook.
- Lifecycle: open/read-only input; drain decoder; release frame handles before session destruction; device removal / display / audio endpoint changes, sleep/wake, reconnect; capped recovery, error surface, no orphan worker.

## 6. Initial resource budget proposals (tune only by measured ADR)
MiB = 2^20 bytes. UHD packed Y210/Y216 is about 31.64 MiB before row alignment and padding.
| Resource | Initial bound / policy |
|---|---|
| Extra backward history | Eco 64 MiB, Balanced 128 MiB, Reference 256 MiB. Account real allocated bytes (including alignment); only retain frames if budget permits; evict old frames; reduce under pressure. Separate from decoder DPB and in-flight surfaces. |
| Decoder reference/reorder pool | Query backend/codec requirements; allocate only safe needed pool plus bounded in-flight surfaces; report separately; never cap below correctness minimum. |
| Seek queue | At most one latest pending target beyond active seek, generation cancellation. |
| Thumbnail work | One active + one latest pending request; 240–320 px max width default, LRU <= 16 MiB, bounded decoder working set reported separately; no whole-file prescan; throttle on playback pressure. |
| Capture | One active + two pending; reject excess with notice; hold/reference actual presented frame, account full staging allocation, no unlimited readbacks. |
| Trim | One active export; no implicit batch queue; bounded read/write buffers and low IO priority. No source modification. |
| Network | Explicit configurable byte AND time caps; provisional 64 MiB / 30 s default upper target, adjust for high bitrate and protocol needs with measured ADR, cap manifest/playlist size and reconnect retries. |
| AI | Optional provider only on demand; bounded audio segment queue, cancel on seek; no unbounded transcript or model cache; provider ADR with hard memory/latency limits. |
| Diagnostics | Visible inspector sampling about 1 Hz; zero expensive polling/overlay rendering while hidden; aggregate essential counters without polling. |

These are proposals, not measured allocations or universal guarantees. Capture/thumbnail/test jobs are separately counted CPU readbacks. Software fallback clearly labeled. Validate no deadlocks, memory/handle growth, stale callbacks or regressions.

## 7. Storage and security boundaries
Settings: atomic versioned JSON, last-known-good config; optional bounded local history/bookmarks; no automatic recursive scan. Keep source, overrides, observed output and diagnostic data separate. Sidecars/proxies read-only and validated; use hardened parser. Stream URL, subtitles, fonts, playlists and metadata untrusted. See SECURITY_AND_RELEASE. Optional AI package loads only on explicit use, provides actual provider/device and isolated resource budgets. No undocumented caption scraping.

## 8. Repository structure (proposed)
```text
AGENTS.md
README.md
docs/                   # this pack, adr/, traceability
CMakeLists.txt
CMakePresets.json
src/core/               # portable pure logic
src/app/ src/ui/ src/platform/windows/
src/media/ src/decode/ src/render/ src/audio/
src/timeline/ src/capture/ src/playlist/ src/streaming/
src/captions/ src/ai/ src/trim/
tools/decode_probe/ tools/benchmark/ tools/testmedia/
tests/unit/ tests/integration/ tests/acceptance/ tests/hardware/
reports/                # sanitized evidence only
third_party/            # pinned manifest, patches, notices
packaging/
```
Create modules incrementally. Pin exact revisions, compiler, SDK, runtime and build flags before dependency lock; review distribution before Phase 1. Keep Phase 0 diagnostic builds separate from shipping app. Use supported APIs and adapter validation rather than guessed signatures.

## 9. ADR triggers
Engine selection; 4:2:2 profile mapping and fallback; composition and HDR pipeline; default cache budgets; third-party licenses/build flags; trim muxer/edit-list strategy; NPU provider; scope exceptions; security-sensitive changes. Each ADR links measurements, alternatives, costs, unresolved gaps, owner/reviewer approval and rollback path. Use `adr/ADR_TEMPLATE.md`.
