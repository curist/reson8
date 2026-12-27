#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Double Tap, 150 BPM in F# minor. Run python3 tools/demos/double_tap.py --check.

Two C#s pass from the cold open to a four-on-the-floor hook. After the glass keys break,
the crystal bells return underneath the synth lead and the two taps finally land on F#.
"""
from bands.night_bus import kit_knobs
from songkit import FX1, FX2, Master, Pump, Slot, Song, drums, held, lane, line, mod_pat, notes, voicings

song = Song("double_tap", "Double Tap", 150, "DoubleTap", band="chip",
            master=Master(eq=(71, 62, 65), comp=33, pump=Pump(35, "kick", 47), level=105),
            about=["Dmaj9 | C#7 | F#m9 | Aadd9/E. Two short C#s tag the hook."])
kit = song.track(1, None, "Elastane kick and snap", engine="kit", level=91, pan=64, send1=0, send2=0,
                 params={"d1.volume": 76, "d5.volume": 83, "d3.volume": 71, "d4.volume": 70,
                         "d5.send2": 28, "d11.send1": 44}, **kit_knobs("Elastane"))
bass = song.track(2, "pulse bass", "rubber bass", oct=2, level=98, cut=57, vmode="mono", r=24, pan=64, send1=0, send2=0)
chop = song.track(3, "turbo lead", "double tap", oct=2, level=123, pan=63, r=38, send1=32, send2=25)
saw = song.track(4, "supersaw", "offbeat chords", oct=2, level=100, pan=53, a=4, r=35, cut=88, send1=0, send2=26)
keys = song.track(5, "glass keys", "broken ninths", oct=2, level=110, pan=42, r=54, send1=26, send2=42,
                  insert2=Slot("juno", 0, 67, mix=31))
ping = song.track(6, "pip pwm", "pixel replies", oct=2, level=116, pan=88, r=25, send1=44, send2=18)
solo = song.track(7, "crystal", "verse bells", oct=2, level=118, pan=67, a=3, r=54, send1=29, send2=43)
edge = song.track(8, "lava shred", "bass answer", oct=2, level=106, pan=74, r=26, send1=11, send2=10)
song.track(FX1, fx=Slot("delay", 110, 45, 54, mix=84, extras=(64, None, 16, 28)))
song.track(FX2, fx=Slot("plate", 62, 78, 44, mix=94))

ROOTS = ("D2", "C#2", "F#1", "E2")
CHORDS = voicings("F#3 A3 C#4 E4 | F3 G#3 B3 C#4 | E3 G#3 A3 C#4 | E3 A3 B3 C#4")
BOUNCE = line((r, [(1, 0, 2.5, 114, 0), (6, 0, 1.5, 101, 0), (9, 0, 2, 110, 0),
                   (12, 12, 1, 90, 0), (14, 0, 1.5, 101, 0)]) for r in ROOTS)
PUSH = notes((i, s, ln, v, ch[1:]) for i, ch in enumerate(CHORDS)
             for s, ln, v in [(2, 3, 87), (7, 1, 70), (10, 3, 84), (14, 1, 76)])
BEAT = drums(2, s1="X...8...X...8..." "X...8...X..68...", s5="....8.......8...", s2="....5.......6...",
             s3="5.4.3..45.4.3..4" "5.4.3..45.4.3.45", s4="......5.......6.")
TAG = notes([(0, 0, 1, 121, "C#5"), (0, 2, 1, 109, "C#5"), (0, 5, 3, 114, "A4"),
             (0, 9, 1.5, 93, "B4"), (0, 11, 5, 118, "C#5"),
             (1, 2, 3, 108, "G#4"), (1, 6, 1, 92, "F4"), (1, 8, 4, 109, "G#4")])
HOOK = TAG.then(notes([(0, 0, 1, 120, "C#5"), (0, 2, 1, 108, "C#5"), (0, 5, 3, 120, "E5"),
                       (0, 9, 1, 93, "C#5"), (0, 11, 4, 114, "A4"), (1, 1, 2, 97, "G#4"),
                       (1, 4, 2, 105, "A4"), (1, 7, 5, 113, "B4")]))
REPLY = notes([(1, 12, 1, 93, "B5"), (1, 13, 1, 76, "A5"), (1, 14, 1.5, 94, "G#5"),
               (3, 12, 1, 94, "E5"), (3, 14, 1, 84, "B5"), (3, 15, .75, 92, "C#6")])

# Leave the kick out of the first two taps. The glass keys take the top of each chord a beat late.
FLASH = notes([(0, 0, 1, 117, "C#5"), (0, 2, 1, 101, "C#5"), (1, 11, 2, 101, "G#4"),
               (2, 0, 1, 120, "C#5"), (2, 2, 1, 112, "C#5"), (2, 5, 5, 109, "E5")], 4)
GLINT = notes((i, s, ln, v, pitch) for i, ch in enumerate(CHORDS)
              for s, ln, v, pitch in [(0, 6, 89, ch[:2]), (4, 4, 93, ch[2:]), (11, 3, 74, ch[1:3])])
TICK = drums(2, s3="..4...4...5...4.", s5="........6.......", s11="................" "..............5.")
HALF = drums(2, s1="X.....7....8...." "X..6......8...7.", s5="........8.......", s2="........7.......",
             s3="6.3.5.345.3.5.4." "5.3.6.3.5..54.36", s4="......5.........").trick(31, "multiply", 3, sound=3)
LOW = line((r, fig) for r, fig in zip(ROOTS, [
    [(1, 0, 5, 109, 0), (7, 12, 1, 86, 0), (12, 0, 3, 95, 0)],
    [(1, 0, 2, 107, 0), (4, 0, 5, 111, 0), (11, 7, 2, 93, 0)],
    [(1, 0, 5, 114, 0), (7, 0, 3, 96, 0), (12, 12, 2, 95, 0)],
    [(1, 0, 7, 109, 0), (11, 7, 1, 82, 0), (13, 0, 2, 98, 0)]]))
VERSE = notes([(0, 3, 1, 97, "F#4"), (0, 5, 2, 104, "A4"), (0, 8, 1, 90, "A4"),
               (0, 10, 1, 96, "A4"), (0, 13, 5, 117, "G#4"), (1, 4, 2, 98, "F4"),
               (1, 7, 4, 107, "C#4"), (2, 3, 1, 95, "C#4"), (2, 5, 2, 110, "E4"),
               (2, 8, 1, 100, "F#4"), (2, 10, 1, 95, "F#4"), (2, 13, 5, 113, "A4"),
               (3, 4, 2, 99, "G#4"), (3, 7, 6, 106, "E4")])
RUSH = notes([(0, 3, 1, 96, "F#4"), (0, 5, 2, 106, "A4"), (0, 8, 2, 98, "A4"),
              (0, 11, 3, 105, "C#5"), (1, 1, 4, 112, "B4"), (1, 6, 4, 100, "G#4"),
              (2, 0, 5, 115, "A4"), (2, 6, 1, 95, "G#4"), (2, 8, 2, 99, "A4"),
              (2, 11, 4, 111, "C#5"), (3, 1, 2, 101, "B4"), (3, 4, 8, 109, "A4")])

# Bm7 to C#7. The bells keep climbing while the bass stays put for the last two bars.
RISE = notes([(0, 0, 6, 112, "F#4"), (0, 7, 3, 99, "A4"), (0, 11, 8, 116, "B4"),
              (1, 5, 2, 96, "A4"), (1, 8, 6, 114, "C#5"), (2, 0, 5, 111, "B4"),
              (2, 6, 2, 92, "C#5"), (2, 9, 6, 113, "D5"), (3, 0, 10, 117, "F5")])
STAIRS = held(voicings("D3 F#3 A3 | E3 A3 C#4 | F#3 B3 D4 | F3 G#3 B3"), len_=12, vel=80)
CLIMB = line((r, [(1, 0, 10, 106, 0)]) for r in ("B1", "C#2", "C#2", "C#2"))
ROLL = TICK.then(drums(2, s1="X...8...X...8..." "X...............", s2="5.5.5.5.6.6.7.7." "67778899........",
                       s3="..5...5...6...6." "..6...6........."))
LIFT = mod_pat(32, 2, lane(saw, "cut", bars={0: 42, 3.5: 105}),
               lane(solo, "send1", bars={0: 18, 2.75: 25, 3.5: 84}),
               lane("mst", "dfilt", "slow_start", bars={0: 64, 2: 64, 3.75: 34}))

# Break the tag into sixteenths and fill its rests with clipped bass.
STUTTER = notes([(0, 0, 1, 121, "C#5"), (0, 2, 1, 108, "C#5"), (0, 3, .75, 86, "C#5")]).trick(3, "multiply", 2)
CHOPPED = STUTTER.then(notes([(0, 6, 1, 98, "F4"), (0, 8, 2, 113, "G#4")]))
ECHO = STUTTER.then(notes([(0, 7, 1, 98, "G#4"), (0, 9, 2, 113, "A4")]))
TEETH = notes([(0, 6, 2, 97, "D3"), (0, 9, 1, 88, "D3"), (0, 12, 3, 103, "A2"),
               (1, 0, 3, 96, "C#3"), (1, 13, 2, 91, "G#2"), (2, 5, 2, 102, "F#2"),
               (2, 8, 1, 94, "F#3"), (2, 11, 4, 107, "F#2"), (3, 1, 2, 91, "E3"), (3, 5, 2, 86, "B2")])
SKIP = drums(2, s1="X.....X..7..X..." "X..7....X....7..", s5="....8.......8...", s3="..6..3....6...54",
             s7="................" "..........5....6")
BREAK = held(voicings("B3 D4 F#4 A4 | A3 C#4 E4 G#4 | G#3 B3 D4 F#4 | G#3 B3 C#4 F4"), len_=13, vel=89)
HUSH = notes([(0, 2, 8, 109, "D5"), (0, 11, 4, 98, "C#5"), (1, 1, 10, 104, "A4"),
              (2, 0, 6, 105, "B4"), (2, 7, 3, 97, "A4"), (2, 11, 6, 110, "G#4"),
              (3, 4, 9, 109, "F4")])
FADE = mod_pat(16, 4, lane(solo, "send2", bars={0: 66, 3.75: 96}),
               lane(keys, "cut", bars={0: 79, 2: 99, 3.75: 40}))
LAND = notes([(0, 0, 1, 112, "C#5"), (0, 2, 1, 102, "C#5"), (0, 5, 3, 109, "A4"),
              (1, 2, 5, 96, "G#4"), (2, 0, 1, 112, "F#4"), (2, 2, 3, 99, "F#4")], 4)
LAST = notes([(0, 0, 12, 86, CHORDS[0]), (1, 0, 14, 77, CHORDS[1]),
              (2, 0, 19, 89, ("F#3", "A3", "C#4", "G#4"))], 4)

# On the second chorus, pass the last two bars to the high square wave. Leave a beat free for the break.
SWAP = HOOK.then(TAG).then(ECHO)
RUN = REPLY.then(notes([(1, 12, 1, 92, "G#5"), (1, 14, 1, 79, "B5"),
                        (2, 5, 3, 106, "E5"), (2, 9, 1, 92, "C#5"), (2, 11, 4, 103, "A4"),
                        (3, 0, 1, 98, "B4"), (3, 2, 1, 91, "B4"), (3, 4, 3, 104, "E5")], 4))

# The last chorus climbs past E to F#, with a slower line underneath. Double the hats on the way out.
HIGH = TAG.then(notes([(0, 0, 1, 118, "C#5"), (0, 2, 1, 110, "C#5"), (0, 5, 2, 112, "E5"),
                       (0, 8, 6, 117, "F#5"), (0, 14, 1, 90, "E5"), (1, 0, 3, 112, "C#5"),
                       (1, 5, 2, 96, "B4"), (1, 8, 4, 110, "A4")]))
DUET = notes([(0, 5, 5, 91, "F#4"), (0, 11, 6, 103, "A4"), (1, 2, 9, 99, "F4"),
              (2, 5, 3, 98, "A4"), (2, 8, 7, 101, "C#5"), (3, 0, 4, 93, "A4"),
              (3, 5, 2, 88, "G#4"), (3, 8, 5, 100, "E4")])
FIRE = BEAT + drums(2, s3=".3.3.3.4.3.3.3.4", s7="................" ".............5.6")
OPEN = mod_pat(32, 4, lane(saw, "cut", bars={0: 72, 4: 103, 7.75: 114}),
               lane(chop, "send1", bars={0: 22, 6: 22, 7.75: 78}))
TAIL = mod_pat(16, 4, lane(chop, "send1", bars={0: 52, 1: 88, 2.5: 42}),
               lane(keys, "send2", bars={0: 60, 2: 96}))

intro = song.part("flash", 4, {kit: TICK, keys: GLINT, chop: FLASH, ping: REPLY})
verse = song.part("verse", 8, {kit: HALF, bass: LOW, keys: GLINT, solo: VERSE.then(RUSH)})
pre = song.part("up", 4, {kit: ROLL, bass: CLIMB, saw: STAIRS, solo: RISE}, mod=LIFT)
chorus = song.part("tap", 8, {kit: BEAT, bass: BOUNCE, saw: PUSH, chop: HOOK, ping: REPLY})
flip = song.part("flip", 4, {kit: SKIP, edge: TEETH, chop: CHOPPED.then(ECHO), bass: LOW, ping: REPLY})
second = song.part("reply", 8, {kit: HALF, edge: TEETH, solo: RUSH.then(VERSE), bass: LOW, ping: REPLY})
swap = song.part("switch", 8, {kit: BEAT, bass: BOUNCE, saw: PUSH, chop: SWAP, ping: RUN})
bridge = song.part("glass", 4, {keys: BREAK, solo: HUSH}, mod=FADE)
last = song.part("again", 8, {kit: BEAT.then(BEAT).then(FIRE).then(FIRE), bass: BOUNCE, saw: PUSH,
                             chop: HOOK.then(HIGH), ping: REPLY, solo: DUET}, mod=OPEN)
end = song.part("sign", 4, {keys: LAST, chop: LAND}, mod=TAIL)
song.order(intro, verse, pre, chorus, flip, second, pre, swap, bridge, last, end)

if __name__ == "__main__":
    song.main()
