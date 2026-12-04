# Continuous graph interaction

This patch addresses band-body and magnetic-edge dragging, SOLO/full-song
handoffs, and live native editor resizing. Approved geometry, band colors,
magnet identities, non-intersection rules and whole-band gain remain intact.

The graph retains its last measured trace while a new SOLO routing window
settles, then blends to the new correctly routed frame over 60 ms. Temporal
optical state is not erased on SOLO changes. A frozen graph stays frozen.
Routing changes still invalidate mixed FFT windows. During continuous geometry
movement in an otherwise unchanged route, the measured post-DSP waveform can
continue animating; these windows remain marked mixed for layout-dependent
measurement/weather interpretation. No analyzer sample is fabricated.

Audio retains the existing 8 ms audition handoff, using a zero-slope smoothstep
instead of a linear ramp. Rapid retargets start from the current mix and all
bands selected remains the exact ordinary full-song path.

Blocked edge drags clamp to legal territory boundaries. Pointer overshoot is
rebased so reversing direction responds immediately. Whole-band drags keep an
original gesture snapshot for CARVE clamping on release, even after a stop.

Resizing updates component transforms and hit rectangles immediately. The warm
background and shelf-transition rasters scale during movement and refresh at
the final size after 90 ms without a new resize. DPI changes still rebuild the
physical-pixel background immediately.

Regression includes continuous geometry versus mixed routing, nonblank native
SOLO/full-song handoffs, legal magnetic stops/reversal, zero-slope audio
retargets, and native resize raster reuse/final refresh.
