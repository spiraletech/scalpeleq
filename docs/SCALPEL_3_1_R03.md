# SCALPEL+ 3.1 R03 — compressor compatibility audit
Isolated from R02 while its Windows verification is running. No production promotion.

Source findings: RootsEditor.cpp hides the historical detector selector for preset/automation compatibility. RootsAudioEngine.h implements 176E and CE1B as linked modern profiles using physical-domain input; legacy profiles have a distinct detector-selection path. PluginProcessor.cpp retains the bank detector parameter. Changing its meaning now could invalidate approved 3.0 presets.

R03 adds a measured guard: both profiles, all four matrix stages, 44.1/48/96 kHz, asymmetric M/S signal, active compression and repeated hidden detector automation. Require exact equality of output samples and detector/reduction/lift/applied meters, with at least 1 dB observed gain reduction. Emit CSV evidence. Existing tests remain in place. This is a stage-level test, not proof of APVTS automation/recall or host behavior. No source DSP coefficients, parameters, or UI changed. Follow-up: audit profile transitions and MUTE/PHASE ownership separately; do not promote before R02 and R03 verification.
