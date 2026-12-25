/* SPDX-License-Identifier: MPL-2.0 */
/* Which stored copies a save under way still needs.
 *
 * A project is saved object by object, its patterns first and object 0, the commit, last. Until object 0 is written the
 * flash still describes the project before, whose patterns are by then the *previous* copies of the objects just written.
 * They look like any other old copy to the store's pool, which once took one for the save's next object: a power cut
 * before object 0 then left settings with no patterns. So a save notes each patterns object it writes, and the pool
 * (base/device/storage.c st_pool_rank, through app.h APP_STORE_POOL_KEEP) takes those copies last.
 *
 * project_write asks for a free sector for every object first, so a save always finds one that is not needed. A save that
 * failed part way keeps its notes until one commits. They are RAM: after a power cut none are left, and a second cut
 * during the next save is not covered.
 *
 * On its own for tests/host/store8_test.c. After app.h (OBJ_PROJ0, PROJ_NOBJ, OBJ_UP0). */
#pragma once
#include <stdint.h>

typedef struct { uint8_t slot, objs; } pool_keep_t;      /* objs bit k: object k's previous copy is needed */

/* object obj was written with n bytes (rc: the store's answer) */
static inline void pool_keep_note(pool_keep_t *p, uint32_t obj, uint32_t n, int rc)
{
    uint32_t slot, k;
    if (obj < OBJ_PROJ0 || obj >= OBJ_UP0)
        return;
    slot = (obj - OBJ_PROJ0) / PROJ_NOBJ, k = (obj - OBJ_PROJ0) % PROJ_NOBJ;
    if (slot != p->slot)
        p->slot = (uint8_t)slot, p->objs = 0;
    if (!k) {
        if (!rc)
            p->objs = 0;                                 /* (committed: the project before is gone) */
    } else if (n)                                        /* (0: an object dropped, after the commit) */
        p->objs |= (uint8_t)(1u << k);
}
static inline int pool_kept(const pool_keep_t *p, uint32_t obj)
{
    return obj >= OBJ_PROJ0 && obj < OBJ_UP0 && (obj - OBJ_PROJ0) / PROJ_NOBJ == p->slot &&
           (p->objs >> ((obj - OBJ_PROJ0) % PROJ_NOBJ) & 1u);
}
