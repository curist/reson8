/* SPDX-License-Identifier: MPL-2.0 */
/* The host's run-time audit of the voice path's and the sink's writes (docs/superpowers/specs/
 * 2026-12-11-voice-path-ownership-design.md 7). With LOOM_AUDIT=1, each call into the voice path (voice_render, from
 * its two callers) and into the sink's public entries (synth_bus_out, synth_kit_ring, synth_kit_slots) is a bracket:
 * the main image's __data, __bss and __common pages are made read-only before it, each first write to a page is caught
 * (SIGBUS), its page's bytes kept and the page made writable, and after it the dirtied pages' changed bytes are held
 * against what the call owns by its identity as it begins -- its kind, voice, core and track (synth.c own_ranges). Any
 * other changed byte fails the run: `audit FAIL <kind> <symbol>+<offset>`, exit 1. Armed, the run prints at its exit
 * the brackets by kind, the sink branches seen and each identity seam's calls, by its site: `audit voice N post N ring
 * N slots N wet N tap N scope N vtake N von N cotake N coon N cpost N cring N cslots N` (AUDIT_V and AUDIT_CO at
 * synth_take_voice, take, and at synth_render_trk, on; AUDIT_SINK_CTX in synth_bus_out, synth_kit_ring and
 * synth_kit_slots), so a seam deleted at its call site shows as a 0 tests/host/audit_test.sh fails on.
 *
 * The audit runs on this Mac's host builds only: not the browser's (PLAT_WEB, whose make web compiles synth.c with
 * PLAT_HOST), not the quick check's or the counts' (SYNTH_QUICK_CHECK, SYNTH_COUNT), and it stays unarmed under
 * LOOM_WORK=2 (its fine timing writes the host's counters inside a bracket). The guard is written with defined() so
 * tools/csrc.py decides it in the device's view (PLAT_HOST 0); every other `#if AUDIT_ON` is decided there by
 * csrc.DEVICE_DEFINES' AUDIT_ON 0, and the device's bytes do not change.
 *
 * Excluded: the HOST_INSTR objects alone -- the host's counters, taps and seams, in a segment of their own (not __DATA,
 * whose pages the audit protects). A program run under the audit keeps its own state out of the checked range, on the
 * heap or as HOST_INSTR. Host-only render data (synth_render's sr_* sinks) stays in it.
 *
 * What it cannot see (the lint, tools/lint_voice_path.py, covers these):
 *   - a write of the same value, or a write restored before the call returns (vs_check's save and restore of fq_flag);
 *   - reads;
 *   - a write to the heap or a stack: the audit protects the main image's __data, __bss and __common alone, so a
 *     write through a pointer into a malloc'd buffer (the host's taps) or another call's frame is not seen;
 *   - device-only branches;
 *   - the device's own sizes (smp_cache_t is 88 B and 8-aligned on the host, 80 B and 4-aligned on the device). */
#ifndef AUDIT_H
#define AUDIT_H
#include <stddef.h>
#include <stdint.h>
#if defined(PLAT_HOST) && !defined(PLAT_WEB) && defined(__APPLE__) && !defined(SYNTH_QUICK_CHECK) && !defined(SYNTH_COUNT)
#define AUDIT_ON 1
#else
#define AUDIT_ON 0
#endif

/* a host-only object that is instrumentation (a counter, a tap, a seam): out of the audit's checked range. Spelled
 * __attribute, not __attribute__: the host's unity build (base/host/plat_host.c, which includes app.c and so host.c)
 * defines __attribute__(x) away */
#if AUDIT_ON
#define HOST_INSTR __attribute((section("__HOST_INSTR,__instr")))
#else
#define HOST_INSTR
#endif

enum { AUDIT_VOICE, AUDIT_POST, AUDIT_RING, AUDIT_SLOTS };
/* the voice bracket's two call sites, for the identity seams' counts (AUDIT_V, AUDIT_CO): synth_take_voice's and
 * synth_render_trk's */
enum { AUDIT_AT_TAKE, AUDIT_AT_ON };

/* what a call owns: count cells of len bytes, stride apart (a plain range: count 1) */
typedef struct { const void *p; size_t len, stride; uint32_t count; } audit_range_t;

#if AUDIT_ON
#include "fixq.h"                       /* (fq_sink_t: the post's group sink, audit_check_sink) */
struct synth;
/* a, b: the post's const fq_sink_t *k (and 0), the kit slots' l and r, else 0 */
void audit_begin(int kind, const void *s, int vi, int c, int trk, uint32_t n, const void *a, const void *b);
void audit_end(void);
/* (synth.c) the storage the call owns, named by index from its identity: up to max ranges into out, how many */
int own_ranges(int kind, const struct synth *s, int vi, int c, int trk, uint32_t n, const void *a, const void *b,
               audit_range_t *out, int max);
/* (synth.c) the self-test's seam: called inside each bracket, after the pages are protected (0: none) */
extern void (*audit_plant)(int kind, const void *s, int vi, int c, int trk);
/* the sink's branches the brackets reached: bus_out_any, tap_bus, scope_take */
extern uint32_t audit_wet, audit_tap, audit_scope;
/* the identity seams' armed calls (synth.c audit_voice_arg, audit_core_arg by AUDIT_AT_*, audit_sink_ctx by kind):
 * each seam's site in the summary, so one deleted from its caller is a 0 */
extern uint32_t audit_seam_v[2], audit_seam_co[2], audit_seam_sink[4];
/* the identity asserts' (synth.c audit_voice_arg): whether this run is armed (after its first begin), and a failure
 * that names what was handed: `audit FAIL <why>`, exit 1 */
int audit_armed(void);
void audit_fail(const char *why);
/* (synth.c) the sink's identity seam: a public sink wrapper's binding (sink_bind_t: the track's plan, sink and slots, a
 * post's core context with its group sink and track) built for its own (s, c, trk, k) -- a kit's c -1, k 0 -- 0 good;
 * and the assert each wrapper makes with it after binding, outside the inner call's closure (AUDIT_SINK_CTX): armed, a
 * binding built for another core or track, a post's group sink not the caller's k, its track field not trk, or k
 * registered to the other core (synth_host_sink_core), fails the run naming the field that was wrong */
int audit_check_sink(int kind, const void *ctx, const struct synth *s, int c, int trk, const fq_sink_t *k);
void audit_sink_ctx(int kind, const void *ctx, const struct synth *s, int c, int trk, const fq_sink_t *k);
#define AUDIT_BEGIN(kind, s, vi, c, trk, n, a, b) audit_begin(kind, s, vi, c, trk, n, a, b)
#define AUDIT_END() audit_end()
#define AUDIT_SINK_CTX(kind, ctx, s, c, trk, k) audit_sink_ctx(kind, ctx, s, c, trk, k)
#else
#define AUDIT_BEGIN(kind, s, vi, c, trk, n, a, b) ((void)0)
#define AUDIT_END() ((void)0)
#define AUDIT_SINK_CTX(kind, ctx, s, c, trk, k) ((void)0)
#endif
#endif
