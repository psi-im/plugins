# Seasonal Snow

A desktop Psi port of [MatterLeast's Seasonal Snow](https://github.com/Ri0n/matterleast/tree/80489b16417cfdde65f8b6b4b64c50d197fcdf5b/plugins/seasonal-snow).
The renderer, cached sprites, holiday calendar and Santa hat artwork are reused
from that implementation.

Enable **Seasonal Snow** in Psi's plugin settings. The effect runs from December
24 through January 7 inclusive, according to the local date. Set
`PSI_SNOW_PREVIEW=1` before launching Psi to preview it at any time.

- Snow covers the main Psi window (including a docked chat pane), not detached
  dialogs. It never receives mouse input.
- The user's own roster avatar wears the red Santa hat when the existing avatar
  frame is visible. Click the hat to pause snow or restore the Light snow preset;
  right-click for Off, Light snow and Heavy snow. The hat remains visible when
  paused, with muted colors. A temporary layout spacer reserves the pom-pom
  overhang; the hat does not alter the user's stored avatar or avatar size.
- The plugin settings expose size (50–300%, default 150%), intensity
  (25–250%, default 100%) and frame rate (15–30 FPS, default 15).
  Light/Heavy presets persist size and intensity; Off lasts until the next
  plugin enable or session.
- Cached DPR-aware sprites and sparse repaint regions keep animation inexpensive.
  A transparent Wayland subsurface is used on Qt 6.8+; earlier Qt and other
  platforms use a click-through QWidget. Both QWidget mouse transparency and
  the native window input-transparency flag are set, including when Qt promotes
  sibling widgets to native windows. Animation stops when the main window is
  hidden or minimized. Psi currently has no shared cross-platform window
  occlusion monitor.
- Only the existing named roster window and own-avatar frame are used; no new
  Psi plugin ABI or core dependency is required. Disabling the plugin destroys
  the overlay, hat, layout spacer and timers. Outside the season only the
  single-shot calendar timer remains.

The Linux plugin CI builds and runs `seasonalsnow_test` with Qt 5 and Qt 6, covering
the calendar, settings, sprite cache, and loading, attaching, pausing and
unloading the actual plugin.

The native input regression also forces the roster tree viewport to acquire a
window handle, both before and after enabling the plugin. The Windows Snow
input workflow verifies real OS mouse clicks with `SendInput` in both cases.
