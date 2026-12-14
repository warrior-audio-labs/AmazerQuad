#!/usr/bin/env python3
"""Generate res/AmazerQuad.svg from frozen panel coordinates (Control Spec)."""
import pathlib

PX_W, PX_H = 660.0, 380.0
MM_W, MM_H = 223.5, 128.5
FX, FY = MM_W / PX_W, MM_H / PX_H

def text(x_px, y_px, s, size=2.4, anchor="middle", bold=False, fill="#d7dde2"):
    w = ' font-weight="bold"' if bold else ""
    return (f'<text x="{x_px * FX:.2f}" y="{y_px * FY:.2f}" font-family="Arial, sans-serif" '
            f'font-size="{size}" fill="{fill}" text-anchor="{anchor}"{w}>{s}</text>')

parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{MM_W}mm" height="{MM_H}mm" viewBox="0 0 {MM_W} {MM_H}">',
         f'<rect width="{MM_W}" height="{MM_H}" fill="#1f2630"/>',
         f'<rect x="0.3" y="0.3" width="{MM_W - 0.6:.1f}" height="{MM_H - 0.6:.1f}" fill="none" stroke="#4a5560"/>',
         text(PX_W / 2, 14, "AmazerQuad", size=4, bold=True, fill="#f0f0f0")]

# Master strip labels (above y=40 controls -> baseline y=16).
for x, lab in [(60, "Tune"), (130, "Fine"), (200, "Level"), (320, "Voice"), (450, "Section"),
               (530, "Poly Pitch"), (590, "Poly Gate")]:
    parts.append(text(x, 18, lab, size=2.0))

# Editor pool slot tags (dynamic spoken names come from quantities).
for i, lab in enumerate(["Sel 1", "Sel 2", "Sel 3", "Sw", "K1", "K2", "K3", "K4", "K5", "K6", "K7"]):
    parts.append(text(55 + i * 53, 82, lab, size=1.9))

# Right output strip labels below each jack.
for y, lab in [(70, "Main L"), (108, "Main R"), (146, "Chor L"), (184, "Chor R"),
               (222, "Delay L"), (260, "Delay R"), (298, "Rev L"), (336, "Rev R")]:
    parts.append(text(615, y + 20, lab, size=1.9))

# Jack block labels above each row + voice numbers.
JACKS = [(70, "Pitch"), (130, "Gate"), (190, "F1 CV"), (250, "Drive CV"), (310, "Wave CV"),
         (370, "Assign 1"), (430, "Assign 2"), (490, "Assign 3"), (550, "Out")]
for v, y in enumerate([165, 220, 275, 330], 1):
    parts.append(text(12, y + 4, str(v), size=2.6, bold=True, fill="#f0f0f0"))
    for x, lab in JACKS:
        parts.append(text(x, y - 24, lab, size=1.9))

parts.append("</svg>")
out = pathlib.Path(__file__).resolve().parent.parent / "res" / "AmazerQuad.svg"
out.write_text("\n".join(parts) + "\n")
print("wrote", out)
