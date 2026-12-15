#!/usr/bin/env python3
"""Panel/count audit for AmazerQuad (bounds/overlaps/counts/tokens)."""
import itertools, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
cpp = (ROOT / "src" / "AmazerQuad.cpp").read_text()
svg = (ROOT / "res" / "AmazerQuad.svg").read_text()
fail = []
W, H = 660, 380

widgets = []
for lab, x in [("Tune", 60), ("Fine", 130), ("Level", 200), ("Voice", 320), ("Section", 450)]:
    widgets.append((lab, x, 40, 14))
widgets += [("PolyPitch", 530, 40, 11), ("PolyGate", 590, 40, 11)]
for i in range(11):
    widgets.append((f"Ed{i}", 55 + i * 53, 105, 14 if i >= 4 else 11))
for i, lab in enumerate(["MainL", "MainR", "ChorL", "ChorR", "DelayL", "DelayR", "RevL", "RevR"]):
    widgets.append((lab, 70 + i * 74, 148, 11))
for v, y in enumerate([195, 245, 295, 345], 1):
    for lab, x in [("Pitch", 70), ("Gate", 130), ("F1CV", 190), ("DriveCV", 250), ("WaveCV", 310),
                   ("Assign1", 370), ("Assign2", 430), ("Assign3", 490)]:
        widgets.append((f"V{v}{lab}", x, y, 11))
    widgets.append((f"V{v}Out", 550, y, 11))

for lab, x, y, r in widgets:
    if x - r < 0 or x + r > W or y - r < 0 or y + r > H:
        fail.append(f"OOB {lab} ({x},{y}) r{r}")
for a, b in itertools.combinations(widgets, 2):
    if abs(a[1]-b[1]) < a[3]+b[3] and abs(a[2]-b[2]) < a[3]+b[3]:
        fail.append(f"OVERLAP {a[0]} / {b[0]}")

# Creation order in widget code must equal strict panel (y,x) order
# (RackAccess sorts by panel position; native Rack by creation).
pat = re.compile(r"add(?:Param|Input|Output)\(create(?:Param|Input|Output)Centered<[^>]+>\(Vec\((\d+(?:\.\d*)?)f, (\d+(?:\.\d*)?)f\), module, AmazerQuad::(\w+)\)\)")
parsed = [(float(x), float(y), ident) for x, y, ident in pat.findall(cpp)]
if len(parsed) != 62:
    fail.append(f"parsed widget count {len(parsed)} != 62")
keys = [(y, x) for x, y, _i in parsed]
if keys != sorted(keys):
    fail.append("widget creation order is not strict (y,x) panel order")

for tok in ["MASTER_TUNE_PARAM", "VOICE_SELECTOR_PARAM", "SECTION_SELECTOR_PARAM", "EDITOR_KNOB_1_PARAM",
            "EDITOR_SELECT_1_PARAM", "EDITOR_SWITCH_1_PARAM", "POLY_PITCH_INPUT", "OSC4_ASSIGN3_CV_INPUT",
            "REVERB_SEND_RIGHT_OUTPUT", "syncEditor()", "loadPool(", "storePoolToVoice(", "updatePoolNames()",
            "copySection(", "randomizeSection()", "resetSection()", "dataToJson", "dataFromJson"]:
    if tok not in cpp:
        fail.append(f"missing token {tok}")

for lab in ["Tune", "Voice", "Section", "Poly Pitch", "Main L", "Rev R", "Pitch", "Assign 1", "Out"]:
    if lab not in svg:
        fail.append(f"SVG label missing {lab}")

man = json.loads((ROOT / "plugin.json").read_text())
if man.get("version") != "2.0.1" or man.get("slug") != "AmazerQuad":
    fail.append(f"manifest {man.get('slug')} {man.get('version')}")

if fail:
    print("AUDIT FAIL:")
    for f in fail: print(" -", f)
    sys.exit(1)
print(f"AUDIT CLEAN: {len(widgets)} widgets in {W}x{H}, bounds/overlaps/counts/tokens/labels OK")
