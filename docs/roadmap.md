# Roadmap and architecture decisions

## Dependencies

Studio / CLI -> session and tools -> CPU + bus + hardware.
Core must not depend on a GUI, compiler backend or netplay. Trace sinks observe execution; debugger reads use `peek` and must not modify emulated state. A single emulated clock will later drive scheduled hardware events.

## Milestones and acceptance criteria

| Milestone | Deliverable | Acceptance |
| --- | --- | --- |
| 0.1 | Headless ARM subset, bus, header inspector, trace | Synthetic demo and unit tests pass |
| 0.2 (alpha delivered) | ARM data processing, barrel shifter, MUL/MLA, BX, THUMB ALU/branches | ARM/THUMB transition and synthetic flag/shift tests pass; remaining CPU semantics and hardware fixtures pending |
| [0.3 (alpha)](hardware-v0.3.md) | Hardware timing, MMIO, IRQ, timers, DMA, more CPU coverage | Original homebrew programs exercise each supported peripheral |
| [0.4 (alpha)](video-v0.4.md) | Modes 0–5, OBJ, effects, SDL3 viewer, keypad and PNG | Original Mode 3 DMA program matches all 38,400 pixels. Synthetic layer and input tests pass |
| [0.5 (alpha)](debug-v0.5.md) | Debugger, ROM coverage map, resource explorer | Click observed range to inspect graphics or data; unknown ranges remain unknown |
| [0.5.1 (alpha)](widescreen.md) | Native 16:10 and 16:9 viewports | Preserve the original 240 x 160 center and switch with W while paused |
| [0.5.2 (alpha)](debug-v0.5.md#player-ram) | Automatic player discovery, manual RAM search and readability refactor | Independent input trials, RAM perturbations on cloned machines, PC evidence, revalidated per-ROM cache, coupled-axis rejection, alternative fixed-point widths and blind replay |
| [0.5.3 (alpha)](release-v0.5.3.md) | Close 0.5: alternate-input coordinate discovery and regression validation | Original conditional-write top-down fixture passes; local platformer replay matches 0.5.2; headless and Studio suites pass; actor attributes beyond position remain hypotheses |
| [0.6.1 (alpha)](audio-v0.6.md#061-entregue-alpha) | Direct Sound observation and FIFO timing | Timestamp every observed sample; independent/cascaded timers, DMA requests, bounded capture and isolated snapshots tested |
| [0.6.2 (alpha)](audio-v0.6.md) | Direct Sound stereo PCM mixer | Deterministic sampling grid, gain, routing, silence and bounded PCM buffer |
| [0.6.3 (alpha)](audio-v0.6.md) | SDL3 audio playback | Submit nonzero PCM, stop/clear on pause or mute, resume at 1x; dummy audio smoke passes |
| [0.6.4 (alpha)](audio-v0.6.md) | Variable PWM/DAC and time-weighted resampling | Native 32/65/131/262 kHz modes, quantization, saturation and mode changes tested |
| [0.6.5 (alpha)](audio-v0.6.md) | Playback reconstruction filter and A/B comparison | DC blocker and low-pass tested; stereo isolation and raw capture preserved |
| [0.6.6 (alpha)](audio-v0.6.md) | Source-rate-aware anti-imaging filter | Preserve passband, reduce high-frequency images, bypass at higher source rates |
| [0.6.7 (alpha)](text-lab-v0.6.7.md) | Text Lab: PPU provenance and live text graphics editing | Generic BG/OBJ/affine/bitmap source addresses, direct DMA evidence, isolated raster edit and undo |
| [0.6.8 (alpha)](hardware-v0.3.md#compatibilidade-068) | Cartridge SRAM and BIOS IRQ wait/LZ77 | Synthetic SRAM, IRQ, LZ77 tests and local RPG boot/menu replay |
| [0.6.9 (alpha)](text-lab-v0.6.7.md#modo-palavra-069) | Recognized word selection and simplified Text Lab | macOS OCR, generic multi-row/multi-OBJ isolated edit, exact undo; manual fallback |
| [0.6.10 (alpha)](text-lab-v0.6.7.md#correção-0610) | Word contrast and invisible preview guard | Dense text foreground regression and actual local boot-screen text preview |
| [0.6.11 (alpha)](text-lab-v0.6.7.md#text-origin-0611) | Original strings via causal replay | ASCII/UTF-16LE candidates, recent checkpoint replay, observed read and OCR verification before apply |
| [0.6.12 (alpha)](text-lab-v0.6.7.md#contexto-e-texto-pré-renderizado-0612) | Context-aware word matches and observed LZ77 raster origin | Whole-word boundaries, contextual ranking, exact local opening-caption raster match |
| [0.6.13 (alpha)](audio-v0.6.md#0613--psg-quatro-canais) | Four PSG channels and stereo PWM mixing | Pulse/sweep, envelope/length, banked wave RAM, noise and combined FIFO tests; four active channels measured in local RPG |
| [0.6.14 (alpha)](audio-v0.6.md#0614--audio-explorer) | Audio Explorer and WAV export | Bounded PCM capture, waveform, FIFO metadata, PSG status, playback/loop and explicit local export |
| [0.7 (alpha)](provenance-v0.7.md) | Provenance | Direct DMA/copy and known decompression tracking, clickable ROM -> RAM -> VRAM -> pixel chain |
| [0.8 (alpha)](timeline-v0.8.md) | Time travel | 601 bounded frame records, checkpoints, recorded-input replay, full deterministic state hashes, branching, memory-write inspection and Studio workflow |
| [0.9.1](retromod-v0.9.md) | RetroMod foundation | Reversible byte/tile/RGB555 editing, same-size IPS/BPS import/export, source/target/patch checksums for BPS, exclusive local outputs and headless preview |
| 0.9.2 (current alpha) | RetroMod Studio workflow | Verified literal ROM tile/color editing, raw tile and IPS/BPS import, isolated playable preview, undo/redo and BPS export |
| 0.9.x (next) | Sprite workflow | Whole-sprite imports, compressed resource support and frame mappings with proven ROM lineage |
| Later | Recompiler, netplay | Differential function tests; reproducible synchronized sessions |
| [Future platform: PlayStation](#future-platform-playstation) | Independent PS1 core with the same RetroLab workflow | Feature parity with the mature GBA tools, validated against original fixtures and local games |

## Current baseline (0.9.2-alpha, 2027-01-01)

- **Core:** original C++23 ARM/THUMB interpreter, bus, MMIO, timers, DMA, IRQ and approximate BIOS routines; SDL3 is optional.
- **Studio:** PPU modes 0–5, sprite/tile/palette inspection, ROM coverage and DMA associations, disassembly, single execution breakpoint, instruction/frame stepping, native 3:2, 16:10 and 16:9 viewports and PNG capture.
- **Player RAM:** automatic experiments on cloned machine state, independent X/Y validation, fixed-point and alternate-input fallbacks, read/write PC evidence, per-ROM cache revalidation and manual scan with sprite movement matching. Coordinates can be confirmed; other actor attributes remain hypotheses until causally verified. No universal detection guarantee.
- **Maintainability:** CPU decoding, hardware/MMIO, rendering, debugger, discovery experiments/session and Studio panels are separated; see [code reading guide](leitura-do-codigo.md).
- **Direct Sound:** timestamped signed PCM events for FIFO A/B, timer 0/1 and cascades; queue occupancy, underflow and DMA requests exposed. Optional bounded observation, variable native PWM clock controlled by SOUNDBIAS, deterministic resampled stereo PCM at 32768 Hz, playback-only reconstruction filter (default) and optional adaptive anti-imaging filter and SDL3 playback; Four PSG channels are now mixed on the same PWM grid; Audio Explorer captures and exports local stereo PCM; complete timing/analog precision remains experimental.
- **Validation:** macOS Studio passed 19/19 CTest tests, including SDL dummy audio submission. Local Fire Emblem reached the new-game and personal-information screens. The optional Mario replay is a separate local test with results matching 0.5.3. GitHub Actions runs the headless suite on pushes and PRs to main. Local timeline validation: 660 frames each in Fire Emblem and Mario, four verified seeks per game and memory-write replay; Mario save and discovery regressions passed.
- **Resource Lab:** Shift+R traverses per-byte observed ROM/RAM/VRAM/palette/OAM chains through DMA, BIOS CpuSet/FastSet and LZ77, and adjacent aligned same-register LDR/STR. Unknown and overwritten data remain unknown; ROM node opens coverage.
- **RetroMod:** initial same-size cartridge edit session, raw 4/8bpp tile and RGB555 palette editing, IPS and BPS codec and local CLI. BPS validates all CRCs; IPS no source checksum. Studio now supports verified raw resources and detached preview; whole-sprite mapping, compressed resources and expansion remain pending.
- **Time Travel:** Shift+B navigates recorded frames, reconstructs from checkpoints every 15 frames and compares CPU/hardware hashes at each replayed frame. G/V/M inspect the last actual memory change during the previous-frame transition. Muted/captured PCM now share a continuous emulated PWM clock. External edits and resuming from partial frames start a new history; observations reset on seek.
- **Text Lab:** T opens local macOS word recognition, isolated whole-word editing across tiles and sprites, per-pixel source capture, VRAM/OAM address inspection, direct DMA and CPU write evidence, isolated bitmap-font patch preview and undo. Exact ASCII/UTF-16LE source strings can be replay-verified and replaced in-session in the original game font. Recent BIOS LZ77 resources can be matched against the complete visual line; matching raster assets are reported separately, without claiming an editable string. General compressed/custom encoding decoding and ROM mod export remain future work.
- **Save:** in-session SRAM and EEPROM transfer and open-bus game-save regression pass for Save & Continue and Save & Quit. Persistent save files are not yet implemented.
- **Outstanding:** broader real-game validation across genres, causal verification of other player attributes, full hardware timing and compatibility, persistent save support, PSG accuracy and engine-specific audio resource parsing, more general dynamic data-flow provenance, instruction-level reverse execution and persistent save states, visual mod editing, compressed resources and ROM expansion, recompilation and netplay.

## Resource explorer requirements

Each ROM map block can contain multiple resources, code and unknown bytes. Selecting it should open a list of observed associations, source ranges, usage timeline and evidence confidence, not assume one resource per block. Sprite/tile preview needs format, palette and layout information; audio preview needs a sample format and playback rate. Music sequences may require a sound-engine-specific parser (e.g. M4A); do not treat a sequence as continuous PCM. Allow captured mixed audio playback even when source resources cannot be reconstructed. No invented resource locations.

Provenance first tracks explicitly known transfers (e.g. DMA), then recognized decompression routines, then optional fine-grained dynamic tracking. Events are not proof of causal data flow; unknown and multiple origins must be representable.

Snapshots must preserve all deterministic state, not just RAM/registers. Trace indexing and resource tracking should be optional and bounded, to limit runtime and storage cost.

## First learning task

Implement and test one immediate or register-shift data-processing operation; verify its flags against GBATEK, include edge cases and conditional execution. Do not silently stub unsupported instructions.

## Interactive resource navigation

The coverage map opens an evidence-backed resource list for a clicked ROM range. Visual resources show decoded pixels, palette, tile layout and OAM usage. Audio resources with known or explicitly supplied format and rate can be played, paused, looped and exported locally from user-supplied material; captured audio can be previewed without reconstructing missing music. For unknown sequence formats, show uncertainty rather than guessing. A pixel inspector traces displayed pixels to candidate VRAM and ROM sources. Resource inspection must not mutate the emulated hardware.


## Future platform: PlayStation

After the GBA core and current reverse-engineering milestones are stable,
the next platform is planned to be the original PlayStation (PS1). This
is a separate core built from scratch, not a replacement or rewrite of
the GBA core. Share the Studio, debugger workflows, trace and experiment
interfaces where their abstractions genuinely match; keep console-specific
CPU, memory mapping, graphics, audio, timing and storage independent.

1. **Core:** MIPS R3000A interpreter, exceptions, coprocessor/GTE, memory,
   DMA, interrupt and timer behavior, GPU commands and VRAM, SPU voices,
   CD-ROM, controllers and memory cards. Establish synthetic tests before
   running local games.
2. **Same analysis workflow as GBA:** instruction stepping and
   disassembly, RAM/VRAM inspection and edits, breakpoints, trace,
   automatic player/actor discovery with causal experiments, Text Lab
   (original string verification and separate visual tools), resource and
   audio explorers, snapshots and deterministic replay.
3. **Console-specific resource tools:** inspect textures, CLUTs and GPU
   primitives, SPU sample/voice data, executable code and CD-ROM assets,
   with evidence-backed provenance. Never claim universal player or
   text recognition when a game has not been validated.
4. **RetroMod / recompiler / netplay:** carry over the mature GBA workflows
   using PS1-specific patch formats, MIPS execution and synchronization.
   No distribution of proprietary BIOS, disc images, game assets or saves.

Acceptance is equivalent functionality to the mature GBA workflow, not
a promise that the same hardware implementation or fixed addresses work
on PS1. GBA behavior, tests and supported features must not regress.
No PS1 implementation has begun and no delivery version is assigned.
