# AmazerQuad — Design Spec

Version 1 design, co-designed with the owner on 2026-12-14 (research:
`../VCV Rack accessible modules/Analog Four Research.md`). Build
contract. Original clean-room implementation of the Analog Four
MK1's sound-generation architecture from published manuals, specs,
teardown photography, and downloaded demo-measurements — no Elektron
code, firmware, or assets copied, and no Elektron branding or
product name used (provisional name AmazerQuad, owner decision Q10).

## Identity

- Module name (spoken): **AmazerQuad** (owner choice, provisional)
- Plugin slug: `AmazerQuad` (no spaces)
- Brand: **Warrior Audio Labs**
- Tags: Oscillator, Filter, Envelope generator (spectral/utility
  tags to confirm against Rack's tag registry at build)
- A four-voice analog-style synthesizer in VCV Rack modelling the
  Analog Four MK1 voice architecture (sound generation only;
  sequencer, kits, performance macros, CV-track sequencing, and
  Overbridge are excluded), built RackAccess-first: standard
  widgets only, specific spoken names, real-unit values, focused
  editor with short tab walks.

## Owner decisions (design session 2026-12-14, Q1–Q13)

- **Q1 Playing model (hybrid):** one polyphonic pitch/gate input
  distributing notes across the four voices, plus an individual
  mono pitch/gate input per voice overriding the polyphonic input
  for that voice while patched. Per-voice outputs + stereo mix in
  both modes.
- **Q2 Panel/editor:** focused editor — always-live master strip,
  Voice selector (1–4 + All, Q13), Section selector paging Osc 1 +
  Osc 2, Mixer/Subs/Noise, Filters & Drive, Modulation sections,
  Amp/Pan/Sends. Per-voice stored settings in module JSON.
- **Q3 Modulation: full set** per voice (amp envelope; 2 assignable
  envelopes and 2 assignable LFOs with Destination selectors;
  vibrato LFO + envelope; autobend envelope; per-oscillator PWM
  LFOs; LFO fade envelopes; noise fade envelope).
- **Q5/Q6/Q7 External CV:** selected performance CVs per voice
  (Filter 1 frequency, Overdrive, waveshape/PW morph) **plus three
  assignable CV inputs per voice** whose destinations (any
  envelope stage time/level, LFO rate/depth, fade — list in Control
  Spec) are chosen per voice in the Modulation editor section, each
  with an attenuverter. No other per-parameter CV jacks in v1.
- **Q4/Q8 Effects (hybrid):** the module has **no effects
  algorithms and no external audio inputs**. Per-voice send levels
  (chorus/delay/reverb) live in the editor and leave the module on
  **stereo send pairs with left-mono behaviour** (left jack carries
  the mono sum when the right side is unpatched; true stereo when
  both are patched) into a **separate multi-effects module**
  (designed afterwards) containing chorus/delay/reverb **plus a
  copy of this module's filter section** (ladder + overdrive +
  multimode) with its own envelopes/LFOs modulating the filters
  and the other effects. Dry per-voice outputs are unaffected.
- **Q9 Presets:** starter factory preset set (~8: Init, pad, bass,
  lead, pluck, drone/texture, percussive, FDBK texture), built and
  tuned after the engine (BlueStar600 pattern).
- **Q11 Voice allocation:** polyphonic notes take the
  lowest-indexed free voice, stealing the earliest-started voice
  when all four are busy; a voice with mono pitch/gate patched
  leaves the poly pool while connected; mono inputs use channel 1
  if polyphonic; note-on retriggers the amp envelope from its
  current level; no legato mode in v1.
- **Q12 FDBK included:** each oscillator's waveform selector gains
  FDBK (Filter 1 output as the sound source through the mixer,
  one-sample DSP feedback with stability clamps).

## Voice architecture (per voice, frozen behaviour)

Signal path: `Osc1 + Osc2 (each incl. sub) + Noise mixer →
Filter 1 ladder → Overdrive → Filter 2 multimode → VCA (amp env) →
Pan → voice output + stereo mix + FX send taps (post-pan)`.

- **Oscillators (×2):** analog-style DCOs. Waveforms Sawtooth,
  Transistor Pulse, Pulse, Triangle — all with **variable
  waveshape**: the PW/waveshape control morphs continuously between
  waveform shapes (morph law is a builder approximation from the
  manual and downloaded Mk1 demos, documented in the Control Spec
  and tunable by ear). Per oscillator: coarse tune (semitones),
  fine tune (cents), linear detune (Hz), keytrack on/off, level
  (oscillator + sub combined), dedicated PWM LFO (rate + depth).
  Waveform selector positions: Saw, Transistor Pulse, Pulse,
  Triangle, FDBK (Q12).
