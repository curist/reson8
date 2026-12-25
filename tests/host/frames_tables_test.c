/* SPDX-License-Identifier: MPL-2.0 */
/* The wavetable engine's nine tables as this tree builds them (tools/gen_wavetables.py -> build/gen/wavetables.h):
 * the numbers the engine and the picture read, and the bytes themselves, which must be our LOOM fork's at 83f206e,
 * table for table and sample for sample (tests/host/frames_ref/tables.sha256, the SHA256 of the 36,864 decoded int8
 * samples; frames_ref/SOURCES.txt, section 1).
 *
 * The header is generated, so this is the gate on the generator and on this tree's copy of it: a shape the engine
 * could not read, or a sample that moved, fails here and not in the engine. The metadata below (WT_CAP, WT_LEN,
 * WT_OFF, WT_UNGAIN) is what wt_prep and the picture will read, and the digest cannot speak for it -- the digest
 * pins the samples, so both are checked.
 *
 * The digest is taken with Python rather than in C: this tree has no SHA-256 of its own, and the reference's was made
 * with hashlib. So the test writes the region out as it reads it -- the array the compiler built from the
 * initializer, not the header's text -- to the path it is given, and frames_tables_test.sh hashes that against the
 * reference.
 *   tests/host/frames_tables_test.sh */
/* hybrid-region: none -- the wavetables only (tools/lint_hybrid_region.py) */
/* region-base: none -- no synth voice: it checks the generated tables' shape and bytes, WT from the data header (tools/lint_hybrid_region.py) */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "wavetables_data.h"                  /* build/gen: the tables (tests/host/dsp_srcs.sh makes them) */
#include "synth.h"                            /* WT_FRAMES: the name the picture uses for the frame count */

static int bad;

static void check(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
}

/* exactly a power of two, and about 1 (2^0): the storage gains are <= 1 and unity for a one-level table, and an
 * ungain that is not a 1/gain would make the level's playback a different level */
static int pow2_near_1(float g)
{
    uint32_t bits;
    memcpy(&bits, &g, sizeof bits);
    return g > 0.5f && g < 2.0f && (bits & 0x007FFFFFu) == 0;
}

int main(int argc, char **argv)
{
    int t, pow2 = 1, wrote = 0;
    size_t n;
    FILE *fp;

    if (argc != 2) {
        fprintf(stderr, "usage: %s OUT.bin   (the 36,864 table bytes, for the digest)\n", argv[0]);
        return 2;
    }

    /* the shape the engine reads: nine tables of sixteen frames, each frame one level of 256 samples at its start */
    check("WT_NTABLE 9, WT_NFRAME 16, WT_NLEVEL 1, WT_N 256, WT_FRAME 256",
          WT_NTABLE == 9 && WT_NFRAME == 16 && WT_NLEVEL == 1 && WT_N == 256 && WT_FRAME == 256);
    /* the level's own metadata: the fork's one level, kept harmonics 1..40 on a 256-sample cycle, at the frame's
     * start (the engine's reads are WT_OFF[l] and WT_LEN[l]) */
    check("level 0: 40 harmonics, 256 samples, at the frame's start",
          WT_CAP[0] == 40 && WT_LEN[0] == 256 && WT_OFF[0] == 0);
    for (t = 0; t < WT_NTABLE; t++)
        pow2 = pow2 && pow2_near_1(WT_UNGAIN[t][0]);
    check("every table's level 0 is played back at unity (WT_UNGAIN a power of two about 1)", pow2);
    /* the flash the tables cost, written out: 9 x 16 x 256 int8 samples */
    check("sizeof WT == 36864 B", sizeof WT == 36864);
    /* the picture's name for the frame count is the header's, the alias synth.c binds with a _Static_assert too */
    check("WT_FRAMES is 16 and WT_NFRAME, the frames the picture walks",
          WT_FRAMES == 16 && WT_FRAMES == WT_NFRAME);

    fp = fopen(argv[1], "wb");
    if (!fp) {
        perror(argv[1]);
    } else {
        n = fwrite(&WT[0][0][0], 1, sizeof WT, fp);   /* (fp is not read again: a FILE * is indeterminate once closed) */
        wrote = fclose(fp) == 0 && n == sizeof WT;
    }
    check("the 36,864 samples written out for the digest", wrote);

    printf("%s\n", bad ? "FRAMES TABLE TESTS FAILED" : "all wavetable checks passed");
    return bad != 0;
}
