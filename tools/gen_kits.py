#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""LOOM-8's factory kits after Loom: each kit eleven keys, written here in each model's own terms
(MACHINEDRUM's 0..100, Sophie's and digisophie's controls), into the GKIT table app/pages/ and app/ui/saves.c use (kit_factory).
  tools/gen_kits.py OUT.h           (run by the build: app/fm1.toml gen; the host tests run it too)
  tools/gen_kits.py --xy NAME       a kit as the host simulator's knob lines (track 1), for renders and checks
  tools/gen_kits.py --names         the kits' names, in order

The keys go as the default kit's: 1 kick, 2 snare, 3 closed hat, 4 open hat (3 and 4 in choke group 1), 5 clap,
6 low tom, 7 high tom, 8 percussion, 9 shaker or noise, 10 cymbal, 11 bell or FM. Pitched keys sit in C (the
kit's kick on C or G, the toms on G and C, the bells on C or G). Volumes balance the keys by role: each key alone,
its first 50 ms against Loom's kick (the kick level with it, the snare and clap 2-3 dB under, the toms 4, the
percussion 8, the bells 9, the hats 10-12, the noise 14), measured in the host simulator."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_out  # noqa: E402

# drumline.h's model numbers (saved by number: never renumber)
M = dict(kick=0, snare=1, hat=2, clap=3, shaker=4, tamb=5, string=6, conga=7, tom=8, fm=9, sample=10,
         xkick=11, xsnare=12, xhat=13, xclap=14, xtom=15, xrim=16, xfm=17, xnoise=18, clang=19, sophie=20)
# 21..33 (the CR-78 models) and a removed FM kit's numbers are holes: a key saved on one becomes the kick. 10 is one
# too: the sample model the sampler's removal left, which is why no kit below names it
PM_ONESHOT, PM_CHOKE1 = 0, 3
k127 = lambda v: max(0, min(127, round(v * 1.27)))                     # MACHINEDRUM's 0..100 on a knob


def length(sec):                                                       # sophie's and clang's LENGTH: 30 ms .. 4 s
    return max(0, min(127, round(127 * math.log(sec / 0.03) / math.log(4 / 0.03))))


def x(model, pitch=None, decay=None, tone=None, sweep=None, noise=None, fm=None, drive=18, **key):
    """an x model in MACHINEDRUM's terms (pitch a note; the rest 0..100); the knobs the model shows (drumline.c XMAP)"""
    if model in ("xclap", "xnoise"):
        knobs = [k127(tone), k127(decay), k127(drive)]
    elif model == "xrim":
        knobs = [pitch, k127(decay), k127(tone), k127(sweep), k127(noise), k127(drive)]
    else:
        knobs = [pitch, k127(decay), k127(tone), k127(sweep), k127(noise), k127(fm), k127(drive)]
    return dict(model=M[model], knobs=knobs, **key)


SOPHIE_M = ["fuse", "stack", "split", "shard", "pipe", "boom", "kick"]


def sophie(model, note, decay, color, metal, feedback, sweep, crush, **key):
    """sophie in Sophie's terms: decay in seconds, sweep -100..100, the rest 0..100"""
    return dict(model=M["sophie"], knobs=[note, length(decay), k127(color), k127(metal), SOPHIE_M.index(model),
                                          k127(feedback), max(0, min(127, round(64 + sweep * 0.63))), k127(crush)], **key)


CLANG_M = ["fuse", "boom", "pipe", "shard"]


def clang(model, note, decay, color, metal, sweep=0, feedback=0, fold=0, **key):
    """clang in digisophie's terms: decay in seconds, color / metal / feedback / fold 0..127, sweep -64..63"""
    return dict(model=M["clang"], knobs=[note, length(decay), color, metal, CLANG_M.index(model), 64 + sweep, feedback,
                                         fold], **key)


def loom(model, k1, k2, k3, k4, **key):
    """one of LOOM-8's own models (kick, snare, hat, clap, shaker, conga, tom, fm ...), its four knobs as they are"""
    return dict(model=M[model], knobs=[k1, k2, k3, k4], **key)


def hat(k, **key):                                                     # the closed and open hats choke each other
    return dict(k, mode=PM_CHOKE1, **key)


S_STRING = sophie("pipe", 52, 0.5, 30, 30, 10, 0, 0)               # (a warm, struck string)
S_CONGA = sophie("boom", 55, 0.25, 25, 20, 5, 30, 0)
X_BELL = x("xfm", 72, 30, 76, 30, 0, 35)                      # (C5; ratio 3.5, its brightness gone in ~0.1 s)
X_PLUCK = x("xfm", 55, 22, 40, 15, 0, 45)                     # (G3; ratio 1: a plucked FM string)
X_CONGA = x("xtom", 60, 20, 70, 25, 0, 0)
X_SHAKER = x("xnoise", tone=100, decay=5)
# the fm key: a short, woody FM blip, low and little metal (a bell was too tonal and metallic for a kit)
X_BLIP = x("xfm", 50, 12, 60, 10, 0, 25)                      # (D3; ratio 2, ~0.1 s)
SO_BLIP = sophie("boom", 50, 0.12, 40, 30, 5, 20, 0)
CL_BLIP = clang("boom", 50, 0.12, 40, 40, 20, 5)
# the kits: name (11 characters at most), then the eleven keys; db = the key's volume, pan 0..127 (64 the middle)
KITS = [
    ("Nylon", [                                   # MACHINEDRUM's, as you hearted them
        x("xkick", 36, 50, 40, 70, 10, 12, drive=45, db=-2),
        x("xsnare", 53, 30, 85, 100, 60, 12, db=8),
        hat(x("xhat", 82, 3, 76, 22, 92, 12), db=13, pan=56),
        hat(x("xhat", 74, 30, 40, 22, 92, 12), db=6, pan=72),
        x("xclap", tone=76, decay=27, db=11),
        x("xtom", 43, 34, 76, 22, 10, 12, db=1, pan=50),
        x("xtom", 55, 30, 76, 22, 10, 12, db=2, pan=78),
        x("xrim", 63, 14, 76, 22, 10, db=4, pan=80),
        x("xnoise", tone=90, decay=12, db=3, pan=44),
        x("xhat", 91, 65, 76, 22, 92, 12, db=-1, pan=40),
        x("xfm", 79, 18, 76, 22, 10, 30, db=0, pan=84),
    ]),
    ("Elastane", [                              # Sophie's, rubbery: a bouncing kick, crushed ticks, a latex snap, toms that boing
        sophie("kick", 31, 0.5, 15, 8, 6, 90, 0, db=-2),
        sophie("stack", 43, 0.25, 40, 45, 40, 40, 55, db=0),
        hat(sophie("shard", 44, 0.05, 70, 45, 30, 0, 50), db=-5, pan=56),
        hat(sophie("shard", 46, 0.35, 70, 55, 50, -4, 30), db=-10, pan=72),
        sophie("split", 42, 0.18, 50, 35, 40, 30, 30, db=-1),           # (a latex snap)
        sophie("boom", 43, 0.4, 15, 15, 10, 85, 0, db=-5, pan=50),
        sophie("boom", 50, 0.35, 15, 15, 10, 85, 0, db=-5, pan=78),
        CL_BLIP, CL_BLIP, CL_BLIP, CL_BLIP,                          # (keys 8..11: SLOTS)
]),
    ("Wire", [                               # digisophie's, hard and metallic: short, bright, folded
        clang("fuse", 33, 0.18, 50, 30, 30, 10, 40, db=7),
        clang("shard", 38, 0.16, 90, 120, 18, 40, 40, db=8),
        hat(clang("shard", 44, 0.03, 127, 127, 0, 90), db=7, pan=56),
        hat(clang("shard", 46, 0.3, 124, 127, -3, 90), db=-3, pan=72),
        clang("shard", 39, 0.12, 127, 127, -5, 70, 30, db=8),
        clang("fuse", 45, 0.25, 40, 60, 30, 20, 30, db=2, pan=50),
        clang("fuse", 52, 0.2, 40, 60, 30, 20, 30, db=3, pan=78),
        CL_BLIP, CL_BLIP, CL_BLIP, CL_BLIP,                          # (keys 8..11: SLOTS)
]),
    ("Burlap", [                                    # a tight kick, a cracking snare, a ghost snare, ride and crash
        x("xkick", 36, 28, 45, 20, 30, 15, drive=30, db=2),
        sophie("shard", 38, 0.24, 52, 76, 18, 28, 0, db=-1),
        hat(x("xhat", 84, 6, 90, 22, 92, 20), db=12, pan=58),
        hat(x("xhat", 80, 30, 60, 22, 92, 20), db=6, pan=72),
        sophie("fuse", 40, 0.16, 52, 76, 18, 28, 20, db=-10),        # (the ghost snare, on the clap's key)
        x("xtom", 45, 30, 76, 40, 10, 12, db=2, pan=50),
        x("xtom", 52, 26, 76, 40, 10, 12, db=3, pan=78),
        x("xrim", 74, 10, 76, 22, 10, db=5, pan=80),
        x("xnoise", tone=86, decay=10, db=3, pan=44),
        x("xhat", 96, 45, 90, 22, 92, 30, db=1, pan=40),              # (a ride: MACHINEDRUM's cymbal, shorter)
        x("xhat", 91, 65, 76, 22, 92, 12, db=2, pan=84),                 # (the crash: MACHINEDRUM's cymbal)
    ]),
    ("Sequin", [                                   # a long boom, a bodied snare and clap, FM toms, cowbell, a zap
        x("xkick", 31, 70, 30, 40, 10, 10, drive=30, db=-2),
        x("xsnare", 50, 30, 60, 30, 50, 80, db=9),
        hat(x("xhat", 82, 4, 90, 22, 92, 12), db=13, pan=56),
        hat(x("xhat", 82, 22, 90, 22, 92, 12), db=9, pan=72),
        x("xclap", tone=76, decay=27, db=11),
        x("xtom", 43, 40, 76, 60, 5, 60, db=0, pan=48),
        x("xtom", 50, 36, 76, 60, 5, 60, db=1, pan=80),
        x("xrim", 72, 12, 76, 60, 10, db=4, pan=82),
        clang("fuse", 50, 0.3, 40, 70, -40, 40, 100, db=-3, pan=44),   # (the zap)
        x("xhat", 91, 70, 50, 22, 92, 40, db=-2, pan=40),
        x("xfm", 79, 18, 76, 22, 10, 30, db=0, pan=86),
    ]),
    ("Frayed", [                                     # crushed and folded: Sophie's crusher, digisophie's fold
        sophie("kick", 31, 0.3, 24, 8, 6, 55, 30, db=-1),
        sophie("shard", 38, 0.2, 52, 76, 18, 28, 70, db=-1),
        hat(sophie("shard", 42, 0.06, 94, 98, 58, 0, 75, pan=58), db=-5),
        hat(sophie("shard", 46, 0.3, 91, 96, 62, -4, 70, pan=72), db=-9),
        clang("pipe", 39, 0.22, 107, 112, -5, 53, 60, db=4),
        clang("boom", 43, 0.4, 30, 56, 37, 20, 50, db=2, pan=50),
        clang("boom", 48, 0.3, 30, 56, 37, 20, 50, db=3, pan=78),
        sophie("shard", 37, 0.09, 76, 72, 34, 16, 80, db=-3, pan=80),
        clang("shard", 45, 0.12, 127, 127, 0, 127, 90, db=-7, pan=44),
        sophie("stack", 49, 1.2, 78, 92, 72, -12, 60, db=-13, pan=40),
        clang("pipe", 60, 0.6, 60, 64, 0, 20, 40, db=-3, pan=84),
    ]),
    # the mixed kits: the x models as the core, the new models as color (LOOM-8's own models stay in the Loom kit)
    ("Denim", [                                  # the analytic kick, snare, hats and clap; sophie's toms, the x rim, cymbal and cowbell
        # the five keys the 909 samples held: each drum's analytic model at its own defaults, its mix kept (not what
        # a key saved on the sample model becomes: project.c kit_models_fix makes every key on a hole the kick)
        loom("kick", 82, 42, 64, 64, db=4),
        loom("snare", 79, 40, 84, 64, db=10),
        hat(loom("hat", 93, 23, 64, 88), db=7, pan=56),        # (the closed hat)
        hat(loom("hat", 93, 88, 64, 88), db=9, pan=72),        # (the open one: its length knob out)
        loom("clap", 100, 64, 64, 38, db=13),
        sophie("fuse", 45, 0.4, 34, 48, 18, 52, 8, db=-5, pan=50),
        sophie("fuse", 52, 0.28, 52, 60, 26, 40, 12, db=-4, pan=78),
        x("xrim", 67, 14, 80, 22, 8, db=4, pan=82),
        x("xnoise", tone=100, decay=8, db=3, pan=46),
        x("xhat", 91, 65, 76, 22, 92, 12, db=-1, pan=40),
        x("xfm", 79, 15, 76, 22, 10, 30, db=1, pan=86),
    ]),
    ("Linen", [                                   # short and dry: a tight kick, ticking hats, clicks, a small clap
        x("xkick", 38, 22, 40, 60, 10, 0, drive=20, db=4),
        x("xsnare", 58, 14, 90, 60, 60, 0, db=10),
        hat(clang("shard", 46, 0.03, 120, 124, 0, 70), db=7, pan=56),
        hat(clang("shard", 46, 0.15, 118, 122, 0, 75), db=0, pan=72),
        x("xclap", tone=95, decay=10, db=13),
        clang("boom", 45, 0.15, 30, 50, 30, 10, db=6, pan=48),
        clang("boom", 52, 0.12, 30, 50, 30, 10, db=7, pan=80),
        x("xrim", 76, 8, 80, 20, 5, db=0, pan=82),
        x("xnoise", tone=100, decay=3, db=0, pan=44),
        x("xhat", 96, 30, 90, 22, 92, 30, db=0, pan=40),              # (a short ride)
        CL_BLIP,
    ]),
    ("Velvet", [                                  # a round, long kick, the analytic clap, dusty hats, a round conga
        x("xkick", 34, 55, 25, 50, 10, 5, drive=25, db=-1),
        x("xsnare", 48, 34, 55, 35, 40, 15, db=7),
        hat(x("xhat", 76, 8, 40, 22, 92, 12), db=11, pan=58),
        hat(x("xhat", 72, 34, 25, 22, 92, 10), db=5, pan=70),
        loom("clap", 100, 64, 64, 38, db=13),     # (was the 909 clap sample)
        x("xtom", 43, 40, 50, 30, 5, 10, db=0, pan=48),
        x("xtom", 52, 40, 50, 30, 5, 10, db=0, pan=80),
        x("xrim", 67, 14, 80, 22, 8, db=0, pan=82),
        x("xnoise", tone=70, decay=12, db=0, pan=44),
        x("xhat", 91, 65, 76, 22, 92, 12, db=0, pan=40),
        SO_BLIP,
    ]),
    ("Twill", [                                   # a circuit kit revoiced on the x models
        x("xkick", 36, 62, 36, 72, 10, 12, db=0),
        x("xsnare", 53, 32, 76, 22, 76, 12, db=7),
        hat(x("xhat", 82, 8, 76, 22, 92, 12), db=6, pan=56),                 # (levels as Denim's hats)
        hat(x("xhat", 82, 65, 76, 22, 92, 12), db=10, pan=72),
        x("xclap", tone=70, decay=40, db=12),
        x("xtom", 43, 70, 76, 22, 10, 12, db=-1, pan=50),            # (the low tom)
        x("xtom", 48, 60, 76, 22, 10, 12, db=-1, pan=78),            # (the high tom)
    ]),

]
# keys 8..11 as the default kit names them (conga, shaker, string, fm): a pattern written on Loom plays the same roles on
# every kit. the kit's own models; the fm key a short FM blip
SLOTS = {
    "Nylon": [X_CONGA, X_SHAKER, X_PLUCK, X_BLIP],
    "Elastane": [sophie("boom", 55, 0.2, 30, 30, 10, 60, 0), sophie("shard", 45, 0.07, 100, 100, 50, 0, 0),
               sophie("pipe", 48, 0.3, 40, 40, 10, 0, 0), sophie("boom", 48, 0.12, 50, 40, 10, 15, 0)],
    "Wire": [clang("boom", 55, 0.2, 30, 40, 20, 10), clang("shard", 45, 0.08, 127, 127, 0, 60),
              clang("pipe", 48, 0.3, 50, 50, 0, 10), CL_BLIP],
    "Burlap": [x("xtom", 57, 18, 80, 35, 5, 0), x("xnoise", tone=88, decay=6), x("xfm", 55, 28, 50, 20, 0, 55),
               clang("boom", 47, 0.1, 50, 50, 30, 10)],
    "Sequin": [x("xtom", 60, 22, 70, 40, 0, 40), x("xnoise", tone=100, decay=4, drive=60), x("xfm", 48, 26, 50, 25, 0, 60),
                x("xfm", 55, 10, 80, 30, 0, 40)],
    "Frayed": [clang("boom", 55, 0.2, 30, 40, 20, 10, 50), sophie("shard", 45, 0.06, 100, 100, 60, 0, 70),
              clang("pipe", 48, 0.3, 50, 50, 0, 10, 40), dict(SO_BLIP, knobs=SO_BLIP["knobs"][:7] + [k127(40)])],
    "Denim": [x("xtom", 64, 18, 70, 20, 0, 0), x("xnoise", tone=90, decay=7), sophie("pipe", 60, 0.3, 40, 30, 10, 0, 0),
                 x("xfm", 52, 14, 55, 12, 0, 20)],
    "Linen": [x("xrim", 64, 10, 60, 30, 0), x("xnoise", tone=100, decay=3), clang("pipe", 55, 0.2, 50, 60, 0, 10),
                clang("boom", 50, 0.08, 45, 45, 20, 5)],
    "Velvet": [S_CONGA, x("xnoise", tone=70, decay=12), S_STRING, sophie("boom", 45, 0.18, 30, 25, 5, 20, 0)],
    "Twill": [x("xtom", 55, 50, 76, 22, 10, 12), x("xnoise", tone=90, decay=7), S_STRING,   # (the conga a mid tom; the
              x("xrim", 74, 10, 76, 22, 10)],                                                    # fm key the 909 rim)
}
# their volumes, balanced by role as the other keys (conga 6 dB under the kick, the shaker 14, the string and the fm 8)
SLOT_DB = {"Nylon": [3, 4, 0, 1], "Elastane": [-5, -6, -6, -7], "Wire": [1, 0, 0, 0], "Burlap": [3, 4, -1, 2],
           "Sequin": [2, 7, -1, 1], "Frayed": [1, -7, 0, -8], "Denim": [3, 4, -7, 0], "Linen": [7, 4, 1, 3],
           "Velvet": [-7, 4, -8, -9], "Twill": [3, 4, -8, 0]}
KITS = [(name, keys[:7] + [dict(k, db=d) for k, d in zip(SLOTS[name], SLOT_DB[name])]) for name, keys in KITS]
assert all(len(keys) == 11 and len(name) <= 11 for name, keys in KITS)


def vol(db):                                                           # drumline.c volume_lin: 76 = 0 dB
    return max(1, min(127, round(76 + db * (75 / 30) if db < 0 else 76 + db * (51 / 20))))


def key_bytes(k):
    knobs = (k["knobs"] + [0] * 8)[:8]
    return [k["model"], *knobs, vol(k.get("db", 0)), k.get("pan", 64), k.get("mode", PM_ONESHOT), k.get("decay", 127)]


def pack(b):
    """a key's bytes (key_bytes) packed (upstream LOOM 779eb444): the model; a head byte -- the knobs up to the last
    that is not 0 (bits 0..3), and whether pan, play mode and decay differ from 64, PM_ONESHOT and 127 (bits 4, 5, 6);
    those knobs, the volume, then pan, mode and decay where they differ"""
    nk = 8
    while nk and b[nk] == 0:
        nk -= 1
    opt = [(b[10], 64, 16), (b[11], PM_ONESHOT, 32), (b[12], 127, 64)]
    return [b[0], nk | sum(bit for v, d, bit in opt if v != d), *b[1:1 + nk], b[9], *(v for v, d, _ in opt if v != d)]


def unpack(data, at):
    """the key's bytes back from the packed ones at data[at:], and where the next key starts: project.c's
    kit_factory_sound, in Python, so the header is checked before it is written"""
    model, head = data[at], data[at + 1]
    nk, at = head & 15, at + 2
    knobs = list(data[at:at + nk]) + [0] * (8 - nk)
    at += nk
    vol, at = data[at], at + 1
    rest = []
    for bit, d in ((16, 64), (32, PM_ONESHOT), (64, 127)):
        rest.append(data[at] if head & bit else d)
        at += 1 if head & bit else 0
    return [model, *knobs, vol, *rest], at


def header():
    data, starts = [], []
    for _, keys in KITS:
        starts.append(len(data))
        for k in keys:
            data += pack(key_bytes(k))
    for (name, keys), at in zip(KITS, starts):   # (the table the C reads gives back every key: or no header)
        for k in keys:
            b, at = unpack(data, at)
            if b != key_bytes(k):
                raise SystemExit(f"gen_kits: {name}: a packed key reads back as {b}, not {key_bytes(k)}")
    if len(data) > 0xFFFF or any(len(keys) != 11 for _, keys in KITS):   # (DL_NSOUND: the C reads eleven a kit)
        raise SystemExit("gen_kits: a kit without its eleven keys, or the packed table past its 16-bit offsets")
    out = ["/* SPDX-License-Identifier: MPL-2.0 */",
           "/* generated by tools/gen_kits.py: the factory kits after Loom (app/project.c kit_factory_sound) */",
           f"#define NGKITS {len(KITS)}",
           "static const char *const GKIT_NAME[NGKITS] = {" + ", ".join(f'"{n}"' for n, _ in KITS) + "};",
           "/* each key, packed (tools/gen_kits.py pack): the model; a head byte -- knobs 1..nk given (bits 0..3, the rest",
           " * 0), pan, play mode, decay given (bits 4, 5, 6; else 64, PM_ONESHOT, 127: the model's own decay); knobs",
           " * 1..nk; volume; then pan, mode and decay where given. GKIT_AT: each kit's first key */",
           "static const uint16_t GKIT_AT[NGKITS] = {" + ", ".join(map(str, starts)) + "};",
           f"static const uint8_t GKIT[{len(data)}] = {{"]
    out += ["    " + ", ".join(map(str, data[i:i + 24])) + "," for i in range(0, len(data), 24)]
    out.append("};")
    return "\n".join(out) + "\n"


def xy(name):
    keys = dict(KITS)[name]
    lines = []
    for i, k in enumerate(keys, 1):
        b = key_bytes(k)
        lines.append(f"knob 1 d{i}.model {b[0]}")
        lines += [f"knob 1 d{i}.k{j + 1} {v}" for j, v in enumerate(b[1:9])]
        lines += [f"knob 1 d{i}.volume {b[9]}", f"knob 1 d{i}.pan {b[10]}", f"knob 1 d{i}.mode {b[11]}",
                  f"knob 1 d{i}.decay {b[12]}"]
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    if sys.argv[1:2] == ["--xy"]:
        sys.stdout.write(xy(sys.argv[2]))
    elif sys.argv[1:2] == ["--names"]:
        print("\n".join(n for n, _ in KITS))
    else:
        gen_out.write(sys.argv[1], header())
