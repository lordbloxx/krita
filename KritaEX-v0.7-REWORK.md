# KritaEX 0.7 — approved product direction

This is a development candidate, not a validated release. The approved UI is a
new, coherent, neutral-dark Windows drawing application, not a recolored Krita.

## Product layout
- Home: new project, open, recent projects and settings; compact project
  creation with name, dimensions, background, optional resolution, and timing
  fields only in animation mode.
- Exactly two project modes: Drawing and Animation. No exposed legacy
  Animation JP/EN workspace choices. ibisPaint inspires drawing usability;
  FlipaClip inspires frame-by-frame animation; Pivot inspires clear movement
  and pivot controls. Use original UI assets and existing open-source engine.
- Top: new/open/save, undo/redo, compact document tabs, zoom and concise menu.
- Left: essential tools. Center: white stage against neutral gray offstage.
- Right: color wheel/current color/history, real brush presets, size, opacity,
  CORRETOR strength and layers. No red tint on surfaces.
- Animation: same editor with a real frame timeline at the bottom, frame
  previews, add/duplicate/delete frames, playback, FPS, onion skin, layer
  controls, and discoverable transform/pivot controls. Do not claim features
  before they are wired to real engine actions and tested.
- Settings: general, pen/tablet, performance, interface, animation, saving,
  shortcuts; advanced options grouped out of the primary workflow.
- Ctrl+Z undo, Ctrl+Y redo. Restore the prior brush after eraser mode.

## Delivery and verification
One organized portable ZIP, root KritaEX.exe, no installer, no nested RAR.
Keep licenses, source attribution, brush resources, user files and profiles,
pressure, WinTab/Windows Ink, paint engine, KRA/PSD/PNG and animation.
Measure package cleanup; do not delete unknown runtime dependencies.

Require portable, native-ui and upgrade-profile on the same revision.
Retain existing paint/stabilization/resource tests, portable round trip and
native document/brush checks. Validate timing, real frames and playback,
pivot transformations, color synchronization, redo, corrector, resize,
clean shutdown and legacy profile preservation. Inspect real screenshots,
not concepts; desktop and OpenGL runner limits must be disclosed.
Validate on Windows 11 1366x768 at 100% scale with 4 GB RAM and actual pen
hardware before calling it a final release.
