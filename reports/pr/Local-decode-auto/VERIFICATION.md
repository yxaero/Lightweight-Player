# Automatic decoder selection in the local preview

Auto offers the pinned runtime its default decoder selection followed by Intel Quick Sync copy-back. Hardware preferred offers D3D11VA followed by Quick Sync copy-back. Software mode explicitly disables hardware decoding. The codec button displays the path reported by the runtime during playback. [Decoder policy](../../../src/player/engine.cpp)

Copy-back transfers decoded frames to system memory. Its presence in the preference list establishes neither hardware use for an arbitrary source nor an energy saving. Hardware compatibility and whole-device power comparisons retain their existing acceptance gates. Source-specific observations are outside this shared record. [Phase 0 hardware and power scope](../../../docs/PHASE_0.md)