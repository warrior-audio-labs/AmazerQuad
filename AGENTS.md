# AmazerQuad — project notes

Accessible four-voice analog-style synthesizer modelling the
Elektron Analog Four MK1 voice architecture for sound generation
only (sequencer excluded), Warrior Audio Labs, slug `AmazerQuad`.
Design contract: `AmazerQuad_Design_Spec.md`; frozen controls:
`AmazerQuad_Control_Spec.md`; build phases:
`AmazerQuad_Implementation_Plan.md`; owner ear tests:
`AmazerQuad_Acceptance_Checklist.md`. Research:
`../VCV Rack accessible modules/Analog Four Research.md` (+ local
demo-audio measurements in `../VCV Rack accessible modules/Analog Four Research Assets/` — local analysis only, never redistribute).

Suite rules in the workspace root AGENTS.md apply in full
(RackAccess first, standard widgets only, creation order = panel
order, real-unit spoken values, append-only enums, manifest
ABI-major packaging gate, mandatory per-build completion cycle
including GitHub publish only on owner explicit go-ahead and
live-machine copy only on owner explicit request).

Key decisions (2026-12-14 design session Q1–Q13): whole 4-voice
module in one pass, no single-voice prototype; hybrid playing
(poly pitch/gate distribution + per-voice mono overrides);
focused editor (master strip + Voice selector incl. All + Section
selector, shared editor pool with dynamic names, per-voice stored
settings in JSON); full modulation set per voice (amp env, 2
assignable envs, 2 assignable LFOs with destination selectors,
vibrato/autobend/PWM-LFO/fade dedicated modulators); selected
performance CVs (Filter 1 Freq, Drive, Waveshape per voice) plus
3 assignable CV inputs per voice (destination-selectable envelope/
LFO parameters, attenuators in Modulation sections); no external
audio inputs and no effects algorithms in this module — per-voice
send levels + stereo send pairs with left-mono behaviour feed a
separate multi-effects module (designed afterwards, containing
copies of both filters + overdrive with envelopes/LFOs modulating
filters and other effects); FDBK filter-feedback oscillator source
included; starter factory presets (~8) after engine tuning;
provisional name AmazerQuad (owner choice, not the Analog Four
trademark). Clean-room original implementation from published
specs/measurements; no Elektron code/firmware/assets copied.

## Mandatory build completion cycle
After every build of this module, without exception: complete bug sweep of the whole build and fix every issue found; behaviour-preserving code cleanup (tidy code, re-verify by rebuilding so the build is not broken); complete accessibility/stability/reliability sweep; then safe refinements checked to introduce no new bugs. Only when all sweeps pass: confirm the `plugin.json` MAJOR version matches the Rack ABI major, publish to GitHub, clean-install hash-verified into `~/Library/Application Support/Rack2/plugins-mac-arm64/<Slug>/`, and copy the plain-named package to `/Users/studiomac/Desktop/test builds/mac/vcv rack plugins/<Project>/` and `/Users/studiomac/Desktop/vcv rack live machine/vcv plugins/warrior audio labs/<Plugin>/`. Full rule: suite AGENTS.md `## Mandatory per-build completion cycle`. Never mark the build complete or publish before the sweeps pass; if any step cannot be completed, say so plainly in the report.
