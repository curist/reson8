# SPDX-License-Identifier: MPL-2.0
"""LOOM-8's factory presets as recipes: each file in tools/presets/ calls P() once a preset; tools/gen_presets.py
turns them into build/app/gen/presets.h (the PRESETS table synth.c includes). A preset is a track's sound
(synth.h par[0..TP_PLAYER)): every value 0..127 as the FM-1's knob holds it (vox's body 0..200), the switches by name.

  P(name, role, engine, knobs={...},          the engine's four knobs by their names (synth.c EG_KNOB), all four
    mode="poly", glide=0, bend=2, volume=100, the Play page (mode: poly / mono / legato)
    amp=(a, d, s, r), fenv=(a, d, s, r),       the amp and filter envelopes
    filter=(type, cut, res, env, key),         type: lp24 ladder lp12 hp12 bp12 lpbp
    sends=(fx1, fx2),
    lfo=None | (type, speed, amount, dest, x, x2)   type: wave wobble drift pump; dest a name for wave and drift
                                                ("synth", "envelope", "filter", "voice", and "... free"), a number
                                                for wobble (its volume amount: 64 none) and pump (its hold)
                                                x: for wave and drift the knob the LFO moves, counted from 0 in the
                                                module ("synth" 0 is E1, 1 is E2; "filter" 0 cutoff, 1 resonance, 2
                                                envelope, 3 tracking); for wobble the fade; for pump its release
                                                x2: the shape for wave (0 square, 1 sine, 2 ramp, 3 saw) and wobble
                                                (0 sine, 1 saw, 2 exponential, 3 square, 4 blip); the
                                                fade for drift
                                                amount: 64 is none for wave and wobble, less is inverted; drift only
                                                adds, 0 is none and n moves the knob between its value and n above it
                                                a fade: 64 is none; below, the LFO fades in from each note over
                                                (64 - fade) * 47 ms, so 0 is a three-second fade in; above, it fades out
    char=None | (type, amount, tone, mix),     type: drive fold crush ring tilt tape sampler
    x=(x1, x2, x3, x4),                         the engine's second page (the hybrid's stretch .., the sample's loop ..)
    second=None,                                a second role, another part it plays well, or none: see below
    octave=None,                                -2 .. +2; None: by the role (a bass -2: on the FM-1's middle keys,
                                                F3 .. G5, it plays around C2; at -1 most had nothing under 100 Hz)
    genres=())                                  what it is for (lofi, synthpop, dnb, house, garage ...): the
                                                checks and the docs read it, the firmware does not
The scales (0..127): LFO speeds 0..7 synced (3 = 1/4), above free: 20 is about 0.16 Hz, 40 0.45 Hz, 60 1.2 Hz, 80
3 Hz, 92 5.6 Hz. Times: 32 is about 10 ms, 64 100 ms, 80 330 ms, 96 1.1 s, 110 3 s. Cutoff: 59 is 800 Hz, 80
2.2 kHz, 100 5.6 kHz (50 Hz .. 20 kHz). A vibrato: lfo=("wobble", 92, 74, 64, fade, 0), about
16 cents at 5.6 Hz, at full depth from the note with fade 64, after 0.4 s with 56, after 2 s with 20, after 3 s with 0.
The role is what a preset is for, as its track would play it. "chord": one key plays a whole chord (pip triad runs
through its notes, the pulse's osc 2 and osc 3 sound them together), so a line of single notes is a part of chords; a sound that
wants a chord held, or the Strum player, is a stab, keys or a pad.
The second role is for a sound that plays another part as well as its own: a violin is strings and plays a lead. Band's
ROLE lists it under both, and a track that picked it there under one keeps to that one. All else goes by the main role: EDIT's
PRESETS message, the default octave, the levels, a new band's parts. At most one, never the main role again.
Omitted, a value is the engine's new sound's (as sound_default leaves it) where that is fixed, else the default
above. Names are what the FM-1 shows. The table goes in the engines' order and each engine's presets in groups: by
main role, h1's by instrument, the hybrid's by family (gen_presets.py ordered). In a group they go as the files list them, so a
new one lands with its like; an engine's first preset is its sound in a new project and stays first."""

ROLES = ["bass", "lead", "pad", "keys", "pluck", "bell", "stab", "strings", "brass", "voice", "chord", "fx", "drum",
         "loop"]                                      # synth.h RL_*, in order
ENGINES = ["midi", "kit", "felt", "pm", "pulse", "lofi", "vox", "frames", "h1"]   # synth.h EG_*, in number order
                                                                        # (EG_HYBRID is "felt")
# the engines' knobs by name, E1 first (synth.c EG_KNOB). PM's ratio is given as a ratio and stored as its index in
# PM_RATIOS (app/dsp/pm.h's list); the pulse's voices are given as a count, 1..7, and stored as count - 1 (the knob's
# list index: E3 "1".."7"); lofi's four are the panel's own bytes, its lists read as the byte their index is
KNOBS = {"felt": ["set", "tone", "decay", "damper"], "pm": ["bright", "ratio", "edge", "fm decay"],
         "pulse": ["width", "detune", "voices", "spread"], "lofi": ["chip", "wave", "duty", "tone"],
         "frames": ["table", "scan", "bend", "ripple"], "h1": ["glow", "halo", "drift", "surge"],
         "vox": ["vowel", "body", "effort", "vibrato"]}
