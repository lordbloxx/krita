# KritaEX v0.6 — Windows QA and footprint

## Scope and concurrency

Development branch: `krita-ex-v0.6`. Published v0.5 remains on
`krita-ex-autumn`, commit `2f01b26137d18e56b61e8ce5c57f934fc8223eca`.
The drawing and animation interfaces are maintained separately; do not change
their files as part of packaging work.

## Changes in this batch

- Retire legacy preference editors for subwindows, background images,
  menu icons, custom interface fonts, tool options placement, logging and
  the legacy font DPI workaround. The internal settings remain available
  for old profile compatibility; opening or resetting Preferences no longer
  writes these hidden values. Desktop splash preferences are hidden.
- About uses the static KritaEX logo. Remove the Sponsors tab and external
  hyperlinks; retain developer credits, translations, acknowledgments, GPL
  text and third-party library/license information.
- The upgrade job now downloads the portable runtime of the exact published
  v0.5 revision (successful run 50669162505), verifies its ZIP against its
  accompanying checksum, opens a seeded v0.5 profile including a custom
  brush and tag, installs v0.6 and checks persistence over two launches.
  The old artifact is retention-limited; preserve it as a versioned
  regression fixture before expiration. Do not substitute a different
  commit or rerun without updating this provenance.

## Initial footprint review

These are proposals, not removals. CMake inspection shows independently
installed MODULE targets for the following candidates, but it does not prove
that no runtime actions, resources, tests or user documents depend on them:

| Candidate | Reason and dependency check |
|---|---|
| `plugins/dockers/logdocker` | Diagnostic log panel. Target `kritalogdocker` links kritaui (and KF6 ColorScheme on Qt6). Audit registry/action and troubleshooting workflows before excluding. |
| `plugins/extensions/dbexplorer` | Resource database diagnostic UI. Module `kritadbexplorer` links kritaresources, kritaresourcewidgets, kritaui and Qt Core/Widgets/Sql; also installs XMLGUI and action files. Do **not** remove the resource database or Qt SQL. |
| `plugins/dockers/tasksetdocker` | Optional macro/task panel; target links kritaui. Check taskset resource registration and imported profiles first. |
| `plugins/dockers/recorder` | Optional timelapse recording, separate from drawing animation. Module links kritaui and Threads and installs recorder.action. Keep until animation/export and recording expectations are confirmed. |
| `krita/data/donation` | About no longer includes sponsors; this directory still installs five promotional images. Check remaining consumers of donation/welcome banners before removing. |
| `krita/data/templates` | 17.97 MiB in the source tree, includes animation, comics, design, DSLR and texture. Keep animation templates; audit other templates and preset picker references before pruning. |
| `krita/data/bundles` | 35.89 MiB in the source tree; legacy Krita 3 bundle and artist SeExpr examples are possible optional downloads only after testing old KRA/presets and resource lookup. Keep essential and default brush bundles. |
| `krita/data/splash` | 4.62 MiB in the source tree; desktop QRC contains banner only, Android has separate splash art. Do not count uninstalled source artwork as Windows RAM or installer savings. |
| `krita/pics/sponsors` | Logos no longer displayed in About; check QRC registration before removing compiled resources. |

Source byte totals are not installer compression ratios or memory
measurements. Retain the entire paint engine and paintops, CORRETOR,
tablet/pressure input (WinTab and Windows Ink), layer/preset/color tools,
animation, KRA, PSD, PNG, resource database, OpenGL/software fallback,
color management and local system information. Keep buginfo (its CMake
target includes DlgSysInfo) for local diagnostics. Do not remove image
format plug-ins or shared libraries merely because they appear optional.

## Verification and release gate

- Runs 50686439149 and 50685200474 reached the installed Windows runtime
  theme acceptance test and failed there; installer and upgrade stages
  were not verified. The obsolete theme-selector test was removed in
  260ef822066a721aca790e40adc743ff5b2afb8d; run 50718337096 is in progress
  at the time of writing.
- Require successful portable, installer and upgrade-profile jobs for the
  same v0.6 commit. The candidate is unsigned. Do not treat an uploaded
  candidate from a failed workflow as a release.
- Existing portable CI exercises PNG-to-KRA-to-PNG and brush/cache tests.
  Existing installer smoke measures cold/warm startup and working set,
  checks clean shutdown/uninstall, and attempts a genuine first-launch
  window capture. A screenshot is evidence only if it was actually
  captured, is not blank and corresponds to the same tested revision.
- Pending: inspect the actual installed home, drawing and animation views;
  capture all three on Windows when drawing/animation UI is ready; verify
  fixed dark/red palette on a stale v0.5 profile, menu/shortcut traversal,
  no external browsing, stage and offstage behavior, PSD import/export,
  animation playback/save/export, and tablet pressure/eraser/CORRETOR.
- Benchmark on real Windows 11 with 4 GB RAM (cold/warm launch, working set,
  peak and private memory, brush latency, autosave and short animation).
  Hosted runner data cannot establish the 4 GB target or physical
  Wacom/Huion/XP-Pen driver compatibility. No such test was performed here.
