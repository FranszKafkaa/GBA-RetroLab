# Text Lab (approved initial design)

**Intent:** inspect text rendered by any GBA cartridge through the hardware
rendering pipeline; reveal live memory addresses and allow reversible edits
without ROM-specific tables or assumptions about string encodings.

**Approaches:** ASCII searching in RAM/ROM is not reliable because games use
custom encodings, fonts and graphics. OCR alone cannot determine memory
provenance. Choose PPU-based provenance for each visible pixel, then explicit
VRAM edits. The user selected this approach and requested T; the existing
ARM/Thumb action moves to Shift+T. Test actual cartridges only as optional
integration fixtures, never as implementation profiles.

**Initial scope:** capture source addresses for regular/affine BGs, OBJ and
bitmap modes from the existing renderer. Inspect the original 240x160 area
even in widescreen. Show tilemap/OAM/bitmap reference, graphic data address,
pixel address, depth/palette, and last observed VRAM write PC/direct DMA source.
Never assert that a visible glyph is an original text string or that the
underlying ROM/RAM source is known if evidence is missing. Bitmap and transformed sources remain inspectable; opaque bitmap regions can also receive raster text. For an editable tile, select a
horizontal sequence of resolvable 8x8 cells, render a user-typed ASCII
replacement using an original simple bitmap font, preview, confirm and undo.
Default tile edits isolate the selected references by borrowing currently unreferenced VRAM (blank preferred; nonblank explicitly disclosed and original contents retained for undo). Optional shared edits target real VRAM and may affect other graphics. Both are ephemeral; the
game can overwrite them. If aliases require conflicting values or data changed
since preview, refuse the patch. Support direct tile-id substitution for
regular BG entries. No ROM write, save or disk edits.

**Constraints:** native SDL3 Studio, independent C++23 debug/core, no new
dependencies, no F1-F12, no per-game heuristics. Existing Player Discovery,
audio, save and controls remain working. Pixel observation is optional and
does not advance cycles; disable it in discovery snapshots.
