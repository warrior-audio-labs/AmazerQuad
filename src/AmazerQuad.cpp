#include "plugin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <random>
#include <string>
#include <vector>

// Standard module-menu shortcut fallback for keyboard/RackAccess users.
// RackAccess normally handles Command+Enter (Control+Enter on macOS); if its
// key hook is inactive or throws while building a menu, Rack's own key
// dispatch reaches the module widget and opens the same context menu.
static bool warriorIsModuleMenuKey(int key, int mods, int action) {
	if (action != GLFW_PRESS || (key != GLFW_KEY_ENTER && key != GLFW_KEY_KP_ENTER))
		return false;
	int m = mods & RACK_MOD_MASK;
	if (m == RACK_MOD_CTRL)
		return true;
#if defined ARCH_MAC
	if (m == GLFW_MOD_CONTROL)
		return true;
#endif
	return false;
}


// AmazerQuad (Warrior Audio Labs): four-voice analog-style synthesizer
// modelling the Analog Four MK1 voice architecture (sound generation
// only). Focused editor: master strip + Voice/Section selectors drive a
// shared 11-control pool relabeled per section; per-voice settings are
// stored in module JSON. Engine follows the frozen Control Spec.

static float aqSan(float v) { return std::isfinite(v) ? v : 0.f; }
static float aqClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
static int aqClampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float aqClampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static bool aqParseFloat(const std::string& s, float* out) {
	const char* c = s.c_str();
	while (*c && !((*c >= '0' && *c <= '9') || *c == '-' || *c == '+')) c++;
	if (!*c) return false;
	char* end = nullptr;
	float v = std::strtof(c, &end);
	if (end == c || !std::isfinite(v)) return false;
	*out = v;
	return true;
}
static float aqLogFrac(float v, float mn, float mx) {
	v = aqClampf(v, mn, mx);
	return aqClamp01(std::log(v / mn) / std::log(mx / mn));
}
static float aqFromLogFrac(float f, float mn, float mx) { return mn * std::pow(mx / mn, aqClamp01(f)); }
static float aqTimeSec(float frac) { return aqFromLogFrac(frac, 0.001f, 10.f); }
static float aqTimeFrac(float sec) { return aqLogFrac(sec, 0.001f, 10.f); }

// Bandlimited helpers (suite polyBLEP formulation).
static float aqPolyBlep(float t, float dt) {
	if (dt <= 0.f) return 0.f;
	if (t < dt) {
		float x = t / dt;
		return x + x - x * x - 1.f;
	}
	if (t > 1.f - dt) {
		float x = (t - 1.f) / dt;
		return x * x + x + x + 1.f;
	}
	return 0.f;
}
static float aqSawBlepped(float p, float dt) {
	float d = aqClampf(dt, 0.f, 0.49f);
	return aqSan(2.f * p - 1.f - aqPolyBlep(p, d));
}
static float aqSquareBlepped(float p, float dt, float pw) {
	float d = aqClampf(dt, 0.f, 0.49f);
	float duty = aqClampf(pw, 0.05f, 0.95f);
	float x = p < duty ? 1.f : -1.f;
	x += aqPolyBlep(p, d);
	float t2 = std::fmod(p + 1.f - duty, 1.f);
	x -= aqPolyBlep(t2, d);
	return aqSan(x);
}
static float aqTri(float p) { return p < 0.5f ? 4.f * p - 1.f : 3.f - 4.f * p; }
static float aqSineStart(float p) { return -std::cos(6.28318530718f * p); }

static const char* const AQ_WAVE_LABELS[5] = {"Saw", "Transistor Pulse", "Pulse", "Triangle", "FDBK"};
static const char* const AQ_SUB_LABELS[5] = {"Off", "1OCT", "2OCT", "2PUL", "5TH"};
static const char* const AQ_F2MODE_LABELS[6] = {"LP", "BP", "HP1", "HP2", "BS", "PK"};
static const char* const AQ_LFO_WAVE_LABELS[8] = {"Sine", "Triangle", "Saw", "Square", "Pulse", "Ramp", "Random Stepped", "Random Smooth"};
static const char* const AQ_DEST_LABELS[16] = {"Osc 1 Pitch", "Osc 1 Waveshape", "Osc 2 Pitch", "Osc 2 Waveshape",
	"Filter 1 Frequency", "Filter 1 Resonance", "Filter 2 Frequency", "Filter 2 Resonance", "Drive",
	"Noise Level", "Sub Level", "Amp", "Pan", "Chorus Send", "Delay Send", "Reverb Send"};
static const char* const AQ_CVDEST_LABELS[24] = {"Env 1 Attack", "Env 1 Decay", "Env 1 Sustain", "Env 1 Release",
	"Env 2 Attack", "Env 2 Decay", "Env 2 Sustain", "Env 2 Release", "Amp Attack", "Amp Decay", "Amp Sustain",
	"Amp Release", "LFO 1 Rate", "LFO 1 Fade", "LFO 2 Rate", "LFO 2 Fade", "Vibrato Rate", "PWM LFO 1 Rate",
	"PWM LFO 2 Rate", "Noise Fade Attack", "Noise Fade Decay", "Autobend Depth", "Vibrato Depth", "Vibrato Env Decay"};
static const char* const AQ_SECTION_LABELS[12] = {"Osc 1", "Osc 2", "Mixer", "Filters & Drive", "Amp Envelope",
	"Env 1", "Env 2", "LFO 1", "LFO 2", "Dedicated Mod", "Assign CVs", "Pan & Sends"};

struct SemisQuantity : ParamQuantity {
	std::string getDisplayValueString() override { return string::f("%.0f semitones", (double) std::round(aqSan(getValue()))); }
	float getDisplayValue() override { return std::round(aqSan(getValue())); }
	void setDisplayValue(float v) override { setValue(v); }
	void setDisplayValueString(std::string s) override {
		float v = 0.f;
		if (aqParseFloat(s, &v)) setValue(v);
	}
};
struct CentsQuantity : ParamQuantity {
	std::string getDisplayValueString() override { return string::f("%.0f cents", (double) std::round(aqSan(getValue()))); }
	float getDisplayValue() override { return std::round(aqSan(getValue())); }
	void setDisplayValue(float v) override { setValue(v); }
	void setDisplayValueString(std::string s) override {
		float v = 0.f;
		if (aqParseFloat(s, &v)) setValue(v);
	}
};
struct MasterLevelQuantity : ParamQuantity {
	std::string getDisplayValueString() override { return string::f("%.0f%%", (double) std::round(aqSan(getValue()) * 100.f)); }
	float getDisplayValue() override { return aqSan(getValue()) * 100.f; }
	void setDisplayValue(float v) override { setValue(v / 100.f); }
	void setDisplayValueString(std::string s) override {
		float v = 0.f;
		if (aqParseFloat(s, &v)) setDisplayValue(v);
	}
};
struct VoiceSelectorQuantity : ParamQuantity {
	std::string getDisplayValueString() override {
		int v = aqClampi((int) std::round(aqSan(getValue())), 0, 4);
		return v >= 4 ? "All voices" : string::f("Voice %d", v + 1);
	}
	void setDisplayValueString(std::string s) override {
		if (s == "All voices" || s == "All") { setValue(4.f); return; }
		float v = 0.f;
		if (aqParseFloat(s, &v)) setValue((float) aqClampi((int) std::round(v) - 1, 0, 4));
	}
};
struct SectionSelectorQuantity : ParamQuantity {
	std::string getDisplayValueString() override {
		return AQ_SECTION_LABELS[aqClampi((int) std::round(aqSan(getValue())), 0, 11)];
	}
	void setDisplayValueString(std::string s) override {
		for (int i = 0; i < 12; i++) {
			if (s == AQ_SECTION_LABELS[i]) { setValue((float) i); return; }
		}
		float v = 0.f;
		if (aqParseFloat(s, &v)) setValue((float) aqClampi((int) std::round(v) - 1, 0, 11));
	}
};

struct AmazerQuad : Module {
	enum ParamId {
		MASTER_TUNE_PARAM, MASTER_FINE_PARAM, MASTER_LEVEL_PARAM, VOICE_SELECTOR_PARAM, SECTION_SELECTOR_PARAM,
		EDITOR_KNOB_1_PARAM, EDITOR_KNOB_2_PARAM, EDITOR_KNOB_3_PARAM, EDITOR_KNOB_4_PARAM,
		EDITOR_KNOB_5_PARAM, EDITOR_KNOB_6_PARAM, EDITOR_KNOB_7_PARAM,
		EDITOR_SELECT_1_PARAM, EDITOR_SELECT_2_PARAM, EDITOR_SELECT_3_PARAM,
		EDITOR_SWITCH_1_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		POLY_PITCH_INPUT, POLY_GATE_INPUT,
		OSC1_PITCH_INPUT, OSC1_GATE_INPUT, OSC1_F1_CV_INPUT, OSC1_DRIVE_CV_INPUT, OSC1_WAVE_CV_INPUT, OSC1_ASSIGN1_CV_INPUT, OSC1_ASSIGN2_CV_INPUT, OSC1_ASSIGN3_CV_INPUT,
		OSC2_PITCH_INPUT, OSC2_GATE_INPUT, OSC2_F1_CV_INPUT, OSC2_DRIVE_CV_INPUT, OSC2_WAVE_CV_INPUT, OSC2_ASSIGN1_CV_INPUT, OSC2_ASSIGN2_CV_INPUT, OSC2_ASSIGN3_CV_INPUT,
		OSC3_PITCH_INPUT, OSC3_GATE_INPUT, OSC3_F1_CV_INPUT, OSC3_DRIVE_CV_INPUT, OSC3_WAVE_CV_INPUT, OSC3_ASSIGN1_CV_INPUT, OSC3_ASSIGN2_CV_INPUT, OSC3_ASSIGN3_CV_INPUT,
		OSC4_PITCH_INPUT, OSC4_GATE_INPUT, OSC4_F1_CV_INPUT, OSC4_DRIVE_CV_INPUT, OSC4_WAVE_CV_INPUT, OSC4_ASSIGN1_CV_INPUT, OSC4_ASSIGN2_CV_INPUT, OSC4_ASSIGN3_CV_INPUT,
		INPUTS_LEN
	};
	enum OutputId { OSC1_OUTPUT, OSC2_OUTPUT, OSC3_OUTPUT, OSC4_OUTPUT, MAIN_LEFT_OUTPUT, MAIN_RIGHT_OUTPUT,
		CHORUS_SEND_LEFT_OUTPUT, CHORUS_SEND_RIGHT_OUTPUT, DELAY_SEND_LEFT_OUTPUT, DELAY_SEND_RIGHT_OUTPUT,
		REVERB_SEND_LEFT_OUTPUT, REVERB_SEND_RIGHT_OUTPUT, OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	// Stored field ids (normalized knob domain 0..1 unless selector/switch).
	enum FieldId {
		F_NONE = -1,
		F_WAVE, F_SUB, F_PW, F_TUNE, F_FINE, F_DETUNE, F_LEVEL, F_PWM_RATE, F_PWM_DEPTH, F_KEYTRACK,
		F_NOISE_LEVEL, F_NOISE_FADE_A, F_NOISE_FADE_D, F_SYNC, F_AM,
		F_F1_FREQ, F_F1_RES, F_F1_KEYTRACK, F_DRIVE, F_F2_FREQ, F_F2_RES, F_F2_KEYTRACK, F_F2_MODE,
		F_AMP_A, F_AMP_D, F_AMP_S, F_AMP_R,
		F_ENV1_A, F_ENV1_D, F_ENV1_S, F_ENV1_R, F_ENV1_DEST, F_ENV1_AMOUNT,
		F_ENV2_A, F_ENV2_D, F_ENV2_S, F_ENV2_R, F_ENV2_DEST, F_ENV2_AMOUNT,
		F_LFO1_RATE, F_LFO1_WAVE, F_LFO1_DEST, F_LFO1_AMOUNT, F_LFO1_FADE,
		F_LFO2_RATE, F_LFO2_WAVE, F_LFO2_DEST, F_LFO2_AMOUNT, F_LFO2_FADE,
		F_VIB_RATE, F_VIB_DEPTH, F_VIB_ENVA, F_VIB_ENVD, F_AUTOBEND_DEPTH, F_AUTOBEND_DECAY,
		F_ACV1_DEST, F_ACV1_AMOUNT, F_ACV2_DEST, F_ACV2_AMOUNT, F_ACV3_DEST, F_ACV3_AMOUNT,
		F_F1CV_AMT, F_DRIVECV_AMT, F_WAVECV_AMT,
		F_PAN, F_CHORUS_SEND, F_DELAY_SEND, F_REVERB_SEND,
		FIELD_COUNT
	};

	struct EnvSettings {
		float a = 0.f, d = 0.f, s = 0.f, r = 0.f;
		int dest = 0;
		float amount = 1.f; // stored normalized 0..1 maps -1..+1
	};
	struct LfoSettings {
		float rate = 0.5f; // log frac 0.01..100 Hz
		int wave = 0;
		int dest = 0;
		float amount = 0.75f; // normalized -> -1..+1 amount = frac*2-1? stored direct amount -1..1 below
		float fade = 0.f; // log frac 1ms..30s
	};
	struct OscSettings {
		int wave = 0; // Saw default (AQ_WAVE_LABELS[0])
		int sub = 0;
		float pw = 0.5f;
		float tune = 0.5f;   // normalized -24..+24 st
		float fine = 0.5f;   // normalized -100..+100 c
		float detune = 0.5f; // normalized -100..+100 Hz
		float level = 1.f;
		float pwmRate = 0.5f; // log frac 0.01..20 Hz (approx via generic log below)
		float pwmDepth = 0.f;
		bool keytrack = true;
	};
	struct VoiceSettings {
		OscSettings osc[2];
		float noiseLevel = 0.f;
		float noiseFadeA = 0.25f; // log frac 1ms..10s (10ms)
		float noiseFadeD = 0.575257f; // 200ms
		float syncAmt = 0.f;
		float amDepth = 0.f;
		float f1Freq = 0.5f; // log frac 20..12000 (~800Hz at .5? see defaults init)
		float f1Res = 0.1f;
		float f1Keytrack = 1.f;
		float drive = 0.f;
		float f2Freq = 0.8f;
		float f2Res = 0.1f;
		float f2Keytrack = 0.f;
		int f2Mode = 0;
		float ampA = 0.3f, ampD = 0.46f, ampS = 0.7f, ampR = 0.57f;
		EnvSettings env[2];
		LfoSettings lfo[2];
		float vibRate = 0.5f; // log frac 0.1..20 Hz
		float vibDepth = 0.f;
		float vibEnvA = 0.46f, vibEnvD = 0.575257f;
		float autobendDepth = 0.5f; // normalized -1..+1 amount storage (0.5 = 0)
		float autobendDecay = 0.46f;
		float pan = 0.5f; // normalized -1..+1
		float sends[3] = {0.f, 0.f, 0.f};
		int assignDest[3] = {0, 12, 11};
		float assignAmt[3] = {1.f, 1.f, 1.f}; // stored normalized 0..1 -> amount -1..+1
		float extAmt[3] = {1.f, 1.f, 1.f};    // F1, Drive, Wave amounts -1..+1 stored direct
	};
	VoiceSettings voice[4];
	int curVoice = 0;
	int curSection = 0;
	int lastVoice = -1;
	int lastSection = -1;
	std::recursive_mutex dataMutex;

