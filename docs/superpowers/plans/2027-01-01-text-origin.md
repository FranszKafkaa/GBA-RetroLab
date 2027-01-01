# Text Origin Implementation Plan

> **For agentic workers:** Execute inline using test-first steps.

**Goal:** Locate and edit original text bytes, verify them by replay and OCR.
**Architecture:** Shared immutable periodic bus/CPU checkpoints, recorded input frames, source candidates and isolated causal experiments. Studio runs OCR verification asynchronously and applies a complete verified state only on confirmation.
**Tech Stack:** C++23, SDL3, optional Vision OCR, CTest.
**Spec:** docs/superpowers/specs/2027-01-01-text-origin-design.md

## Global Constraints
No game-specific addresses, no on-disk ROM changes, no false confirmation, equal lengths only, no arbitrary graphics replacement in source mode, bounded snapshots and trials, exact undo while paused.

## Review Focus
- Exact source occurrence may be unrelated: reject unless read and rendered replacement seen.
- One-time rendering: replay before source read, including writes that produce RAM string.
- Inputs/history gap: require deterministic unchanged replay; refuse stale or incomplete history.
- ROM copy on write: original and other clones untouched.
- UI: edit must be blocked unless OCR confirms; manual tools remain separate.

## Task 1: portable core
- [x] Tests for ASCII/UTF-16 candidates, cloned ROM patch, bounded history, baseline and RAM-before-read replay with synthetic frame.
- [x] Implement read-only region spans, ROM copy-on-write, TextHistory, TextOrigin candidate and replay.
- [x] Run headless tests.

## Task 2: Studio
- [x] Integrate history for normal frames and invalidate on discontinuities.
- [x] Source editor default, candidate addresses, async replay+OCR, preview/apply/undo and visual mode.
- [x] Verify synthetic ROM and real local Fire Emblem source replay; test GUI, headless and sanitizers; update docs and sync.
