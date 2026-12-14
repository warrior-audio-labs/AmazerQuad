# AmazerQuad

This is the AmazerQuad, a plug-in module for VCV Rack. A four-voice virtual analog emulation synth, with a unique modulation section and an option to use the filter output as a feedback source in place of an oscillator. It has full four-stage envelopes, with individual sends per voice, so you can send the voices out to effects. It also supports full four-voice note polyphony. I hope you will enjoy it as much as I do. It is fully compatible with the Rack Access accessibility solution and should be 100% usable by blind users using screen readers. It was vibe coded with AI, OpenCode specifically. I am not a software developer and I do not claim to be one. If you are a user, feel free to enjoy this plugin and report any bugs or errors that you find. And if you are a developer and feel that you can make a meaningful contribution or improvement to this plugin, then please feel free to submit your contributions for review.

An accessible four-voice analog-style synthesizer for VCV Rack,
built RackAccess-first, modelling the Elektron Analog Four MK1
voice architecture (sound generation only; no sequencer). Four
independent voices, each with two waveshape-morphing oscillators
plus sub-oscillators and noise, a transistor-ladder lowpass filter,
analog-style overdrive, a multimode second filter, and a deep
per-voice modulation system with assignable envelopes, LFOs,
dedicated vibrato/autobend/PWM modulators, selected performance
CV inputs, and three assignable CV inputs per voice. Play it from
one polyphonic pitch/gate cable, four independent mono inputs, or
a mix of both. Per-voice chorus/delay/reverb send pairs (left
jack doubles as mono) feed the separate multi-effects module.

## Using AmazerQuad with VoiceOver and RackAccess

Tab order follows the panel: the always-live master strip first
(Master Tune, Master Fine, Master Level, Voice selector, Section
selector, Poly Pitch/Gate), then the focused editor band for the
selected voice and section, then the per-voice jack block (Pitch,
Gate, Filter 1 CV, Drive CV, Waveshape CV, Assign CV 1–3, Voice
Output for voices 1–4), then the Main and send outputs on the
right strip.

- **Voice selector** (1, 2, 3, 4, All) chooses which voice the
  editor controls; **Section selector** pages Osc 1, Osc 2, Mixer,
  Filters & Drive, Amp Envelope, Env 1, Env 2, LFO 1, LFO 2,
  Dedicated Mod, Assign CVs, and Pan & Sends. Each voice keeps its
  own stored settings; All applies the current section to every
  voice at once. Editor controls speak their section names, with
  real-unit values (semitones, cents, Hz, ms/s, percent) including
  effective values while modulation or CV is moving them.
- **Playing:** one Poly Pitch/Gate pair plays chords across the
  four voices; patch a voice’s mono Pitch/Gate and that voice
  leaves the poly pool and plays only its mono input.
- **Sends:** Chorus/Delay/Reverb send pairs (left jack doubles as
  mono) feed the separate AmazerQuad FX module; dry voice outputs
  and the Main stereo mix are unaffected by send levels.

Full control, destination, and coordinate lists:
AmazerQuad_Control_Spec.md.

## Building from source

Requirements: VCV Rack 2.x and the Rack SDK for your platform, plus
GNU Make and a C++11 compiler. This plugin has no extra dependencies.

```
export RACK_DIR=/path/to/Rack-SDK
make            # build plugin.dylib / plugin.dll / plugin.so
make dist       # create dist/AmazerQuad-<version>-<os>-<cpu>.vcvplugin
make install    # build and install into your Rack user plugins folder
```

On Windows, build inside MSYS2 (mingw64 shell) with the Windows Rack SDK.
GitHub Actions builds all four packages (macOS x64 and ARM64, Windows x64,
Linux x64) on every push; pushing a tag such as `v2.0.0` publishes them as a
GitHub Release (the tag must match the version in `plugin.json` — the MAJOR
version must match the Rack ABI major, currently 2).

## Installation

Manual install: unzip the `.vcvplugin` package into Rack's user plugins folder
(`Documents/Rack2/plugins-mac-arm64/` on macOS ARM64, `plugins-win-x64/` on
Windows, `plugins-lin-x64/` on Linux), then restart Rack. Or use `make install`
when building from source.

## Licence

AmazerQuad is free software under the **GNU General Public License v3.0 or
later** (see the `LICENSE` file). Original clean-room implementation from
published specifications and measurements; no Elektron code, firmware, or
assets are included, and it is not an Elektron product.
