#!/usr/bin/env python3
"""Complete the AmazerQuad jack block + right output strip in creation
order (strict y,x), replacing the partial draft block."""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
p = ROOT / "src" / "AmazerQuad.cpp"
cpp = p.read_text()

start_marker = "\t\t// Jack block voice 1 y=165\n"
start = cpp.index(start_marker)
end_marker = "\t}\n\n\tvoid step() override {"
end = cpp.index(end_marker, start)

lines = []
rows = [
    (165, 1, [("PITCH", 70), ("GATE", 130), ("F1_CV", 190), ("DRIVE_CV", 250), ("WAVE_CV", 310),
              ("ASSIGN1_CV", 370), ("ASSIGN2_CV", 430), ("ASSIGN3_CV", 490)]),
    (220, 2, [("PITCH", 70), ("GATE", 130), ("F1_CV", 190), ("DRIVE_CV", 250), ("WAVE_CV", 310),
              ("ASSIGN1_CV", 370), ("ASSIGN2_CV", 430), ("ASSIGN3_CV", 490)]),
    (275, 3, [("PITCH", 70), ("GATE", 130), ("F1_CV", 190), ("DRIVE_CV", 250), ("WAVE_CV", 310),
              ("ASSIGN1_CV", 370), ("ASSIGN2_CV", 430), ("ASSIGN3_CV", 490)]),
    (330, 4, [("PITCH", 70), ("GATE", 130), ("F1_CV", 190), ("DRIVE_CV", 250), ("WAVE_CV", 310),
              ("ASSIGN1_CV", 370), ("ASSIGN2_CV", 430), ("ASSIGN3_CV", 490)]),
]
right = [(184, "CHORUS_SEND_RIGHT_OUTPUT"), (222, "DELAY_SEND_LEFT_OUTPUT"), (260, "DELAY_SEND_RIGHT_OUTPUT"),
         (298, "REVERB_SEND_LEFT_OUTPUT"), (336, "REVERB_SEND_RIGHT_OUTPUT")]
events = []
for y, v, cols in rows:
    for suf, x in cols:
        events.append((y, x, f'\t\taddInput(createInputCentered<PJ301MPort>(Vec({x}.f, {y}.f), module, AmazerQuad::OSC{v}_{suf}_INPUT));'))
    events.append((y, 550, f'\t\taddOutput(createOutputCentered<PJ301MPort>(Vec(550.f, {y}.f), module, AmazerQuad::OSC{v}_OUTPUT));'))
for y, oid in right:
    events.append((y, 615, f'\t\taddOutput(createOutputCentered<PJ301MPort>(Vec(615.f, {y}.f), module, AmazerQuad::{{oid}}));'.replace("{oid}", oid)))
events.sort(key=lambda e: (e[0], e[1]))
block = "\n".join(e[2] for e in events) + "\n"
# Fix the f-string brace escape artifact in right-strip lines if any.
block = block.replace("{{", "{").replace("}}", "}")
cpp = cpp[:start] + "\t\t// Jack block (voices 1-4) + right output strip, in (y,x) creation order\n" + block + cpp[end:]
p.write_text(cpp)
print("jack block replaced with", len(events), "lines")
