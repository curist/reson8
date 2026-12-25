<!-- SPDX-License-Identifier: MPL-2.0 -->
# The image's flash budget, and what a byte of it costs (measured 2026-11-12)

The app slot is 581,564 B. With the hybrid engine (felt, `rated-320-hybrid` `6ddf825`) the LLVM 23.1.5-5 build was
**581,512 B** — 52 B left — so branch `flash-diet` went looking for room. Numbers below are that build's `llvm-nm`
and `./build.sh` reports.

## What was found

| Tried | Result |
| --- | --- |
| Unreferenced code | None left: the link already passes `--gc-sections` with `-ffunction-sections` (base/tools/build.py), and the unity build is at `-Oz` (`app/fm1.toml` `unity_opt = "z"`, 11 KB saved). |
| Unreferenced data | `-fdata-sections` added: **−12 B** (581,500). Not worth an fm1-base change. |
| Duplicate code: `fastmath.h`'s helpers | 1,546 B of duplicates in `.text` (`fm_exp2f` ×4, `fm_db2lin` ×3, `fm_cosf`/`fm_expf`/`fm_sinf` ×2, `fm_sqrtf` ×2) — **structural**: the RAM code and the flash cannot call each other (size_fns' far-call closure), so each side needs its own copy, and forcing `always_inline` everywhere costs **+10,808 B**. Leave it. |
| Identical blobs ≥ 32 B | Only those fastmath copies. No duplicated tables. |
| `int32` arrays whose values fit 16 bits | None. (Only `int16`-capable ones were already `int16`: `CZ_CARRIER`.) |
| `int32` arrays whose values fit 24 bits | `CZ_SPEED` (512 B, −128 B if packed: not worth an accessor). |
| Wavetable frames | 144 frames of 256 B, 140 distinct: no dedup win. |
| Large type's font | `LFONT_L_DATA` (6,514 B) is live: it is `FONT_L`, the *title* face in normal type, not the removed large type. |
| Dead data behind `--gc-sections` | Nothing big (the scan above). |

So the image holds live, incompressible data, and the room has to be bought from a *representation*.

## Bought: `CZ_RECIP` as 3 bytes an entry — 2,292 B

`tools/gen_cz1.py` emitted `(1024 << 16) / x` as `uint32_t[2048]` (8,192 B). The values are under 2^24 from x = 5 up, so
the table is now `CZ_RECIP3[2043*3]` (6,129 B) plus `CZ_RECIP_SMALL[5]` (20 B), read by `cz_recip()` — **exact**, so the
cz engine's output is bit-identical (`dsp_hash: 958 cases, 0 differ`; the cz test's ChoralRoot table comparison and its
64-tone bit-for-bit fingerprint both pass).

The lesson worth keeping: the accessor must be `noinline`. Inlined at `cz_native_line_mv`'s two slope sites the
3-byte load cost **+1,808 B** of code and the change saved only 156 B; with `__attribute__((noinline))` it saves
**2,292 B** *and* `cz_native_line_mv` is 298 B smaller than the original inlined table read (6,790 vs 7,088 B).

Image: **579,220 B**, **2,344 B free**.

## Not bought, and why

- **`CZ_TONES` bit-packed** (per-offset widths: one tone 104 B, 64 tones ≈ 6,648 B, −1,544 B): the tone's bytes are read
  *per tick* (`cz_tick`), so unpacking needs a 128 B buffer a voice, 2 KB of RAM, against 11 KB free — not worth it.
- **The wavetables at 128-sample frames** (`WT`, 36,864 B → 18,432 B): the one big lever left. It raises the tables' read
  images by ~6 dB (audible in jacquard's top octave), so it needs a listening pass, not a measurement.
- **`PRESETS`** (9,284 B, 211 presets × 44 B): product data, no free structure to exploit.

## The compilers

JieLi's compiler builds the same tree 13,960 B bigger (595,472 B against LLVM's 581,512) — see the hybrid spec's §9b.4.
Any budget here is the LLVM build's: JieLi's lane is over the slot and stays there without the wavetable lever or a
slot/feature decision.
