# BAND gain correction

The BAND GAIN dial now controls a flat interior level over its magnetic
territory, replacing the previous single peaking filter. CARVE continues to use
its independent signed peaking filters, frequency and Q. The graph evaluates
the same new BAND response as the audio engine and labels it BAND LEVEL.

The fixed-storage minimum-phase filter has smooth boundary transitions. At
either exact magnetic edge it reaches half the requested dB; it approaches
unity outside the territory. It is not a rectangular frequency brick wall.
Across each factory band's logarithmic 25%, 50% and 75% positions, the analytic
level stays within 0.01 dB of the dial throughout the signed 60 dB range at
44.1, 48, 96 and 192 kHz. Existing host gain IDs, ranges and session values
remain unchanged. The retired bell-width Q parameter is retained for recall
but cannot turn BAND level back into a narrow peak. CARVE Q remains active.

The new standalone regression compares biquad responses with an independent
closed-form magnitude oracle, measures actual engine output across all seven
bands, and covers narrow territories, changing gains, moving boundaries and
block partition invariance. Existing bypass, routing, dynamics, solo, reset
and magnetic layout regressions remain active.

Filter construction uses a Butterworth shelving prototype with a standard
lowpass-to-bandpass transformation and bilinear mapping:
https://docs.scipy.org/doc/scipy/reference/generated/scipy.signal.lp2bp_zpk.html
No SciPy or other runtime dependency is added.
