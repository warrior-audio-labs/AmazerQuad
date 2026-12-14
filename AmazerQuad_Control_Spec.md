# AmazerQuad Control Spec (frozen build contract)

Frozen 2026-12-14 (design decisions Q1–Q13 in
`AmazerQuad_Design_Spec.md`; research in
`../VCV Rack accessible modules/Analog Four Research.md`). Manifest
version must meet the VCV Rack ABI major requirement (currently
major 2; use 2.0.0) — suite AGENTS.md packaging gate.

## Parameter IDs (creation order = panel order)

Master strip (always live):

| ID | Widget | Name | Range | Default |
|---|---|---|---|---|
| MASTER_TUNE_PARAM | RoundBlackKnob snap | "Master Tune" | −24…+24 st | 0 |
| MASTER_FINE_PARAM | RoundBlackKnob | "Master Fine" | −100…+100 cents | 0 |
| MASTER_LEVEL_PARAM | RoundBlackKnob | "Master Level" | 0–200% (param 0–2) | 100% |
| VOICE_SELECTOR_PARAM | RoundBlackSnapKnob | "Voice" (1,2,3,4,All) | 0–4 | 0 (Voice 1) |
| SECTION_SELECTOR_PARAM | RoundBlackSnapKnob | "Section" (12 names below) | 0–11 | 0 (Osc 1) |

Focused editor pool (relabeled per Voice × Section; unused pool
controls in a section speak "Not applicable" and are inert — write
back only used controls):

| ID | Widget | Spoken name (dynamic per section) |
|---|---|---|
| EDITOR_KNOB_1…7_PARAM | RoundBlackKnob ×7 | section control name (table below) |
| EDITOR_SELECT_1…3_PARAM | RoundBlackSnapKnob ×3 | section selector name |
| EDITOR_SWITCH_1_PARAM | CKSS | section switch name |

PARAMS_LEN = 16.

### Editor sections (Section selector positions 0–11) and pool mapping

| # | Section (spoken) | Controls (pool slot: name, range, default) |
|---|---|---|
| 0 | Osc 1 | SEL1 Waveform {Saw, Transistor Pulse, Pulse, Triangle, FDBK} def Saw; SEL2 Sub {Off, 1OCT, 2OCT, 2PUL, 5TH} def Off; K1 Waveshape/PW 0–100% def 50%; K2 Tune −24…+24 st snap def 0; K3 Fine −100…+100c def 0; K4 Detune −100…+100 Hz def 0; K5 Level 0–100% def 100%; K6 PWM LFO Rate log 0.01–20 Hz def 0.5 Hz; K7 PWM LFO Depth 0–100% def 0%; SW1 Keytrack {Off, On} def On |
| 1 | Osc 2 | as Osc 1 (Osc 2 names) |
| 2 | Mixer | K1 Noise Level 0–100% def 0%; K2 Noise Fade Attack log 1ms–10s def 10ms; K3 Noise Fade Decay log def 200ms; K4 Osc 2 Sync Amount 0–100% def 0%; K5 Osc 2 AM Depth 0–100% def 0% |
| 3 | Filters & Drive | K1 Filter 1 Frequency log 20Hz–12kHz def 800Hz; K2 Filter 1 Resonance 0–100% def 10%; K3 Filter 1 Keytrack 0/50/100% selector-as-knob snap def 100%; K4 Drive 0–100% def 0%; K5 Filter 2 Frequency log def 8kHz; K6 Filter 2 Resonance def 10%; K7 Filter 2 Keytrack snap def 0%; SEL1 Filter 2 Mode {LP, BP, HP1, HP2, BS, PK} def LP |
| 4 | Amp Envelope | K1 Attack, K2 Decay, K4 Release log 1ms–10s defs 5ms/100ms/300ms; K3 Sustain 0–100% def 70% |
| 5 | Env 1 | K1 Attack, K2 Decay, K4 Release log defs 10ms/200ms/300ms; K3 Sustain def 50%; SEL1 Destination (list below) def Filter 1 Frequency; K5 Amount −100…+100% def 100% |
| 6 | Env 2 | as Env 1 |
| 7 | LFO 1 | K1 Rate log 0.01–100Hz def 1Hz; SEL1 Waveform {Sine, Triangle, Saw, Square, Pulse, Ramp, Random Stepped, Random Smooth} def Sine; SEL2 Destination (list below) def Filter 1 Frequency; K3 Amount −100…+100% def 50%; K4 Fade log 1ms–30s def 1ms (fade-in time; 1ms ≈ immediate) |
| 8 | LFO 2 | as LFO 1 |
| 9 | Dedicated Mod | K1 Vibrato Rate log 0.1–20Hz def 5Hz; K2 Vibrato Depth 0–100% def 0%; K3 Vibrato Env Attack log def 100ms; K4 Vibrato Env Decay log def 500ms; K5 Autobend Depth −100…+100% def 0%; K6 Autobend Decay log def 100ms |
| 10 | Assign CVs | SEL1 CV1 Destination (CV list below) def Env 1 Attack; K1 CV1 Amount (attenuverter) −100…+100% def 100%; SEL2 CV2 Destination def LFO 1 Rate; K2 CV2 Amount def 100%; SEL3 CV3 Destination def Amp Release; K3 CV3 Amount def 100%; K4 Filter 1 CV Amount def 100%; K5 Drive CV Amount def 100%; K6 Waveshape CV Amount def 100% |
| 11 | Pan & Sends | K1 Pan −100…+100% def 0%; K2 Chorus Send 0–100% def 0%; K3 Delay Send def 0%; K4 Reverb Send def 0% |

