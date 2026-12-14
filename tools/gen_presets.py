#!/usr/bin/env python3
"""Generate AmazerQuad factory presets (voices JSON mirroring dataToJson)."""
import copy, json, math, pathlib

def logfrac(v, mn, mx): return max(0.0, min(1.0, math.log(v/mn)/math.log(mx/mn)))
def timefrac(s): return logfrac(s, 0.001, 10.0)

def default_voice():
    osc = lambda: {"wave": 0, "sub": 0, "pw": 0.5, "tune": 0.5, "fine": 0.5, "detune": 0.5,
                   "level": 1.0, "pwmRate": logfrac(0.5, 0.01, 20.0), "pwmDepth": 0.0, "keytrack": 1}
    env = lambda a, d, s, r: {"a": timefrac(a), "d": timefrac(d), "s": s, "r": timefrac(r), "dest": 0, "amount": 1.0}
    lfo = lambda rate, amt: {"rate": logfrac(rate, 0.01, 100.0), "wave": 0, "dest": 0, "amount": amt, "fade": 0.0}
    return {
        "osc1": osc(), "osc2": osc(),
        "noise": {"level": 0.0, "fadeA": timefrac(0.01), "fadeD": timefrac(0.2)},
        "syncAmt": 0.0, "amDepth": 0.0,
        "f1": {"freq": logfrac(800, 20, 12000), "res": 0.1, "keytrack": 1.0},
        "drive": 0.0,
        "f2": {"freq": logfrac(8000, 20, 12000), "res": 0.1, "keytrack": 0.0, "mode": 0},
        "ampEnv": {"a": timefrac(0.005), "d": timefrac(0.1), "s": 0.7, "r": timefrac(0.3)},
        "env1": env(0.01, 0.2, 0.5, 0.3), "env2": env(0.01, 0.2, 0.5, 0.3),
        "lfo1": lfo(1.0, 0.5), "lfo2": lfo(1.0, 0.5),
        "vib": {"rate": logfrac(5, 0.1, 20), "depth": 0.0, "envA": timefrac(0.1), "envD": timefrac(0.5)},
        "autobend": {"depth": 0.5, "decay": timefrac(0.1)},
        "pan": 0.5, "sends": [0.0, 0.0, 0.0],
        "assignCv": [{"dest": 0, "amount": 1.0}, {"dest": 12, "amount": 1.0}, {"dest": 11, "amount": 1.0}],
        "extCvAmt": {"f1": 1.0, "drive": 1.0, "wave": 1.0},
    }

def voices(mutate):
    out = []
    for v in range(4):
        s = default_voice()
        mutate(s, v)
        out.append(s)
    return out

def preset(name, data_voices, master_level=1.0):
    params = []
    defaults = {0: 0.0, 1: 0.0, 2: master_level}
    for pid in range(16):
        params.append({"id": pid, "value": defaults.get(pid, 0.0)})
    doc = {"plugin": "AmazerQuad", "model": "AmazerQuad", "version": "2.0.0",
           "params": params, "data": {"voices": data_voices}}
    outdir = pathlib.Path(__file__).resolve().parent.parent / "presets" / "AmazerQuad"
    outdir.mkdir(parents=True, exist_ok=True)
    (outdir / f"{name}.vcvpreset").write_text(json.dumps(doc, indent=1))
    print("wrote", name)

def pad(s, v):
    s["osc1"].update({"wave": 3, "pw": 0.8})
    s["osc2"].update({"wave": 3, "pw": 0.65, "detune": 0.53})
    s["ampEnv"].update({"a": timefrac(0.4), "d": timefrac(0.5), "s": 0.8, "r": timefrac(1.5)})
    s["f1"].update({"freq": logfrac(900, 20, 12000), "res": 0.25})
    s["sends"] = [0.25, 0.15, 0.45]
    s["pan"] = 0.3 + v * 0.13

def bass(s, v):
    s["osc1"].update({"wave": 0, "sub": 1, "level": 0.9})
    s["osc2"].update({"wave": 0, "sub": 1, "level": 0.5, "tune": 0.5})
    s["f1"].update({"freq": logfrac(300, 20, 12000), "res": 0.35})
    s["drive"] = 0.35
    s["ampEnv"].update({"a": timefrac(0.003), "d": timefrac(0.15), "s": 0.6, "r": timefrac(0.15)})

def lead(s, v):
    s["osc1"].update({"wave": 0, "pw": 0.3})
    s["osc2"].update({"wave": 0, "pw": 0.3, "detune": 0.52})
    s["f1"].update({"freq": logfrac(3500, 20, 12000), "res": 0.3})
    s["drive"] = 0.2
    s["vib"]["depth"] = 0.35
    s["sends"] = [0.15, 0.05, 0.2]

def pluck(s, v):
    s["osc1"].update({"wave": 3, "pw": 0.7})
    s["env1"].update({"a": timefrac(0.002), "d": timefrac(0.25), "s": 0.0, "r": timefrac(0.1), "dest": 4, "amount": 0.8})
    s["ampEnv"].update({"a": timefrac(0.002), "d": timefrac(0.3), "s": 0.15, "r": timefrac(0.2)})

def drone(s, v):
    s["osc1"].update({"wave": 4})
    s["osc2"].update({"wave": 0, "level": 0.4})
    s["f1"].update({"freq": logfrac(200, 20, 12000), "res": 0.85})
    s["ampEnv"].update({"a": timefrac(1.5), "d": timefrac(1.0), "s": 0.9, "r": timefrac(3.0)})
    s["sends"] = [0.1, 0.05, 0.5]

def perc(s, v):
    s["osc1"].update({"wave": 2, "pw": 0.5})
    s["osc2"].update({"wave": 2, "pw": 0.5, "level": 0.3})
    s["noise"]["level"] = 0.4
    s["drive"] = 0.5
    s["ampEnv"].update({"a": timefrac(0.001), "d": timefrac(0.08), "s": 0.0, "r": timefrac(0.05)})

def wide(s, v):
    s["osc1"].update({"wave": 0, "fine": 0.5 + (v - 1.5) * 0.04})
    s["osc2"].update({"wave": 0, "fine": 0.5 + (v - 1.5) * 0.04, "detune": 0.52})
    s["f1"].update({"freq": logfrac(2200, 20, 12000), "res": 0.2})
    s["sends"] = [0.3, 0.1, 0.25]
    s["pan"] = [0.2, 0.4, 0.6, 0.8][v]

preset("Init", voices(lambda s, v: None))
preset("Warm Pad", voices(pad))
preset("Sub Bass", voices(bass))
preset("Bright Lead", voices(lead))
preset("Pluck", voices(pluck))
preset("FDBK Drone", voices(drone))
preset("Percussive", voices(perc))
preset("Wide Poly", voices(wide))
print("done")
