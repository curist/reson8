/* SPDX-License-Identifier: MPL-2.0 */
/* The host's audit of the voice path's and the sink's writes (audit.h: what it sees, what it cannot, how it is armed).
 * Its own state is HOST_INSTR, and its buffers are heap, allocated when it arms: nothing of it is in the pages it
 * protects. A bracket: begin protects every page the main image's __data, __bss and __common span (getsectiondata);
 * a first write to one of them faults (SIGBUS on this Mac, SIGSEGV kept too), and the handler copies the page's bytes,
 * notes the page and makes it writable; end makes every page writable again and holds each changed byte of a noted page
 * that lies inside the three sections against own_ranges (synth.c), taken at the begin: what the call owns is named
 * from its identity as the call starts, so a slot's run rebound inside it grants nothing. The seeded second core
 * (host.c LOOM_C2_SEED) runs one thread at a time and passes no token inside a bracket (synth.c calls no
 * plat_cpu2_sync or _busy), so one bracket is open at a time across both threads; the handler serves whichever thread
 * wrote. */
#include "audit.h"
#if AUDIT_ON
#include <dlfcn.h>
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define AUDIT_MAXR 64                            /* the ranges a call may own (own_ranges' max) */
#define AUDIT_MAXF 16                            /* the failures a bracket prints before it leaves */

HOST_INSTR uint32_t audit_wet, audit_tap, audit_scope;
HOST_INSTR uint32_t audit_seam_v[2], audit_seam_co[2], audit_seam_sink[4];

static const char *const KIND[] = {"voice", "post", "ring", "slots"};
HOST_INSTR static struct {
    int armed;                                   /* 0: LOOM_AUDIT not read yet, 1 armed, -1 not */
    pid_t pid;                                   /* the process that armed (the summary is its alone) */
    int open, kind, vi, c, trk;                  /* the open bracket's call */
    const void *s, *a, *b;
    uint32_t n;
    uintptr_t lo;                                /* the first page of the span the three sections cover */
    size_t psz, npg;                             /* the page's size, the span's pages */
    uintptr_t sec[3][2];                         /* the three sections: [start, end) */
    uint8_t *prot, *dirty;                       /* each page of the span: protected; written in this bracket */
    size_t *dl, nd;                              /* the pages written in this bracket, in the order they were */
    uint8_t *pre;                                /* each written page's bytes before its first write (span-indexed) */
    audit_range_t *own;                          /* what the open bracket's call owns, taken at its begin */
    int nr;
    unsigned long count[4];
} au;

static void audit_fault(int sig, siginfo_t *si, void *uc)
{
    const uintptr_t a = (uintptr_t)si->si_addr;
    size_t i;
    (void)uc;
    if (!au.open || a < au.lo || (i = (a - au.lo) / au.psz) >= au.npg || !au.prot[i] || au.dirty[i]) {
        struct sigaction d;                      /* (not the audit's: the default action, at the instruction's retry) */
        memset(&d, 0, sizeof d);
        d.sa_handler = SIG_DFL;
        sigaction(sig, &d, 0);
        return;
    }
    memcpy(au.pre + i * au.psz, (const void *)(au.lo + i * au.psz), au.psz);
    au.dirty[i] = 1;
    au.dl[au.nd++] = i;
    mprotect((void *)(au.lo + i * au.psz), au.psz, PROT_READ | PROT_WRITE);
}

