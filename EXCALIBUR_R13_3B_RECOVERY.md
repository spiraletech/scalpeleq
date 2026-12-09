# R13.3B — MATRIX construction recovery

Research run 48305815020, commit 72b9f33, failed compilation with MSVC C2512 at ExcaliburPolyMatrix.h:20. Engine has an explicit constructor with default sample rate; Stage aggregate array initialization attempts implicit initialization. Supply a direct Stage constructor invoking Engine(48000.0); prepare(rate) remains authoritative. No signal path, test thresholds, UI, activation policy or integration branch changes. Windows native regression was skipped on the failed run. Reverification pending; diagnostic-only activation remains locked.
