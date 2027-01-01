# RetroMod foundation implementation plan

**Goal:** Deliver the first 0.9 increment on top of the existing 0.8 core while the Mac is offline.

**Architecture:** Independent patch codec (IPS/BPS), a reversible in-memory edit session, and the headless CLI. Studio integration is a subsequent increment. No ROM or game-specific profiles included.

- [x] Write failing synthetic codec/session tests: IPS literal/RLE/EOF offset/16 MiB limit, BPS CRCs, four import actions, relative offsets and overflow/malformed inputs, bounded undo/redo and atomic rejection.
- [x] Implement `include/retrolab/mod.hpp`, `src/mod_patch.cpp`, `src/mod_session.cpp`. Same-size ROMs up to 32 MiB in this initial milestone; IPS changes in first 16 MiB; BPS preferred for source verification. Immutable source and bounded undo history.
- [x] Add headless `retrolab mod edit|diff|apply|preview`; exclusive new files only, preview from memory, never overwrite source. Integration tests with original synthetic fixtures, plus raw tile/RGB555 editing.
- [x] Run Linux headless CTest and sanitizers; document commands and limitations. Publish only code/tests/docs; verify GitHub.
