# AmazerQuad Acceptance Checklist (owner ear tests, VoiceOver + Rack)

Restart Rack after install. All tests with a fresh module unless noted.
Use the Voice selector (1–4, All) and Section selector to reach every
control; editor pool controls speak their section names.

## Voices and playing

- [ ] Poly Pitch/Gate: chords allocate lowest-free voices, fifth
      simultaneous note steals the earliest voice; per-voice outputs
      light up one voice per note.
- [ ] Mono pitch/gate patched into a voice removes it from the poly
      pool while the remaining voices keep playing polyphonically;
      unplug and it rejoins allocation.
- [ ] Voice selector + All: editing a section under All writes all
      four voices; switching back to a single voice shows its own
      stored values, which can then differ per voice.

## Oscillators

- [ ] Waveshape morph: sweeping PW/Waveshape moves smoothly through
      sine-like → triangle → saw → pulse characters on both
      oscillators; PWM LFO rate/depth animates it; Waveshape CV
      wiggles it from outside.
- [ ] Sub types sound as named (square −1 oct, square −2 oct,
      25% pulse −2 oct, 33% pulse a fifth below) and follow pitch
      without following the morph.
- [ ] Sync Amount hard-syncs Osc 2 to Osc 1; AM Depth ring-modulates;
      detune/fine/keytrack-off behave (keytrack off drones ignoring
      pitch CV).
- [ ] FDBK: selecting FDBK replaces the oscillator with a
      filter-fed tone that still tracks pitch and plays through
      Filter 2/VCA without blowing up at high resonance.

## Filters, drive, modulation

- [ ] Ladder Filter 1 + Drive: raising Drive saturates between the
      filters; Filter 2 modes (LP/BP/HP1/HP2/BS/PK) sound distinct;
      keytrack amounts track as labelled.
- [ ] Envelopes/LFOs: Env 1/2 and LFO 1/2 destinations move only
      their chosen parameter (try Filter 1 Frequency, then Pan);
      amounts invert at negative settings; effective values speak
      under modulation where applicable.
- [ ] Dedicated modulation audible: vibrato + its envelope fade,
      autobend pitch dip on notes, noise fade, LFO fades.

## CV, sends, outputs, tab order

- [ ] Filter 1 CV, Drive CV, Waveshape CV sweep their parameters
      per voice with attenuators scaling/inverting; Assign CV 1–3
      follow their chosen destinations (e.g. Env 1 Attack, LFO 2
      Rate) from external CV.
- [ ] Sends: left-only Chorus/Delay/Reverb send jacks carry mono
      sums; both sides patched give stereo; per-voice send knobs in
      Pan & Sends affect only their voice. Dry voice outputs stay
      dry regardless.
- [ ] Factory presets load and sound as named (Init, pad, bass,
      lead, pluck, drone, percussive, FDBK texture).
- [ ] Full tab walk in panel order, every name specific
      (“Voice 3 Filter 2 Frequency”, “Assign CV 2 Destination”…),
      unused editor slots clearly inert, panel audit clean.
