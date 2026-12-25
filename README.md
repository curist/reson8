# RESON-8

A personal fork of [LOOM-8](https://github.com/charlesvestal/fm1-loom), Charles Vestal's groovebox firmware for the M-VAVE FM-1, made to run at 320 MHz,
with its own set of synths.

> **Before you flash:** I run my FM-1 at 320 MHz. If yours runs at 360 MHz, patch in a small voltage change first:
> [see below](#running-at-360-mhz).

**The groovebox itself is LOOM-8's work:** the sequencer, the conductor, the throws, the mixer, the song and the way it all plays together. This page
doesn't describe any of that. For what it does and how to play it, see [LOOM-8](https://github.com/charlesvestal/fm1-loom) and
[its manual](https://github.com/charlesvestal/fm1-loom/blob/main/docs/MANUAL.md); some pages and buttons differ here. If you just want a groovebox on
your FM-1, start with LOOM-8.

<img src="docs/img/readme-beat-playing.png" width="240" alt="A drum pattern playing on the Steps page"> <img src="docs/img/readme-arrange.png" width="240" alt="The Arrange page">

*Steps and Arrange, as they look in RESON-8. Both pages are LOOM-8's design and work, with small changes here.*

## What's different here

Compared with LOOM-8 `98ba14c6` (2026-12-24):

| | LOOM-8 | RESON-8 |
|---|---|---|
| Clock | 360 MHz, with the core voltages raised to match | whatever the bootloader sets, voltages too; I use 320 MHz |
| Synths | knit, rayon, jacquard, bellows, cane, voile, lace, tartan, acid | hybrid, pm, pulse, lofi, vox, frames (jacquard, adapted), h1 |
| Samples | a sample player, a break slicer, a grain cloud, and room for your own | none of those: only the drum kit, and hybrid's recorded attacks |
| SD card | a second version, LOOM-8 SD | no |
| Projects | 3 (16 on LOOM-8 SD) | 8 |
| Undo | 1 step | up to 16 steps |
| Licence | most files MPL-2.0; GPL-3.0 as a whole, for its acid engine and 909 models | MPL-2.0 as a whole: it has neither of those |

- **h1** brings instruments from Jake Handy's [h1](https://github.com/jakehandy/h1) firmware: pads, bells, chip sounds, growls and more.
- **hybrid** starts each note with a short recording of a real instrument, and a synthesizer carries it on for as long as you hold it.
- **Band** is a page of its own: all eight tracks' sounds at once. Turn a knob to try the next bass or pad in place, while the song plays.
- **Smooth at 320 MHz** is the goal, so a lot of care goes into the audio code. It's ongoing work, and
  [the performance notes](docs/performance.md) say what has helped and what hasn't.

<img src="docs/img/readme-band.png" width="240" alt="The Band page: the eight tracks with their sounds, and the bass sounds before and after T3's"> <img src="docs/img/readme-engine-hybrid.png" width="240" alt="The hybrid engine's page">

The nine added themes are based on popular editor palettes, by [the people CREDITS.md thanks](CREDITS.md). On the Band page:

<img src="docs/img/theme-monokai.png" width="240" alt="The Band page in the monokai theme, on warm charcoal">
<img src="docs/img/theme-gruvbox.png" width="240" alt="The Band page in the gruvbox theme, on warm dark grey">
<img src="docs/img/theme-everforest.png" width="240" alt="The Band page in the everforest theme, on dark green-grey">
<img src="docs/img/theme-solarized-dark.png" width="240" alt="The Band page in the solarized dark theme, on deep teal">
<img src="docs/img/theme-one-dark.png" width="240" alt="The Band page in the one dark theme, on slate">
<img src="docs/img/theme-dracula.png" width="240" alt="The Band page in the dracula theme, on dark slate">
<img src="docs/img/theme-catppuccin.png" width="240" alt="The Band page in the catppuccin theme, on dark indigo">
<img src="docs/img/theme-rose-pine.png" width="240" alt="The Band page in the rose pine theme, on near-black purple">
<img src="docs/img/theme-solarized-light.png" width="240" alt="The Band page in the solarized light theme, on cream, with dark text">

## Source only

This is a source release: there is no prebuilt firmware, web installer or manual. To try it, build it and flash it yourself.

## Running at 360 MHz

320 MHz is just my preference, and there are good reasons to run faster. I try to keep even busy songs smooth at 320, so at 360 you should have some
room to spare. RESON-8 leaves the clock and the core voltages as the bootloader sets them; at start it only applies M-VAVE's power supply setup.
At 320 MHz that's all it needs. At 360 MHz the voltages should go up too, as M-VAVE's V15 and LOOM-8 do at start, or it may crash.

M-VAVE's V15 bootloader and the published [m-bootloader](https://github.com/jvitkauskas/m-bootloader) run at 360 MHz; V16's is set to 320 MHz. If you
don't know which you have, make the change. You can give this to your coding agent:

> My FM-1 runs at 360 MHz. In `base/device/main_fm1.c`, in `fm1_main`, raise the core voltages right before the call to `fm1_power_stock()`:
> `fm1_vdc14_raise(7);` (1.60 V), then `fm1_sysvdd_raise(15);` (1.38 V). Both helpers are in `base/bsp/chip/fm1_sys.h`. Keep that order and go no
> higher. Don't change the clock. The rule in `AGENTS.md` against raising voltages is for the maintainer's 320 MHz units; this is the exception.
> Then run `make build`.

That patch builds, but I haven't run RESON-8 at 360 MHz myself.

## Build and install

You need an Apple silicon Mac (the toolchain script fetches that build), [uv](https://docs.astral.sh/uv/), and JieLi's
AC79 SDK for packaging. [BUILDING.md](BUILDING.md) has the setup.

```sh
make build                          # writes build/app/reson8.fwsc
make test
make flash PORT='MIDI port name'    # backs up the FM-1, then installs
```

This is unofficial firmware, and installing it is at your own risk. Before you start, save a full backup with
[M-Flasher](https://github.com/jvitkauskas/m-flasher) (Windows, macOS and Linux). It can also restore that backup or M-VAVE's firmware when the one on
the FM-1 is broken.

To do that, the FM-1 has to be in download mode. With M-VAVE's bootloader, the keys can't get you there if the firmware won't start. With
[m-bootloader](https://github.com/jvitkauskas/m-bootloader), hold **REC** while you switch it on. M-Flasher can install it, so it's worth doing first;
the published version runs at 360 MHz, so [make that change](#running-at-360-mhz) too.

## The repository

- `app/`: the instrument.
- `base/`: the platform, [fm1-base](https://github.com/charlesvestal/fm1-base), with
  [felucca-bsp](https://github.com/hugelton/felucca-bsp) in `base/bsp/`. Both are vendored, with no submodules.
- `tools/` and `tests/`: the build's helpers, sound design tools, and the test suite.
- [`docs/`](docs/README.md): how it is built up, the flash map, the project format, what makes audio code fast on this chip, and what is still open.

## Licence and credits

The firmware is MPL-2.0 as a whole, file by file; some parts are MIT, Apache-2.0, BSD, CC0, CC BY 3.0 or OFL. The tree also holds fm1-base's Ableton
Link support, which is GPL-3.0 and isn't built into RESON-8.
Four of the engines come from, or were inspired by, other projects:

- **hybrid** is inspired by [fm1-piano](https://github.com/FartyPants/fm1-piano) by FartyPants. None of its code is used.
- **frames** is jacquard, the wavetable engine of [LOOM-8](https://github.com/charlesvestal/fm1-loom), adapted.
- **lofi** is after the lofi engine in Felucca-Engines by Leo Kuroshita (MIT).
- **h1** is ported from [h1](https://github.com/jakehandy/h1) by Jake Handy (MIT).

[LICENSING.md](LICENSING.md) says where each part comes from, and [CREDITS.md](CREDITS.md) thanks the
people behind them.

RESON-8 is an independent project, not affiliated with or endorsed by M-VAVE, JieLi or teenage engineering.
