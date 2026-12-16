# Krita Smooth – acceptance checks

This branch is an experimental derivative of Krita. It preserves the original licenses and uses Krita's existing tablet backends; it does not claim universal device compatibility. Keep master unchanged.

## Reproducible software checks

- Build on Windows using a hosted runner rather than the 4 GB target laptop.
- Run automated input/stabilizer checks and retain logs for the exact commit.
- Extract the Windows portable ZIP into a fresh directory; check that `bin/krita.exe` (or the package's documented entry point) starts without depending on the build tree.
- Open a new canvas, draw, undo, save a KRA, close, and reopen. Check the packaged default brush is available on a fresh profile.
- Confirm the distributed ZIP includes its required runtime dependencies and original license notices.

## Physical tablet acceptance (not yet verified)

Use the same hardware, driver, canvas size, zoom, brush size, and input API for an A/B comparison with upstream Krita. On Windows 11, test both WinTab and Windows Ink where the device supports them. Switch API in Krita's tablet preferences and restart; do not change drivers mid-comparison. Record device model and driver version. Windows Ink needs driver support. Test Wacom, Huion, and XP-Pen independently.

For each device/API:

1. Unstabilized slow pressure ramp, light strokes, fast strokes, and lift/taper. Check that low pressure is captured and that pressure changes don't jump or disappear.
2. Repeat with the stabilizer at the same setting. Check starts and ends, tight curves, sharp corners, circles, slow line jitter, fast straight strokes, and abrupt reversal.
3. Repeat with sensor stabilization on and off. Record intentional differences; loss of pressure while off is a failure.
4. Check the same stroke at several zoom levels and verify that switching input APIs doesn't change brush settings.
5. On a real 4 GB Windows 11 device, test a 1920x1080 canvas with a few layers and report memory and responsiveness. Compare against upstream under identical conditions.

Capture a short video or tablet tester trace when possible. Report commit, build, device/API, expected/observed behavior and Pass/Fail/Not run. A successful hosted build or startup smoke test is not a substitute for hardware tests.
