# RESON-8 licensing

RESON-8 is free software, file by file: each file says its licence in its first lines (`SPDX-License-Identifier`).
Most are under the Mozilla Public License, version 2.0 (`MPL-2.0`, full text in `LICENSE`); the third-party parts are
under the licences the two lists below state (MIT, Apache-2.0 and BSD for the code in "Where the code comes from",
CC0 1.0 for the recorded material and the SIL Open Font License 1.1 for the fonts in "Third-party material"), and the
radio's tables and calibration are JieLi's under Apache-2.0. **No file in the application is GPL-3.0-only any more**, so the firmware and the browser
emulator, as a whole, are under **MPL-2.0** too: the source you must make available is the MPL-2.0 files' and your
changes to them, file by file, and each file stays what its header says — take one out and it is that on its own.
Because none of them is marked "Incompatible With Secondary Licenses", they can still be combined with GPL-3.0 code
(MPL-2.0 section 3.3): a product that adds GPL-3.0 code makes its own whole GPL.

`COPYING` is GPL-3.0's text. The one GPL-3.0-only part in the tree is fm1-base's opt-in Ableton Link (`base/link/`,
`base/examples/link/`, and tests in `base/tests/wifi/`): RESON-8 does not enable it, and none of it is compiled into the
firmware.

RESON-8 has none of Melodee's synth engines or drum models. What it uses of Melodee's is platform code in `base/`, under
MPL-2.0 with its authors' agreement: the USB MIDI host, the second core's start and the packed boot images
(`base/LICENSING.md`, `base/bsp/NOTICE`).

LOOM-8 was GPL-3.0-only up to 0.7. Its author relicensed it to MPL-2.0 for 0.8, so that it can link JieLi's
Bluetooth libraries (binary only), as fm1-base allows a firmware to. It now runs Bluetooth on fm1-base's own stack
instead, and links nothing of JieLi's. Before that, every part that was not his own
was checked (fm1-base's `skill/felucca-to-fm1-base/RULES.md`): fm1-base's `tools/provenance.py` finds no lines of
Felucca, Melodee or Jangada outside `base/`; the files that said they were adapted were compared function by
function; what had been taken over was written again from what it does (the sample tools' WAV reading and IMA
ADPCM, the samples protocol's helpers in `app/samples.c`, the tests' instruction counter), or is used with its
author's permission (9W9's, below).

