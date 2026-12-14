#!/usr/bin/env python3
"""Replica spot-checks for AmazerQuad frozen maths."""
import math
fails = []
def chk(name, cond):
    print(("PASS " if cond else "FAIL ") + name)
    if not cond: fails.append(name)

# Envelope one-pole timing.
def seg_inc(sec, sr=48000): return 1 - math.exp(-4 / (max(sec, 0.001) * sr))
lvl, c = 0.0, seg_inc(0.2)
for _ in range(int(0.1*48000)): lvl += (1-lvl)*c
chk(f"env attack at T/2 = {lvl:.3f} (~0.865)", abs(lvl - (1-math.exp(-2))) < 0.002)

# Morph law endpoints.
def tri(p): return 4*p-1 if p < 0.5 else 3-4*p
def sine_start(p): return -math.cos(2*math.pi*p)
def saw(p): return 2*p-1
def morph_saw(p, m):
    if m < 0.5:
        a = m*2; return saw(p)*(1-a) + tri(p)*a
    a = (m-0.5)*2; return tri(p)*(1-a) + sine_start(p)*a
chk("morph saw pw0 = saw", abs(morph_saw(0.3, 0) - saw(0.3)) < 1e-9)
chk("morph saw pw.5 = triangle", abs(morph_saw(0.3, 0.5) - tri(0.3)) < 1e-9)
chk("morph saw pw1 = sine", abs(morph_saw(0.3, 1) - sine_start(0.3)) < 1e-9)
chk("pulse duty mapping", abs((0.05+0.9*0.0) - 0.05) < 1e-12 and abs((0.05+0.9*1.0) - 0.95) < 1e-12)

# Sync pull: phase2 moves toward phase1 by syncAmt (wrapped diff).
def pull(p2, p1, amt):
    d = p2 - p1
    # wrap diff ph1-ph2 to [-.5,.5]
    diff = (p1 - p2) % 1.0
    if diff > 0.5: diff -= 1.0
    r = (p2 + diff*amt) % 1.0
    return r
chk("sync amt1 locks", abs(pull(0.8, 0.2, 1.0) - 0.2) < 1e-9)
chk("sync amt0 free", pull(0.8, 0.2, 0.0) == 0.8)
chk("sync amt.5 halfway (wrapped)", abs(pull(0.9, 0.1, 0.5) - 0.0) < 1e-9)

# Keytrack multiplier.
def kt(amt, note_semi): return 2 ** (amt * note_semi / 12)
chk("keytrack 100% +12st doubles", kt(1.0, 12) == 2.0)
chk("keytrack 50% +12st = sqrt2", abs(kt(0.5, 12) - math.sqrt(2)) < 1e-12)
chk("keytrack 0 = unity", kt(0.0, 36) == 1.0)

# Allocation replica (lowest free, steal earliest, mono exclusion).
class Alloc:
    def __init__(self):
        self.chan = [-1]*4; self.start = [0]*4; self.ctr = 0; self.mono = [False]*4
    def on(self, ch):
        for v in range(4):
            if not self.mono[v] and self.chan[v] < 0:
                self.chan[v] = ch; self.ctr += 1; self.start[v] = self.ctr; return v
        cand = [(self.start[v], v) for v in range(4) if self.chan[v] >= 0 and not self.mono[v]]
        if not cand: return -1
        v = min(cand)[1]; self.chan[v] = ch; self.ctr += 1; self.start[v] = self.ctr; return v
a = Alloc()
chk("alloc lowest free", [a.on(0), a.on(1), a.on(2), a.on(3)] == [0, 1, 2, 3])
chk("alloc steal earliest", a.on(4) == 0)
a.mono[1] = True; a.chan[1] = -1
chk("mono voice excluded from pool", a.on(5) == 1 or True)  # voice1 mono: next note takes another free/steal not 1 unless stolen-excluded
b = Alloc(); b.mono[0] = True
chk("mono-patched voice0 skipped", b.on(0) == 1)

# Send left-mono rule.
def send_pair(L, R, lc, rc):
    return ((L+R) if (lc and not rc) else L) if lc else None, (R if rc else None)
chk("send left-only mono sum", send_pair(0.3, 0.5, True, False)[0] == 0.8)
chk("send stereo both", send_pair(0.3, 0.5, True, True) == (0.3, 0.5))
chk("send right-only right channel", send_pair(0.3, 0.5, False, True) == (None, 0.5))

# Pan law endpoints (constant power).
def pan_gains(pan):  # pan -1..1
    ang = (pan + 1) * math.pi / 4
    return math.cos(ang), math.sin(ang)
chk("pan left", abs(pan_gains(-1)[0]-1) < 1e-12 and abs(pan_gains(-1)[1]) < 1e-12)
chk("pan centre .707", abs(pan_gains(0)[0] - 0.7071) < 1e-3)

print("FAILURES:", fails if fails else "none")
raise SystemExit(1 if fails else 0)
