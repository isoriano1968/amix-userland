#!/usr/bin/env python3
"""mkmod.py OUT.mod -- the Christmas demo's music, written as a 4-channel
ProTracker module: our own arrangement of two public-domain carols, Jingle
Bells (J. L. Pierpont, 1857) and Deck the Halls (traditional Welsh), with
every instrument synthesised here (no sampled sound from anywhere).

  channel 1  the melody, a music-box chime
  channel 2  the bass, plucked, root and fifth
  channel 3  the chords as arpeggios (in the last chorus: a second voice)
  channel 4  kick, snare and sleigh bells

Speed 6 at 125 BPM: a row is 0.12 s, a quarter note four rows, a bar of 4/4
sixteen rows, a pattern four bars.  The output is the same on every run."""
import math
import random
import struct
import sys

# ProTracker periods, finetune 0: C-1 .. B-3
PERIODS = [856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
           428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
           214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113]
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
RATE_C2 = 8363                 # a sample's rate when played at C-2
CYCLE = 32                     # samples a period of the tonal instruments at their base note

random.seed(1225)


def note(n, octave):
    """'E', 'F#', "G'" (an octave up), 'B,' (an octave down) -> period index"""
    k = NAMES[n[0]]
    for c in n[1:]:
        k += {"#": 1, "b": -1, "'": 12, ",": -12}[c]
    i = (octave - 1) * 12 + k
    if not 0 <= i < len(PERIODS):
        raise SystemExit("mkmod: %s at octave %d is out of range" % (n, octave))
    return i


# ---------------------------------------------------------------- instruments

def s8(v):
    return max(-127, min(127, int(round(v * 127))))