	// Effective normalized values per voice/field (motion under env/LFO/CV).
	float effField[4][FIELD_COUNT] = {};

	// Section -> field mapping. kind: 0 knob(1..7), 1 selector(1..3), 2 switch(1).
	int poolField(int section, int kind, int slot) {
		switch (section) {
			case 0: case 1: { // Osc 1 / Osc 2 (osc-relative fields)
				if (kind == 1 && slot == 1) return F_WAVE;
				if (kind == 1 && slot == 2) return F_SUB;
				if (kind == 2) return F_KEYTRACK;
				const int kmap[7] = {F_PW, F_TUNE, F_FINE, F_DETUNE, F_LEVEL, F_PWM_RATE, F_PWM_DEPTH};
				return (kind == 0 && slot >= 1 && slot <= 7) ? kmap[slot - 1] : F_NONE;
			}
			case 2: { // Mixer
				const int kmap[5] = {F_NOISE_LEVEL, F_NOISE_FADE_A, F_NOISE_FADE_D, F_SYNC, F_AM};
				return (kind == 0 && slot >= 1 && slot <= 5) ? kmap[slot - 1] : F_NONE;
			}
			case 3: { // Filters & Drive
				if (kind == 1 && slot == 1) return F_F2_MODE;
				const int kmap[7] = {F_F1_FREQ, F_F1_RES, F_F1_KEYTRACK, F_DRIVE, F_F2_FREQ, F_F2_RES, F_F2_KEYTRACK};
				return (kind == 0 && slot >= 1 && slot <= 7) ? kmap[slot - 1] : F_NONE;
			}
			case 4: { // Amp Envelope
				const int kmap[4] = {F_AMP_A, F_AMP_D, F_AMP_S, F_AMP_R};
				return (kind == 0 && slot >= 1 && slot <= 4) ? kmap[slot - 1] : F_NONE;
			}
			case 5: case 6: { // Env 1 / Env 2
				int base = section == 5 ? F_ENV1_A : F_ENV2_A;
				if (kind == 1 && slot == 1) return section == 5 ? F_ENV1_DEST : F_ENV2_DEST;
				if (kind == 0 && slot >= 1 && slot <= 4) return base + slot - 1;
				if (kind == 0 && slot == 5) return section == 5 ? F_ENV1_AMOUNT : F_ENV2_AMOUNT;
				return F_NONE;
			}
			case 7: case 8: { // LFO 1 / LFO 2
				if (kind == 1 && slot == 1) return section == 7 ? F_LFO1_WAVE : F_LFO2_WAVE;
				if (kind == 1 && slot == 2) return section == 7 ? F_LFO1_DEST : F_LFO2_DEST;
				if (kind == 0 && slot == 1) return section == 7 ? F_LFO1_RATE : F_LFO2_RATE;
				if (kind == 0 && slot == 3) return section == 7 ? F_LFO1_AMOUNT : F_LFO2_AMOUNT;
				if (kind == 0 && slot == 4) return section == 7 ? F_LFO1_FADE : F_LFO2_FADE;
				return F_NONE;
			}
			case 9: { // Dedicated Mod
				const int kmap[6] = {F_VIB_RATE, F_VIB_DEPTH, F_VIB_ENVA, F_VIB_ENVD, F_AUTOBEND_DEPTH, F_AUTOBEND_DECAY};
				return (kind == 0 && slot >= 1 && slot <= 6) ? kmap[slot - 1] : F_NONE;
			}
			case 10: { // Assign CVs
				if (kind == 1 && slot >= 1 && slot <= 3) return slot == 1 ? F_ACV1_DEST : (slot == 2 ? F_ACV2_DEST : F_ACV3_DEST);
				const int kmap[6] = {F_ACV1_AMOUNT, F_ACV2_AMOUNT, F_ACV3_AMOUNT, F_F1CV_AMT, F_DRIVECV_AMT, F_WAVECV_AMT};
				return (kind == 0 && slot >= 1 && slot <= 6) ? kmap[slot - 1] : F_NONE;
			}
			case 11: { // Pan & Sends
				const int kmap[4] = {F_PAN, F_CHORUS_SEND, F_DELAY_SEND, F_REVERB_SEND};
				return (kind == 0 && slot >= 1 && slot <= 4) ? kmap[slot - 1] : F_NONE;
			}
			default: return F_NONE;
		}
	}

	float getField(int v, int field, int oscIdx = 0) { return getFieldS(voice[v], field, oscIdx); }

	static float getFieldS(const VoiceSettings& s, int field, int oscIdx = 0) {
		switch (field) {
			case F_WAVE: return (float) s.osc[oscIdx].wave;
			case F_SUB: return (float) s.osc[oscIdx].sub;
			case F_PW: return s.osc[oscIdx].pw;
			case F_TUNE: return s.osc[oscIdx].tune;
			case F_FINE: return s.osc[oscIdx].fine;
			case F_DETUNE: return s.osc[oscIdx].detune;
			case F_LEVEL: return s.osc[oscIdx].level;
			case F_PWM_RATE: return s.osc[oscIdx].pwmRate;
			case F_PWM_DEPTH: return s.osc[oscIdx].pwmDepth;
			case F_KEYTRACK: return s.osc[oscIdx].keytrack ? 1.f : 0.f;
			case F_NOISE_LEVEL: return s.noiseLevel;
			case F_NOISE_FADE_A: return s.noiseFadeA;
			case F_NOISE_FADE_D: return s.noiseFadeD;
			case F_SYNC: return s.syncAmt;
			case F_AM: return s.amDepth;
			case F_F1_FREQ: return s.f1Freq;
			case F_F1_RES: return s.f1Res;
			case F_F1_KEYTRACK: return s.f1Keytrack;
			case F_DRIVE: return s.drive;
			case F_F2_FREQ: return s.f2Freq;
			case F_F2_RES: return s.f2Res;
			case F_F2_KEYTRACK: return s.f2Keytrack;
			case F_F2_MODE: return (float) s.f2Mode;
			case F_AMP_A: return s.ampA;
			case F_AMP_D: return s.ampD;
			case F_AMP_S: return s.ampS;
			case F_AMP_R: return s.ampR;
			case F_ENV1_A: return s.env[0].a;
			case F_ENV1_D: return s.env[0].d;
			case F_ENV1_S: return s.env[0].s;
			case F_ENV1_R: return s.env[0].r;
			case F_ENV1_DEST: return (float) s.env[0].dest;
			case F_ENV1_AMOUNT: return (s.env[0].amount + 1.f) * 0.5f;
			case F_ENV2_A: return s.env[1].a;
			case F_ENV2_D: return s.env[1].d;
			case F_ENV2_S: return s.env[1].s;
			case F_ENV2_R: return s.env[1].r;
			case F_ENV2_DEST: return (float) s.env[1].dest;
			case F_ENV2_AMOUNT: return (s.env[1].amount + 1.f) * 0.5f;
			case F_LFO1_RATE: return s.lfo[0].rate;
			case F_LFO1_WAVE: return (float) s.lfo[0].wave;
			case F_LFO1_DEST: return (float) s.lfo[0].dest;
			case F_LFO1_AMOUNT: return (s.lfo[0].amount + 1.f) * 0.5f;
			case F_LFO1_FADE: return s.lfo[0].fade;
			case F_LFO2_RATE: return s.lfo[1].rate;
			case F_LFO2_WAVE: return (float) s.lfo[1].wave;
			case F_LFO2_DEST: return (float) s.lfo[1].dest;
			case F_LFO2_AMOUNT: return (s.lfo[1].amount + 1.f) * 0.5f;
			case F_LFO2_FADE: return s.lfo[1].fade;
			case F_VIB_RATE: return s.vibRate;
			case F_VIB_DEPTH: return s.vibDepth;
			case F_VIB_ENVA: return s.vibEnvA;
			case F_VIB_ENVD: return s.vibEnvD;
			case F_AUTOBEND_DEPTH: return s.autobendDepth;
			case F_AUTOBEND_DECAY: return s.autobendDecay;
			case F_ACV1_DEST: return (float) s.assignDest[0];
			case F_ACV1_AMOUNT: return (s.assignAmt[0] + 1.f) * 0.5f;
			case F_ACV2_DEST: return (float) s.assignDest[1];
			case F_ACV2_AMOUNT: return (s.assignAmt[1] + 1.f) * 0.5f;
			case F_ACV3_DEST: return (float) s.assignDest[2];
			case F_ACV3_AMOUNT: return (s.assignAmt[2] + 1.f) * 0.5f;
			case F_F1CV_AMT: return (s.extAmt[0] + 1.f) * 0.5f;
			case F_DRIVECV_AMT: return (s.extAmt[1] + 1.f) * 0.5f;
			case F_WAVECV_AMT: return (s.extAmt[2] + 1.f) * 0.5f;
			case F_PAN: return s.pan;
			case F_CHORUS_SEND: return s.sends[0];
			case F_DELAY_SEND: return s.sends[1];
			case F_REVERB_SEND: return s.sends[2];
			default: return 0.f;
		}
	}

	void setField(int v, int field, float val, int oscIdx = 0) {
		VoiceSettings& s = voice[v];
		switch (field) {
			case F_WAVE: s.osc[oscIdx].wave = aqClampi((int) std::round(val), 0, 4); break;
			case F_SUB: s.osc[oscIdx].sub = aqClampi((int) std::round(val), 0, 4); break;
			case F_PW: s.osc[oscIdx].pw = aqClamp01(val); break;
			case F_TUNE: s.osc[oscIdx].tune = aqClamp01(val); break;
			case F_FINE: s.osc[oscIdx].fine = aqClamp01(val); break;
			case F_DETUNE: s.osc[oscIdx].detune = aqClamp01(val); break;
			case F_LEVEL: s.osc[oscIdx].level = aqClamp01(val); break;
			case F_PWM_RATE: s.osc[oscIdx].pwmRate = aqClamp01(val); break;
			case F_PWM_DEPTH: s.osc[oscIdx].pwmDepth = aqClamp01(val); break;
			case F_KEYTRACK: s.osc[oscIdx].keytrack = val > 0.5f; break;
			case F_NOISE_LEVEL: s.noiseLevel = aqClamp01(val); break;
			case F_NOISE_FADE_A: s.noiseFadeA = aqClamp01(val); break;
			case F_NOISE_FADE_D: s.noiseFadeD = aqClamp01(val); break;
			case F_SYNC: s.syncAmt = aqClamp01(val); break;
			case F_AM: s.amDepth = aqClamp01(val); break;
			case F_F1_FREQ: s.f1Freq = aqClamp01(val); break;
			case F_F1_RES: s.f1Res = aqClamp01(val); break;
			case F_F1_KEYTRACK: s.f1Keytrack = val < 0.25f ? 0.f : (val < 0.75f ? 0.5f : 1.f); break;
			case F_DRIVE: s.drive = aqClamp01(val); break;
			case F_F2_FREQ: s.f2Freq = aqClamp01(val); break;
			case F_F2_RES: s.f2Res = aqClamp01(val); break;
			case F_F2_KEYTRACK: s.f2Keytrack = val < 0.25f ? 0.f : (val < 0.75f ? 0.5f : 1.f); break;
			case F_F2_MODE: s.f2Mode = aqClampi((int) std::round(val), 0, 5); break;
			case F_AMP_A: s.ampA = aqClamp01(val); break;
			case F_AMP_D: s.ampD = aqClamp01(val); break;
			case F_AMP_S: s.ampS = aqClamp01(val); break;
			case F_AMP_R: s.ampR = aqClamp01(val); break;
			case F_ENV1_A: s.env[0].a = aqClamp01(val); break;
			case F_ENV1_D: s.env[0].d = aqClamp01(val); break;
			case F_ENV1_S: s.env[0].s = aqClamp01(val); break;
			case F_ENV1_R: s.env[0].r = aqClamp01(val); break;
			case F_ENV1_DEST: s.env[0].dest = aqClampi((int) std::round(val), 0, 15); break;
			case F_ENV1_AMOUNT: s.env[0].amount = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_ENV2_A: s.env[1].a = aqClamp01(val); break;
			case F_ENV2_D: s.env[1].d = aqClamp01(val); break;
			case F_ENV2_S: s.env[1].s = aqClamp01(val); break;
			case F_ENV2_R: s.env[1].r = aqClamp01(val); break;
			case F_ENV2_DEST: s.env[1].dest = aqClampi((int) std::round(val), 0, 15); break;
			case F_ENV2_AMOUNT: s.env[1].amount = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_LFO1_RATE: s.lfo[0].rate = aqClamp01(val); break;
			case F_LFO1_WAVE: s.lfo[0].wave = aqClampi((int) std::round(val), 0, 7); break;
			case F_LFO1_DEST: s.lfo[0].dest = aqClampi((int) std::round(val), 0, 15); break;
			case F_LFO1_AMOUNT: s.lfo[0].amount = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_LFO1_FADE: s.lfo[0].fade = aqClamp01(val); break;
			case F_LFO2_RATE: s.lfo[1].rate = aqClamp01(val); break;
			case F_LFO2_WAVE: s.lfo[1].wave = aqClampi((int) std::round(val), 0, 7); break;
			case F_LFO2_DEST: s.lfo[1].dest = aqClampi((int) std::round(val), 0, 15); break;
			case F_LFO2_AMOUNT: s.lfo[1].amount = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_LFO2_FADE: s.lfo[1].fade = aqClampf(val, 0.f, 1.f); break;
			case F_VIB_RATE: s.vibRate = aqClamp01(val); break;
			case F_VIB_DEPTH: s.vibDepth = aqClamp01(val); break;
			case F_VIB_ENVA: s.vibEnvA = aqClamp01(val); break;
			case F_VIB_ENVD: s.vibEnvD = aqClamp01(val); break;
			case F_AUTOBEND_DEPTH: s.autobendDepth = aqClamp01(val); break;
			case F_AUTOBEND_DECAY: s.autobendDecay = aqClamp01(val); break;
			case F_ACV1_DEST: s.assignDest[0] = aqClampi((int) std::round(val), 0, 23); break;
			case F_ACV1_AMOUNT: s.assignAmt[0] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_ACV2_DEST: s.assignDest[1] = aqClampi((int) std::round(val), 0, 23); break;
			case F_ACV2_AMOUNT: s.assignAmt[1] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_ACV3_DEST: s.assignDest[2] = aqClampi((int) std::round(val), 0, 23); break;
			case F_ACV3_AMOUNT: s.assignAmt[2] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_F1CV_AMT: s.extAmt[0] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_DRIVECV_AMT: s.extAmt[1] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_WAVECV_AMT: s.extAmt[2] = aqClampf(val * 2.f - 1.f, -1.f, 1.f); break;
			case F_PAN: s.pan = aqClamp01(val); break;
			case F_CHORUS_SEND: s.sends[0] = aqClamp01(val); break;
			case F_DELAY_SEND: s.sends[1] = aqClamp01(val); break;
			case F_REVERB_SEND: s.sends[2] = aqClamp01(val); break;
			default: break;
		}
	}