All-voices edit (Q13): Voice selector position 4 (All) writes the
current section's fields to all four voices' stored settings on
editor write-back; individual voices keep their own copies after.

### Modulation destination list (Env 1/2, LFO 1/2 Destination selectors)

0 Osc 1 Pitch, 1 Osc 1 Waveshape, 2 Osc 2 Pitch, 3 Osc 2 Waveshape,
4 Filter 1 Frequency, 5 Filter 1 Resonance, 6 Filter 2 Frequency,
7 Filter 2 Resonance, 8 Drive, 9 Noise Level, 10 Sub Level,
11 Amp (post-envelope VCA multiplier), 12 Pan, 13 Chorus Send,
14 Delay Send, 15 Reverb Send. Amounts bipolar ±100% (env/LFO
output −1…+1 × amount added in the destination's normalised
domain: log-fraction for frequencies/times, linear fraction
elsewhere, clamped).

### Assignable CV destination list (CV 1–3 selectors)

0 Env 1 Attack, 1 Env 1 Decay, 2 Env 1 Sustain, 3 Env 1 Release,
4 Env 2 Attack, 5 Env 2 Decay, 6 Env 2 Sustain, 7 Env 2 Release,
8 Amp Attack, 9 Amp Decay, 10 Amp Sustain, 11 Amp Release,
12 LFO 1 Rate, 13 LFO 1 Fade, 14 LFO 2 Rate, 15 LFO 2 Fade,
16 Vibrato Rate, 17 PWM LFO 1 Rate, 18 PWM LFO 2 Rate,
19 Noise Fade Attack, 20 Noise Fade Decay, 21 Autobend Depth,
22 Vibrato Depth, 23 Vibrato Env Decay. CV contribution =
amount × clamp(cv, −10, 10)/10 added in the destination's
normalised domain (log-fraction for times/rates/frequencies —
rates exponential 2^(cv·amount); fraction for levels), clamped.

## Input/output IDs (creation order = panel order)

Inputs (34): POLY_PITCH_INPUT "Poly Pitch Input", POLY_GATE_INPUT
"Poly Gate Input"; per voice v ∈ 1..4: OSC{v}_PITCH_INPUT,
OSC{v}_GATE_INPUT, OSC{v}_F1_CV_INPUT "Oscillator {v} Filter 1 CV
Input", OSC{v}_DRIVE_CV_INPUT, OSC{v}_WAVE_CV_INPUT,
OSC{v}_ASSIGN1_CV_INPUT, OSC{v}_ASSIGN2_CV_INPUT,
OSC{v}_ASSIGN3_CV_INPUT.
Outputs (12): OSC1_OUTPUT…OSC4_OUTPUT (mono per voice),
MAIN_LEFT_OUTPUT, MAIN_RIGHT_OUTPUT, CHORUS_SEND_LEFT_OUTPUT,
CHORUS_SEND_RIGHT_OUTPUT, DELAY_SEND_LEFT_OUTPUT,
DELAY_SEND_RIGHT_OUTPUT, REVERB_SEND_LEFT_OUTPUT,
REVERB_SEND_RIGHT_OUTPUT. LIGHTS_LEN = 0.

Send-pair mono rule (Q4): if only the left send jack of a pair is
connected, it carries the mono sum (L+R) of that send; if both are
connected, true stereo; right-only carries the right channel.