def chime(seconds=1.4):
    """the melody: integer partials with their own decays, a music box"""
    rate = RATE_C2                              # played around C-2: 16 samples a period is C5
    parts = ((1, 1.0, 1.5), (2, 0.45, 0.7), (3, 0.22, 0.35), (4, 0.12, 0.18), (6, 0.08, 0.05))
    out = []
    for i in range(int(seconds * rate)):
        t = i / rate
        v = 0.0
        for p, a, d in parts:
            v += a * math.exp(-t / d) * math.sin(2 * math.pi * p * i / (CYCLE // 2))
        v *= min(1.0, i / 12.0)                 # no click
        out.append(v * 0.55)
    return out


def bass(seconds=0.6):
    """plucked: a soft triangle with a little octave, dying away"""
    rate = RATE_C2 / 2                          # played around C-1
    out = []
    for i in range(int(seconds * rate)):
        ph = (i % (2 * CYCLE)) / (2 * CYCLE)
        tri = 4 * abs(ph - 0.5) - 1
        v = 0.8 * tri + 0.25 * math.sin(4 * math.pi * i / (2 * CYCLE))
        v *= math.exp(-i / rate / 0.35) * min(1.0, i / 8.0)
        out.append(v * 0.9)
    return out


def pad():
    """the arpeggio: one period of a rounded square (looped)"""
    out = []
    for i in range(CYCLE):
        v = sum(math.sin(2 * math.pi * k * i / CYCLE) / k for k in (1, 3, 5, 7))
        out.append(v * 0.85)
    return out


def kick():
    rate = RATE_C2
    out, ph = [], 0.0
    for i in range(int(0.30 * rate)):
        t = i / rate
        f = 45 + 110 * math.exp(-t / 0.035)
        ph += 2 * math.pi * f / rate
        out.append(math.sin(ph) * math.exp(-t / 0.12))
    return out


def snare():
    rate = RATE_C2
    out, lp = [], 0.0
    for i in range(int(0.22 * rate)):
        t = i / rate
        n = random.uniform(-1, 1)
        lp += 0.6 * (n - lp)
        tone = math.sin(2 * math.pi * 190 * t) * math.exp(-t / 0.03)
        out.append((0.75 * lp * math.exp(-t / 0.07) + 0.5 * tone) * 0.95)
    return out


def jingle():
    """sleigh bells: a shake of small bells, high inharmonic partials"""
    rate = RATE_C2 * 2
    bells = [(random.uniform(2600, 6800), random.uniform(0, 0.02), random.uniform(0.03, 0.09))
             for _ in range(14)]
    out, hp, last = [], 0.0, 0.0
    for i in range(int(0.20 * rate)):
        t = i / rate
        v = 0.0
        for f, start, d in bells:
            if t >= start:
                v += math.sin(2 * math.pi * f * (t - start)) * math.exp(-(t - start) / d)
        n = random.uniform(-1, 1)
        hp = 0.7 * (hp + n - last)
        last = n
        v = v / 5 + 0.25 * hp * math.exp(-t / 0.03)
        out.append(v * min(1.0, i / 4.0))
    return out


# ---------------------------------------------------------------- the score
# melody: a bar is a list of (note, sixteenths); "-" is a rest
JB_VERSE = [
    [("G,", 4), ("E", 4), ("D", 4), ("C", 4)], [("G,", 8), ("-", 4), ("G,", 2), ("G,", 2)],
    [("G,", 4), ("E", 4), ("D", 4), ("C", 4)], [("A,", 8), ("-", 8)],
    [("A,", 4), ("F", 4), ("E", 4), ("D", 4)], [("B,", 8), ("-", 8)],
    [("G", 4), ("G", 4), ("F", 4), ("D", 4)], [("E", 8), ("-", 8)],
    [("G,", 4), ("E", 4), ("D", 4), ("C", 4)], [("G,", 8), ("-", 4), ("G,", 2), ("G,", 2)],
    [("G,", 4), ("E", 4), ("D", 4), ("C", 4)], [("A,", 8), ("-", 4), ("A,", 4)],
    [("A,", 4), ("F", 4), ("E", 4), ("D", 4)], [("G", 4), ("G", 4), ("G", 4), ("G", 4)],
    [("A", 4), ("G", 4), ("F", 4), ("D", 4)], [("C", 8), ("G", 8)],
]
JB_CHORUS = [
    [("E", 4), ("E", 4), ("E", 8)], [("E", 4), ("E", 4), ("E", 8)],
    [("E", 4), ("G", 4), ("C", 6), ("D", 2)], [("E", 16)],
    [("F", 4), ("F", 4), ("F", 6), ("F", 2)], [("F", 4), ("E", 4), ("E", 4), ("E", 2), ("E", 2)],
    [("E", 4), ("D", 4), ("D", 4), ("E", 4)], [("D", 8), ("G", 8)],
    [("E", 4), ("E", 4), ("E", 8)], [("E", 4), ("E", 4), ("E", 8)],
    [("E", 4), ("G", 4), ("C", 6), ("D", 2)], [("E", 16)],
    [("F", 4), ("F", 4), ("F", 6), ("F", 2)], [("F", 4), ("E", 4), ("E", 4), ("E", 2), ("E", 2)],
    [("G", 4), ("G", 4), ("F", 4), ("D", 4)], [("C", 16)],
]
DECK = [
    [("G", 6), ("F", 2), ("E", 4), ("D", 4)], [("C", 4), ("D", 4), ("E", 4), ("C", 4)],
    [("D", 2), ("E", 2), ("F", 2), ("D", 2), ("E", 6), ("D", 2)], [("C", 4), ("B,", 4), ("C", 8)],
    [("G", 6), ("F", 2), ("E", 4), ("D", 4)], [("C", 4), ("D", 4), ("E", 4), ("C", 4)],
    [("D", 2), ("E", 2), ("F", 2), ("D", 2), ("E", 6), ("D", 2)], [("C", 4), ("B,", 4), ("C", 8)],
    [("D", 6), ("E", 2), ("F", 4), ("D", 4)], [("E", 6), ("F", 2), ("G", 4), ("D", 4)],
    [("E", 2), ("F#", 2), ("G", 4), ("A", 2), ("B", 2), ("C'", 4)], [("B", 4), ("A", 4), ("G", 8)],
    [("G", 6), ("F", 2), ("E", 4), ("D", 4)], [("C", 4), ("D", 4), ("E", 4), ("C", 4)],
    [("A", 2), ("A", 2), ("A", 2), ("A", 2), ("G", 6), ("F", 2)], [("E", 4), ("D", 4), ("C", 8)],
]
# one chord a bar (or two: (first half, second half))
JB_VERSE_CH = ["C", "C", "C", "F", "F", "G", "G", "C", "C", "C", "C", "F", "F", "G", "G", ("C", "G")]
JB_CHORUS_CH = ["C", "C", "C", "C", "F", "C", "D", "G", "C", "C", "C", "C", "F", "C", ("G", "G"), "C"]
DECK_CH = ["C", ("C", "G"), ("G", "C"), ("G", "C"), "C", ("C", "G"), ("G", "C"), ("G", "C"),
           "G", ("C", "G"), ("D", "G"), ("D", "G"), "C", ("C", "G"), ("F", "C"), ("G", "C")]
CHORDS = {"C": ("C", "G"), "F": ("F", "C"), "G": ("G", "D"), "D": ("D", "A")}   # root, fifth
SCALE = ["C", "D", "E", "F", "G", "A", "B"]

S_CHIME, S_BASS, S_PAD, S_KICK, S_SNARE, S_JINGLE = 1, 2, 3, 4, 5, 6


def cell(period_index=None, sample=0, fx=0, param=0):
    p = PERIODS[period_index] if period_index is not None else 0
    return bytes([(sample & 0xF0) | (p >> 8), p & 0xFF, ((sample & 0x0F) << 4) | fx, param])


EMPTY = cell()


def third_below(n):
    """the diatonic third under a melody note (C major), for the second voice"""
    base = n.rstrip("',#")
    shift = n[len(base):]
    i = SCALE.index(base[0]) - 2
    octave = shift.count("'") - shift.count(",")
    if i < 0:
        i += 7
        octave -= 1
    return SCALE[i] + ("'" * octave if octave > 0 else "," * -octave)


def bars_to_patterns(melody, chords, intro=False, second_voice=False):
    pats = []
    for b0 in range(0, len(melody), 4):
        rows = [[EMPTY] * 4 for _ in range(64)]
        for b in range(4):
            bar, ch = melody[b0 + b], chords[b0 + b]
            ch = ch if isinstance(ch, tuple) else (ch, ch)
            r0 = b * 16
            # the melody, and the second voice
            r = r0
            for n, d in bar:
                if n == "-":
                    rows[r][0] = cell(fx=0xC, param=0)
                else:
                    rows[r][0] = cell(note(n, 2), S_CHIME)
                    if second_voice:
                        rows[r][2] = cell(note(third_below(n), 2), S_CHIME, 0xC, 26)
                r += d
            if r != r0 + 16:
                raise SystemExit("mkmod: a bar of %d sixteenths" % (r - r0))
            # bass: root on 1 and 3, fifth on 2 and 4
            for q in range(4):
                c = ch[q // 2]
                root, fifth = CHORDS[c]
                rows[r0 + q * 4][1] = cell(note(root if q % 2 == 0 else fifth, 1), S_BASS)
            # arpeggio: the major chord on each half bar
            if not second_voice:
                for h in range(2):
                    rows[r0 + h * 8][2] = cell(note(CHORDS[ch[h]][0], 2), S_PAD, 0x0, 0x47)
            # drums and bells
            for k in range(0, 16, 2):
                if k in (0, 8):
                    rows[r0 + k][3] = cell(note("C", 2), S_KICK)
                elif k in (4, 12) and not intro:
                    rows[r0 + k][3] = cell(note("C", 2), S_SNARE)
                else:
                    rows[r0 + k][3] = cell(note("C", 3), S_JINGLE)
        pats.append(rows)
    return pats


def intro_pattern():
    """sleigh bells coming closer, bass and a chime that rings in the carol"""
    rows = [[EMPTY] * 4 for _ in range(64)]
    for r in range(0, 64, 2):
        rows[r][3] = cell(note("C", 3), S_JINGLE, 0xC, min(64, 8 + r))
    for r, n in ((0, "C'"), (8, "G"), (16, "E"), (24, "C"), (32, "C'"), (40, "G"), (48, "A"), (56, "B")):
        rows[r][0] = cell(note(n, 2), S_CHIME)
    for r, n in ((0, "C"), (16, "G"), (32, "C"), (48, "G")):
        rows[r][1] = cell(note(n, 1), S_BASS)
        rows[r][2] = cell(note(n, 2), S_PAD, 0x0, 0x47)
    rows[0][3] = cell(note("C", 3), S_JINGLE, 0xF, 6)      # speed 6
    rows[1][3] = cell(fx=0xF, param=125)                   # 125 BPM
    return rows


def sample_bytes(v):
    b = bytes((s8(x) & 0xFF) for x in v)
    if len(b) % 2:
        b += b"\0"
    return b


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "xmas.mod"
    samples = [
        ("chime (amix xmas, synth)", chime(), 48, None),
        ("pluck bass", bass(), 46, None),
        ("arp square", pad(), 16, (0, CYCLE)),
        ("kick", kick(), 64, None),
        ("snare", snare(), 38, None),
        ("sleigh bells", jingle(), 30, None),
    ]
    pats = [intro_pattern()]
    pats += bars_to_patterns(JB_VERSE, JB_VERSE_CH)
    pats += bars_to_patterns(JB_CHORUS, JB_CHORUS_CH)
    pats += bars_to_patterns(DECK, DECK_CH)
    pats += bars_to_patterns(JB_CHORUS, JB_CHORUS_CH, second_voice=True)
    order = list(range(len(pats)))

    m = bytearray(b"AMIX Xmas 2026".ljust(20, b"\0"))
    names = ["arranged for AMIX by", "isoriano1968, from the", "public-domain carols",
             "Jingle Bells and", "Deck the Halls"]
    for i in range(31):
        if i < len(samples):
            name, v, vol, loop = samples[i]
            data = sample_bytes(v)
            if loop is None:
                data = b"\0\0" + data[2:]
                ls, ll = 0, 1
            else:
                ls, ll = loop[0] // 2, loop[1] // 2
            m += name.encode()[:22].ljust(22, b"\0")
            m += struct.pack(">HBBHH", len(data) // 2, 0, vol, ls, ll)
        else:
            text = names[i - len(samples)] if i - len(samples) < len(names) else ""
            m += text.encode()[:22].ljust(22, b"\0") + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    m += bytes([len(order), 127]) + bytes(order).ljust(128, b"\0") + b"M.K."
    for p in pats:
        for row in p:
            for c in row:
                m += c
    for name, v, vol, loop in samples:
        data = sample_bytes(v)
        if loop is None:
            data = b"\0\0" + data[2:]
        m += data
    with open(out, "wb") as f:
        f.write(m)
    print("%s: %d patterns, %.0f s, %d bytes" % (out, len(pats), len(order) * 64 * 0.12, len(m)))


main()