static void audit_summary(void)
{
    if (getpid() != au.pid)                      /* (a forked child's exit: its counts are its parent's too) */
        return;
    fflush(stdout);                              /* (the run's own lines first: the summary a line of its own) */
    fprintf(stderr, "audit voice %lu post %lu ring %lu slots %lu wet %lu tap %lu scope %lu vtake %lu von %lu cotake %lu "
            "coon %lu cpost %lu cring %lu cslots %lu\n", au.count[AUDIT_VOICE], au.count[AUDIT_POST],
            au.count[AUDIT_RING], au.count[AUDIT_SLOTS], (unsigned long)audit_wet, (unsigned long)audit_tap,
            (unsigned long)audit_scope, (unsigned long)audit_seam_v[AUDIT_AT_TAKE],
            (unsigned long)audit_seam_v[AUDIT_AT_ON], (unsigned long)audit_seam_co[AUDIT_AT_TAKE],
            (unsigned long)audit_seam_co[AUDIT_AT_ON], (unsigned long)audit_seam_sink[AUDIT_POST],
            (unsigned long)audit_seam_sink[AUDIT_RING], (unsigned long)audit_seam_sink[AUDIT_SLOTS]);
}

static void audit_die(const char *why)
{
    fflush(stdout);
    fprintf(stderr, "audit FAIL %s\n", why);
    _exit(1);
}

int audit_armed(void) { return au.armed == 1; }
void audit_fail(const char *why) { audit_die(why); }

static void audit_arm(void)
{
    static const char *const SECT[3] = {"__data", "__bss", "__common"};
    const char *e = getenv("LOOM_AUDIT"), *w = getenv("LOOM_WORK");
    uintptr_t hi = 0;
    struct sigaction sa;
    int k;
    au.armed = -1;
    if (!e || strcmp(e, "1"))
        return;
    if (w && strtol(w, 0, 10) >= 2) {
        fprintf(stderr, "LOOM_AUDIT: not armed under LOOM_WORK=2 (its voices' and stages' timing writes the host's "
                        "counters inside a bracket)\n");
        return;
    }
    au.psz = (size_t)getpagesize();
    au.lo = UINTPTR_MAX;
    for (k = 0; k < 3; k++) {
        unsigned long sz = 0;
        const uint8_t *p = getsectiondata(&_mh_execute_header, "__DATA", SECT[k], &sz);
        au.sec[k][0] = (uintptr_t)p;
        au.sec[k][1] = (uintptr_t)p + (p ? sz : 0);
        if (!p || !sz)
            continue;
        if ((uintptr_t)p / au.psz * au.psz < au.lo)
            au.lo = (uintptr_t)p / au.psz * au.psz;
        if (au.sec[k][1] > hi)
            hi = au.sec[k][1];
    }
    if (!hi)
        audit_die("arm: the main image has no __DATA __data, __bss or __common");
    au.npg = (hi - au.lo + au.psz - 1) / au.psz;
    au.prot = calloc(au.npg, 1);
    au.dirty = calloc(au.npg, 1);
    au.dl = calloc(au.npg, sizeof *au.dl);
    au.pre = malloc(au.npg * au.psz);
    au.own = calloc(AUDIT_MAXR, sizeof *au.own);
    if (!au.prot || !au.dirty || !au.dl || !au.pre || !au.own)
        audit_die("arm: no memory for the pages' copies");
    for (k = 0; k < 3; k++)
        if (au.sec[k][1] > au.sec[k][0])
            memset(au.prot + (au.sec[k][0] - au.lo) / au.psz, 1,
                   (au.sec[k][1] - 1 - au.lo) / au.psz - (au.sec[k][0] - au.lo) / au.psz + 1);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = audit_fault;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGBUS, &sa, 0) || sigaction(SIGSEGV, &sa, 0))
        audit_die("arm: no fault handler");
    au.pid = getpid();
    atexit(audit_summary);
    au.armed = 1;
}

static void audit_protect(int prot)              /* every protected page, in runs */
{
    size_t i = 0, j;
    while (i < au.npg) {
        if (!au.prot[i]) {
            i++;
            continue;
        }
        for (j = i; j < au.npg && au.prot[j]; j++)
            ;
        if (mprotect((void *)(au.lo + i * au.psz), (j - i) * au.psz, prot))
            audit_die("mprotect refused the image's pages");
        i = j;
    }
}