# h1's knobs are its instrument's (X1: app/dsp/h1/h1_inst.h H1_TIDE 0, H1_KNOT 1, H1_PIP 2, H1_LAVA 3, H1_TURBO 4,
# H1_KOI 5, H1_URCHIN 6, H1_INK 7, H1_HAUNT 8, H1_ORBIT 9); KNOBS["h1"] is TIDE's, the engine's default row, and P() checks an h1 preset
# against the instrument its x[0] names
H1_KNOBS = [["glow", "halo", "drift", "surge"], ["bloom", "ring", "twist", "warp"], ["shape", "wobble", "zap", "crunch"],
            ["fold", "heat", "lean", "sub"], ["chorus", "tape", "glare", "drive"],
            ["mallet", "ripple", "linger", "sink"], ["ratio", "depth", "fuzz", "tail"],
            ["slide", "shake", "press", "dry"], ["fog", "dread", "shiver", "depth"],
            ["sweep", "spin", "shimmer", "gravity"]]
PM_RATIOS = [0.5, 1, 2, 3, 3.5, 4, 5, 7]
MODES = ["poly", "mono", "legato"]                    # VM_*
FILTERS = ["lp24", "ladder", "lp12", "hp12", "dynamic", "bp12", "lpbp"]   # FT_* ("lpbp": FT_LPBP, lp+bp)
LFOS = ["off", "wave", "wobble", "drift", "pump"]    # LT_*
DESTS = ["synth", "envelope", "filter", "voice", "synth free", "envelope free", "filter free", "voice free"]   # LD_*
CHARS = ["off", "drive", "fold", "crush", "ring", "tilt", "tape", "sampler"]   # CT_*
X_DEF = {"felt": (64, 64, 0, 64), "pm": (0, 0, 0, 0), "pulse": (0, 0, 0, 0), "lofi": (0, 0, 0, 0),
         "frames": (0, 0, 0, 0), "h1": (0, 0, 0, 0), "vox": (0, 64, 0, 0)}   # the second pages as sound_default
                                                                        # leaves them
NOLFO = ("off", 3, 64, "filter", 0, 1)
NOCHAR = ("off", 64, 64, 127)

PRESETS = []


def P(name, role, engine, knobs, mode="poly", glide=0, bend=2, volume=100, amp=(0, 64, 127, 40),
      fenv=(0, 64, 0, 40), filter=("lp24", 127, 0, 64, 64), sends=(0, 0), lfo=None, char=None, x=None, octave=None,
      genres=(), second=None):
    assert role in ROLES, (name, role)
    assert second is None or second in ROLES, f"{name}: no role {second!r}"
    assert second != role, f"{name}: its second role is its main one, {role}"
    assert engine in KNOBS, (name, engine)
    assert len(name) <= 11 and name == name.lower(), name
    names = H1_KNOBS[(x or (0,))[0]] if engine == "h1" else KNOBS[engine]
    assert sorted(knobs) == sorted(names), (name, knobs)
    lf = lfo or NOLFO
    assert lf[0] in LFOS and len(lf) == 6, (name, lf)
    if lf[0] in ("wave", "drift", "off"):
        assert lf[3] in DESTS, (name, lf)
    ch = char or NOCHAR
    assert ch[0] in CHARS and len(ch) == 4, (name, ch)
    oc = octave if octave is not None else (-2 if role == "bass" else 0)
    assert -2 <= oc <= 2, (name, oc)
    xs = x if x is not None else X_DEF.get(engine, (0, 0, 0, 0))
    kv = [knobs[k] for k in names]
    if engine == "pm":                                # (the ratio by value, stored as its index)
        assert kv[1] in PM_RATIOS, (name, kv[1])
        kv[1] = PM_RATIOS.index(kv[1])
    if engine == "pulse":                             # (the voices by count, stored as the list's index)
        assert 1 <= kv[2] <= 7, (name, kv[2])
        kv[2] -= 1
    vals = [*kv, glide, bend, volume, *amp, *fenv, filter[1], filter[2], filter[3],
            filter[4], *sends, lf[1], lf[2], lf[4], lf[5], ch[1], ch[2], ch[3], *xs]
    top = [127] * len(vals)
    if engine == "vox":                               # (body goes on past 127: app/dsp/vox.h VOX_BODY_HI)
        top[1] = 200
    assert all(isinstance(v, int) and 0 <= v <= t for v, t in zip(vals, top)), (name, vals)
    assert mode in MODES and filter[0] in FILTERS, name
    PRESETS.append(dict(name=name, role=role, second=second, engine=engine, knobs=kv, mode=mode,
                        glide=glide, bend=bend, volume=volume, amp=tuple(amp), fenv=tuple(fenv), filter=tuple(filter),
                        sends=tuple(sends), lfo=tuple(lf), char=tuple(ch), x=tuple(xs), octave=oc,
                        genres=tuple(genres)))