- **Sub-oscillators (one per oscillator):** Off, 1OCT (square,
  −12 st), 2OCT (square, −24 st), 2PUL (25% pulse, −24 st), 5TH
  (33% pulse, −7 st). Not affected by waveshape/PWM.
- **Oscillator sync/AM:** Osc 2 sync amount (0–100% hard-sync
  blend) and AM depth (Osc 2 ring-modulating Osc 1), in the Osc 2
  editor section (builder-freeze amounts; hardware has sync/AM
  modes).
- **Noise:** level knob, inverse-filtered spectrum approximation
  (builder), noise fade envelope (attack/decay) in Mixed section.
- **Filter 1:** discrete-transistor-style 4-pole ladder (ZDF or
  equivalent bilinear ladder, builder choice documented), frequency
  (log Hz), resonance (0–100%, self-oscillation at top), keytrack
  amount (0×/50%/100% selector), saturation from mixer drive.
- **Overdrive:** analog-style waveshaper between the filters,
  amount 0–100%, level-compensated (builder curve).
- **Filter 2:** 2-pole multimode (state-variable): LP, BP, HP1,
  HP2, BS, PK selector; frequency, resonance, keytrack amount.
- **VCA/Pan:** amp envelope; pan knob −100…+100% (C centre) in
  Amp/Pan/Sends section. Per-voice output (mono, post-pan as
  mono sum of the panned signal) + stereo mix contribution.
- **Modulation (Q3 full set):** amp envelope (A/D/S/R); Env 1 and
  Env 2 assignable (A/D/S/R, shape exponential segments, Destination
  selector + amount); LFO 1 and LFO 2 assignable (rate, waveform
  selector, Destination + amount); vibrato LFO (rate/depth +
  vibrato envelope attack/decay); autobend (depth + decay);
  LFO fade 1/2 times (fade source LFOs in); noise fade (attack/
  decay in Mixer section); PWM LFOs per oscillator. Destination
  list frozen in the Control Spec from the manual.
- **External CV (Q5–Q7):** per voice jacks Filter 1 CV, Drive CV,
  Waveshape CV (both oscillators' morph), Assign CV 1–3
  (destination-selectable modulation-section parameters), each with
  a stored attenuverter; effective values spoken under CV.

## Panel (Q2 frozen pattern)

- Wide panel, standard height (exact size frozen in Control Spec):
  master strip (Master Tune, Master Fine, Master Level), editor
  header (Voice selector incl. All, Section selector), editor band
  (shared control pool relabelled per section/voice — dynamic
  spoken names, Collider pattern), per-voice jack block (Pitch,
  Gate, F1 CV, Drive CV, Waveshape CV, Assign CV 1–3, Output),
  output strip (Main L/R, Chorus/Delay/Reverb send pairs).
- Creation order equals panel order; scripted audit gate
  (bounds/duplicates/overlaps/monotonic creation/label
  correspondence/dead-control scan) before packaging; SVG generated
  from final coordinates with a label above every widget.

## Context menu

Setup/housekeeping actions only (owner-approved 2026-12-14): Copy
whole voice / current section to another voice, Randomize current
section, Reset current section to defaults — all history-wrapped
single ModuleChange actions on this module. Every live sound
control stays on the panel per the Q2 pattern.

## Persistence and presets

- Per-voice settings for all four voices (including All-edited
  values copied to each voice's stored settings), master params,
  and editor selector positions persist in module JSON (plain
  numbers/indices only, cross-machine safe).
- Factory presets (Q9) after engine tuning.

## Out of scope

Sequencer and everything it drives (kits/sounds browser, p-locks,
performance macros, CV-track sequencing), arpeggiator, MIDI device
menu (Rack MIDI-Map targets knobs natively; playing interface is
CV/gate), external audio inputs (Q8), effects algorithms (separate
module, Q4), legato mode (Q11), waveform morphing beyond the PW
law, per-parameter CV beyond Q5–Q7.

## Acceptance (by ear, RackAccess)

In the Acceptance Checklist (voice independence, morph law,
sub-oscillator types, ladder/overdrive/multimode character, FDBK,
sync/AM, modulation destinations, CV assignability, allocation
rules, send pairs + left-mono, full tab walk with specific names).
