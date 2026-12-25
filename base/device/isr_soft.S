/* SPDX-License-Identifier: MPL-2.0 */
/* (rated-320, fm1.toml audio_ring) the soft interrupts' entries for the ring's render (device/audio_ring.c,
 * main_fm1.c): felucca-bsp's FM1_ISR wrapper (bsp/chip/fm1_isr.S), here so the bsp stays upstream's. */
	.macro FM1_SOFT_ISR name, body
	.section .text.\name,"ax",@progbits
	.globl \name
\name:
	[--sp] = {psr, rets, reti}
	[--sp] = {r3-r0}
	call \body
	{r3-r0} = [sp++]
	{psr, rets, reti} = [sp++]
	csync
	rti
	.endm

	FM1_SOFT_ISR isr_soft0, fm1_soft0_irq
	FM1_SOFT_ISR isr_soft7, fm1_soft7_irq