void audit_begin(int kind, const void *s, int vi, int c, int trk, uint32_t n, const void *a, const void *b)
{
    if (!au.armed)
        audit_arm();
    if (au.armed != 1)
        return;
    if (au.open) {
        char why[96];
        snprintf(why, sizeof why, "%s: a bracket begun while the %s bracket is open (a missed end)", KIND[kind & 3],
                 KIND[au.kind & 3]);
        audit_die(why);
    }
    au.kind = kind, au.s = s, au.vi = vi, au.c = c, au.trk = trk, au.n = n, au.a = a, au.b = b;
    au.nr = own_ranges(kind, s, vi, c, trk, n, a, b, au.own, AUDIT_MAXR);   /* (before the call: its identity's, never
                                                  * what the call's own writes make of it) */
    if (au.nr > AUDIT_MAXR)
        audit_die("own_ranges: more ranges than AUDIT_MAXR");
    au.count[kind & 3]++;
    au.nd = 0;
    au.open = 1;
    audit_protect(PROT_READ);
    if (audit_plant)
        audit_plant(kind, s, vi, c, trk);
}

static int owned(uintptr_t p, int nr)
{
    int k;
    for (k = 0; k < nr; k++) {
        const audit_range_t *r = &au.own[k];
        const uintptr_t o = p - (uintptr_t)r->p;
        if (p < (uintptr_t)r->p)
            continue;
        if (r->count <= 1 || !r->stride) {
            if (o < r->len)
                return 1;
        } else if (o / r->stride < r->count && o % r->stride < r->len)
            return 1;
    }
    return 0;
}

void audit_end(void)
{
    size_t d, i, j;
    int k, nf = 0;
    const void *last = 0;
    if (au.armed != 1)
        return;
    if (!au.open)
        audit_die("an end with no bracket open");
    audit_protect(PROT_READ | PROT_WRITE);
    au.open = 0;
    for (d = 1; d < au.nd; d++)                  /* (the pages in address order: the report's, run to run) */
        for (j = d; j > 0 && au.dl[j - 1] > au.dl[j]; j--) {
            const size_t t = au.dl[j];
            au.dl[j] = au.dl[j - 1];
            au.dl[j - 1] = t;
        }
    for (d = 0; d < au.nd; d++) {
        const size_t pg = au.dl[d];
        const uint8_t *now = (const uint8_t *)(au.lo + pg * au.psz), *was = au.pre + pg * au.psz;
        au.dirty[pg] = 0;
        if (!memcmp(now, was, au.psz))
            continue;
        for (i = 0; i < au.psz; i++) {
            const uintptr_t p = au.lo + pg * au.psz + i;
            int in = 0;
            if (now[i] == was[i])
                continue;
            for (k = 0; k < 3; k++)
                in |= p >= au.sec[k][0] && p < au.sec[k][1];
            if (!in || owned(p, au.nr))
                continue;
            {
                Dl_info di;
                memset(&di, 0, sizeof di);
                if (!dladdr((const void *)p, &di) || !di.dli_sname) {
                    di.dli_sname = "?";
                    di.dli_saddr = 0;
                }
                if (di.dli_saddr && di.dli_saddr == last)
                    continue;                    /* (one line a symbol: its first byte that changed) */
                last = di.dli_saddr;
                if (!nf)
                    fflush(stdout);              /* (the run's own lines first: each failure a line of its own) */
                fprintf(stderr, "audit FAIL %s %s+%lu\n", KIND[au.kind & 3], di.dli_sname,
                        (unsigned long)(p - (uintptr_t)di.dli_saddr));
                if (++nf >= AUDIT_MAXF)
                    break;
            }
        }
        if (nf >= AUDIT_MAXF)
            break;
    }
    for (; d < au.nd; d++)
        au.dirty[au.dl[d]] = 0;
    au.nd = 0;
    if (nf)
        _exit(1);
}
#endif
