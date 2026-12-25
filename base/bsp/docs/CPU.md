# The CPU: what we have seen it do

## 64-bit multiplies among 16-bit loads: a crash on one unit, the cause not known

**What was seen** (fm1-radio, October 2026; felucca-bsp `f20c2c3`): PacketVideo's AAC decoder crashed every few
minutes. The crash records showed a register one bit off: a loop index of 0x12 read as 0x00800012, a counter of 0 as
0x00800000, `sp` a word off so that a return popped a neighbouring value; the memory the value came from was intact.
The code had 32x32->64-bit multiplies (`r9_r8 = r3 * r15 (s)`) inlined among 16-bit loads (`r4 = h[r5+-380] (u)`).
It was built with **JieLi's clang** (one test turns off its `-pi32v2-parallel-pack`, an option only that compiler has)
and run at **360 MHz**:

| Test (WiFi off), JieLi's clang, 360 MHz | Result |
| --- | --- |
| SBR's analysis filterbank alone, on fixed input, built at `-O2` | crashed within a minute, every time |
| the same, each run with interrupts off | crashed |
| the same without instruction pairing (`-mllvm -pi32v2-parallel-pack=false`) | crashed |
| the same with a `nop` after each multiply | crashed |
| the same with the multiplies in functions of their own (`noinline`) | 8 minutes clean |
| 1.2 billion 64-bit multiplies, each checked | no error |
| 2 billion 16-bit loads, each checked | no error |
| 16-bit loads beside 64-bit multiplies | crashed within a minute |
| 32-bit loads beside 64-bit multiplies | 2 errors in 4 billion |
| SYSVDD 13 (1.32 V) instead of 15 | crashed as fast |

**What it does not show**: that the CPU is at fault, or that every FM-1 does it. Every failing case is one compiler's
code on one unit; moving the multiply into a `noinline` function changes that code's registers and schedule too, so
the clean case does not tell a hardware hazard from a code-generation fault in a register pair, and nothing tells a
fault of the AC791N from one of that chip. The earlier conclusion here — keep 64-bit multiplies out of
line, everywhere, on the FM-1 — went further than the evidence.

**What we measured** (RESON-8, 2026-12-16, branch `probe-mul64`): the same shape built by the open pi32v2 LLVM
23.1.7-4, at the rated 320 MHz on the bootloader's rails (SYSVDD level 11), on unit 1. A kernel with a 64-bit
multiply-accumulate right after a 16-bit load (`r2 = h[r4+r2] (s)` then `r3_r2 = r2 * r3 (s)`), a Q31 product beside
16-bit loads and a hoisted 64-bit factor, each pass's hash checked against the host's, ran 1 ms of every UI frame; the
sequencer's divisions were inlined (64-bit multiplies beside 16-bit loads in `scale_step` and `scale_snap`) and the SBC
encoder's product was in its 64-bit form (`SbcAnalysisFilter8`, on the second core). About 32 minutes, 30 of them
with a song playing and Bluetooth audio streaming: 873,580 passes (about 8.4e8 checked multiplies), **0 wrong, no
crash**. One unit and one run: a soak on the same probe would make it firmer.

So one unit, built with the toolchain we use and run at the clock we run, did not show it, where fm1-radio's unit
crashed within a minute. Which of the three made the difference -- the compiler, the clock and rails, or the chip --
is not known; nothing here requires 64-bit multiplies to be kept out of line, and fm1-base's build check for the
pattern (`mul64_near_loads`) is retired here. If a unit ever shows a register a bit off again, this probe
(`probe-mul64`: its `mulp runs N bad M` log line) on that unit is the first thing to run.