	std::string fieldBaseName(int field, int section) {
		int oscIdx = (section == 1) ? 1 : 0;
		std::string o = oscIdx == 0 ? "Oscillator 1" : "Oscillator 2";
		switch (field) {
			case F_WAVE: return o + " Waveform";
			case F_SUB: return o + " Sub";
			case F_PW: return o + " Waveshape";
			case F_TUNE: return o + " Tune";
			case F_FINE: return o + " Fine";
			case F_DETUNE: return o + " Detune";
			case F_LEVEL: return o + " Level";
			case F_PWM_RATE: return o + " PWM LFO Rate";
			case F_PWM_DEPTH: return o + " PWM LFO Depth";
			case F_KEYTRACK: return o + " Keytrack";
			case F_NOISE_LEVEL: return "Noise Level";
			case F_NOISE_FADE_A: return "Noise Fade Attack";
			case F_NOISE_FADE_D: return "Noise Fade Decay";
			case F_SYNC: return "Osc 2 Sync Amount";
			case F_AM: return "Osc 2 AM Depth";
			case F_F1_FREQ: return "Filter 1 Frequency";
			case F_F1_RES: return "Filter 1 Resonance";
			case F_F1_KEYTRACK: return "Filter 1 Keytrack";
			case F_DRIVE: return "Drive";
			case F_F2_FREQ: return "Filter 2 Frequency";
			case F_F2_RES: return "Filter 2 Resonance";
			case F_F2_KEYTRACK: return "Filter 2 Keytrack";
			case F_F2_MODE: return "Filter 2 Mode";
			case F_AMP_A: return "Amp Envelope Attack";
			case F_AMP_D: return "Amp Envelope Decay";
			case F_AMP_S: return "Amp Envelope Sustain";
			case F_AMP_R: return "Amp Envelope Release";
			case F_ENV1_A: return "Envelope 1 Attack";
			case F_ENV1_D: return "Envelope 1 Decay";
			case F_ENV1_S: return "Envelope 1 Sustain";
			case F_ENV1_R: return "Envelope 1 Release";
			case F_ENV1_DEST: return "Envelope 1 Destination";
			case F_ENV1_AMOUNT: return "Envelope 1 Amount";
			case F_ENV2_A: return "Envelope 2 Attack";
			case F_ENV2_D: return "Envelope 2 Decay";
			case F_ENV2_S: return "Envelope 2 Sustain";
			case F_ENV2_R: return "Envelope 2 Release";
			case F_ENV2_DEST: return "Envelope 2 Destination";
			case F_ENV2_AMOUNT: return "Envelope 2 Amount";
			case F_LFO1_RATE: return "LFO 1 Rate";
			case F_LFO1_WAVE: return "LFO 1 Waveform";
			case F_LFO1_DEST: return "LFO 1 Destination";
			case F_LFO1_AMOUNT: return "LFO 1 Amount";
			case F_LFO1_FADE: return "LFO 1 Fade";
			case F_LFO2_RATE: return "LFO 2 Rate";
			case F_LFO2_WAVE: return "LFO 2 Waveform";
			case F_LFO2_DEST: return "LFO 2 Destination";
			case F_LFO2_AMOUNT: return "LFO 2 Amount";
			case F_LFO2_FADE: return "LFO 2 Fade";
			case F_VIB_RATE: return "Vibrato Rate";
			case F_VIB_DEPTH: return "Vibrato Depth";
			case F_VIB_ENVA: return "Vibrato Envelope Attack";
			case F_VIB_ENVD: return "Vibrato Envelope Decay";
			case F_AUTOBEND_DEPTH: return "Autobend Depth";
			case F_AUTOBEND_DECAY: return "Autobend Decay";
			case F_ACV1_DEST: return "Assign CV 1 Destination";
			case F_ACV1_AMOUNT: return "Assign CV 1 Amount";
			case F_ACV2_DEST: return "Assign CV 2 Destination";
			case F_ACV2_AMOUNT: return "Assign CV 2 Amount";
			case F_ACV3_DEST: return "Assign CV 3 Destination";
			case F_ACV3_AMOUNT: return "Assign CV 3 Amount";
			case F_F1CV_AMT: return "Filter 1 CV Amount";
			case F_DRIVECV_AMT: return "Drive CV Amount";
			case F_WAVECV_AMT: return "Waveshape CV Amount";
			case F_PAN: return "Pan";
			case F_CHORUS_SEND: return "Chorus Send";
			case F_DELAY_SEND: return "Delay Send";
			case F_REVERB_SEND: return "Reverb Send";
			default: return "Unused";
		}
	}

	static bool fieldIsLogFreq(int f) { return f == F_F1_FREQ || f == F_F2_FREQ; }
	static bool fieldIsLogTime(int f) {
		return f == F_NOISE_FADE_A || f == F_NOISE_FADE_D || f == F_AMP_A || f == F_AMP_D || f == F_AMP_R ||
			f == F_ENV1_A || f == F_ENV1_D || f == F_ENV1_R || f == F_ENV2_A || f == F_ENV2_D || f == F_ENV2_R ||
			f == F_VIB_ENVA || f == F_VIB_ENVD || f == F_AUTOBEND_DECAY;
	}
	static bool fieldIsLogRate(int f) {
		return f == F_PWM_RATE || f == F_LFO1_RATE || f == F_LFO2_RATE || f == F_VIB_RATE;
	}
	static void fieldRateRange(int f, float& mn, float& mx) {
		if (f == F_PWM_RATE) { mn = 0.01f; mx = 20.f; }
		else if (f == F_VIB_RATE) { mn = 0.1f; mx = 20.f; }
		else { mn = 0.01f; mx = 100.f; }
	}

