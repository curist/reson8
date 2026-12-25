/* SPDX-License-Identifier: MPL-2.0 */
/* The maths census's hooks (docs/superpowers/specs/2026-12-17-cheap-maths-design.md §6.1), linked only into a binary
 * built by tools/census_cc.sh: -finstrument-functions-after-inlining calls __cyg_profile_func_enter and _exit around
 * every function, and these count the ones CENSUS_FNS lists, by call site and block.
 *
 * CENSUS_FNS: one line a function, "<hex address> <kind>", the address as nm prints it (unslid). Kind m is a counted
 * function; B the block (engine_render); V, K, H, N, P, M, F the markers (a voice's render, the kit's render, a hit, a
 * note-on, the set-up, the master, the effects), counted too, and the context of every call made inside them.
 * CENSUS_OUT: the records, little-endian: "MCS1", u32 blocks; then one 25-byte record per (block, fn, site, ctx) seen,
 * u32 block, u64 fn, u64 site, u8 ctx, u32 count. fn and site unslid; site is the return address. ctx is the
 * innermost marker's kind under the block, '-' for none. A call outside any block is block 0xFFFFFFFF.
 *
 * Fails loudly (exit 2): no CENSUS_FNS or CENSUS_OUT, a call from a second thread, a marker's exit that is not the
 * innermost one, or an unbalanced stack at the end. */
#define _DARWIN_C_SOURCE
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NI __attribute__((no_instrument_function))
#define FN_N 4096u                       /* the functions' table (open addressing, a power of two) */
#define CT_N 262144u                     /* the counters' table: (fn, site, ctx) */
#define OUTSIDE 0xFFFFFFFFu

typedef struct { uint64_t fn; char kind; } fn_t;
typedef struct { uint64_t fn, site; uint32_t n; char ctx; uint8_t used; } ct_t;

static fn_t fns[FN_N];
static ct_t cts[CT_N];
static uint32_t touched[CT_N], ntouched;
static char stack[64];
static int depth, ready;
static uint32_t block = OUTSIDE, blocks;
static intptr_t slide;
static pthread_t owner;
static FILE *out;

static NI void die(const char *why)
{
    fprintf(stderr, "census: %s\n", why);
    _exit(2);
}
static NI uint32_t hash(uint64_t a) { return (uint32_t)((a * 0x9E3779B97F4A7C15ull) >> 40); }
static NI char kind_of(uint64_t fn)
{
    uint32_t i = hash(fn) & (FN_N - 1u);
    while (fns[i].kind) {
        if (fns[i].fn == fn)
            return fns[i].kind;
        i = (i + 1u) & (FN_N - 1u);
    }
    return 0;
}
static NI void flush(void)
{
    uint32_t k;
    for (k = 0; k < ntouched; k++) {
        ct_t *c = &cts[touched[k]];
        uint8_t ctx = (uint8_t)c->ctx;
        fwrite(&block, 4, 1, out);
        fwrite(&c->fn, 8, 1, out);
        fwrite(&c->site, 8, 1, out);
        fwrite(&ctx, 1, 1, out);
        fwrite(&c->n, 4, 1, out);
        memset(c, 0, sizeof *c);
    }
    ntouched = 0;
}
static NI void finish(void)
{
    flush();
    fseek(out, 4, SEEK_SET);
    fwrite(&blocks, 4, 1, out);
    fclose(out);
    if (depth)
        die("unbalanced stack at exit (a marker entered and never left)");
}
static NI void setup(void)
{
    const char *p = getenv("CENSUS_FNS"), *o = getenv("CENSUS_OUT");
    char line[128];
    FILE *f;
    if (!p || !o)
        die("CENSUS_FNS and CENSUS_OUT must both be set");
    if (!(f = fopen(p, "r")))
        die("cannot read CENSUS_FNS");
    while (fgets(line, sizeof line, f)) {
        unsigned long long a;
        char k;
        uint32_t i;
        if (sscanf(line, "%llx %c", &a, &k) != 2)
            continue;
        i = hash(a) & (FN_N - 1u);
        while (fns[i].kind)
            i = (i + 1u) & (FN_N - 1u);
        fns[i].fn = a;
        fns[i].kind = k;
    }
    fclose(f);
    if (!(out = fopen(o, "wb")))
        die("cannot write CENSUS_OUT");
    fwrite("MCS1\0\0\0\0", 8, 1, out);
    slide = _dyld_get_image_vmaddr_slide(0);
    owner = pthread_self();
    ready = 1;
    atexit(finish);
}
static NI void count(uint64_t fn, uint64_t site, char ctx)
{
    uint32_t i = hash(fn ^ (site * 31u) ^ (uint64_t)(unsigned char)ctx) & (CT_N - 1u);
    while (cts[i].used && !(cts[i].fn == fn && cts[i].site == site && cts[i].ctx == ctx))
        i = (i + 1u) & (CT_N - 1u);
    if (!cts[i].used) {
        if (ntouched >= CT_N / 2u)
            die("too many distinct sites in one block");
        cts[i].used = 1;
        cts[i].fn = fn;
        cts[i].site = site;
        cts[i].ctx = ctx;
        touched[ntouched++] = i;
    }
    cts[i].n++;
}

NI void __cyg_profile_func_enter(void *fn_p, void *site_p)
{
    uint64_t fn, site;
    char k;
    if (!ready)
        setup();
    fn = (uint64_t)((intptr_t)fn_p - slide);
    if (!(k = kind_of(fn)))
        return;
    if (!pthread_equal(pthread_self(), owner))
        die("a counted function called from a second thread");
    site = (uint64_t)((intptr_t)site_p - slide);
    if (k == 'B') {
        flush();
        block = blocks++;
    } else {
        count(fn, site, depth && stack[depth - 1] != 'B' ? stack[depth - 1] : '-');
        if (k == 'm')
            return;
    }
    if (depth >= (int)sizeof stack)
        die("marker stack overflow");
    stack[depth++] = k;
}
NI void __cyg_profile_func_exit(void *fn_p, void *site_p)
{
    char k;
    (void)site_p;
    if (!ready)
        return;
    k = kind_of((uint64_t)((intptr_t)fn_p - slide));
    if (!k || k == 'm')
        return;
    if (!depth || stack[depth - 1] != k)
        die("unbalanced stack: a marker's exit is not the innermost one");
    if (--depth == 0) {
        flush();
        block = OUTSIDE;
    }
}