## Panel coordinates (px, panel 660 × 380; SVG 223.5 mm × 128.5 mm)

Master strip y=40: Master Tune x60, Master Fine x130, Master Level
x200, Voice selector x320, Section selector x450.
Editor band y=105: pool slots x = 55 + i×53 (i=0..10): SEL1, SEL2,
SEL3, SW1, K1…K7 in that order.
Jack block rows (voices 1–4) y = 165, 220, 275, 330: Pitch x70,
Gate x130, F1 CV x190, Drive CV x250, Wave CV x310, Assign CV1
x370, Assign CV2 x430, Assign CV3 x490, Voice Out x550.
Right output strip x=615: Main L y=70, Main R y=108, Chorus Send L
y=146, Chorus Send R y=184, Delay Send L y=222, Delay Send R y=260,
Reverb Send L y=298, Reverb Send R y=336.
Poly Pitch/Gate inputs in the master strip: POLY_PITCH_INPUT at
(530, 40) and POLY_GATE_INPUT at (590, 40) (labels "Poly Pitch" /
"Poly Gate" above).
Creation order: widgets created in strict (y, x) reading order
across the whole panel. Screws at box corners.

## Engine rules (summary; builder detail in Implementation Plan)

- Morphing oscillators: polyBLEP saw/square family; PW control
  morphs waveshape blend (law frozen in Implementation Plan from
  manual + demo measurements; builder approximation documented).
  FDBK: source = previous-sample Filter 1 output.
  Sync: Osc 2 phase reset blended by Sync Amount; AM: Osc 2
  ring-modulates Osc 1 pre-mixer by AM Depth.
- Filters: Filter 1 = 4-pole transistor-ladder model (ZDF ladder,
  saturation from mixer drive); Drive = level-compensated
  waveshaper between filters; Filter 2 = 2-pole state-variable
  multimode (LP/BP/HP1/HP2/BS/PK taps).
- Envelopes: exponential segments `1−exp(−4/(T·sr))`, retrigger
  from current level; LFOs: shaped waveforms free-running per
  voice (no tempo sync in v1 — sequencer excluded).
- Allocation Q11 exactly as Design Spec. Disabled/never-assigned
  voices silent; phases advance only while a voice is active.
- All inputs sanitised; all outputs clamped ±10 V (sends ±10 V).
- Editor sync: selector/section changes load stored settings into
  the pool; pool writes store back immediately (process-thread
  sync in widget step or process, builder detail documented);
  quantities speak effective values (incl. CV/envelope/LFO
  contributions at the destination) where the Control Spec's
  destination maths requires it — builder-freeze per control.

## Builder freezes (review additions, 2026-12-14)

These freeze the builder-detail items left open in the Engine rules
summary. All are documented approximations, tunable by ear against
the downloaded Mk1 demos at build/acceptance time.

- **Waveshape morph law:** the Waveshape/PW control `m` (0–1, plus
  PWM LFO and Waveshape CV contributions, clamped) morphs the
  selected waveform family: Saw: `m<0.5` blend saw→triangle,
  `m>=0.5` blend triangle→sine (polyBLEP saw, analytic triangle/
  sine); Triangle: triangle→sine blend over the full range; Pulse:
  duty = 0.05…0.95 from `m` (polyBLEP edges); Transistor Pulse:
  pulse with softened edges (raised-cosine edge ramp over
  0.08 cycles) with duty from `m`; Sine: sine regardless of `m`
  (PWM LFO/CV then have no effect on a sine oscillator, as on the
  hardware family). FDBK ignores `m`.
- **Sync/AM laws:** Sync Amount pulls Osc 2 phase toward Osc 1
  phase each sample: `phase2 += (phase1 − phase2) × syncAmt` (wrap
  -aware shortest path), 0 = free, 1 = locked. AM Depth ring-
  modulates: Osc 1 signal × (1 − depth + depth × Osc2 bipolar
  waveform) pre-mixer.
- **Filter/drive curves:** Filter 1 ZDF ladder with tanh saturation
  driven by mixer level; Drive = level-compensated soft clip
  `tanh(k·x)/tanh(k)`-style curve scaled by amount (builder gain
  frozen at build, documented in code); Filter 2 = ZDF SVF with
  LP/BP/HP1/HP2/BS/PK taps from one core state.
