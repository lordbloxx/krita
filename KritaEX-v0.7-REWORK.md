# KritaEX 0.7 — interface rework candidate

The Windows application now has a neutral dark palette, a gray offstage area
and an always-visible brush list with real resource previews, live categories,
search, size, opacity, and CORRETOR. Brush engine editing remains available
without a second copy of size/opacity controls or a second scratchpad.
A fixed tool rail and the native layer panel flank the single document stage.
Animation adds the real timeline to the same stage, rather than restoring a
different saved workspace. Color and tool options are available on demand.
The native Windows controls and the application engine are retained.

Existing brush resources, shortcuts, pen pressure, drivers, painting engines,
animation channels and document formats are not intentionally changed.
Legacy layouts and customized toolbar XML are not used to initialize the
new editor; the existing user profile and resources are not deleted.
Windows installation preserves attribution, corresponding source and credits.

## Verification gates

- Native CI must compile the production application.
- Existing offstage-paint, stabilization, paint information, resource database,
  portable smoke, KRA round trip, installer, and v0.5 profile checks remain.
- Installed-app native UI check must create drawing and animated projects,
  verify stage, brush list and layer panel visibility, change the real active
  brush, confirm timeline visibility only in animation, and capture real
  application widgets at available native window sizes.
- The automatic captures are widget grabs, not concept renders. A GUI runner's
  desktop size and native OpenGL capture capabilities may differ from a real
  Windows 11 laptop. A green run is not proof of identical appearance or a
  4 GB RAM performance claim. Verify painting and redraw without minimization
  on a physical 1366×768 display, with a tablet, before calling it a release.
- Test a migration from 0.6 too, check pen pressure, eraser, color selection,
  PSD/PNG/KRA file compatibility, zoom, layer operations and animation playback.

This branch is a development candidate, not a validated final release.