	static std::string aqFieldLabel(int field, int kind, int slot) {
		switch (field) {
			case F_WAVE: return "Oscillator waveform";
			case F_SUB: return "Sub oscillator";
			case F_PW: return "Pulse width";
			case F_TUNE: return "Tune semitones";
			case F_FINE: return "Fine tune cents";
			case F_DETUNE: return "Detune hertz";
			case F_LEVEL: return "Oscillator level";
			case F_PWM_RATE: return "PWM rate";
			case F_PWM_DEPTH: return "PWM depth";
			case F_KEYTRACK: return "Keytrack";
			case F_NOISE_LEVEL: return "Noise level";
			case F_NOISE_FADE_A: return "Noise fade attack";
			case F_NOISE_FADE_D: return "Noise fade decay";
			case F_SYNC: return "Oscillator sync";
			case F_AM: return "AM depth";
			case F_F1_FREQ: return "Filter 1 frequency";
			case F_F1_RES: return "Filter 1 resonance";
			case F_F1_KEYTRACK: return "Filter 1 keytrack";
			case F_DRIVE: return "Drive";
			case F_F2_FREQ: return "Filter 2 frequency";
			case F_F2_RES: return "Filter 2 resonance";
			case F_F2_KEYTRACK: return "Filter 2 keytrack";
			case F_F2_MODE: return "Filter 2 mode";
			case F_AMP_A: return "Amp attack";
			case F_AMP_D: return "Amp decay";
			case F_AMP_S: return "Amp sustain";
			case F_AMP_R: return "Amp release";
			case F_ENV1_A: return "Envelope 1 attack";
			case F_ENV1_D: return "Envelope 1 decay";
			case F_ENV1_S: return "Envelope 1 sustain";
			case F_ENV1_R: return "Envelope 1 release";
			case F_ENV1_DEST: return "Envelope 1 destination";
			case F_ENV1_AMOUNT: return "Envelope 1 amount";
			case F_ENV2_A: return "Envelope 2 attack";
			case F_ENV2_D: return "Envelope 2 decay";
			case F_ENV2_S: return "Envelope 2 sustain";
			case F_ENV2_R: return "Envelope 2 release";
			case F_ENV2_DEST: return "Envelope 2 destination";
			case F_ENV2_AMOUNT: return "Envelope 2 amount";
			case F_LFO1_RATE: return "LFO 1 rate";
			case F_LFO1_WAVE: return "LFO 1 waveform";
			case F_LFO1_DEST: return "LFO 1 destination";
			case F_LFO1_AMOUNT: return "LFO 1 amount";
			case F_LFO1_FADE: return "LFO 1 fade";
			case F_LFO2_RATE: return "LFO 2 rate";
			case F_LFO2_WAVE: return "LFO 2 waveform";
			case F_LFO2_DEST: return "LFO 2 destination";
			case F_LFO2_AMOUNT: return "LFO 2 amount";
			case F_LFO2_FADE: return "LFO 2 fade";
			case F_VIB_RATE: return "Vibrato rate";
			case F_VIB_DEPTH: return "Vibrato depth";
			case F_VIB_ENVA: return "Vibrato envelope attack";
			case F_VIB_ENVD: return "Vibrato envelope decay";
			case F_AUTOBEND_DEPTH: return "Auto-bend depth";
			case F_AUTOBEND_DECAY: return "Auto-bend decay";
			case F_ACV1_DEST: return "Aux CV 1 destination";
			case F_ACV1_AMOUNT: return "Aux CV 1 amount";
			case F_ACV2_DEST: return "Aux CV 2 destination";
			case F_ACV2_AMOUNT: return "Aux CV 2 amount";
			case F_ACV3_DEST: return "Aux CV 3 destination";
			case F_ACV3_AMOUNT: return "Aux CV 3 amount";
			case F_F1CV_AMT: return "Filter 1 CV amount";
			case F_DRIVECV_AMT: return "Drive CV amount";
			case F_WAVECV_AMT: return "Wave CV amount";
			case F_PAN: return "Pan";
			case F_CHORUS_SEND: return "Chorus send";
			case F_DELAY_SEND: return "Delay send";
			case F_REVERB_SEND: return "Reverb send";
			default: break;
		}
		if (kind == 1) return string::f("Editor selector %d (not applicable)", slot);
		return string::f("Editor control %d (not applicable)", slot);
	}
	struct EditorKnobQuantity : ParamQuantity {
		int slot = 1;
		std::string getLabel() override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return string::f("Editor control %d", slot);
			int f = m->poolField(m->curSection, 0, slot);
			return aqFieldLabel(f, 0, slot);
		}
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return "Unused";
			int f = m->poolField(m->curSection, 0, slot);
			if (f < 0) return "Unused";
			int v = m->curVoice < 4 ? m->curVoice : 0;
			int oscIdx = m->curSection == 1 ? 1 : 0;
			float val = m->getField(v, f, oscIdx);
			// keep editor param as source of truth while editing
			val = getValue();
			if (f == F_TUNE) return string::f("%.0f semitones", (double) std::round(val * 48.f - 24.f));
			if (f == F_FINE) return string::f("%.0f cents", (double) std::round(val * 200.f - 100.f));
			if (f == F_DETUNE) return string::f("%.0f Hz", (double) std::round(val * 200.f - 100.f));
			if (AmazerQuad::fieldIsLogFreq(f)) {
				float hz = aqFromLogFrac(val, 20.f, 12000.f);
				return hz < 1000.f ? string::f("%.0f Hz", (double) hz) : string::f("%.2f kHz", (double) (hz / 1000.f));
			}
			if (AmazerQuad::fieldIsLogTime(f)) {
				float s = aqTimeSec(val);
				return s < 1.f ? string::f("%.0f ms", (double) std::round(s * 1000.f)) : string::f("%.2f s", (double) s);
			}
			if (AmazerQuad::fieldIsLogRate(f)) {
				float mn, mx;
				AmazerQuad::fieldRateRange(f, mn, mx);
				return string::f("%.2f Hz", (double) aqFromLogFrac(val, mn, mx));
			}
			if (f == F_LFO1_FADE || f == F_LFO2_FADE) {
				float s = aqFromLogFrac(val, 0.001f, 30.f);
				return s < 1.f ? string::f("%.0f ms", (double) std::round(s * 1000.f)) : string::f("%.2f s", (double) s);
			}
			if (f == F_PAN || f == F_ENV1_AMOUNT || f == F_ENV2_AMOUNT || f == F_LFO1_AMOUNT || f == F_LFO2_AMOUNT ||
				f == F_ACV1_AMOUNT || f == F_ACV2_AMOUNT || f == F_ACV3_AMOUNT || f == F_F1CV_AMT || f == F_DRIVECV_AMT ||
				f == F_WAVECV_AMT || f == F_AUTOBEND_DEPTH) {
				return string::f("%.0f%%", (double) std::round((val * 2.f - 1.f) * 100.f));
			}
			return string::f("%.0f%%", (double) std::round(aqClamp01(val) * 100.f));
		}
		void setDisplayValueString(std::string s) override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return;
			int f = m->poolField(m->curSection, 0, slot);
			if (f < 0) return;
			float v = 0.f;
			if (!aqParseFloat(s, &v)) return;
			float norm = getValue();
			if (f == F_TUNE) norm = (aqClampf(v, -24.f, 24.f) + 24.f) / 48.f;
			else if (f == F_FINE) norm = (aqClampf(v, -100.f, 100.f) + 100.f) / 200.f;
			else if (f == F_DETUNE) norm = (aqClampf(v, -100.f, 100.f) + 100.f) / 200.f;
			else if (AmazerQuad::fieldIsLogFreq(f)) {
				float hz = aqClampf(v, 20.f, 12000.f);
				norm = std::log(hz / 20.f) / std::log(12000.f / 20.f);
			} else if (AmazerQuad::fieldIsLogTime(f)) {
				float sec = v > 10.f ? (v / 1000.f) : v; // accept ms or seconds
				norm = aqTimeFrac(aqClampf(sec, 0.001f, 10.f));
			} else if (AmazerQuad::fieldIsLogRate(f)) {
				float mn, mx; AmazerQuad::fieldRateRange(f, mn, mx);
				norm = aqLogFrac(aqClampf(v, mn, mx), mn, mx);
			} else if (f == F_LFO1_FADE || f == F_LFO2_FADE) {
				float sec = v > 30.f ? (v / 1000.f) : v;
				norm = aqLogFrac(aqClampf(sec, 0.001f, 30.f), 0.001f, 30.f);
			} else if (f == F_PAN || f == F_ENV1_AMOUNT || f == F_ENV2_AMOUNT || f == F_LFO1_AMOUNT || f == F_LFO2_AMOUNT ||
				f == F_ACV1_AMOUNT || f == F_ACV2_AMOUNT || f == F_ACV3_AMOUNT || f == F_F1CV_AMT || f == F_DRIVECV_AMT ||
				f == F_WAVECV_AMT || f == F_AUTOBEND_DEPTH) {
				// accept -100..100 or 0..100 as percent
				if (v > 1.f || v < -1.f) v = aqClampf(v, -100.f, 100.f) / 100.f;
				norm = (aqClampf(v, -1.f, 1.f) + 1.f) * 0.5f;
			} else {
				// percent 0..100 or normalized 0..1
				if (v > 1.f) v = v / 100.f;
				norm = aqClamp01(v);
			}
			setValue(aqClamp01(norm));
		}
	};
	struct EditorSelectQuantity : ParamQuantity {
		int slot = 1;
		std::string getLabel() override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return string::f("Editor selector %d", slot);
			int f = m->poolField(m->curSection, 1, slot);
			return aqFieldLabel(f, 1, slot);
		}
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return "Unused";
			int f = m->poolField(m->curSection, 1, slot);
			if (f < 0) return "Unused";
			int v = aqClampi((int) std::round(getValue()), 0, 64);
			const char* lab = nullptr;
			if (f == F_WAVE) lab = AQ_WAVE_LABELS[aqClampi(v, 0, 4)];
			else if (f == F_SUB) lab = AQ_SUB_LABELS[aqClampi(v, 0, 4)];
			else if (f == F_F2_MODE) lab = AQ_F2MODE_LABELS[aqClampi(v, 0, 5)];
			else if (f == F_LFO1_WAVE || f == F_LFO2_WAVE) lab = AQ_LFO_WAVE_LABELS[aqClampi(v, 0, 7)];
			else if (f == F_ENV1_DEST || f == F_ENV2_DEST || f == F_LFO1_DEST || f == F_LFO2_DEST) lab = AQ_DEST_LABELS[aqClampi(v, 0, 15)];
			else if (f == F_ACV1_DEST || f == F_ACV2_DEST || f == F_ACV3_DEST) lab = AQ_CVDEST_LABELS[aqClampi(v, 0, 23)];
			return lab ? lab : "Unused";
		}
		void setDisplayValueString(std::string s) override {
			auto* m = dynamic_cast<AmazerQuad*>(module);
			if (!m) return;
			int f = m->poolField(m->curSection, 1, slot);
			const char* const* labels = nullptr;
			int count = 0;
			if (f == F_WAVE) { labels = AQ_WAVE_LABELS; count = 5; }
			else if (f == F_SUB) { labels = AQ_SUB_LABELS; count = 5; }
			else if (f == F_F2_MODE) { labels = AQ_F2MODE_LABELS; count = 6; }
			else if (f == F_LFO1_WAVE || f == F_LFO2_WAVE) { labels = AQ_LFO_WAVE_LABELS; count = 8; }
			else if (f == F_ENV1_DEST || f == F_ENV2_DEST || f == F_LFO1_DEST || f == F_LFO2_DEST) { labels = AQ_DEST_LABELS; count = 16; }
			else if (f == F_ACV1_DEST || f == F_ACV2_DEST || f == F_ACV3_DEST) { labels = AQ_CVDEST_LABELS; count = 24; }
			if (labels) {
				for (int i = 0; i < count; i++)
					if (s == labels[i]) { setValue((float) i); return; }
			}
			float v = 0.f;
			if (aqParseFloat(s, &v)) setValue((float) aqClampi((int) std::round(v), 0, 64));
		}
	};
	struct EditorSwitchQuantity : ParamQuantity {
		std::string getDisplayValueString() override { return getValue() > 0.5f ? "On" : "Off"; }
	};

	struct EnvState {
		int stage = 0; // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
		int seg = 0;
		float level = 0.f;
		void reset() { stage = 0; seg = 0; level = 0.f; }
		void trigger() { stage = 1; seg = 0; }
	};
	struct VoiceState {
		double ph[2] = {0.0, 0.0};
		double subPh[2] = {0.0, 0.0};
		float tpState[2] = {0.f, 0.f};
		float f1s[4] = {0.f, 0.f, 0.f, 0.f};
		float f1OutPrev = 0.f;
		float driveState = 0.f;
		float svfLow = 0.f, svfBand = 0.f, hp1State = 0.f;
		float noiseLp = 0.f;
		EnvState ampEnv, env1, env2, vibEnv, noiseEnv;
		float lfoPhase[2] = {0.f, 0.f};
		float lfoFadeMul[2] = {0.f, 0.f};
		float lfoRandHold[2] = {0.f, 0.f};
		float lfoRandSmooth[2] = {0.f, 0.f};
		float pwmPhase[2] = {0.f, 0.f};
		float vibPhase = 0.f;
		float autobendVal = 0.f;
		bool prevGate = false;
		bool pendingTrigger = false;
		void reset() {
			ph[0] = ph[1] = 0.0;
			subPh[0] = subPh[1] = 0.0;
			tpState[0] = tpState[1] = 0.f;
			for (int i = 0; i < 4; i++) f1s[i] = 0.f;
			f1OutPrev = 0.f;
			driveState = 0.f;
			svfLow = svfBand = hp1State = 0.f;
			noiseLp = 0.f;
			ampEnv.reset(); env1.reset(); env2.reset(); vibEnv.reset(); noiseEnv.reset();
			lfoPhase[0] = lfoPhase[1] = 0.f;
			lfoFadeMul[0] = lfoFadeMul[1] = 0.f;
			lfoRandHold[0] = lfoRandHold[1] = 0.f;
			lfoRandSmooth[0] = lfoRandSmooth[1] = 0.f;
			pwmPhase[0] = pwmPhase[1] = 0.f;
			vibPhase = 0.f;
			autobendVal = 0.f;
			prevGate = false;
			pendingTrigger = false;
		}
	};
	VoiceState vstate[4];
	int voiceChannel[4] = {-1, -1, -1, -1};
	uint64_t voiceStart[4] = {0, 0, 0, 0};
	uint64_t allocCounter = 0;
	dsp::SchmittTrigger polyGateTrig[16];
	bool polyGateHighArr[16] = {};
	bool polyGateEdgeArr[16] = {};
	std::mt19937 noiseRng{1234567u};
	std::mt19937 lfoRng{7654321u};

	void resetEngineStates() {
		for (int v = 0; v < 4; v++) {
			vstate[v].reset();
			voiceChannel[v] = -1;
			voiceStart[v] = 0;
		}
		allocCounter = 0;
		for (int ch = 0; ch < 16; ch++) {
			polyGateTrig[ch].reset();
			polyGateHighArr[ch] = false;
			polyGateEdgeArr[ch] = false;
		}
	}


	static void initVoiceDefaults(VoiceSettings& s) {
		s = VoiceSettings();
		for (int o = 0; o < 2; o++) {
			s.osc[o].wave = 0;
			s.osc[o].sub = 0;
			s.osc[o].pw = 0.5f;
			s.osc[o].tune = 0.5f;
			s.osc[o].fine = 0.5f;
			s.osc[o].detune = 0.5f;
			s.osc[o].level = 1.f;
			s.osc[o].pwmRate = aqLogFrac(0.5f, 0.01f, 20.f);
			s.osc[o].pwmDepth = 0.f;
			s.osc[o].keytrack = true;
		}
		s.noiseLevel = 0.f;
		s.noiseFadeA = aqTimeFrac(0.01f);
		s.noiseFadeD = aqTimeFrac(0.2f);
		s.syncAmt = 0.f;
		s.amDepth = 0.f;
		s.f1Freq = aqLogFrac(800.f, 20.f, 12000.f);
		s.f1Res = 0.1f;
		s.f1Keytrack = 1.f;
		s.drive = 0.f;
		s.f2Freq = aqLogFrac(8000.f, 20.f, 12000.f);
		s.f2Res = 0.1f;
		s.f2Keytrack = 0.f;
		s.f2Mode = 0;
		s.ampA = aqTimeFrac(0.005f);
		s.ampD = aqTimeFrac(0.1f);
		s.ampS = 0.7f;
		s.ampR = aqTimeFrac(0.3f);
		for (int e = 0; e < 2; e++) {
			s.env[e].a = aqTimeFrac(0.01f);
			s.env[e].d = aqTimeFrac(0.2f);
			s.env[e].s = 0.5f;
			s.env[e].r = aqTimeFrac(0.3f);
			s.env[e].dest = 0;
			s.env[e].amount = 1.f;
			s.lfo[e].rate = aqLogFrac(1.f, 0.01f, 100.f);
			s.lfo[e].wave = 0;
			s.lfo[e].dest = 0;
			s.lfo[e].amount = 0.5f;
			s.lfo[e].fade = 0.f;
		}
		s.vibRate = aqLogFrac(5.f, 0.1f, 20.f);
		s.vibDepth = 0.f;
		s.vibEnvA = aqTimeFrac(0.1f);
		s.vibEnvD = aqTimeFrac(0.5f);
		s.autobendDepth = 0.5f;
		s.autobendDecay = aqTimeFrac(0.1f);
		s.pan = 0.5f;
		s.sends[0] = s.sends[1] = s.sends[2] = 0.f;
		s.assignDest[0] = 0;
		s.assignDest[1] = 12;
		s.assignDest[2] = 11;
		s.assignAmt[0] = s.assignAmt[1] = s.assignAmt[2] = 1.f;
		s.extAmt[0] = s.extAmt[1] = s.extAmt[2] = 1.f;
	}

	AmazerQuad() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int v = 0; v < 4; v++) {
			initVoiceDefaults(voice[v]);
			for (int f = 0; f < FIELD_COUNT; f++)
				effField[v][f] = getField(v, f, 0);
		}
		configParam<SemisQuantity>(MASTER_TUNE_PARAM, -24.f, 24.f, 0.f, "Master Tune");
		getParamQuantity(MASTER_TUNE_PARAM)->snapEnabled = true;
		configParam<CentsQuantity>(MASTER_FINE_PARAM, -100.f, 100.f, 0.f, "Master Fine");
		configParam<MasterLevelQuantity>(MASTER_LEVEL_PARAM, 0.f, 2.f, 1.f, "Master Level");
		configParam<VoiceSelectorQuantity>(VOICE_SELECTOR_PARAM, 0.f, 4.f, 0.f, "Voice");
		getParamQuantity(VOICE_SELECTOR_PARAM)->snapEnabled = true;
		configParam<SectionSelectorQuantity>(SECTION_SELECTOR_PARAM, 0.f, 11.f, 0.f, "Section");
		getParamQuantity(SECTION_SELECTOR_PARAM)->snapEnabled = true;
		for (int k = 1; k <= 7; k++) {
			configParam<EditorKnobQuantity>(EDITOR_KNOB_1_PARAM + k - 1, 0.f, 1.f, 0.f, "Editor Control");
			if (auto* q = dynamic_cast<EditorKnobQuantity*>(getParamQuantity(EDITOR_KNOB_1_PARAM + k - 1))) q->slot = k;
		}
		for (int k = 1; k <= 3; k++) {
			configParam<EditorSelectQuantity>(EDITOR_SELECT_1_PARAM + k - 1, 0.f, 23.f, 0.f, "Editor Selector");
			getParamQuantity(EDITOR_SELECT_1_PARAM + k - 1)->snapEnabled = true;
			if (auto* q = dynamic_cast<EditorSelectQuantity*>(getParamQuantity(EDITOR_SELECT_1_PARAM + k - 1))) q->slot = k;
		}
		configParam<EditorSwitchQuantity>(EDITOR_SWITCH_1_PARAM, 0.f, 1.f, 0.f, "Editor Switch");
		configInput(POLY_PITCH_INPUT, "Poly Pitch Input");
		configInput(POLY_GATE_INPUT, "Poly Gate Input");
		for (int v = 0; v < 4; v++) {
			std::string n = std::to_string(v + 1);
			int baseIn = POLY_GATE_INPUT + 1 + v * 8;
			configInput(baseIn + 0, ("Voice " + n + " Pitch Input").c_str());
			configInput(baseIn + 1, ("Voice " + n + " Gate Input").c_str());
			configInput(baseIn + 2, ("Voice " + n + " Filter 1 CV Input").c_str());
			configInput(baseIn + 3, ("Voice " + n + " Drive CV Input").c_str());
			configInput(baseIn + 4, ("Voice " + n + " Waveshape CV Input").c_str());
			configInput(baseIn + 5, ("Voice " + n + " Assign CV 1 Input").c_str());
			configInput(baseIn + 6, ("Voice " + n + " Assign CV 2 Input").c_str());
			configInput(baseIn + 7, ("Voice " + n + " Assign CV 3 Input").c_str());
			configOutput(v, ("Voice " + n + " Output").c_str());
		}
		configOutput(MAIN_LEFT_OUTPUT, "Main Left Output");
		configOutput(MAIN_RIGHT_OUTPUT, "Main Right Output");
		configOutput(CHORUS_SEND_LEFT_OUTPUT, "Chorus Send Left Output");
		configOutput(CHORUS_SEND_RIGHT_OUTPUT, "Chorus Send Right Output");
		configOutput(DELAY_SEND_LEFT_OUTPUT, "Delay Send Left Output");
		configOutput(DELAY_SEND_RIGHT_OUTPUT, "Delay Send Right Output");
		configOutput(REVERB_SEND_LEFT_OUTPUT, "Reverb Send Left Output");
		configOutput(REVERB_SEND_RIGHT_OUTPUT, "Reverb Send Right Output");
		loadPool(0, 0);
		updatePoolNames();
	}

	int poolOscIdx() { return curSection == 1 ? 1 : 0; }

	void loadPool(int v, int sec) {
		int oi = sec == 1 ? 1 : 0;
		for (int k = 1; k <= 7; k++) {
			int f = poolField(sec, 0, k);
			params[EDITOR_KNOB_1_PARAM + k - 1].setValue(f < 0 ? 0.f : getField(v, f, oi));
		}
		for (int k = 1; k <= 3; k++) {
			int f = poolField(sec, 1, k);
			params[EDITOR_SELECT_1_PARAM + k - 1].setValue(f < 0 ? 0.f : getField(v, f, oi));
		}
		{
			int f = poolField(sec, 2, 1);
			params[EDITOR_SWITCH_1_PARAM].setValue(f < 0 ? 0.f : getField(v, f, oi));
		}
	}

	void storePoolToVoice(int v, int sec) {
		int oi = sec == 1 ? 1 : 0;
		for (int k = 1; k <= 7; k++) {
			int f = poolField(sec, 0, k);
			if (f >= 0)
				setField(v, f, params[EDITOR_KNOB_1_PARAM + k - 1].getValue(), oi);
		}
		for (int k = 1; k <= 3; k++) {
			int f = poolField(sec, 1, k);
			if (f >= 0)
				setField(v, f, params[EDITOR_SELECT_1_PARAM + k - 1].getValue(), oi);
		}
		{
			int f = poolField(sec, 2, 1);
			if (f >= 0)
				setField(v, f, params[EDITOR_SWITCH_1_PARAM].getValue(), oi);
		}
	}

	void updatePoolNames() {
		std::string prefix = curVoice < 4 ? string::f("Voice %d ", curVoice + 1) : "All Voices ";
		std::string sec = AQ_SECTION_LABELS[aqClampi(curSection, 0, 11)];
		for (int k = 1; k <= 7; k++) {
			int f = poolField(curSection, 0, k);
			paramQuantities[EDITOR_KNOB_1_PARAM + k - 1]->name = f < 0 ? (sec + " unused control " + std::to_string(k)) : (prefix + fieldBaseName(f, curSection));
		}
		for (int k = 1; k <= 3; k++) {
			int f = poolField(curSection, 1, k);
			paramQuantities[EDITOR_SELECT_1_PARAM + k - 1]->name = f < 0 ? (sec + " unused selector " + std::to_string(k)) : (prefix + fieldBaseName(f, curSection));
		}
		{
			int f = poolField(curSection, 2, 1);
			paramQuantities[EDITOR_SWITCH_1_PARAM]->name = f < 0 ? (sec + " unused switch") : (prefix + fieldBaseName(f, curSection));
		}
	}

	void syncEditor() {
		float vraw = params[VOICE_SELECTOR_PARAM].getValue();
		float sraw = params[SECTION_SELECTOR_PARAM].getValue();
		int v = std::isfinite(vraw) ? aqClampi((int) std::round(vraw), 0, 4) : curVoice;
		int sec = std::isfinite(sraw) ? aqClampi((int) std::round(sraw), 0, 11) : curSection;
		if (v != lastVoice || sec != lastSection) {
			if (lastVoice >= 0) {
				if (lastVoice < 4)
					storePoolToVoice(lastVoice, lastSection);
				else
					for (int vv = 0; vv < 4; vv++) storePoolToVoice(vv, lastSection);
			}
			curVoice = v;
			curSection = sec;
			loadPool(v < 4 ? v : 0, sec);
			updatePoolNames();
			lastVoice = v;
			lastSection = sec;
		} else {
			if (v < 4)
				storePoolToVoice(v, sec);
			else
				for (int vv = 0; vv < 4; vv++) storePoolToVoice(vv, sec);
		}
	}

	void onReset() override {
		Module::onReset();
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		for (int v = 0; v < 4; v++) {
			initVoiceDefaults(voice[v]);
			for (int f = 0; f < FIELD_COUNT; f++)
				effField[v][f] = getField(v, f, curSection == 1 ? 1 : 0);
		}
		curVoice = 0;
		curSection = 0;
		lastVoice = -1;
		lastSection = -1;
		params[VOICE_SELECTOR_PARAM].setValue(0.f);
		params[SECTION_SELECTOR_PARAM].setValue(0.f);
		loadPool(0, 0);
		resetEngineStates();
	}

	json_t* dataToJson() override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		syncEditor();
		json_t* rootJ = json_object();
		json_t* arr = json_array();
		for (int v = 0; v < 4; v++) {
			const VoiceSettings& s = voice[v];
			json_t* o = json_object();
			json_t* o1 = json_object();
			json_t* o2 = json_object();
			json_t* oscArr[2] = {o1, o2};
			for (int oi = 0; oi < 2; oi++) {
				json_object_set_new(oscArr[oi], "wave", json_integer(s.osc[oi].wave));
				json_object_set_new(oscArr[oi], "sub", json_integer(s.osc[oi].sub));
				json_object_set_new(oscArr[oi], "pw", json_real(s.osc[oi].pw));
				json_object_set_new(oscArr[oi], "tune", json_real(s.osc[oi].tune));
				json_object_set_new(oscArr[oi], "fine", json_real(s.osc[oi].fine));
				json_object_set_new(oscArr[oi], "detune", json_real(s.osc[oi].detune));
				json_object_set_new(oscArr[oi], "level", json_real(s.osc[oi].level));
				json_object_set_new(oscArr[oi], "pwmRate", json_real(s.osc[oi].pwmRate));
				json_object_set_new(oscArr[oi], "pwmDepth", json_real(s.osc[oi].pwmDepth));
				json_object_set_new(oscArr[oi], "keytrack", json_integer(s.osc[oi].keytrack ? 1 : 0));
			}
			json_object_set_new(o, "osc1", o1);
			json_object_set_new(o, "osc2", o2);
			json_t* nz = json_object();
			json_object_set_new(nz, "level", json_real(s.noiseLevel));
			json_object_set_new(nz, "fadeA", json_real(s.noiseFadeA));
			json_object_set_new(nz, "fadeD", json_real(s.noiseFadeD));
			json_object_set_new(o, "noise", nz);
			json_object_set_new(o, "syncAmt", json_real(s.syncAmt));
			json_object_set_new(o, "amDepth", json_real(s.amDepth));
			json_t* f1 = json_object();
			json_object_set_new(f1, "freq", json_real(s.f1Freq));
			json_object_set_new(f1, "res", json_real(s.f1Res));
			json_object_set_new(f1, "keytrack", json_real(s.f1Keytrack));
			json_object_set_new(o, "f1", f1);
			json_object_set_new(o, "drive", json_real(s.drive));
			json_t* f2 = json_object();
			json_object_set_new(f2, "freq", json_real(s.f2Freq));
			json_object_set_new(f2, "res", json_real(s.f2Res));
			json_object_set_new(f2, "keytrack", json_real(s.f2Keytrack));
			json_object_set_new(f2, "mode", json_integer(s.f2Mode));
			json_object_set_new(o, "f2", f2);
			json_t* ae = json_object();
			json_object_set_new(ae, "a", json_real(s.ampA));
			json_object_set_new(ae, "d", json_real(s.ampD));
			json_object_set_new(ae, "s", json_real(s.ampS));
			json_object_set_new(ae, "r", json_real(s.ampR));
			json_object_set_new(o, "ampEnv", ae);
			for (int e = 0; e < 2; e++) {
				json_t* ev = json_object();
				json_object_set_new(ev, "a", json_real(s.env[e].a));
				json_object_set_new(ev, "d", json_real(s.env[e].d));
				json_object_set_new(ev, "s", json_real(s.env[e].s));
				json_object_set_new(ev, "r", json_real(s.env[e].r));
				json_object_set_new(ev, "dest", json_integer(s.env[e].dest));
				json_object_set_new(ev, "amount", json_real(s.env[e].amount));
				json_object_set_new(o, e == 0 ? "env1" : "env2", ev);
				json_t* lf = json_object();
				json_object_set_new(lf, "rate", json_real(s.lfo[e].rate));
				json_object_set_new(lf, "wave", json_integer(s.lfo[e].wave));
				json_object_set_new(lf, "dest", json_integer(s.lfo[e].dest));
				json_object_set_new(lf, "amount", json_real(s.lfo[e].amount));
				json_object_set_new(lf, "fade", json_real(s.lfo[e].fade));
				json_object_set_new(o, e == 0 ? "lfo1" : "lfo2", lf);
			}
			json_t* vb = json_object();
			json_object_set_new(vb, "rate", json_real(s.vibRate));
			json_object_set_new(vb, "depth", json_real(s.vibDepth));
			json_object_set_new(vb, "envA", json_real(s.vibEnvA));
			json_object_set_new(vb, "envD", json_real(s.vibEnvD));
			json_object_set_new(o, "vib", vb);
			json_t* ab = json_object();
			json_object_set_new(ab, "depth", json_real(s.autobendDepth));
			json_object_set_new(ab, "decay", json_real(s.autobendDecay));
			json_object_set_new(o, "autobend", ab);
			json_object_set_new(o, "pan", json_real(s.pan));
			json_t* sendsJ = json_array();
			for (int i = 0; i < 3; i++) json_array_append_new(sendsJ, json_real(s.sends[i]));
			json_object_set_new(o, "sends", sendsJ);
			json_t* acJ = json_array();
			for (int i = 0; i < 3; i++) {
				json_t* one = json_object();
				json_object_set_new(one, "dest", json_integer(s.assignDest[i]));
				json_object_set_new(one, "amount", json_real(s.assignAmt[i]));
				json_array_append_new(acJ, one);
			}
			json_object_set_new(o, "assignCv", acJ);
			json_t* extJ = json_object();
			json_object_set_new(extJ, "f1", json_real(s.extAmt[0]));
			json_object_set_new(extJ, "drive", json_real(s.extAmt[1]));
			json_object_set_new(extJ, "wave", json_real(s.extAmt[2]));
			json_object_set_new(o, "extCvAmt", extJ);
			json_array_append_new(arr, o);
		}
		json_object_set_new(rootJ, "voices", arr);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		Module::dataFromJson(rootJ);
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		for (int v = 0; v < 4; v++)
			initVoiceDefaults(voice[v]);
		json_t* arr = rootJ ? json_object_get(rootJ, "voices") : nullptr;
		if (arr && json_is_array(arr)) {
			auto num = [](json_t* obj, const char* key, float fallback) {
				if (!obj || !json_is_object(obj)) return fallback;
				json_t* val = json_object_get(obj, key);
				if (val && json_is_number(val)) {
					float f = (float) json_number_value(val);
					return std::isfinite(f) ? f : fallback;
				}
				return fallback;
			};
			for (int v = 0; v < 4 && v < (int) json_array_size(arr); v++) {
				json_t* o = json_array_get(arr, v);
				if (!o || !json_is_object(o))
					continue;
				VoiceSettings& s = voice[v];
				for (int oi = 0; oi < 2; oi++) {
					json_t* oo = json_object_get(o, oi == 0 ? "osc1" : "osc2");
					s.osc[oi].wave = aqClampi((int) std::round(num(oo, "wave", (float) s.osc[oi].wave)), 0, 4);
					s.osc[oi].sub = aqClampi((int) std::round(num(oo, "sub", (float) s.osc[oi].sub)), 0, 4);
					s.osc[oi].pw = aqClamp01(num(oo, "pw", s.osc[oi].pw));
					s.osc[oi].tune = aqClamp01(num(oo, "tune", s.osc[oi].tune));
					s.osc[oi].fine = aqClamp01(num(oo, "fine", s.osc[oi].fine));
					s.osc[oi].detune = aqClamp01(num(oo, "detune", s.osc[oi].detune));
					s.osc[oi].level = aqClamp01(num(oo, "level", s.osc[oi].level));
					s.osc[oi].pwmRate = aqClamp01(num(oo, "pwmRate", s.osc[oi].pwmRate));
					s.osc[oi].pwmDepth = aqClamp01(num(oo, "pwmDepth", s.osc[oi].pwmDepth));
					s.osc[oi].keytrack = num(oo, "keytrack", s.osc[oi].keytrack ? 1.f : 0.f) > 0.5f;
				}
				json_t* nz = json_object_get(o, "noise");
				s.noiseLevel = aqClamp01(num(nz, "level", s.noiseLevel));
				s.noiseFadeA = aqClamp01(num(nz, "fadeA", s.noiseFadeA));
				s.noiseFadeD = aqClamp01(num(nz, "fadeD", s.noiseFadeD));
				s.syncAmt = aqClamp01(num(o, "syncAmt", s.syncAmt));
				s.amDepth = aqClamp01(num(o, "amDepth", s.amDepth));
				json_t* f1 = json_object_get(o, "f1");
				s.f1Freq = aqClamp01(num(f1, "freq", s.f1Freq));
				s.f1Res = aqClamp01(num(f1, "res", s.f1Res));
				s.f1Keytrack = num(f1, "keytrack", s.f1Keytrack);
				if (s.f1Keytrack < 0.25f) s.f1Keytrack = 0.f; else if (s.f1Keytrack < 0.75f) s.f1Keytrack = 0.5f; else s.f1Keytrack = 1.f;
				s.drive = aqClamp01(num(o, "drive", s.drive));
				json_t* f2 = json_object_get(o, "f2");
				s.f2Freq = aqClamp01(num(f2, "freq", s.f2Freq));
				s.f2Res = aqClamp01(num(f2, "res", s.f2Res));
				s.f2Keytrack = num(f2, "keytrack", s.f2Keytrack);
				if (s.f2Keytrack < 0.25f) s.f2Keytrack = 0.f; else if (s.f2Keytrack < 0.75f) s.f2Keytrack = 0.5f; else s.f2Keytrack = 1.f;
				s.f2Mode = aqClampi((int) std::round(num(f2, "mode", (float) s.f2Mode)), 0, 5);
				json_t* ae = json_object_get(o, "ampEnv");
				s.ampA = aqClamp01(num(ae, "a", s.ampA));
				s.ampD = aqClamp01(num(ae, "d", s.ampD));
				s.ampS = aqClamp01(num(ae, "s", s.ampS));
				s.ampR = aqClamp01(num(ae, "r", s.ampR));
				for (int e = 0; e < 2; e++) {
					json_t* ev = json_object_get(o, e == 0 ? "env1" : "env2");
					s.env[e].a = aqClamp01(num(ev, "a", s.env[e].a));
					s.env[e].d = aqClamp01(num(ev, "d", s.env[e].d));
					s.env[e].s = aqClamp01(num(ev, "s", s.env[e].s));
					s.env[e].r = aqClamp01(num(ev, "r", s.env[e].r));
					s.env[e].dest = aqClampi((int) std::round(num(ev, "dest", (float) s.env[e].dest)), 0, 15);
					s.env[e].amount = aqClampf(num(ev, "amount", s.env[e].amount), -1.f, 1.f);
					json_t* lf = json_object_get(o, e == 0 ? "lfo1" : "lfo2");
					s.lfo[e].rate = aqClamp01(num(lf, "rate", s.lfo[e].rate));
					s.lfo[e].wave = aqClampi((int) std::round(num(lf, "wave", (float) s.lfo[e].wave)), 0, 7);
					s.lfo[e].dest = aqClampi((int) std::round(num(lf, "dest", (float) s.lfo[e].dest)), 0, 15);
					s.lfo[e].amount = aqClampf(num(lf, "amount", s.lfo[e].amount), -1.f, 1.f);
					s.lfo[e].fade = aqClamp01(num(lf, "fade", s.lfo[e].fade));
				}
				json_t* vb = json_object_get(o, "vib");
				s.vibRate = aqClamp01(num(vb, "rate", s.vibRate));
				s.vibDepth = aqClamp01(num(vb, "depth", s.vibDepth));
				s.vibEnvA = aqClamp01(num(vb, "envA", s.vibEnvA));
				s.vibEnvD = aqClamp01(num(vb, "envD", s.vibEnvD));
				json_t* ab = json_object_get(o, "autobend");
				s.autobendDepth = aqClamp01(num(ab, "depth", s.autobendDepth));
				s.autobendDecay = aqClamp01(num(ab, "decay", s.autobendDecay));
				s.pan = aqClamp01(num(o, "pan", s.pan));
				json_t* sendsJ = json_object_get(o, "sends");
				if (sendsJ && json_is_array(sendsJ)) {
					for (int i = 0; i < 3 && i < (int) json_array_size(sendsJ); i++) {
						json_t* val = json_array_get(sendsJ, i);
						if (val && json_is_number(val))
							s.sends[i] = aqClamp01((float) json_number_value(val));
					}
				}
				json_t* acJ = json_object_get(o, "assignCv");
				if (acJ && json_is_array(acJ)) {
					for (int i = 0; i < 3 && i < (int) json_array_size(acJ); i++) {
						json_t* one = json_array_get(acJ, i);
						s.assignDest[i] = aqClampi((int) std::round(num(one, "dest", (float) s.assignDest[i])), 0, 23);
						s.assignAmt[i] = aqClampf(num(one, "amount", s.assignAmt[i]), -1.f, 1.f);
					}
				}
				json_t* extJ = json_object_get(o, "extCvAmt");
				s.extAmt[0] = aqClampf(num(extJ, "f1", s.extAmt[0]), -1.f, 1.f);
				s.extAmt[1] = aqClampf(num(extJ, "drive", s.extAmt[1]), -1.f, 1.f);
				s.extAmt[2] = aqClampf(num(extJ, "wave", s.extAmt[2]), -1.f, 1.f);
			}
		}
		curVoice = aqClampi((int) std::round(params[VOICE_SELECTOR_PARAM].getValue()), 0, 4);
		curSection = aqClampi((int) std::round(params[SECTION_SELECTOR_PARAM].getValue()), 0, 11);
		lastVoice = -1;
		lastSection = -1;
		loadPool(curVoice < 4 ? curVoice : 0, curSection);
		for (int v = 0; v < 4; v++)
			for (int f = 0; f < FIELD_COUNT; f++)
				effField[v][f] = getField(v, f, curSection == 1 ? 1 : 0);
		resetEngineStates();
	}


	static float segInc(float sec, float sr) {
		float t = std::max(sec, 0.001f);
		return 1.f - std::exp(-4.f / (t * std::max(sr, 1.f)));
	}
	static int segSamples(float sec, float sr) {
		return std::max(1, (int) std::round(std::max(sec, 0.001f) * sr));
	}
	float envStep(EnvState& e, bool gate, bool rise, float aS, float dS, float sus, float rS, float sr) {
		if (rise) {
			e.stage = 1;
			e.seg = 0;
		} else if (!gate && e.stage >= 1 && e.stage <= 3) {
			e.stage = 4;
			e.seg = 0;
		}
		float level = e.level;
		switch (e.stage) {
			case 1: {
				float c = segInc(aS, sr);
				level += (1.f - level) * c;
				if (++e.seg >= segSamples(aS, sr) || level >= 0.999f) { level = 1.f; e.stage = 2; e.seg = 0; }
				break;
			}
			case 2: {
				float c = segInc(dS, sr);
				level += (sus - level) * c;
				if (++e.seg >= segSamples(dS, sr) || std::fabs(level - sus) < 0.001f) { level = sus; e.stage = 3; e.seg = 0; }
				break;
			}
			case 3: level = sus; break;
			case 4: {
				float c = segInc(rS, sr);
				level += (0.f - level) * c;
				if (level <= 0.00001f) { level = 0.f; e.stage = 0; e.seg = 0; }
				break;
			}
			default: level = 0.f; break;
		}
		e.level = aqClamp01(aqSan(level));
		return e.level;
	}

	float ladderStep(VoiceState& st, float in, float hz, float res01, float sr) {
		double f = 2.0 * std::sin(3.14159265359 * (double) aqClampf(hz, 1.f, sr * 0.45f) / (double) sr);
		f = aqClampf((float) f, 0.f, 1.f);
		double k = (double) aqClamp01(res01) * 4.0;
		double x = (double) aqSan(in) - k * (double) st.f1s[3];
		st.f1s[0] += (float) (f * (std::tanh(x) - (double) st.f1s[0]));
		st.f1s[1] += (float) (f * ((double) st.f1s[0] - (double) st.f1s[1]));
		st.f1s[2] += (float) (f * ((double) st.f1s[1] - (double) st.f1s[2]));
		st.f1s[3] += (float) (f * ((double) st.f1s[2] - (double) st.f1s[3]));
		float out = aqSan(st.f1s[3]);
		st.f1OutPrev = out;
		return out;
	}

	float svfStep(VoiceState& st, float in, float hz, float res01, float sr, int mode) {
		double f = 2.0 * std::sin(3.14159265359 * (double) aqClampf(hz, 1.f, sr * 0.45f) / (double) sr);
		f = aqClampf((float) f, 0.f, 0.99f);
		double q = aqClampf(1.f - res01 * 0.95f, 0.05, 1.0);
		double x = (double) aqSan(in);
		double low = (double) st.svfLow + f * (double) st.svfBand;
		double high = x - low - q * (double) st.svfBand;
		double band = (double) st.svfBand + f * high;
		double notch = high + low;
		double peak = low - high;
		st.svfLow = (float) aqSan(low);
		st.svfBand = (float) aqSan(band);
		st.hp1State += (float) (f * (x - (double) st.hp1State));
		st.hp1State = aqSan(st.hp1State);
		double hp1 = x - (double) st.hp1State;
		float out = 0.f;
		switch (mode) {
			case 1: out = (float) (band * 2.0); break;
			case 2: out = (float) hp1; break;
			case 3: out = (float) high; break;
			case 4: out = (float) notch; break;
			case 5: out = (float) peak; break;
			default: out = (float) low; break;
		}
		return aqSan(out);
	}

	float oscWaveValue(int wave, float p, float dt, float pw, float fdbk, VoiceState& st, int oscIdx) {
		float m = aqClamp01(pw);
		switch (wave) {
			case 0: { // Saw: default (mid PW) is a real saw; upper PW morphs saw -> sine
				float saw = aqSawBlepped(p, dt);
				float sine = aqSineStart(p);
				if (m <= 0.5f)
					return saw;
				float a = (m - 0.5f) * 2.f;
				return saw * (1.f - a) + sine * a;
			}
			case 1: { // Transistor Pulse: blepped square softened by one-pole
				float duty = 0.05f + 0.9f * m;
				float x = aqSquareBlepped(p, dt, duty);
				st.tpState[oscIdx] += 0.35f * (x - st.tpState[oscIdx]);
				return st.tpState[oscIdx];
			}
			case 2: { // Pulse
				float duty = 0.05f + 0.9f * m;
				return aqSquareBlepped(p, dt, duty);
			}
			case 3: { // Triangle: default (mid PW) is a real triangle; upper PW morphs triangle -> sine
				float tri = aqTri(p);
				float sine = aqSineStart(p);
				if (m <= 0.5f)
					return tri;
				float a = (m - 0.5f) * 2.f;
				return tri * (1.f - a) + sine * a;
			}
			default: return fdbk; // FDBK
		}
	}

	std::vector<int> sectionFields(int sec) {
		std::vector<int> out;
		for (int kind = 0; kind < 3; kind++) {
			int maxSlot = kind == 0 ? 7 : (kind == 1 ? 3 : 1);
			for (int slot = 1; slot <= maxSlot; slot++) {
				int f = poolField(sec, kind, slot);
				if (f >= 0 && std::find(out.begin(), out.end(), f) == out.end())
					out.push_back(f);
			}
		}
		return out;
	}

	float defaultFieldValue(int field, int oscIdx) {
		VoiceSettings d;
		initVoiceDefaults(d);
		return getFieldS(d, field, oscIdx);
	}

	void copySection(int srcV, int dstV, int sec) {
		int oi = sec == 1 ? 1 : 0;
		for (int f : sectionFields(sec))
			setField(dstV, f, getField(srcV, f, oi), oi);
	}

	bool fieldIsSelectorOrSwitch(int f) {
		switch (f) {
			case F_WAVE: case F_SUB: case F_KEYTRACK: case F_F2_MODE:
			case F_ENV1_DEST: case F_ENV2_DEST: case F_LFO1_WAVE: case F_LFO1_DEST:
			case F_LFO2_WAVE: case F_LFO2_DEST: case F_ACV1_DEST: case F_ACV2_DEST: case F_ACV3_DEST:
				return true;
			default: return false;
		}
	}

	void randomizeSection() {
		std::mt19937& rng = lfoRng;
		std::uniform_real_distribution<float> dist(0.f, 1.f);
		int oi = curSection == 1 ? 1 : 0;
		for (int f : sectionFields(curSection)) {
			if (fieldIsSelectorOrSwitch(f))
				continue;
			if (curVoice < 4) {
				setField(curVoice, f, dist(rng), oi);
			} else {
				for (int v = 0; v < 4; v++)
					setField(v, f, dist(rng), oi);
			}
		}
	}

	void resetSection() {
		int oi = curSection == 1 ? 1 : 0;
		for (int f : sectionFields(curSection)) {
			float dflt = defaultFieldValue(f, oi);
			if (curVoice < 4) {
				setField(curVoice, f, dflt, oi);
			} else {
				for (int v = 0; v < 4; v++)
					setField(v, f, dflt, oi);
			}
		}
	}

	void process(const ProcessArgs& args) override {
		std::lock_guard<std::recursive_mutex> lock(dataMutex);
		float sr = args.sampleRate > 0.f ? args.sampleRate : 44100.f;
		syncEditor();

		float masterTune = aqSan(params[MASTER_TUNE_PARAM].getValue());
		float masterFine = aqSan(params[MASTER_FINE_PARAM].getValue());
		float masterLevel = aqClampf(aqSan(params[MASTER_LEVEL_PARAM].getValue()), 0.f, 2.f);

		int pitchCh = inputs[POLY_PITCH_INPUT].isConnected() ? aqClampi(inputs[POLY_PITCH_INPUT].getChannels(), 0, 16) : 0;
		int gateCh = inputs[POLY_GATE_INPUT].isConnected() ? aqClampi(inputs[POLY_GATE_INPUT].getChannels(), 0, 16) : 0;
		for (int ch = 0; ch < 16; ch++) {
			float v = (ch < gateCh) ? aqSan(inputs[POLY_GATE_INPUT].getVoltage(ch)) : 0.f;
			polyGateEdgeArr[ch] = polyGateTrig[ch].process(v);
			polyGateHighArr[ch] = polyGateTrig[ch].isHigh();
		}
		auto monoActive = [&](int v) {
			int base = 2 + v * 8;
			return inputs[base + 0].isConnected() || inputs[base + 1].isConnected();
		};
		// Free finished/mono-taken-over assignments.
		for (int v = 0; v < 4; v++) {
			if (voiceChannel[v] < 0)
				continue;
			int ch = voiceChannel[v];
			if (monoActive(v) || (ch >= 0 && ch < 16 && !polyGateHighArr[ch] && vstate[v].ampEnv.stage == 0))
				voiceChannel[v] = -1;
		}
		// Allocate rising channels lowest-free, steal earliest started.
		for (int ch = 0; ch < 16; ch++) {
			if (!polyGateEdgeArr[ch])
				continue;
			int chosen = -1;
			for (int v = 0; v < 4; v++) {
				if (!monoActive(v) && voiceChannel[v] < 0) {
					chosen = v;
					break;
				}
			}
			if (chosen < 0) {
				uint64_t best = UINT64_MAX;
				for (int v = 0; v < 4; v++) {
					if (!monoActive(v) && voiceChannel[v] >= 0 && voiceStart[v] < best) {
						best = voiceStart[v];
						chosen = v;
					}
				}
			}
			if (chosen >= 0) {
				voiceChannel[chosen] = ch;
				voiceStart[chosen] = ++allocCounter;
				vstate[chosen].pendingTrigger = true;
			}
		}

		float mainL = 0.f, mainR = 0.f;
		float sendL[3] = {0.f, 0.f, 0.f}, sendR[3] = {0.f, 0.f, 0.f};

		for (int v = 0; v < 4; v++) {
			VoiceSettings& S = voice[v];
			VoiceState& st = vstate[v];
			int baseIn = 2 + v * 8;
			bool mono = monoActive(v);
			float pitchVolts = 0.f;
			bool gateHigh = false;
			bool rise = false;
			if (mono) {
				bool pConn = inputs[baseIn + 0].isConnected();
				bool gConn = inputs[baseIn + 1].isConnected();
				pitchVolts = pConn ? aqSan(inputs[baseIn + 0].getVoltage(0)) : 0.f;
				gateHigh = gConn ? (aqSan(inputs[baseIn + 1].getVoltage(0)) >= 1.f) : pConn;
				rise = gateHigh && !st.prevGate;
				st.prevGate = gateHigh;
				voiceChannel[v] = -1;
			} else if (voiceChannel[v] >= 0) {
				int ch = voiceChannel[v];
				pitchVolts = (ch < pitchCh) ? aqSan(inputs[POLY_PITCH_INPUT].getVoltage(ch)) : 0.f;
				gateHigh = (ch < 16) ? polyGateHighArr[ch] : false;
				rise = st.pendingTrigger;
			} else {
				if (st.ampEnv.stage == 0) {
					outputs[v].setVoltage(0.f);
					continue;
				}
			}
			if (st.pendingTrigger) {
				rise = true;
				st.pendingTrigger = false;
			}
			bool active = gateHigh || st.ampEnv.stage > 0;
			if (!active && !rise) {
				outputs[v].setVoltage(0.f);
				continue;
			}
			if (rise) {
				st.ampEnv.trigger();
				st.env1.trigger();
				st.env2.trigger();
				st.vibEnv.trigger();
				st.noiseEnv.trigger();
				st.autobendVal = 1.f;
				st.lfoFadeMul[0] = st.lfoFadeMul[1] = 0.f;
				// Reset filter state on retrigger to avoid stale-state pops/clicks.
				st.f1s[0] = st.f1s[1] = st.f1s[2] = st.f1s[3] = 0.f;
				st.f1OutPrev = 0.f;
				st.svfLow = 0.f;
				st.svfBand = 0.f;
				st.hp1State = 0.f;
			}

			// Assignable CV contributions (destinations 0..23).
			auto cvIn = [&](int idx) {
				int id = baseIn + 5 + idx;
				return inputs[id].isConnected() ? aqSan(inputs[id].getVoltage(0)) : 0.f;
			};
			float cvDest[24] = {};
			for (int i = 0; i < 3; i++) {
				float c = aqClampf(cvIn(i), -10.f, 10.f) / 10.f * S.assignAmt[i];
				int d = aqClampi(S.assignDest[i], 0, 23);
				cvDest[d] += c;
			}
			auto effTime = [&](float baseFrac, int cvd) { return aqTimeSec(aqClamp01(baseFrac + cvDest[cvd])); };
			auto effRateHz = [&](float baseFrac, int cvd, float mn, float mx) {
				return aqFromLogFrac(aqClamp01(baseFrac + cvDest[cvd]), mn, mx);
			};

			float ampLev = envStep(st.ampEnv, gateHigh, rise, effTime(S.ampA, 8), effTime(S.ampD, 9), aqClamp01(S.ampS + cvDest[10]), effTime(S.ampR, 11), sr);
			float env1Out = envStep(st.env1, gateHigh, rise, effTime(S.env[0].a, 0), effTime(S.env[0].d, 1), aqClamp01(S.env[0].s + cvDest[2]), effTime(S.env[0].r, 3), sr);
			float env2Out = envStep(st.env2, gateHigh, rise, effTime(S.env[1].a, 4), effTime(S.env[1].d, 5), aqClamp01(S.env[1].s + cvDest[6]), effTime(S.env[1].r, 7), sr);
			float vibEnvOut = envStep(st.vibEnv, gateHigh, rise, effTime(S.vibEnvA, 23), effTime(S.vibEnvD, 23), 0.f, effTime(S.vibEnvD, 23), sr);
			float noiseEnvOut = envStep(st.noiseEnv, gateHigh, rise, effTime(S.noiseFadeA, 19), effTime(S.noiseFadeD, 20), 1.f, effTime(S.noiseFadeD, 20), sr);
			{
				float dec = effTime(S.autobendDecay, 21);
				float c = std::exp(-1.f / std::max(dec, 0.001f) / sr);
				st.autobendVal *= c;
			}
			float lfoOut[2] = {0.f, 0.f};
			for (int li = 0; li < 2; li++) {
				float fadeSec = aqFromLogFrac(aqClamp01(S.lfo[li].fade + cvDest[13 + li * 2]), 0.001f, 30.f);
				float fc = segInc(fadeSec, sr);
				st.lfoFadeMul[li] += (1.f - st.lfoFadeMul[li]) * fc;
				float rateHz = effRateHz(S.lfo[li].rate, 12 + li * 2, 0.01f, 100.f);
				int wave = aqClampi(S.lfo[li].wave, 0, 7);
				if (wave == 6 || wave == 7) {
					float prev = st.lfoPhase[li];
					st.lfoPhase[li] += rateHz / sr;
					if (st.lfoPhase[li] >= 1.f) {
						st.lfoPhase[li] -= std::floor(st.lfoPhase[li]);
						st.lfoRandHold[li] = std::uniform_real_distribution<float>(-1.f, 1.f)(lfoRng);
					}
					(void) prev;
					if (wave == 6) {
						lfoOut[li] = st.lfoRandHold[li];
					} else {
						float tc = segInc(1.f / std::max(rateHz, 0.01f), sr);
						st.lfoRandSmooth[li] += (st.lfoRandHold[li] - st.lfoRandSmooth[li]) * tc;
						lfoOut[li] = st.lfoRandSmooth[li];
					}
				} else {
					st.lfoPhase[li] += rateHz / sr;
					st.lfoPhase[li] -= std::floor(st.lfoPhase[li]);
					float p = st.lfoPhase[li];
					switch (wave) {
						case 0: lfoOut[li] = std::sin(6.28318530718f * p); break;
						case 1: lfoOut[li] = aqTri(p); break;
						case 2: lfoOut[li] = 2.f * p - 1.f; break;
						case 3: lfoOut[li] = p < 0.5f ? 1.f : -1.f; break;
						case 4: lfoOut[li] = p < 0.25f ? 1.f : -1.f; break;
						default: lfoOut[li] = 1.f - 2.f * p; break;
					}
				}
				lfoOut[li] *= st.lfoFadeMul[li];
			}

			float destSum[16] = {};
			destSum[aqClampi(S.env[0].dest, 0, 15)] += env1Out * S.env[0].amount;
			destSum[aqClampi(S.env[1].dest, 0, 15)] += env2Out * S.env[1].amount;
			destSum[aqClampi(S.lfo[0].dest, 0, 15)] += lfoOut[0] * S.lfo[0].amount;
			destSum[aqClampi(S.lfo[1].dest, 0, 15)] += lfoOut[1] * S.lfo[1].amount;

			float f1CvC = S.extAmt[0] * aqClampf(aqSan(inputs[baseIn + 2].isConnected() ? inputs[baseIn + 2].getVoltage(0) : 0.f), -10.f, 10.f) / 10.f;
			float driveCvC = S.extAmt[1] * aqClampf(aqSan(inputs[baseIn + 3].isConnected() ? inputs[baseIn + 3].getVoltage(0) : 0.f), -10.f, 10.f) / 10.f;
			float waveCvC = S.extAmt[2] * aqClampf(aqSan(inputs[baseIn + 4].isConnected() ? inputs[baseIn + 4].getVoltage(0) : 0.f), -10.f, 10.f) / 10.f;

			float vibRateHz = effRateHz(S.vibRate, 16, 0.1f, 20.f);
			st.vibPhase += vibRateHz / sr;
			st.vibPhase -= std::floor(st.vibPhase);
			float vibCents = std::sin(6.28318530718f * st.vibPhase) * aqClamp01(S.vibDepth + cvDest[22]) * 100.f * vibEnvOut;
			float bendCents = st.autobendVal * aqClampf((S.autobendDepth * 2.f - 1.f) + cvDest[21], -1.f, 1.f) * 1200.f;

			float noteSemi = pitchVolts * 12.f + masterTune;
			float oscSig[2] = {0.f, 0.f};
			float oscInc[2] = {0.f, 0.f};
			for (int o = 0; o < 2; o++) {
				float tuneSemi = (float) std::round(aqClamp01(S.osc[o].tune) * 48.f - 24.f);
				float fineSemi = (aqClamp01(S.osc[o].fine) * 200.f - 100.f) / 100.f;
				float pitchDestSemi = destSum[o == 0 ? 0 : 2] * 12.f;
				float semis = masterTune + masterFine / 100.f + tuneSemi + fineSemi + pitchDestSemi + vibCents / 100.f + bendCents / 100.f;
				if (S.osc[o].keytrack)
					semis += pitchVolts * 12.f;
				float detHz = aqClamp01(S.osc[o].detune) * 200.f - 100.f;
				double freq = 261.6255653 * std::pow(2.0, (double) semis / 12.0) + (double) detHz;
				freq = freq < 0.01 ? 0.01 : (freq > 0.45 * (double) sr ? 0.45 * (double) sr : freq);
				if (!std::isfinite(freq)) freq = 261.6255653;
				oscInc[o] = (float) (freq / (double) sr);
				effField[v][o == 0 ? F_TUNE : F_TUNE] = aqClamp01((semis + 24.f) / 48.f);
				float pwmHz = effRateHz(S.osc[o].pwmRate, 17 + o, 0.01f, 20.f);
				st.pwmPhase[o] += pwmHz / sr;
				st.pwmPhase[o] -= std::floor(st.pwmPhase[o]);
				float pwmOut = std::sin(6.28318530718f * st.pwmPhase[o]);
				float pwEff = aqClamp01(S.osc[o].pw + pwmOut * S.osc[o].pwmDepth * 0.5f + waveCvC + destSum[o == 0 ? 1 : 3]);
				effField[v][F_PW] = pwEff;
				effField[v][F_PWM_RATE] = aqClamp01(S.osc[o].pwmRate + cvDest[17 + o]);
			}
			// Sync pull Osc2 toward Osc1, then evaluate waveforms.
			{
				double diff = st.ph[0] - st.ph[1];
				diff -= std::floor(diff + 0.5);
				st.ph[1] += diff * (double) S.syncAmt;
				st.ph[1] -= std::floor(st.ph[1]);
			}
			float subGain = aqClamp01(1.f + destSum[10]);
			for (int o = 0; o < 2; o++) {
				float pwEff = effField[v][F_PW];
				float main1 = oscWaveValue(S.osc[o].wave, (float) st.ph[o], oscInc[o], pwEff, st.f1OutPrev, st, o);
				oscSig[o] = main1;
			}
			if (S.amDepth > 0.f)
				oscSig[0] *= (1.f - S.amDepth + S.amDepth * oscSig[1]);
			float mix = 0.f;
			for (int o = 0; o < 2; o++) {
				float subSig = 0.f;
				int subType = S.osc[o].sub;
				if (subType > 0) {
					double ratio = subType == 1 ? 0.5 : (subType == 2 || subType == 3 ? 0.25 : (2.0 / 3.0));
					float duty = subType == 3 ? 0.25f : (subType == 4 ? 0.33f : 0.5f);
					st.subPh[o] += (double) oscInc[o] * ratio;
					st.subPh[o] -= std::floor(st.subPh[o]);
					subSig = aqSquareBlepped((float) st.subPh[o], oscInc[o] * (float) ratio, duty);
				}
				mix += (oscSig[o] + subSig * subGain) * S.osc[o].level;
				st.ph[o] += (double) oscInc[o];
				st.ph[o] -= std::floor(st.ph[o]);
			}
			{
				float nw = std::uniform_real_distribution<float>(-1.f, 1.f)(noiseRng);
				st.noiseLp += 0.35f * (nw - st.noiseLp);
				float noiseEff = aqClamp01(S.noiseLevel + destSum[9]);
				effField[v][F_NOISE_LEVEL] = noiseEff;
				mix += st.noiseLp * noiseEff * noiseEnvOut;
			}
			float f1Frac = aqClamp01(S.f1Freq + destSum[4] + f1CvC);
			float f1Hz = aqFromLogFrac(f1Frac, 20.f, 12000.f) * std::pow(2.f, S.f1Keytrack * noteSemi / 12.f);
			float f1Res = aqClamp01(S.f1Res + destSum[5]);
			effField[v][F_F1_FREQ] = f1Frac;
			effField[v][F_F1_RES] = f1Res;
			float f1Out = ladderStep(st, mix * 0.7f, f1Hz, f1Res, sr);
			float driveEff = aqClamp01(S.drive + destSum[8] + driveCvC);
			effField[v][F_DRIVE] = driveEff;
			float drvIn = f1Out * (1.f + driveEff * 6.f);
			float drvOut = std::tanh(drvIn) / (1.f + driveEff * 1.5f);
			float f2Frac = aqClamp01(S.f2Freq + destSum[6]);
			float f2Hz = aqFromLogFrac(f2Frac, 20.f, 12000.f) * std::pow(2.f, S.f2Keytrack * noteSemi / 12.f);
			float f2Res = aqClamp01(S.f2Res + destSum[7]);
			effField[v][F_F2_FREQ] = f2Frac;
			effField[v][F_F2_RES] = f2Res;
			float f2Out = svfStep(st, drvOut, f2Hz, f2Res, sr, aqClampi(S.f2Mode, 0, 5));
			float ampMult = aqClamp01(1.f + destSum[11]);
			float sig = aqSan(f2Out * ampLev * ampMult * 5.f);
			float panEff = aqClamp01(S.pan + destSum[12]);
			effField[v][F_PAN] = panEff;
			float panVal = panEff * 2.f - 1.f;
			float ang = (panVal + 1.f) * 0.78539816339f;
			float gl = std::cos(ang), gr = std::sin(ang);
			outputs[v].setVoltage(aqSan(sig));
			mainL += sig * gl;
			mainR += sig * gr;
			for (int i = 0; i < 3; i++) {
				float se = aqClamp01(S.sends[i] + destSum[13 + i]);
				effField[v][i == 0 ? F_CHORUS_SEND : (i == 1 ? F_DELAY_SEND : F_REVERB_SEND)] = se;
				sendL[i] += sig * gl * se;
				sendR[i] += sig * gr * se;
			}
			effField[v][F_AMP_A] = aqClamp01(S.ampA + cvDest[8]);
			effField[v][F_AMP_D] = aqClamp01(S.ampD + cvDest[9]);
			effField[v][F_AMP_S] = aqClamp01(S.ampS + cvDest[10]);
			effField[v][F_AMP_R] = aqClamp01(S.ampR + cvDest[11]);
			effField[v][F_ENV1_A] = aqClamp01(S.env[0].a + cvDest[0]);
			effField[v][F_ENV1_D] = aqClamp01(S.env[0].d + cvDest[1]);
			effField[v][F_ENV1_S] = aqClamp01(S.env[0].s + cvDest[2]);
			effField[v][F_ENV1_R] = aqClamp01(S.env[0].r + cvDest[3]);
			effField[v][F_ENV2_A] = aqClamp01(S.env[1].a + cvDest[4]);
			effField[v][F_ENV2_D] = aqClamp01(S.env[1].d + cvDest[5]);
			effField[v][F_ENV2_S] = aqClamp01(S.env[1].s + cvDest[6]);
			effField[v][F_ENV2_R] = aqClamp01(S.env[1].r + cvDest[7]);
			effField[v][F_LFO1_RATE] = aqClamp01(S.lfo[0].rate + cvDest[12]);
			effField[v][F_LFO2_RATE] = aqClamp01(S.lfo[1].rate + cvDest[14]);
			effField[v][F_VIB_RATE] = aqClamp01(S.vibRate + cvDest[16]);
			effField[v][F_NOISE_FADE_A] = aqClamp01(S.noiseFadeA + cvDest[19]);
			effField[v][F_NOISE_FADE_D] = aqClamp01(S.noiseFadeD + cvDest[20]);
		}

		float mL = aqSan(mainL * masterLevel), mR = aqSan(mainR * masterLevel);
		mL = mL < -10.f ? -10.f : (mL > 10.f ? 10.f : mL);
		mR = mR < -10.f ? -10.f : (mR > 10.f ? 10.f : mR);
		outputs[MAIN_LEFT_OUTPUT].setVoltage(mL);
		outputs[MAIN_RIGHT_OUTPUT].setVoltage(mR);
		auto setPair = [&](int li, int ri, float L, float R) {
			bool lc = outputs[li].isConnected();
			bool rc = outputs[ri].isConnected();
			if (lc && !rc)
				outputs[li].setVoltage(aqClampf(aqSan(L + R), -10.f, 10.f));
			else if (lc)
				outputs[li].setVoltage(aqClampf(aqSan(L), -10.f, 10.f));
			if (rc)
				outputs[ri].setVoltage(aqClampf(aqSan(R), -10.f, 10.f));
		};
		setPair(CHORUS_SEND_LEFT_OUTPUT, CHORUS_SEND_RIGHT_OUTPUT, sendL[0], sendR[0]);
		setPair(DELAY_SEND_LEFT_OUTPUT, DELAY_SEND_RIGHT_OUTPUT, sendL[1], sendR[1]);
		setPair(REVERB_SEND_LEFT_OUTPUT, REVERB_SEND_RIGHT_OUTPUT, sendL[2], sendR[2]);
	}
};