- **Keytrack:** oscillator keytrack Off → that oscillator ignores
  pitch CV (tune + detune + pitch destinations only). Filter
  keytrack amount `k` ∈ {0, 0.5, 1}: cutoff multiplier
  `2^(k × (noteMidi − 60)/12)` from the voice's current pitch CV.
- **Detune:** linear Hz added after the semitone law, frequency
  clamped ≥ 0.01 Hz before the 0.45·sr clamp.
- **Vibrato/autobend:** vibrato = sine LFO (rate, depth in cents
  ±100 × depth) scaled by its envelope (attack to 1, decay after
  gate fall); autobend = pitch transient at note-on: offset cents
  = depth × ±1200 decaying exponentially with Autobend Decay.
- **Noise:** white noise through a fixed one-pole lowpass tilt
  (builder coefficient), gated by noise fade envelope
  (attack→1 while gate held, decay to 0 after gate fall — builder:
  fade env follows gate like a 2-stage envelope).
- **LFO Random Smooth:** stepped random held value slewed by a
  one-pole with time constant = 1/rate.
- **Pan law:** constant-power (cos/sin); per-voice mono Output =
  pre-pan VCA signal; Main L/R and send taps are post-pan.
  Master Level scales the stereo mix only (not voice outputs or
  sends).
- **Allocation timing:** a voice leaves the poly pool only when
  its mono pitch OR gate input is connected; pitch is tracked live
  while its gate is high; a voice returns to the pool when its amp
  release completes (level < 0.001), so stealing a releasing voice
  is legal and click-free (retrigger from current level).
- **Editor sync thread rule:** pool load/store runs in the widget
  `step()` (UI thread); the engine reads stored voice settings
  each sample. Stored-settings writes are plain values; no locks.
- **Spoken values (effective-value rule):** the engine stores the
  last effective value of every modulatable parameter per voice
  (after envelope/LFO/CV/destination contributions). Pool and
  master quantities speak effective values in real units where a
  modulation/CV contribution applies (times ms/s, frequencies
  Hz/kHz, pitches semitones/cents, levels %), and knob values
  otherwise. Destination domains: Osc Pitch = semitones
  (amount × mod × 12, clamp ±24 st added), Waveshape = PW fraction,
  frequencies = log-fraction, resonances/drive/noise/sub/amp/
  pan/sends = linear fraction, all clamped to range.

## Context menu (owner-approved additions, 2026-12-14 review)

All actions are history-wrapped single `history::ModuleChange`
actions on this module (whole-module JSON old/new, one Ctrl+Z) and
refresh the editor pool after applying. No performance or
sound-shaping controls move to menus; the panel keeps every live
control as frozen above.

- **Copy whole voice to…** (submenu: Voice 1–4): copies the
  currently selected single voice's stored settings to the chosen
  destination voice. Only shown when Voice selector is 1–4 (not
  All); destination excludes the source voice.
- **Copy current section to…** (submenu: Voice 1–4): copies only
  the current Section's fields from the selected voice to the
  chosen destination voice. Same source/destination rules.
- **Randomize current section**: randomizes the current section's
  value controls within their ranges (destination/sub/waveform
  selectors unchanged except where listed as values in the section
  table); with Voice = All, each voice is randomized independently
  (fresh values per voice); with a single voice selected, only
  that voice. Seeded builder RNG, documented ranges in code.
- **Reset current section to defaults**: restores the current
  section's fields to the Control Spec defaults (selected voice,
  or all voices under All).

## Persistence (module JSON)

`{ "voices": [ { osc1:{...}, osc2:{...}, noise:{level,fadeA,fadeD},
syncAmt, amDepth, f1:{freq,res,keytrack}, drive,
f2:{freq,res,keytrack,mode}, ampEnv:{a,d,s,r},
env1:{a,d,s,r,dest,amount}, env2:{...},
lfo1:{rate,wave,dest,amount,fade}, lfo2:{...},
vib:{rate,depth,envA,envD}, autobend:{depth,decay},
pan, sends:[chorus,delay,reverb],
assignCv:[{dest,amount}x3], extCvAmt:{f1,drive,wave} } ×4 ] }`
Plain numbers/indices only. Master/selector/section params persist
as Rack params. No paths or device state.

## Manifest

slug `AmazerQuad`, name `AmazerQuad`, version `2.0.0`, brand/author
Warrior Audio Labs, licence GPL-3.0-or-later, one module slug
`AmazerQuad`, tags ["Oscillator", "Filter", "Utility"].
