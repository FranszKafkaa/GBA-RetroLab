# Text Lab word mode Implementation Plan

> **For agentic workers:** Execute test-first in the current checkout. Steps are tracked with checkboxes.

**Goal:** Display recognized words and support whole-word selection and live editing.
**Architecture:** A platform-independent rectangle/selection model and isolated edit facility; Studio-only local Vision backend with a no-OCR fallback on other platforms.
**Tech Stack:** C++23, SDL3, optional macOS Objective-C++ Vision, CTest.
**Spec:** docs/superpowers/specs/2027-01-01-text-words-design.md

## Global Constraints
No game-specific text tables or ROM uploads; original string remains unknown. Preserve current cell editing, preview, undo, and keyboard shortcuts. Never modify unrelated pixels or apply without confirmation.

## Review Focus
- Words span two tile rows and partial tiles: verify outside pixels and undo.
- Unrecognized text or unsupported blend: fall back to cells, never assert text.
- Stale frame: reject edits.
- Too-long replacement: reject without partial writes.
- Headless/non-Apple builds: no Vision dependency.

## Task 1: rectangle edit
- [x] Add failing synthetic two-row selection/isolated word edit test in tests/text_lab_tests.cpp.
- [x] Add TextBounds, TextLab::select_word and rectangle paint to the existing model; isolate touched tile refs and preserve writes outside bounds.
- [x] Run text lab and all headless tests.

## Task 2: OCR and Studio
- [x] Add local OCR probe test for original synthetic pixel font word and selection hit testing.
- [x] Implement Vision backend with word boxes and optional fallback; cache per frame. Add readable word/replace/preview/apply/undo and Details in panel, manual pixel fallback.
- [x] Verify Studio SDL smoke and real Fire Emblem replay. Verify no game assets in git, document limitations and publish tested changes.
