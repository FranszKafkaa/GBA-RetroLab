# Text Lab: select and edit visible words

Approved: a click on recognized text selects an entire word (including multiple tile rows), shows its readable value and a replacement field. Addresses and trace stay behind a Details toggle; preview/apply/undo remain explicit. The pixel/cell fallback remains available.

Use an optional macOS Vision OCR backend on the actual 240x160 frame, upscaled locally. Unlike a font table, this knows no ROM-specific character mapping. Keep OCR separate from the portable core and show unavailable/unrecognized results honestly. OCR identifies visual text, not original bytes, and may misread tiny/stylized/non-Latin fonts; original string tracing is separate.

For an editable word, inspect the PPU layer and resolve its bounding rectangle to the actual storage, preserving pixels outside the rectangle and copying/repointing touched tiles before changes. Refuse ambiguous or unsupported storage instead of pretending to edit it. Replacement uses an original diagnostic ASCII font sized to the rectangle; preview on an isolated clone, confirm before applying, undo only if bytes remain valid. A word may be recognized even if it cannot safely be edited. Maintain cell mode, hex editing and shared edit as explicit alternatives; no function keys, no ROM or persistent save changes.
