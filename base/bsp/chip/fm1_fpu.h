/* SPDX-License-Identifier: MPL-2.0 */
/* The FPU's float-to-integer conversion with the even rounding (RESON-8's local addition, 2026-12-10: the compiler
 * lowers lrintf / roundeven to a library call, never to this instruction, and inline asm lives in the BSP).
 * ftoi (even): round to nearest, ties to even, one instruction, defined for every input -- the FPU saturates: NaN and
 * anything >= 2^31 give 2^31 - 1, anything < -2^31 gives -2^31 (fm1-emu docs/isa-notes.md, FPU). */
#pragma once
#include <stdint.h>

static inline __attribute__((always_inline)) int32_t fm1_ftoi_even(float x)
{
    int32_t i;
    __asm__("%0 = ftoi(%1) (even)" : "=r"(i) : "r"(x));
    return i;
}

/* The math coprocessor, copex (RESON-8's local addition, 2026-12-18, the owner's word): sin and cos of pi x, e^x and
 * ln x, one instruction each, the forms the AC79 SDK's cpu.a uses (math_fast_funtion.c.o). The operand and the result
 * are a register pair; a float goes in as the low word's bits, and the op is an immediate. Measured on unit 1
 * (2026-12-18): sin and cos abs 2.2e-7, e^x rel 1.7e-7 over -6..6, ln x abs 5.8e-7 over 0.01..1000; sin pi/2 = 1,
 * cos pi = -1. Right for -32 <= x < 32 in e^x, 2^-65 <= x < 2^63 in ln x and a few periods of the sine (pi32v2-isa
 * docs/COPEX.md); past them the result is wrong and looks like any number, so a caller keeps its arguments there.
 * Pure functions of their operand (no state), so the asm is not volatile: the compiler may merge or drop them. */
static inline __attribute__((always_inline)) uint64_t fm1_cx_in(float x)
{
    union { float f; uint32_t u; } b;
    b.f = x;
    return b.u;
}
static inline __attribute__((always_inline)) float fm1_cx_word(uint32_t w)
{
    union { float f; uint32_t u; } b;
    b.u = w;
    return b.f;
}
/* sin pi x and cos pi x from one op (16): the high word sin, the low word cos */
static inline __attribute__((always_inline)) void fm1_cx_sincospi(float x, float *s, float *c)
{
    uint64_t r;
    __asm__("%0 = copex(%1) (16)" : "=r"(r) : "r"(fm1_cx_in(x)));
    *s = fm1_cx_word((uint32_t)(r >> 32));
    *c = fm1_cx_word((uint32_t)r);
}
/* x in a register of its own (no instruction by itself): a phase a loop carries is then copied into copex's operand pair
 * and keeps one register, where the compiler would hold it in a pair whose other half is 0 */
static inline __attribute__((always_inline)) float fm1_cx_own(float x)
{
    __asm__("" : "+r"(x));
    return x;
}
/* no instruction by itself: the compiler finishes what comes before it before it starts on what uses the three after it. In
 * a loop that fills the registers it would work ahead, and put on the stack what then has no register */
static inline __attribute__((always_inline)) void fm1_in_order(float *a, float *b, float *c)
{
    __asm__ volatile("" : "+r"(*a), "+r"(*b), "+r"(*c));
}
/* e^x (op 22: the low word) */
static inline __attribute__((always_inline)) float fm1_cx_exp(float x)
{
    uint64_t r;
    __asm__("%0 = copex(%1) (22)" : "=r"(r) : "r"(fm1_cx_in(x)));
    return fm1_cx_word((uint32_t)r);
}
/* ln x, x > 0 (op 23: the low word) */
static inline __attribute__((always_inline)) float fm1_cx_ln(float x)
{
    uint64_t r;
    __asm__("%0 = copex(%1) (23)" : "=r"(r) : "r"(fm1_cx_in(x)));
    return fm1_cx_word((uint32_t)r);
}