RESON-8 is derived from [LOOM-8](https://github.com/charlesvestal/fm1-loom) by Charles Vestal (MPL-2.0). Both are built
on [fm1-base](https://github.com/tidelands/fm1-base) and
[felucca-bsp](https://github.com/hugelton/felucca-bsp), vendored in `base/` (felucca-bsp is `base/bsp`),
MPL-2.0 file by file. They come from [Felucca](https://github.com/hugelton/Felucca) by Leo Kuroshita
(@kurogedelic, Hügelton Instruments), whose code is in them under MPL-2.0 with his permission
(hugelton/felucca-bsp#4), from keremimo's dual-core audio (felucca-bsp#5), from Melodee's USB MIDI host by Adrien
Tibi and Kerem Kilic (felucca-bsp#7, `base/bsp/NOTICE`), from Henri David's Bluetooth stack (Optimist, below) and
from Charles Vestal's platform layer of the FM-1 firmwares; see `base/LICENSING.md` and `base/CREDITS.md`.

LOOM-8, and so RESON-8, is inspired by the teenage engineering OP-XY's way of working. RESON-8 is an independent
project, not affiliated with, endorsed by or derived from teenage engineering, M-VAVE or JieLi. Their names, and those
of other instruments, are used only descriptively and belong to their owners.

## Where the code comes from

| What | Origin | Licence |
| --- | --- | --- |
| The platform: the FM-1's hardware, the loader and the update, USB, the store, the screen and its fonts, the installer, the host simulator and the browser emulator's core, the Bluetooth glue (`base/device/bt_own*.c`) | fm1-base and felucca-bsp (`base/`) | MPL-2.0 |
| Bluetooth MIDI, pairing, MIDI devices and Bluetooth audio (`base/bt/`) and the radio drivers (`base/bsp/chip/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_bredr.h`), except the parts in the next three rows | [Optimist](https://github.com/w0ts/optimist)'s own Bluetooth stack, Copyright (C) 2026 Henri David (hdavid), offered under GPL-3.0-only or MPL-2.0 ([w0ts/optimist#55](https://github.com/w0ts/optimist/issues/55)) | MPL-2.0 (taken under it) |
| The SBC encoder Bluetooth audio sends (`base/bt/br/sbc/`) | Android's Bluetooth stack (AOSP), Copyright 1999-2012 Broadcom Corporation, two files changed and marked so | Apache-2.0 (`base/LICENSES/Apache-2.0.txt`) |
| The elliptic-curve keys of Bluetooth pairing (`base/bt/br/uECC*`, `types.h`, the `.inc` files) | [micro-ecc](https://github.com/kmackay/micro-ecc) by Kenneth MacKay | BSD-2-Clause (below) |
| The radio's start-up tables (`base/bsp/chip/ble_rf_tables_v15.h`) and its calibration at every start (`base/bsp/chip/fm1_rf_cal.h`) | JieLi's AC79 SDK (Copyright (c) 2024-2026 Zhuhai Jieli Technology Co., Ltd.): the tables as M-VAVE's stock V15 firmware runs them (Copyright (c) 2026 Zhuhai Shengke / M-VAVE, `fm1_open`), the calibration rewritten in C by Charles Vestal; each header states the changes (`base/bsp/NOTICE`) | Apache-2.0 (`base/LICENSES/Apache-2.0.txt`) |
| The DSP (`app/dsp/`, but the third-party parts below), the sequencer (`app/seq/`), the engine (`app/engine.c`), the project (`app/project.c`, `app/lz.c`), the pages and the input (`app/pages.c`, `app/ui.c`), the samples protocol (`app/samples.c`), the glue to fm1-base (`app/app.h`, `app/app.c`, `app/plat_loom.c`), the simulator's part (`app/host.c`), the emulator page (`app/web/emu/`), the web pages (`app/web/`), the words (`app/words.tsv`, `app/web/words/`), the tools (`tools/`), the tests (`tests/`), the docs (`docs/`) | LOOM-8 by Charles Vestal, Copyright (C) 2026, with RESON-8's own changes and additions: including what it took from his own firmwares X0X (the engine's command queue, the overload guard, `lz.c` and the project's stream, the sequencer's discipline, the master compressor, PUMP and limiter), Polly (the menus) and NuSaw | MPL-2.0 |
| `app/gfx_loom.c`, `tools/gen_font.py`: the text drawing and the faces' rendering | fm1-base's `device/gfx.c` and `tools/gen_font.py` (Leo Kuroshita's code there, felucca-bsp#4), with LOOM-8's own compact fonts, anti-aliased drawing and layout audit | MPL-2.0 |
| The IMA ADPCM codec (`app/dsp/sample.c`, `tools/sampleio.py`) | the IMA standard (IMA Digital Audio Focus and Technical Working Groups, "Recommended Practices for Enhancing Digital Audio Compatibility in Multimedia Systems", 1992): its tables and algorithm | MPL-2.0 (the code) |
| The plate reverb in `app/dsp/fx.c` (`do_reverb`) and the delay's time slew | after [9W9](https://github.com/athousanddetails/schwung-9W9)'s reverb (`er99_verb_tick`), by athousanddetails, through X0X's port; LOOM-8 adds the modulated taps and the stereo | MPL-2.0, with the permission of 9W9's author, athousanddetails (below) |
| The screen reader's words (`app/words.tsv`, `app/web/words/`) | [fm1-reader](https://github.com/charlesvestal/fm1-reader)'s protocol (fm1-base's `device/announce.c`, `tools/gen_words.py`) | MPL-2.0 |
| The idea of the hybrid engine: a recorded attack that continues as a modelled tail (`app/dsp/hybrid.c`) | inspired by [fm1-piano](https://github.com/FartyPants/fm1-piano) by FartyPants; no code from it | credit only |
| The engine frames (`app/dsp/`, `tools/gen_wavetables.py`) | LOOM-8's jacquard, by Charles Vestal, adapted | MPL-2.0 |
| The idea of a browser emulator for FM-1 firmware (`app/web/emu/`) | [Groove OS](https://www.groove-os.com/) by Peter Gombos, whose site runs its firmware in the browser; no code from it | credit only |
| The idea of building the code that never runs per sample for size (`tools/size_fns.py`) | Melodee's (`tools/size_fns.py` there); no code from it | credit only |
| What the second core and the tests' timing learned on the device | Melodee's dual-core audio (keremimo) and Jangada (zednaked); no code from them in LOOM-8 (fm1-base's second core is keremimo's, by his agreement: felucca-bsp#5) | credit only |
| The reverb's shimmer in `app/dsp/fx.c` (`lush_ticks`: its two heads an octave up, their crossfade and filters) | after [Chordism](https://github.com/charlesvestal/schwung-chordism)'s shimmer, Copyright (c) 2026 Charles Vestal, through LOOM-8 (`feebbd13`); lush and lush S are Dattorro's plate (J. Dattorro, "Effect Design, Part 1", JAES 45(9), 1997), LOOM-8's own code | MIT (as NuSaw's, below) |
| the chorus in `app/dsp/fx.c` (its stepped, slewed triangle on a short line) | after [NuSaw](https://github.com/charlesvestal/nusaw-plugin), Copyright (c) 2026 Charles Vestal | MIT (below) |
| the gate in `app/dsp/efx_ins.c` (its patterns: `GT_LV`, `GT_PAT`; its vary: `efx_gate_levels`) | after Open-XY's Trance Gate ([Open-XY](https://github.com/etcetc000/open-xy)), Copyright (c) 2026 Open-XY contributors | MIT (below) |
| lofi's wave RAM table in `app/dsp/lofi.h` (`CHIP_WRAM`), transcribed; the engine's signal path is after the same source, written fresh | [Felucca-Engines](https://github.com/hugelton/Felucca-Engines) `d026007` (`src/eng_lofi.c`), Copyright (c) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments | MIT (below) |
| `app/dsp/psxrev.h` (the reverb's PlayStation modes) | ported from [schwung-psxverb](https://github.com/charlesvestal/move-everything-psxverb), Copyright (c) 2025 Charles Vestal; the register sets and the resampling filter are psx-spx's documentation of the PlayStation's SPU | MIT (below) |
| The x models in `app/dsp/drumline.c` (x kick, x snare, x hat, x clap, x tom, x rim, x fm, x noise: `x_start`, `x_render`) | ported from [MACHINEDRUM](https://github.com/Omodaka9375/machinedrum) (`src/drums.js`, `src/audio.js`), Copyright (c) 2026 Branislav Đalić | MIT (below) |
| sophie in `app/dsp/drumline.c` (`sophie_start`, `sophie_render`) | ported from [Sophie](https://github.com/mestela/schwung-sophie) (`src/dsp/sophie.c`), Copyright (c) 2026 Matt Estela and the digisophie contributors, through SPH-16's port | MIT (below) |
| `app/dsp/digisophie.c`, `digisophie.h`, `digisophie_sin.inc` (clang) | [digisophie](https://github.com/soejrd/digisophie) (`sophie.c`), Copyright (c) 2026 Matt Estela, unchanged | MIT (below) |
| `app/dsp/h1/` (the engine h1: TIDE, KNOT, PIP, LAVA, TURBO, KOI, URCHIN, INK, HAUNT and ORBIT) | ported from [h1](https://github.com/jakehandy/h1) `c7734d9` (`core/inst_tide.c`, `inst_knot.c`, `inst_pip.c`, `inst_lava.c`, `inst_turbo.c`, `inst_koi.c`, `inst_urchin.c`, `inst_ink.c`, `inst_haunt.c`, `inst_orbit.c`, `dsp.h`, `mathx.h`, `internal.h`), Copyright (c) 2026 Jake Handy (`app/dsp/h1/LICENSE`) | MIT (below) |
| Seventeen themes' colors in `app/pages/state.c` (`THEMES[]`: monokai to catppuccin latte) | after Monokai (Wimer Hazenberg's, in the values of Visual Studio Code's theme), Gruvbox, Everforest, Solarized, One Dark, Dracula, Catppuccin, Rosé Pine, Nord, Tokyo Night, Kanagawa, Ayu, Night Owl and SynthWave '84 (`CREDITS.md` has the links), many of the colors changed or added | MIT (below) |

## Third-party material

- The fonts RESON-8 draws with (`base/assets/fonts/`, rendered by `tools/gen_font.py`): Barlow Semi Condensed
  (SIL Open Font License 1.1, `base/assets/fonts/Barlow-OFL.txt`) and Terminus (SIL Open Font License 1.1,
  `base/assets/fonts/Terminus-LICENSE.txt`).
- JieLi's AC79 SDK (Apache-2.0; not part of this tree: see `BUILDING.md`): the package tool (fm1-base's
  `tools/fm1pkg_make.py`) uses three of its files. No JieLi library is linked: Bluetooth runs on fm1-base's own
  stack (fm1.toml `ble_stack = "own"`), and the build checks that nothing of JieLi's is in. The radio's tables and
  calibration above are JieLi's code under Apache-2.0, in felucca-bsp's source.
- micro-ecc, in the Bluetooth stack, is under the BSD 2-Clause License (also in `base/LICENSES/BSD-2-Clause-micro-ecc.txt`):

```
Copyright (c) 2014, Kenneth MacKay
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:
 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

- The hybrid's recorded attack (`tools/hybrid/piano.atk`, compiled into the image as `HYB_PIANO_ADP`/`HYB_PIANO_CK`,
  `app/dsp/hybrid.c`'s builtin piano set, and rebuilt by `tools/gen_hybrid.py`): cut from the Versilian Community
  Sample Library (VCSL, https://github.com/sgossner/VCSL), CC0 1.0, commit `c1ea7bc`, Kawai grand, sustain, velocity
  layer 3. The eight recordings it is derived from, their MIDI roots and their SHA-256 hashes are in
  `tools/hybrid/SOURCE.txt`; `tools/hybrid_cal.py` makes the attack from them.
- The hybrid's guitar set (`tools/hybrid/guitar/guitar.atk`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set guitar`): cut from the **FreePats Spanish classical guitar**, version 2019-06-18,
  recorded in 2008 by roberto@zenvoid.org for the FreePats project, published under the terms of Creative Commons CC0
  public domain dedication (https://creativecommons.org/publicdomain/zero/1.0/); repo
  `freepats/spanish-classical-guitar`, commit `6f4eb1b092acc88f5448cea1a0001bd07b971af8`. The three recordings it is
  derived from, their MIDI roots and their SHA-256 hashes are in `tools/hybrid/guitar/SOURCE.txt`.
- The hybrid's upright bass set (`tools/hybrid/bass/bass.atk`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set bass`): cut from **VSCO 2 CE** (VS Chamber Orchestra: Community Edition),
  solo contrabass pizzicato, recorded by Sam Gossner and Simon Dalzell. The repository's LICENSE is CC0 1.0 Universal
  (https://creativecommons.org/publicdomain/zero/1.0/), and its `Readme.txt` asks for credit to Versilian Studios/Sam
  Gossner and Ivy Audio/Simon Dalzell, and a link to the VSCO: CE homepage
  (https://vis.versilstudios.com/vsco-community.html); repo `sgossner/VSCO-2-CE`, commit
  `440300901dfe9275fd84e0b7763af1f8443ae62e`. The six recordings it is derived from, their MIDI roots and their
  SHA-256 hashes are in `tools/hybrid/bass/SOURCE.txt`.
- The hybrid's flute set (`tools/hybrid/flute/flute.atk` and `flute.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set flute`): cut from **VSCO 2 CE** (VS Chamber Orchestra: Community Edition), flute,
  sustained without vibrato (`susNV`) for its roots and with vibrato (`susvib`) for their motion, recorded by Sam Gossner
  and Simon Dalzell. The repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/),
  and its `Readme.txt` asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the
  VSCO: CE homepage (https://vis.versilstudios.com/vsco-community.html); repo `sgossner/VSCO-2-CE`, commit
  `440300901dfe9275fd84e0b7763af1f8443ae62e`. The twelve recordings it is derived from (six roots, six vibrato takes),
  their MIDI notes and their SHA-256 hashes are in `tools/hybrid/flute/SOURCE.txt`.
- The hybrid's trumpet set (`tools/hybrid/trumpet/trumpet.atk` and `trumpet.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set trumpet`): cut from **VSCO 2 CE** (VS Chamber Orchestra: Community Edition), trumpet,
  sustained straight (`sus`) for its roots and with vibrato (`susvib`) for their motion, recorded by Sam Gossner and
  Simon Dalzell. The repository's LICENSE is CC0 1.0 Universal (https://creativecommons.org/publicdomain/zero/1.0/), and
  its `Readme.txt` asks for credit to Versilian Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the VSCO:
  CE homepage (https://vis.versilstudios.com/vsco-community.html); repo `sgossner/VSCO-2-CE`, commit
  `440300901dfe9275fd84e0b7763af1f8443ae62e`. The twelve recordings it is derived from (six roots, six vibrato takes),
  their MIDI notes and their SHA-256 hashes are in `tools/hybrid/trumpet/SOURCE.txt`.
- The hybrid's violin set (`tools/hybrid/violin/violin.atk` and `violin.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set violin`): cut from the **University of Iowa Electronic Music Studios' Musical Instrument
  Samples**, violin 2012 (Lawrence Fritts), arco, mf, mono -- chromatic scale files cut into one note each by
  `tools/iowa_cut.py`. The collection is not a CC0 deed and not a repository: its page
  (https://theremin.music.uiowa.edu/MIS.html) says the recordings "may be downloaded and used for any projects, without
  restrictions", so this source is **pinned by hash** -- each downloaded file's URL, SHA-256 and fetch date, and the
  notes six roots come from, are in `tools/hybrid/violin/SOURCE.txt`, beside the SHA-256 of every note the set is
  derived from.
- The violin set's vibrato is borrowed from **VSCO 2 CE** (VS Chamber Orchestra: Community Edition), solo violin, `Arco
  Vib` (CC0 1.0, https://creativecommons.org/publicdomain/zero/1.0/; repo `sgossner/VSCO-2-CE`, commit
  `440300901dfe9275fd84e0b7763af1f8443ae62e`, whose `Readme.txt` asks for credit to Versilian Studios/Sam Gossner and
  Ivy Audio/Simon Dalzell, and a link to the VSCO: CE homepage https://vis.versilstudios.com/vsco-community.html): only
  its measured vibrato rate and per-partial flicker, at half its depth, enter the set -- no VSCO violin audio is in the
  region. Its fifteen takes' SHA-256 hashes are in `tools/hybrid/violin/SOURCE.txt`.
- The hybrid's cello set (`tools/hybrid/cello/cello.atk` and `cello.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set cello`): derived from the **Karoryfer x bigcat cello**, played by Kamila Borowiak,
  sustained arco, the mp layer and at C4 the p layer (CC0 1.0, https://creativecommons.org/publicdomain/zero/1.0/, the repository's
  `LICENSE`); repo `sfzinstruments/karoryfer-bigcat.cello`, commit `6fd75fbfc1dbb3109bf26220ba1adea46188a18b`. Its
  vibrato rate and per-partial flicker are measured from the VSCO 2 CE solo violin, as the violin set's are, and no
  VSCO audio is in this set. The six recordings, their MIDI notes, the vibrato takes and the SHA-256 hashes are in
  `tools/hybrid/cello/SOURCE.txt`.
- The hybrid's EP200 set (`tools/hybrid/ep200/ep200.atk` and `ep200.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set ep200`): derived from **Wurlitzer EP200 samples by Greg Sullivan (sullivang.net), CC BY 3.0**
  (https://creativecommons.org/licenses/by/3.0/), the forte layer, from repo `sfzinstruments/GregSullivan.E-Pianos`,
  commit `8c3e581acda3594b553948ff0222d4f84a698376` (`Wurlitzer EP200/Samples/*.flac`, decoded to WAV with `flac -d`).
  The licence asks for this credit, and it is the one set here that is not CC0 or "without restrictions": admitted by
  the owner for this set (2026-12-09). The six recordings it
  is derived from, their MIDI notes and their SHA-256 hashes are in `tools/hybrid/ep200/SOURCE.txt`.
- The hybrid's harp set (`tools/hybrid/harp/harp.atk` and `harp.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set harp`): derived from **VSCO 2 CE** (VS Chamber Orchestra: Community Edition), harp, mf
  (CC0 1.0, https://creativecommons.org/publicdomain/zero/1.0/), whose `Readme.txt` asks for credit to Versilian
  Studios/Sam Gossner and Ivy Audio/Simon Dalzell, and a link to the VSCO: CE homepage
  (https://vis.versilstudios.com/vsco-community.html); repo `sgossner/VSCO-2-CE`, commit
  `440300901dfe9275fd84e0b7763af1f8443ae62e`. The six recordings, their MIDI notes and SHA-256 hashes are in
  `tools/hybrid/harp/SOURCE.txt`.
- The hybrid's steel-string set (`tools/hybrid/steel/steel.atk` and `steel.rec`, the region's payload, and rebuilt by
  `tools/hybrid_cal.py --set steel`): derived from **Meta Open Sound**'s Meta Steel Guitar (CC0 1.0,
  https://creativecommons.org/publicdomain/zero/1.0/), repo `facebookincubator/Meta-open-sound`, release
  `meta-steel-guitar-v1.0.0`, `meta-steel-guitar-wav.zip` (SHA-256
  `771561fd4090d5614149f6dae5141586cea8dd0f5989a55fa7a9f85473fe1310`). The six recordings, their MIDI notes and SHA-256
  hashes are in `tools/hybrid/steel/SOURCE.txt`. Both guitar sets also use eight short contacts from the same release.
  `tools/hybrid_pick.py` adds modelled catches to the four longer contacts and writes `tools/hybrid/steel/pick.pcm`
  for the resource region. The source files, cut points and
  SHA-256 hashes are in `tools/hybrid/steel/PICK.txt`.
- The plate reverb's code comes from [9W9](https://github.com/athousanddetails/schwung-9W9), a TR-909 model by
  athousanddetails, through X0X's port, and is in LOOM-8 under MPL-2.0 with his permission, on the condition that it
  is credited to athousanddetails: athousanddetails, asked whether the plate reverb's code (and the sample renders
  then in the tree) could be used in this firmware relicensed under MPL-2.0, answered (Discord, 2026-10-25): "Yeah, as
  long as it's stated it's athousanddetails on it, yes". The recorded samples it also covered have left the tree
  (the sampler out, 2026-11-17).
- The reverb's PlayStation modes come from schwung-psxverb, and
  the chorus from NuSaw and lush's shimmer from Chordism (both Copyright (c) 2026 Charles Vestal), under the MIT
  License:

```
Copyright (c) 2025, 2026 Charles Vestal

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

- The gate's patterns and vary, after Open-XY's Trance Gate, under the MIT License. The Trance Gate's own source
  file was not found (2026-12-18); this is upstream LOOM's credit (`1f4220d1`), accepted by the owner:

```
Copyright (c) 2026 Open-XY contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

- The x models are ported from MACHINEDRUM, sophie from Sophie, and clang is digisophie, each under the MIT License:

```
Copyright (c) 2026 Branislav Đalić (MACHINEDRUM)
Copyright (c) 2026 Matt Estela (Sophie; digisophie)
Copyright (c) 2026 digisophie contributors (Sophie)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

- The engine h1 (`app/dsp/h1/`) is ported from h1, under the MIT License
  (`app/dsp/h1/LICENSE`):

```
MIT License

Copyright (c) 2026 Jake Handy

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

- lofi's wave RAM table (`app/dsp/lofi.h`) comes from Felucca-Engines, under the MIT License:

```
Copyright (c) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

- Seventeen of the themes (`app/pages/state.c`) are based on these palettes, each under the MIT License:

```
Copyright (c) 2015 - present Microsoft Corporation (Visual Studio Code's Monokai theme)
Copyright (c) Pavel Pertsev (Gruvbox)
Copyright (c) 2019 sainnhe (Everforest)
Copyright (c) 2011 Ethan Schoonover (Solarized)
Copyright (c) 2016 GitHub Inc. (One Dark)
Copyright (c) 2023 Dracula Theme (Dracula)
Copyright (c) 2021 Catppuccin (Catppuccin)
Copyright (c) 2023 Rosé Pine (Rosé Pine)
Copyright (c) 2016-present Sven Greb (Nord)
Copyright (c) 2018-present Enkia (Tokyo Night)
Copyright (c) 2021 Tommaso Laurenzi (Kanagawa)
Copyright (c) Konstantin Pschera (Ayu)
Copyright (c) 2018 Sarah Drasner (Night Owl)
Copyright (c) 2019 Robb Owen (SynthWave '84)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
