# AmazerQuad — Implementation Plan

Build plan for `AmazerQuad_Design_Spec.md` +
`AmazerQuad_Control_Spec.md` (frozen 2026-12-14, design decisions
Q1–Q13). Sources: Analog Four MK1/MKII published manuals and
Elektron knowledge-base articles (oscillators/filters), teardown
photography, and the downloaded Mk1 demo measurements in
`../VCV Rack accessible modules/Analog Four Research Assets/`.
Single-file C++ module (plus panel/tools), suite scaffold pattern.
Build only on owner go-ahead, one module at a time; compile per
phase; mandatory per-build completion cycle (bug sweep + fixes,
behaviour-preserving cleanup, accessibility/stability/reliability
sweep, safe refinements) before packaging; GitHub publish and
live-machine copy only on owner explicit go-ahead/request.

## Phase 0 — builder measurements from downloaded demos

- Analyse downloaded Mk1 demo clips (already segmented:
  `Analog Four Research Assets/clips_index.csv`) for waveshape
  morph character, filter/drive behaviour notes, and compare
  against the frozen builder laws in the Control Spec (Builder
  freezes section: morph law, ladder saturation, drive curve,
  noise tilt). Tunable constants are documented in code and
  MemoryWrites; the laws themselves are frozen unless ear tests
  prove them wrong.
- No Elektron code, firmware, tables, or audio assets are copied;
  numbers are measurements and manual ranges only.

## Phase 1 — Scaffold and frozen enums

- Folder `AmazerQuad/` with `src/`, `res/`, `tools/`, suite
  Makefile, `plugin.json` (Warrior Audio Labs, slug `AmazerQuad`,
  version 2.0.0 per ABI-major gate), `plugin.hpp/cpp` registering
  `modelAmazerQuad`.
- Param/Input/Output enums frozen per Control Spec (16 params:
  3 master + Voice + Section + 11 editor pool; 34 inputs;
  12 outputs; no lights). Per-voice stored-settings struct mirrors
  the JSON schema.
- Explicit per-control config/widget lines (scanner-clean pattern
  from Quad ADSR/LFO/FG/VCO); every configured control read in
  process()/editor sync (dead-control gate).

## Phase 2 — Voice engine

- Oscillator engines: polyBLEP saw/square/pulse family with
  waveshape morph law from Phase 0, analytic sine/triangle ends,
  sub-oscillators (square/pulse ratios), noise (tilted), sync
  blend + AM, FDBK one-sample feedback with stability clamps.
- Mixer → ZDF transistor-ladder LP (saturating) → level-compensated
  overdrive waveshaper → 2-pole SVF multimode (LP/BP/HP1/HP2/BS/PK)
  → amp VCA (amp envelope) → pan law (constant-power) → voice out,
  stereo mix contribution, post-pan stereo send taps.
- Modulation: exponential-segment envelopes (amp, Env 1, Env 2,
  fades, vibrato env, autobend), shaped LFOs (8 waveforms),
  destination routing in normalised domains per Control Spec,
  external CV set (F1/Drive/Waveshape fixed + 3 assignable with
  destination selectors), all sanitised/clamped.
- Allocation Q11 exactly: lowest-free poly assignment, steal
  earliest, mono-patched voice excluded from poly pool, note-off
  frees its voice, note-on retriggers amp env from current level.
- Editor sync: Voice/Section changes load stored settings into the
  pool (dynamic quantity names per section, "Not applicable" for
  unused pool slots); pool writes store back immediately; All
  position writes obtained values to all four voices. Stored
  settings persist via module JSON (voices array).

## Phase 3 — Panel, artwork, audit

- Panel 660 × 380 px per Control Spec coordinates; SVG generated
  from final coordinates (mm units), label above every widget plus
  section/voice row labels.
- Scripted audit gate: bounds/duplicates/overlaps (knobs r14,
  switches/jacks r11), monotonic (y,x) creation order, label
  correspondence, dead-control scan (every ID referenced outside
  enum/config/widget), editor-pool naming audit (every pool slot
  speaks a specific name in every section). Any hit blocks packaging.

## Phase 4 — Verification and packaging

- Clean build; Rack Scanner source mode (expect 0 blockers/
  0 warnings; dead-space suggestions from frozen spacing only).
- Logic spot-checks (python replicas): morph law endpoints,
  sub ratios, ladder/overdrive endpoint behaviour, SVF mode
  responses at DC/Nyquist centre frequencies, destination routing
  table (each destination's normalised maths), assignable-CV
  destination table, allocation traces (lowest-free, steal-oldest,
  mono exclusion), send-pair left-mono rule, editor All write-back.
- Starter factory presets (Q9, ~8) generated after engine tuning,
  each loaded/verified against the acceptance checklist sounds.
- Mandatory completion sweeps per suite AGENTS.md (incl. manifest
  ABI-major gate); plain-named test package to default test-build
  location, clean-install SHA-256 verified. GitHub publish and
  live-machine copy only on owner explicit go-ahead/request.
  Owner ear tests per Acceptance Checklist at build-cycle end.
