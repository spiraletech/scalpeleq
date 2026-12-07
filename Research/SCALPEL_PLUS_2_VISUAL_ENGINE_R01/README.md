# SCALPEL+ 2.0 — Visual convergence (implementation candidate 01)

Portable C++20 optical renderer; no native DSP or repository edits. No generated concept art. This is a convergence prototype, not a released VST3 or pixel-identical port of any archived specimen.

## Build / verify

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Or on Linux: `g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic crucible.cpp -o visual_crucible && ./visual_crucible`.
The executable writes `renders/*.ppm` and `fixture_metrics.csv` in its working directory. 27 checks passed with GCC in this research environment. The optional JUCE UI component is excluded from these tests.

## Ownership

- `VisualEngine.h`: 256-band input, one coverage contract, five material policies, 32 local depth intervals, 12-point reactive quadrature, bounded optical chemistry, 60 Hz target motion (elapsed-time integration), no audio-thread work. `CloudReferenceLut.h` is an offline sampled 97 × 17 calibration from approved CLOUD 002.4; no runtime raster dependency. It is not exact native R05 or pixel parity with 002.4.
- `CustomPickerModel.h`: RGB/HSV conversion, wheel and brightness updates, graphite reset and popup state. `JUCE_CustomWheel.h` is an uncompiled JUCE 8 component candidate.
- `crucible.cpp`: real synthetic waveforms, 4096-point Hann FFT, offline one-second guarded reference tone projections. The measurements are peak-hold display fixtures, not a live music or realtime latency benchmark. Native ARCANA still needs a worker-side implementation and validation.
- `fixture_metrics.csv`, `tests.log`, `build.log`: actual research evidence. Timing is a single Linux CPU run including update and 560 × 220 pixel evaluation, not a Windows or JUCE render guarantee.

## Canon and boundaries

CLOUD: approved 002.4 visual reference; candidate LUT resampling preserves reference bytes but does not promise native image parity. HEAT MAP: keep exact five thermal anchors and the approved optical shadow dissipation from 50–72% local depth. Legitimate dark low-dB values remain. PHANTOM: preserve all six approved LEAN R02 hex values, R03 motion settings provisional. REACTIVE: preserve 24 pigment anchors, the 4.5–68% chemical family limits and 78% optical cap; feature-to-family weights are derived from earlier research but this is a simplified policy, not an exact port of 003.30. No default purple. Champagne contributes only chroma, without a yellow pigment; no strict yellow/brightness equivalence to earlier rasters was tested. The preview remains visually muted for broadband and has limited relief. CUSTOM: existing BASIC slot and graphite fallback; default color #85878d is a prototype calibration, not exact original BASIC RGB parity.

All modes share coverage from the provided display frame. Measured dBFS is independent of display range. Freeze holds optical state, reduced motion disables circulation, stale data is blanked, and route/epoch changes reset motion. The native authoritative continuity/solo/domain gate must still be retained; the standalone engine is not a replacement for it. Existing DSP, magnets, bands, native trace/X-RAY and editor layout are outside this package.

See `NATIVE_HANDOFF.md` for exact integration points.
