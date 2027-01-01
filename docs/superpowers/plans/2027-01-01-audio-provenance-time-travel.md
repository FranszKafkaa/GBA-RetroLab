# Audio Provenance and Time Travel Implementation Plan

> **For agentic workers:** execute the milestones in order with tests before implementation and a regression gate per version.

**Goal:** Finish the 0.6 Audio Explorer, deliver 0.7 evidence-backed resource provenance, and finish 0.8 deterministic time travel.
**Architecture:** Keep the emulator independent of SDL; tools observe detached/copyable core state. Separate debugger modules and panels share existing interfaces.
**Tech Stack:** C++23, CMake, SDL3, CTest.
**Spec:** docs/roadmap.md (0.6–0.8 acceptance criteria).

## Global constraints
- Original core, no external emulator code.
- No function keys or ROM-specific resource/actor tables.
- Do not distribute games, BIOS, captures, or local saves; WAV export explicit and local.
- Never claim a resource source from matching address/value alone; identify unknowns.
- Preserve existing Text Lab, player discovery, save, and audio behavior.

## Milestones
- [x] 0.6: bounded stereo capture, FIFO event metadata, waveform, playback/export; test exact PCM WAV header/signed payload and capture discontinuities; integrate Shift+A Audio Explorer and test SDL entry point.
- [x] 0.7: track byte-valid RAM/VRAM/OAM/palette lineage through observed DMA, known BIOS decompression and conservatively verified copy operations; invalidate overwritten origins, distinguish unknown and mixed sources. Add clickable pixel-to-source panel and ROM navigation. Test direct DMA, staged DMA, decompression, overwritten and mirrored address cases.
- [x] 0.8: hash all deterministic CPU and hardware state including hidden counters, PSG, DMA, timers, frame buffers and save memory; ignore observation buffers and pointers. Bounded checkpoint timeline with input replay, backward/forward and branching, reset stale debugger state and host audio. Test hashes, restoration, branches, eviction, ROM reset, UI shortcuts.
- [x] Run macOS Studio, sanitizer and local game regression suites before publishing each version. Document remaining hardware accuracy limitations.
