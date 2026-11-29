#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Rainbow mode's songs (firmware/src/kid.c KID_SONGS), read as ks_decode reads them: every note a known token and on
the keys (F3 .. G5), every bar full and no note across a bar line (a wrong length would shift what follows), a chord
for each bar, the beat's bar the song's, and within ks_decode's room (KS_MAXN notes, KS_MAXB bars). The songs that
were notes alone before they had lengths keep their notes."""
import re
import sys

SRC = sys.argv[1] if len(sys.argv) > 1 else "firmware/src/kid.c"
src = open(SRC, encoding="utf-8").read()

PC = dict(C=0, D=2, E=4, F=5, G=7, A=9, B=11)
DUR = dict(w=16, h=8, q=4, e=2, s=1)
MAXN = int(re.search(r"#define KS_MAXN (\d+)u", src).group(1))
MAXB = int(re.search(r"#define KS_MAXB (\d+)u", src).group(1))
beats = re.search(r"enum \{ (KB_DANCE.*?) \};", src, re.S).group(1)
names = [n.strip().split("=")[0].strip() for n in beats.replace("\n", " ").split(",")]
names = [n for n in names if n and not n.startswith("/*")]
KB_COUNT = names.index("KB_COUNT")
TWELVE = {"KB_WALTZ", "KB_JIG"}

OLD = {   # the notes FOLLOW had before the songs had lengths
    "TWINKLE": "C4 C4 G4 G4 A4 A4 G4 F4 F4 E4 E4 D4 D4 C4 G4 G4 F4 F4 E4 E4 D4 G4 G4 F4 F4 E4 E4 D4 "
               "C4 C4 G4 G4 A4 A4 G4 F4 F4 E4 E4 D4 D4 C4",
    "MARY": "E4 D4 C4 D4 E4 E4 E4 D4 D4 D4 E4 G4 G4 E4 D4 C4 D4 E4 E4 E4 E4 D4 D4 E4 D4 C4",
    "HOT CROSS BUNS": "E4 D4 C4 E4 D4 C4 C4 C4 C4 C4 D4 D4 D4 D4 E4 D4 C4",
    "ROW YOUR BOAT": "C4 C4 C4 D4 E4 E4 D4 E4 F4 G4 C5 C5 C5 G4 G4 G4 E4 E4 E4 C4 C4 C4 G4 F4 E4 D4 C4",
    "OLD MACDONALD": "G4 G4 G4 D4 E4 E4 D4 B4 B4 A4 A4 G4 D4 G4 G4 G4 D4 E4 E4 D4 B4 B4 A4 A4 G4",
    "FRERE JACQUES": "C4 D4 E4 C4 C4 D4 E4 C4 E4 F4 G4 E4 F4 G4 G4 A4 G4 F4 E4 C4 G4 A4 G4 F4 E4 C4 C4 G3 C4 C4 G3 C4",
    "LONDON BRIDGE": "G4 A4 G4 F4 E4 F4 G4 D4 E4 F4 E4 F4 G4 G4 A4 G4 F4 E4 F4 G4 D4 G4 E4 C4",
    "ODE TO JOY": "E4 E4 F4 G4 G4 F4 E4 D4 C4 C4 D4 E4 E4 D4 D4 E4 E4 F4 G4 G4 F4 E4 D4 C4 C4 D4 E4 D4 C4 C4",
}

table = re.search(r"static const kid_song_t KID_SONGS\[\] = \{(.*?)\n\};", src, re.S).group(1)
entry = re.compile(r'\{"([^"]+)",\s*(\d+),\s*(KB_\w+),\s*(\d+),\s*(\d+),\s*"([^"]*)",\s*((?:"[^"]*"\s*)+)\}')
songs = entry.findall(table)
fails = []
if len(songs) != table.count('{"'):
    fails.append(f"read {len(songs)} songs of {table.count('{\"')} entries")

for name, bpm, beat, bar, pick, chords, notes in songs:
    bar, pick, bpm = int(bar), int(pick), int(bpm)
    notes = "".join(re.findall(r'"([^"]*)"', notes))
    err = lambda m: fails.append(f"{name}: {m}")
    if not 60 <= bpm <= 180:
        err(f"tempo {bpm} out of SELECT's 60 .. 180")
    if beat not in names or names.index(beat) >= len(names) - 1:
        err(f"unknown beat {beat}")
    elif (bar == 12) != (beat in TWELVE) or bar not in (12, 16):
        err(f"a bar of {bar} on {beat}")
    if not 0 <= pick < bar:
        err(f"pickup {pick}")
    t, pitches, bad = 0, [], []
    for tok in notes.split():
        m = re.fullmatch(r"(?:([A-G])(#?)(\d)|R)([whqes]?)(\.?)", tok)
        if not m:
            bad.append(tok)
            continue
        d = DUR[m.group(4) or "q"]
        if m.group(5):
            d += d // 2
        if m.group(1):
            midi = 12 * (int(m.group(3)) + 1) + PC[m.group(1)] + (m.group(2) == "#")
            if not 53 <= midi <= 79:
                err(f"{tok} is off the keys (F3 .. G5)")
            pitches.append(m.group(1) + m.group(2) + m.group(3))
        start = t - pick                                  # (a note across a bar line: a length is wrong)
        if start >= 0 and start // bar != (start + d - 1) // bar or start < 0 < start + d:
            err(f"{tok} at {t} crosses a bar line")
        t += d
    if bad:
        err(f"tokens not read: {bad}")
    if len(notes.split()) > MAXN:
        err(f"{len(notes.split())} notes, more than KS_MAXN {MAXN}")
    if (t - pick) % bar and t % bar:
        err(f"length {t} (pickup {pick}) is not whole bars of {bar}")
    nb = -(-(t - pick) // bar)
    ch = chords.split()
    if nb > MAXB:
        err(f"{nb} bars, more than KS_MAXB {MAXB}")
    if len(ch) != nb:
        err(f"{len(ch)} chords for {nb} bars")
    for c in ch:
        if len(c.split("/")) > 2 or not all(re.fullmatch(r"[A-G][#b]?(m|maj|dim|sus)?\d*", h) for h in c.split("/")):
            err(f"chord {c}")
    if name in OLD and " ".join(pitches) != OLD[name]:
        err("its notes changed")
    print(f"  {name:16} {len(pitches):3} notes, {nb:2} bars of {bar}, {bpm} bpm, {beat}")

missing = set(OLD) - {s[0] for s in songs}
if missing:
    fails.append(f"songs gone: {sorted(missing)}")
for f in fails:
    print("FAIL", f)
sys.exit(1 if fails else 0)