static void withHistoryA(AmazerQuad* m, std::function<void()> fn) {
	json_t* oldJ = m->toJson();
	fn();
	history::ModuleChange* h = new history::ModuleChange;
	h->moduleId = m->id;
	h->oldModuleJ = oldJ;
	h->newModuleJ = m->toJson();
	APP->history->push(h);
}

struct AmazerQuadWidget : ModuleWidget {
	AmazerQuadWidget(AmazerQuad* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/AmazerQuad.svg")));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, box.size.y - RACK_GRID_WIDTH)));

		// Master strip y=40
		addParam(createParamCentered<RoundBlackKnob>(Vec(60.f, 40.f), module, AmazerQuad::MASTER_TUNE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(130.f, 40.f), module, AmazerQuad::MASTER_FINE_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(200.f, 40.f), module, AmazerQuad::MASTER_LEVEL_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(320.f, 40.f), module, AmazerQuad::VOICE_SELECTOR_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(450.f, 40.f), module, AmazerQuad::SECTION_SELECTOR_PARAM));
		addInput(createInputCentered<PJ301MPort>(Vec(530.f, 40.f), module, AmazerQuad::POLY_PITCH_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(590.f, 40.f), module, AmazerQuad::POLY_GATE_INPUT));

		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(55.f, 105.f), module, AmazerQuad::EDITOR_SELECT_1_PARAM));

		// Editor band y=105 (pool slots SEL1..3, SW1, K1..7), then grouped outputs y=148
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(108.f, 105.f), module, AmazerQuad::EDITOR_SELECT_2_PARAM));
		addParam(createParamCentered<RoundBlackSnapKnob>(Vec(161.f, 105.f), module, AmazerQuad::EDITOR_SELECT_3_PARAM));
		addParam(createParamCentered<CKSS>(Vec(214.f, 105.f), module, AmazerQuad::EDITOR_SWITCH_1_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(267.f, 105.f), module, AmazerQuad::EDITOR_KNOB_1_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(320.f, 105.f), module, AmazerQuad::EDITOR_KNOB_2_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(373.f, 105.f), module, AmazerQuad::EDITOR_KNOB_3_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(426.f, 105.f), module, AmazerQuad::EDITOR_KNOB_4_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(479.f, 105.f), module, AmazerQuad::EDITOR_KNOB_5_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(532.f, 105.f), module, AmazerQuad::EDITOR_KNOB_6_PARAM));
		addParam(createParamCentered<RoundBlackKnob>(Vec(585.f, 105.f), module, AmazerQuad::EDITOR_KNOB_7_PARAM));
		addOutput(createOutputCentered<PJ301MPort>(Vec(70.f, 148.f), module, AmazerQuad::MAIN_LEFT_OUTPUT));

		addOutput(createOutputCentered<PJ301MPort>(Vec(144.f, 148.f), module, AmazerQuad::MAIN_RIGHT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(218.f, 148.f), module, AmazerQuad::CHORUS_SEND_LEFT_OUTPUT));

		// Voice jack rows y=195/245/295/345 (creation order = panel order)
		addOutput(createOutputCentered<PJ301MPort>(Vec(292.f, 148.f), module, AmazerQuad::CHORUS_SEND_RIGHT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(366.f, 148.f), module, AmazerQuad::DELAY_SEND_LEFT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(440.f, 148.f), module, AmazerQuad::DELAY_SEND_RIGHT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(514.f, 148.f), module, AmazerQuad::REVERB_SEND_LEFT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(588.f, 148.f), module, AmazerQuad::REVERB_SEND_RIGHT_OUTPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(70.f, 195.f), module, AmazerQuad::OSC1_PITCH_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(130.f, 195.f), module, AmazerQuad::OSC1_GATE_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(190.f, 195.f), module, AmazerQuad::OSC1_F1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(250.f, 195.f), module, AmazerQuad::OSC1_DRIVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(310.f, 195.f), module, AmazerQuad::OSC1_WAVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(370.f, 195.f), module, AmazerQuad::OSC1_ASSIGN1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(430.f, 195.f), module, AmazerQuad::OSC1_ASSIGN2_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(490.f, 195.f), module, AmazerQuad::OSC1_ASSIGN3_CV_INPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(550.f, 195.f), module, AmazerQuad::OSC1_OUTPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(70.f, 245.f), module, AmazerQuad::OSC2_PITCH_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(130.f, 245.f), module, AmazerQuad::OSC2_GATE_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(190.f, 245.f), module, AmazerQuad::OSC2_F1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(250.f, 245.f), module, AmazerQuad::OSC2_DRIVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(310.f, 245.f), module, AmazerQuad::OSC2_WAVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(370.f, 245.f), module, AmazerQuad::OSC2_ASSIGN1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(430.f, 245.f), module, AmazerQuad::OSC2_ASSIGN2_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(490.f, 245.f), module, AmazerQuad::OSC2_ASSIGN3_CV_INPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(550.f, 245.f), module, AmazerQuad::OSC2_OUTPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(70.f, 295.f), module, AmazerQuad::OSC3_PITCH_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(130.f, 295.f), module, AmazerQuad::OSC3_GATE_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(190.f, 295.f), module, AmazerQuad::OSC3_F1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(250.f, 295.f), module, AmazerQuad::OSC3_DRIVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(310.f, 295.f), module, AmazerQuad::OSC3_WAVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(370.f, 295.f), module, AmazerQuad::OSC3_ASSIGN1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(430.f, 295.f), module, AmazerQuad::OSC3_ASSIGN2_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(490.f, 295.f), module, AmazerQuad::OSC3_ASSIGN3_CV_INPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(550.f, 295.f), module, AmazerQuad::OSC3_OUTPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(70.f, 345.f), module, AmazerQuad::OSC4_PITCH_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(130.f, 345.f), module, AmazerQuad::OSC4_GATE_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(190.f, 345.f), module, AmazerQuad::OSC4_F1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(250.f, 345.f), module, AmazerQuad::OSC4_DRIVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(310.f, 345.f), module, AmazerQuad::OSC4_WAVE_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(370.f, 345.f), module, AmazerQuad::OSC4_ASSIGN1_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(430.f, 345.f), module, AmazerQuad::OSC4_ASSIGN2_CV_INPUT));
		addInput(createInputCentered<PJ301MPort>(Vec(490.f, 345.f), module, AmazerQuad::OSC4_ASSIGN3_CV_INPUT));
		addOutput(createOutputCentered<PJ301MPort>(Vec(550.f, 345.f), module, AmazerQuad::OSC4_OUTPUT));
	}

	void step() override {
		ModuleWidget::step();
		if (auto* m = dynamic_cast<AmazerQuad*>(module))
			m->updatePoolNames();
	}

		void onSelectKey(const SelectKeyEvent& e) override {
		if (warriorIsModuleMenuKey(e.key, e.mods, e.action)) {
			createContextMenu();
			e.consume(this);
			return;
		}
		ModuleWidget::onSelectKey(e);
	}
	void onHoverKey(const HoverKeyEvent& e) override {
		if (warriorIsModuleMenuKey(e.key, e.mods, e.action)) {
			createContextMenu();
			e.consume(this);
			return;
		}
		ModuleWidget::onHoverKey(e);
	}

