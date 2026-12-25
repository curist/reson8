# Composing for RESON-8

## Start a session

Copy this into a new session in the RESON-8 repo. An artist, a track or a recording is enough.

> Follow `tools/demos/COMPOSING.md`. My reference is **[artist, track or audio file]**.
> Curate a band for it and write **[one song or a set]** on the current firmware.
> I especially like **[optional moment, timestamp or feeling]**.
> Choose the sounds, tempo and arrangement. Render it, listen back, refine it and give me a matched comparison.

For a revision, try “Keep the groove in **[song]**. I like **[moment]**. Make the return feel **[a few words]**.”
Keep the previous take available. Commit or install only when requested. For installation, use the requested
song-to-slot mapping.

## From reference to band

1. **Listen.** Compare the opening, a busy passage, a transition and the ending. For a long set, check several
   sections for changes of tempo or instrumentation. Pick two or three moments worth learning from and say what
   the players do there. Distinguish what you heard from what you inferred. If you only have an artist name,
   explain the direction you chose and which recordings, if any, you could actually audition.
2. **Choose what to keep.** Translate each observation into a musical choice. For example, if the kick feels
   big even at low volume, try leaving the first sixteenth of the bass part empty. Write fresh melodies,
   rhythms and voicings. Leave the reference audio out of the deliverables.
3. **Audition the band.** Review [recent bands](bands/) and the host's available presets. Try a short phrase
   with the rhythm section, then with the lead and harmony. Compare at least two sounds for the defining part
   in context. Pick the one that leaves room for the other players. Put the lineup, starting levels, pans,
   inserts and two shared sends in the song's own file when you are building only one song; the band
   selection/configuration should stay there, with no separate band file. Put them in
   `tools/demos/bands/<band>.py` instead only when building a set of more than one song, and import it from
   each song. Choose up to eight tracks. For a set, keep the players in the same places and let different
   ones lead each song.

## Write and revise

Use [songkit](songkit.py) and a separate `tools/demos/<song>.py` for each piece. Keep firmware stress songs
under [stress_test/](stress_test/) with `source=__file__` on the Song so its score names the correct script.
Both directories share one set of song names. Use the nested path for direct Python commands and the bare
song name for rendering and linting.

Give each song a recognizable
phrase, a contrasting passage and a reason to hear the phrase again. Decide which instrument drops out,
which one answers and what changes on the last pass. Keep the musical moves in the saved project so the FM-1
can play the arrangement on its own.

Treat everyday descriptions as directions to audition. Pick one change, listen in context and keep what helps.

| If the request is… | Try… | Listen for… |
| --- | --- | --- |
| Richer | Keep a common note while an inner voice moves, or let the next instrument finish the phrase. | Can you still follow the original hook? |
| More alive | Nudge a reply, vary the accents or change just the last bar before a scene switch. | Does the pulse still feel steady? |
| More spacious | Leave a rest after the lead and raise its delay send for the last note. | Does the echo clear before the answer? |
| Bigger return | Thin the preceding bar, then bring back the low end or lift the hook an octave. | Does the return land at the same playback volume? |

Inlet examples include [the octave return](sun_ferry.py), [the marimba and piano trading roles](skipping_stones.py)
and [the guitar break that foreshadows the ending](after_swim.py). Choose a new palette for each new reference.

## Check and deliver

- Run `make host`, then `python3 tools/demos/<song>.py --check` with NumPy and SciPy available. Inspect scene
  playback, MOD save/load, voice peaks, modelled load, stems and gaps. Listen to the joins and the final decay.
  Host measurements describe the simulation. Identify any checks that need a device.
- Render with [render.sh](render.sh). Keep each take's WAV, M4A and generated score together under
  `build/demos/out/<band>/<take>/` before the next run overwrites shared outputs. If AAC conversion fails,
  encode the verified mix WAV with FFmpeg. Keep the score scripts in source control and generated audio and
  `.xy` files under `build/`.
- Compare the same passage from both takes at matched perceived loudness, original first. Deliver the revised
  tracks, the short comparison and the WAVs and scores. For a set, add a continuous mix with chapters.
  Mention any transitions or processing exclusive to the listening copies.
- The linter checks Git's inventory, so use `git add -N` for new song scripts. Update only the intended hashes
  with `python3 tools/lint_demos_xy.py --update <song>`. Run `make lint-demos`, `make lint-headroom` and
  `make check`. Confirm that the regenerated scores match the ones archived with the listening copies.
- For an explicitly requested device transfer, use [song_to_unit.py](../song_to_unit.py) with a host matching
  the running firmware. Verify the backup, the changed slots and the byte-for-byte read-back. Include the
  recovery path. A song transfer leaves the firmware in place.
