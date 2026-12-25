<!-- SPDX-License-Identifier: MPL-2.0 -->
# 93 · USB recording stays on the FM-1’s clock

**2026-12-20 · Dropped for SRAM cost.** Keep all ten USB recording channels asynchronous and leave `JL_SRC` to
[Bluetooth](89-bt-true-rate.md). No firmware change or hardware trial.

`app/fm1.toml` builds recording (stereo master and eight tracks), not playback. `uac_size` in `base/bsp/chip/usb.c`
varies packet sizes to follow the FM-1’s 24 MHz / 544 clock (44,117.647 Hz nominal). Converting to the host’s
44,100 Hz would require tracking drift between the two clocks. The BSP’s optional 16-tap host-clock filter is off
and does not support this ten-channel tap. There is no filter CPU cost to recover.

AUDIO TO already makes USB and Bluetooth mutually exclusive. They share one
17,728 B memory block. That loan can change hands while a converter job is still running. [Until the job reports
done](92-src-far-writes.md), neither route may stop it or touch its input, output room or history.

The proposed private buffers alone would take 5,120 B in and 5,280 B out (256 and 264 ten-channel frames at
16 bits). Five stereo histories and their phase and offset add 520 B: **10,920 B of the 14,128 B free** at
`d8f06f43`, before the controller and bookkeeping.

Throughput is also uncertain. At the Bluetooth estimate
of 5.9 µs per stereo frame, five serial jobs would take **7.55 ms per 5.80 ms block**, even without Bluetooth.
The SDK lists up to eight channels per job, but neither the timing nor the history size for an 8+2 split is proven.

Revisit only with a substantially smaller DMA-safe buffer arrangement and measured throughput that keeps all ten
channels aligned within the block deadline.