void appendContextMenu(Menu* menu) override {
	try {
		auto* m = dynamic_cast<AmazerQuad*>(module);
		if (!m)
			return;
		menu->addChild(new MenuSeparator);
		int selRaw = (int) std::round(m->params[AmazerQuad::VOICE_SELECTOR_PARAM].getValue());
		int secRaw = (int) std::round(m->params[AmazerQuad::SECTION_SELECTOR_PARAM].getValue());
		int srcVoice = selRaw >= 0 && selRaw < 4 ? selRaw : -1;
		int curSec = secRaw >= 0 && secRaw < 12 ? secRaw : 0;
		if (srcVoice >= 0) {
			menu->addChild(createSubmenuItem("Copy whole voice to...", "", [=](Menu* sub) {
				for (int dst = 0; dst < 4; dst++) {
					if (dst == srcVoice) continue;
					sub->addChild(createMenuItem(string::f("Voice %d", dst + 1), "", [=]() {
						withHistoryA(m, [=]() {
							std::lock_guard<std::recursive_mutex> l(m->dataMutex);
							m->voice[dst] = m->voice[srcVoice];
						});
					}));
				}
			}));
			menu->addChild(createSubmenuItem("Copy current section to...", "", [=](Menu* sub) {
				for (int dst = 0; dst < 4; dst++) {
					if (dst == srcVoice) continue;
					sub->addChild(createMenuItem(string::f("Voice %d", dst + 1), "", [=]() {
						withHistoryA(m, [=]() {
							std::lock_guard<std::recursive_mutex> l(m->dataMutex);
							m->copySection(srcVoice, dst, curSec);
						});
					}));
				}
			}));
		}
		menu->addChild(createMenuItem("Randomize current section", "", [=]() {
			withHistoryA(m, [=]() { m->randomizeSection(); });
			std::lock_guard<std::recursive_mutex> l(m->dataMutex);
			m->loadPool(m->curVoice < 4 ? m->curVoice : 0, m->curSection);
		}));
		menu->addChild(createMenuItem("Reset current section to defaults", "", [=]() {
			withHistoryA(m, [=]() { m->resetSection(); });
			std::lock_guard<std::recursive_mutex> l(m->dataMutex);
			m->loadPool(m->curVoice < 4 ? m->curVoice : 0, m->curSection);
		}));
		} catch (...) {
		// Never throw into Rack menu building (RackAccess catches exceptions).
	}
}
};

Model* modelAmazerQuad = createModel<AmazerQuad, AmazerQuadWidget>("AmazerQuad");
