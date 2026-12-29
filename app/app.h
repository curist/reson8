/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8: the project (everything that is saved), the app's entry points and its half of the contract with fm1-base
 * (base/device/unity.c, base/host/plat_host.c). Included first by fm1-base's unity build and by its simulator. */
#pragma once
#ifdef __clang__                                   /* a constant that changes value is an error: TP_HPF 329 sat in an int8_t table as 73 (2026-12-03) */
#pragma clang diagnostic error "-Wconstant-conversion"
#endif
#include <stdint.h>
#include "plat.h"
#include "seq/pattern.h"
#include "seq/seq.h"
#include "dsp/synth.h"
#include "dsp/h1/h1_inst.h"                     /* the h1 engine's instruments: X1's clamp (ui/sound.c eng_entry) */
#include "dsp/fx.h"

#define APP_NAME "RESON-8"
#define APP_BLOCK 256u                  /* frames a render (5.8 ms): fm1-base's USB audio input takes 256-frame halves
                                         * at most (felucca-bsp usb.c); LOOM-8's own platform had 512-frame halves,
                                         * each rendered as two 256-frame calls, which is what the simulator always did */
#define FM1B_UAC_DEEP 1                 /* the USB audio input a half deeper: a song's busy blocks take most of their
                                         * time, which ran fm1-base's ring dry (holds in a recording; base/device/unity.c) */
#define FM1B_ERASE_SLICED 1             /* a store, data-area or restore-journal sector erase and page program in windows of
                                         * 200 us of the part's own time (~0.25 ms with the interrupts off), whatever AUDIO TO
                                         * is (fm1-base c191340, felucca-bsp 34a15b9; the restore's journal record too: rs_rec_*),
                                         * the interrupts (the 10 kHz key and light scan, the input, the render) running
                                         * between them, instead of one 8-17 ms window with the sound silenced (felucca-bsp
                                         * FL_ERASE_SLICED; base/device/unity.c st_erase). Owner, 2026-12-05, reversing
                                         * 2026-11-24's "not yet": a SAVE while playing no longer leaves a ~60-120 ms hole in the
                                         * sound, and a save's or restore's lights stay steady: a 1 ms window (upstream
                                         * 2f03579's without USB audio, taken 2026-12-12) holds the 10 kHz scan a whole frame
                                         * and the mid and quarter LED levels flicker over Bluetooth or the speaker; USB
                                         * audio's packets no longer drop either (past ~0.3 ms of interrupts off they did;
                                         * fm1-base c191340, 2026-12-08). Here, not the environment: the build id must change.
                                         * A part that does not suspend falls back to one window per erase; app_log's "erase"
                                         * line counts those. Device code only: the host simulator and the web emulator never
                                         * compile base/device (no erase-suspend model needed) */
#define APP_CANVAS_PX (240u * 40u)      /* the main area drawn in three bands, the knobs in two; a canvas of up to 20 rows
                                         * drawn while the one before is sent. (60 rows, two bands and one, cost 9,600 B
                                         * of SRAM that code every block runs uses better: docs/performance.md) */
#define APP_SYS_TEXT                    /* fm1-base's own screens (crash, update, restore, calibration) in LOOM-8's faces:
                                         * gfx_loom.c app_sys_*; fm1-base's are then not linked (18 KB) */

/* the store, all in the data area: the panel calibration (the platform's, where every fm1-base firmware keeps it),
 * the user presets at 0xDE000, then NPROJ project slots of PROJ_NOBJ objects each (the settings, then the LZ chunks
 * of the patterns), pooled, a 4 KB sector a copy, from 0xA3000 up to 0xC9000. The map, in whole 4 KB sectors (the
 * flash's own numbering; docs/superpowers/specs/2026-11-16-packaging-and-flash-design.md 7.1; the full map with its
 * contracts: docs/flash-map.md):
 *
 *   0x00000..0x04000   4   boot head (the bootloader's, unchanged)
 *   0x04000..0xA3000 159   the app area (fm1.toml app_end; was ..0x9F000, before it ..0x97000 and ..0x93000)
 *   0xA3000..0xC9000  38   the store pool (APP_STORE_POOL_*: the eight projects' objects; was 42 from 0x9F000)
 *   0xC9000..0xDC000  19   the hybrid's instruments' first run (APP_RES_BASE / APP_RES_SECTORS: the package's
 *                          resource region; run A; was 27 sectors at 0xC1000 until N = 8), then the
 *                          guitar picks (HBS_FAM_PICK)
 *   0xDC000..0xDE000   2   the panel calibration
 *   0xDE000..0xE0000   2   the user kits (APP_STORE_MAP OBJ_PRESETS; the user presets are pooled: OBJ_UP0, OBJ_UP1)
 *   0xE0000..0xE5000   5   the update's staging: the loader, the journal, the crash log, the stats and the record
 *   0xE5000..0xEA000   5   free (PLAT_XDATA1: was the sample bank's second window): FL_AUTO's two sectors and the
 *                          SDK's radio VM band 0xE7000..0xE9FFF, which stays untouched (nothing may write it)
 *   0xEA000..0xFC000  18   the hybrid's instruments' second run (APP_RES2_BASE / APP_RES2_SECTORS): the frames
 *                          wavetables, the bold and big faces (HBS_FAM_FONT), the factory presets (HBS_FAM_PRESETS)
 *                          and any set run A no longer holds, in USR (spec 2026-12-09-flash-map-n8 §3)
 *   0xFC000..0xFE000   2   Felucca's settings pair (OBJ_BLE: the radio's address and pairing)
 *   0xFE000..0xFF000   1   free
 *   0xFF000..0x100000  1   key_mac
 *
 * The region is two runs: A at APP_RES_BASE and B in USR (APP_RES2_BASE), each with its own commit record and read
 * through plat_res/plat_res_at (base/device/res.c); both records must check. fm1.toml's app_clear_end = 0xC9000
 * erases [app_end, clear) - the new pool - over a valid smaller installed head (2026-12-26-flash-map-n12-design.md §3); app.c checks both runs'
 * own bounds, and nothing else of LOOM-8's is free in the data area */
#define NPROJ 8                         /* project slots in flash (local fork: upstream 3; the pool below is what they share) */
#define PROJ_NOSLOT 0xFFu                /* proj_slot of a new project when every slot is taken: SAVE TO gives it one */
#define PROJ_NOBJ 7
/* OBJ_UP0, OBJ_UP1: the user presets, 32 each (LOOM b471084: 64 of them), pooled after the projects' objects; OBJ_BLE
 * after them (its id moved from 58: the radio's record reads as none once after the update and is made again --
 * the pool's objects are one run of ids, storage.c) */
enum { OBJ_PANEL, OBJ_PRESETS, OBJ_PROJ0, OBJ_UP0 = OBJ_PROJ0 + NPROJ * PROJ_NOBJ, OBJ_UP1, OBJ_BLE, OBJ_NOBJ };
#define OBJ_PROJ(slot, k) (OBJ_PROJ0 + (slot) * PROJ_NOBJ + (k))
#define APP_STORE_MAP {[OBJ_PANEL] = 0xDC000u, [OBJ_PRESETS] = 0xDE000u, \
    [OBJ_BLE] = 0xFC000u}              /* OBJ_BLE: the radio's address and pairing, in Felucca's settings pair; the
                                        * projects' are pooled (below), so no entry (storage.c does not read them) */
/* the projects' objects pooled (fm1-base storage.c, 2026-10-31): 38 sectors from 0xA3000 (was 42 from 0x9F000)
 * for the slots' objects (local fork: eight slots of seven; upstream: 20 sectors for three).
 * Three slots' 21 objects until 0.12 had a pair each
 * (42 sectors, to 0xC0FFF: the map above, kept for that), so a project of a few KB takes two sectors and the slots share
 * the room; eight of up to four sectors fit (MEMORY FULL past the room: project.c). The A/B pairs' copies move into the pool at
 * the first boot (st_pool_boot). The pool takes the room the data area has below the instruments' region: the 909 cymbals'
 * resource region, 0xAF000..0xC0FFF (18 sectors), was the last free part and became the pool's on 2026-11-09, so the pool
 * ends exactly where the instruments' region starts and eight four-sector songs fit with room for their next saves
 * (tests/host/store8_test.c) */
#define APP_STORE_POOL
#define APP_STORE_POOL_BASE 0xA3000u
#define APP_STORE_POOL_N 38u
#define APP_STORE_POOL_OLD 38u          /* (as N: past the pool's end is run A, no copy of ours to move in) */
#define APP_STORE_POOL_OBJ0 OBJ_PROJ0
#define APP_STORE_POOL_OBJN (NPROJ * PROJ_NOBJ + 2)   /* (and OBJ_UP0, OBJ_UP1) */
/* up to 0.12 a save wrote every stream object past the packed stream as its format word alone (project.c st_flush:
 * the word, 4 bytes; format v1's is the arena's CT_ARENA_MARK): nothing to keep, so not moved into the pool (a stream
 * object holds data after the word) */
/* the resource region (fm1-base device/res.c; fm1.toml resources / resources2): the hybrid's instruments, the
 * directory instruments.c reads (tools/gen_instruments.py, app/instruments.h: 16 B while the instruments are Phase 2's),
 * written by the update loader from the package and read in place: one install leaves a playable instrument. 19
 * sectors (was 27 at 0xC1000 until N = 8); the loader writes run A from the package's res.bin (type 101) and run B
 * from its type-102 extra at APP_RES2_BASE */
#define APP_RES_BASE 0xC9000u
#define APP_RES_SECTORS 19u
/* run B (spec §3, §4): the frames wavetables' addressed bytes and any set run A no longer holds, in USR
 * 0xEA000..0xFC000, clear of the radio's VM/trim band below and Felucca's globals above */
#define APP_RES2_BASE 0xEA000u
#define APP_RES2_SECTORS 18u
#define APP_STORE_POOL_EMPTY(obj, p, n) \
    ((n) == 4u && (obj) < OBJ_UP0 && ((obj) - OBJ_PROJ0) % PROJ_NOBJ >= 2u && (p)[0] == 2u && !(p)[1] && !(p)[2] && !(p)[3])

/* a project's objects are saved together, its object 0 last (project.c project_write): until that is written the store
 * passes over what the save wrote before it, so a save cut off or failed leaves the project before, in any slot */
#define APP_STORE_POOL_COMMIT(obj) ((obj) < OBJ_UP0 ? (obj) - ((obj) - OBJ_PROJ0) % PROJ_NOBJ : (obj))
int project_saving(uint32_t obj);
#define APP_STORE_POOL_SAVING(obj) project_saving(obj)

/* backup and restore over USB (fm1-base's backup.c; base/tools/fm1_backup.py, base/web/backup): the user kits, the
 * eight project slots and the user presets, all or nothing. Not the instruments (they come with the firmware, in its resource
 * region, not as store objects); a restore writes only the objects listed here */
#define APP_BACKUP_OBJS {OBJ_PRESETS, \
    OBJ_PROJ0 + 0, OBJ_PROJ0 + 1, OBJ_PROJ0 + 2, OBJ_PROJ0 + 3, OBJ_PROJ0 + 4, OBJ_PROJ0 + 5, OBJ_PROJ0 + 6, \
    OBJ_PROJ0 + 7, OBJ_PROJ0 + 8, OBJ_PROJ0 + 9, OBJ_PROJ0 + 10, OBJ_PROJ0 + 11, OBJ_PROJ0 + 12, OBJ_PROJ0 + 13, \
    OBJ_PROJ0 + 14, OBJ_PROJ0 + 15, OBJ_PROJ0 + 16, OBJ_PROJ0 + 17, OBJ_PROJ0 + 18, OBJ_PROJ0 + 19, OBJ_PROJ0 + 20, \
    OBJ_PROJ0 + 21, OBJ_PROJ0 + 22, OBJ_PROJ0 + 23, OBJ_PROJ0 + 24, OBJ_PROJ0 + 25, OBJ_PROJ0 + 26, OBJ_PROJ0 + 27, \
    OBJ_PROJ0 + 28, OBJ_PROJ0 + 29, OBJ_PROJ0 + 30, OBJ_PROJ0 + 31, OBJ_PROJ0 + 32, OBJ_PROJ0 + 33, OBJ_PROJ0 + 34, \
    OBJ_PROJ0 + 35, OBJ_PROJ0 + 36, OBJ_PROJ0 + 37, OBJ_PROJ0 + 38, OBJ_PROJ0 + 39, OBJ_PROJ0 + 40, OBJ_PROJ0 + 41, \
    OBJ_PROJ0 + 42, OBJ_PROJ0 + 43, OBJ_PROJ0 + 44, OBJ_PROJ0 + 45, OBJ_PROJ0 + 46, OBJ_PROJ0 + 47, OBJ_PROJ0 + 48, \
    OBJ_PROJ0 + 49, OBJ_PROJ0 + 50, OBJ_PROJ0 + 51, OBJ_PROJ0 + 52, OBJ_PROJ0 + 53, OBJ_PROJ0 + 54, OBJ_PROJ0 + 55, \
    OBJ_UP0, OBJ_UP1}
#define APP_BACKUP_MAGIC 0x4B423852u     /* "R8BK" (LOOM's "LM8B" is refused: nothing of its is restored) */
#define APP_BACKUP_VERSION 4u          /* 4: the user presets' objects at the list's end (OBJ_UP0, OBJ_UP1; LOOM b471084).
                                         * An image of 3 or 2 holds the list's first objects and restores, its user
                                         * presets none (the presets object's old PRES is not read: no converter).
                                         * format v1's objects at container version 1 were version 2's; the effects list's
                                         * store move (container 2) made this 3, and an image of version 2 still restores:
                                         * its objects are the ones a version 1 store holds, which a load converts
                                         * (project.c project_upgrade). Version 1 (a pre-container backup) stays refused at
                                         * its head, before anything is erased (base/device/backup.c): its payloads would
                                         * read as absent. Any version's projects can be restored one by one
                                         * (tools/project_backup.py: an image of this version, the rest left out) */
#define APP_BACKUP_VERSION_MIN 2u      /* the oldest this restore takes (fm1-base 86c494f: plat.h). An older image holds
                                         * the list's first objects, and a restore otherwise changes nothing */
#define APP_BACKUP_WHAT "replaces projects, presets"
#define APP_BACKUP_BUF proj_stage        /* a restore's object buffer is project.c's assembly buffer, not 3,840 B of the
                                          * pool of its own (fm1-base plat.h; LOOM 496ed04 lends its io_buf). Never
                                          * io_buf: here that is plat_store_buf, storage.c's st_buf, into which the
                                          * restore's staging loads the flash's copy, over the payload it fetched */
extern uint8_t proj_stage[];
#define APP_BACKUP_UNSAVED 1            /* app_backup_unsaved: edits not saved yet make a restore ask on the screen,
                                         * even with the host's proof (fm1-base backup.c, plat.h) */
/* the cache RAM (fm1.toml cache_ram_ways; plat.h plat_cache_ram): what is placed there for each count of ways, by the
 * room (4 KiB a way) and what each object is, largest first. Only what the first core's code reads, the main loop's and
 * the interrupts' (after LOOM 0bf82862's LOOM_CR, but our second core's jobs are not its, so the list is ours): no
 * object a job of the second core reaches, even through a pointer, none a DMA or the flash driver takes, no audio
 * buffer, none with an initial value (.cache_ram is zeroed at the start, no more). tools/cache_ram_reach.py checks it on
 * every build. app_init stops when the memory's test failed. Without ways, and on the host: plain memory
 *   2 (8,192 B)     proj 5,152
 *   4 (16,384 B)    proj, the undo 9,816
 *   6 (24,576 B)    the undo, the sequencer 9,764 (proj too would be 156 B over)
 * The SEL list stays in the SRAM: its rows' texts are pointers the check above cannot follow */
#define CR_PROJ
#define CR_UNDO
#define CR_SEQ
#if !defined(PLAT_HOST) && FM1B_CACHE_RAM
#define CR_RAM __attribute__((section(".cache_ram")))
#if FM1B_CACHE_RAM < 6
#undef CR_PROJ
#define CR_PROJ CR_RAM
#else
#undef CR_SEQ
#define CR_SEQ CR_RAM
#endif
#if FM1B_CACHE_RAM >= 4
#undef CR_UNDO
#define CR_UNDO CR_RAM
#endif
#endif
int app_backup_playing(void);
int app_backup_unsaved(void);
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

/* the contract: the platform calls these (app.c) */
void app_init(void);                    /* boot: the instruments' region, the project, the presets, the engine, the second core */
void app_render(int32_t *lr, uint32_t n, uint32_t gain_q12);   /* audio interrupt: n stereo frames, 24-bit */
#define APP_GAIN_REBASE                 /* engine.c: start a Bluetooth follows-volume block at MASTER after a full-level render */
void app_gain_rebase(uint32_t gain_q12);
void app_panic(void);                   /* silence now (before an update rewrites the flash) */
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(text_in a, text_in b);
#define APP_BTDEV                       /* Bluetooth MIDI devices (fm1-base lib/btdev.h): GLO's BT DEVICE list (bt.c) */
#define APP_SPLASH                      /* the name over ten strings, still at power-on (splash.c, app.c) */
void app_splash(void);
#define APP_USB_STATS                   /* plat_usb_audio_stats is built (bt.c reads the input's alt setting: AUDIO TO) */
enum { AT_FM1, AT_BT, AT_USB };         /* AUDIO TO: the FM-1, Bluetooth, the computer (bt.c) */
extern volatile uint32_t app_blocks;    /* the audio blocks rendered since the start (app.c app_render; bt.c waits two) */
#define APP_TICK                        /* 1 kHz, the timer interrupt (nested in the render): the keys read and their
                                         * notes played on time (ui/keys_tick.c app_tick), whatever the main loop is drawing or
                                         * waiting for (LOOM e8292bc) */
void app_tick(void);
#define APP_SPLASH_FRAMES               /* ... then plucked, vibrating and frozen on this boot's emblem by app_frame:
                                         * the platform drops its 400 ms wait (main_fm1.c) */
#define APP_REDRAW                      /* the screen mirror lost a part (or a viewer came): every band again */
void app_redraw(void);
#define APP_LOG                         /* the development readout over USB-MIDI: plat_loom.c's "erase" line (the sliced erase) */
void app_log(void (*line)(const char *t));
#define APP_SYSEX                       /* the diagnostics and the preset audition over USB-MIDI (samples.c: F0 7D 46 4C) */
int app_sysex(const uint8_t *p, uint32_t n);

/* the host simulator's part (host.c): LOOM-8's checks and commands, the screen reader's dump */
#ifdef PLAT_HOST
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_CMD
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d);
#define APP_HOST_SPEAKDUMP
void app_speak_dump(void);
#define APP_HOST_REBOOT
void app_host_reboot(void);
#define APP_HOST_FAILS
int app_host_fails(void);
#define APP_HOST_MS                     /* the voices' and the estimated load's peaks (host.c "stats") */
void app_host_ms(void);
#define APP_HOST_CPU2                   /* the second core simulated in host.c (its work counted apart) */
#endif

/* LOOM-8's own platform extras, beyond fm1-base's plat.h (its second core too: fm1.toml cpu2 = true): on the FM-1 in
 * plat_loom.c (felucca-bsp's helpers), in the simulator in host.c */
uint32_t plat_cpu_peak_pct(void);       /* the render's peak load since the last call, % */
uint32_t plat_cycles(void);             /* a cycle counter for the profiler (ISR) */
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max);   /* the copy before the current one (a torn stream) */
int loom_store_save(uint32_t obj, const void *src, uint32_t len);  /* plat_store_save, the host keeping the copy before */
int plat_vdc14_mv(void);                /* VDC14 as set at start, mV (the Status page) */
int plat_sysvdd_mv(void);
int plat_last_crash(uint32_t v[5]);     /* 1: a crash since power-on (vec, pc, emu, dbg, rets as its red screen) */
/* the lights: lit buttons and keys; glow: the unlit buttons dim (PLAY's green one); dim_keys dim; red: PLAY red;
 * no_glow_buttons are excluded from the button glow (the content LEDs: their own layer has them) */
void loom_lights(uint32_t buttons, uint32_t keys, int glow, uint32_t dim_keys, int red, uint32_t no_glow_buttons);

/* a debug build (not tools/build.py --release): GLO's last page, Debug, with the load and the voices */
#define DEBUG_BUILD (APP_VERSION[0] == 'D' && APP_VERSION[1] == 'E' && APP_VERSION[2] == 'V' && \
                     (!APP_VERSION[3] || APP_VERSION[3] == 'T'))   /* DEV, or the load test's DEVTEST */
#define PROJ_MAGIC 0x384E5352u          /* "RSN8": the container's magic (CT_MAGIC_PROJ, container.h). LOOM's "LOM8"
                                         * and everything older read as absent: no legacy data */
#define PROJ_FORMAT 1u                  /* the container's version (CT_VERSION): a later field is a new section with its
                                         * own length and CRC, never a bump of this word. LOOM bumped its own 21 times
                                         * (4..21, a layout each); this build refuses every one of them, never converts
                                         * (project.c FORMAT_OK). The format is defined once, for
                                         * good: docs/superpowers/specs/2026-11-17-format-v1-design.md */
#define NUSER_PRESETS 64                /* (16 until LOOM b471084's port: 32 an object, OBJ_UP0 and OBJ_UP1) */
#define NAME_LEN 12

typedef struct {
    uint8_t par[NTP];                   /* dsp/synth.h: the sound, player, mix, brain, channel, the drum kit */
    char name[NAME_LEN];                /* the preset's name, as loaded or saved */
    uint8_t wv_from;                    /* its weave (a sequenced track's; pages.c wv_*): the track woven in + 1, 0 off */
    uint8_t wv_pat;                     /* the pattern woven in */
    uint8_t wv_rule;                    /* the rule (WEAVE_NAME) */
    uint8_t wv_plays;                   /* bit 0, PLAYS: 0 always, 1 only on the WEAVE track; bits 1-2, GROUP (pages.c
                                         * GRP_SHIFT: 0 the engine's, 1 drums, 2 melodic); bit 3, ARP_CHORDS (the arp's KEYS);
                                         * bits 4-7, the arp's STEPS less 1 (slots.c arp_steps; 0: an older build's save).
                                         * Upstream's rsv[3], whose bits are the same (140b9ab, 33901c5) */
} trk_t;

/* a project's settings, as the SETG section of its object 0: small, inline. The patterns (seq/pattern.h patterns_t)
 * are the PATT section, an LZ stream across the slot's other objects (the arena, container.h) */
typedef struct {
    uint32_t magic, format;             /* kept for the layout's sake, no longer written: the container's magic and
                                         * version authorise the object (project.c settings_pack/unpack) */
    char name[NAME_LEN];                /* the tool-set project name shown in place of "song" on the Song page
                                         * tag (empty or "NEW": hidden); no on-unit typing; layout kept */

    uint16_t tempo_x10;                 /* 400..3000 */
    uint8_t swing;                      /* the FM-1's CONTENT LED setting (content_led; a reserved byte): 0 on, 1 off */
    uint8_t groove;                     /* the project's groove type (pattern.h GR_*); each track has its amount */
    uint8_t metronome;                  /* SEQ_METRO_*: 0 off, 1 while recording, 2 on, 3 count-in only */
    uint8_t lights;                     /* 0 off, 1 keys and glow, 2 keys only */
    uint8_t clock, send_notes, core_rsv, usb_full;   /* usb_full: USBA_*. core_rsv: upstream's one_core, never read
                                                     * (local fork: always both cores, app.c app_init); kept: the layout is frozen */
    uint8_t scene;                      /* the scene to start on */
    uint8_t trk_sel;                    /* the track selected */
    uint8_t rsv[10];                    /* (format 4 had 14: its last four are master[0..3] now); rsv[0] the count-in,
                                         * [1] the theme, [2] the flags below, [3] CC_IN_ENDLESS, MOD_VIEW_OFF, OTHER_CH_OFF, [4..7]
                                         * the save count (project.c: the slot saved or loaded last opens at power-on),
                                         * [8] RSV_SCENES, [9] AUD_ALWAYS, AUD_NEVER, SYNC_AT */
    uint8_t mst_head[MS_HEAD];          /* the master's first sixteen as SETG's head holds them (fx.h MS_*: format 4's twelve
                                         * end where these sixteen end): settings_pack fills it from master[], settings_unpack
                                         * copies it back. Nothing else reads it */
    trk_t trk[NALLTRK];
    uint8_t mixm[NTRK];                 /* the Mix page's audio mutes (section MIXR; the scenes' are note mutes): a track's
                                         * channel MIX_ON, MIX_MUTE (its dry and sends off) or MIX_WET (its dry off) */
    uint8_t mixk[NTRK][2];              /* a kit's keys muted there (key k + 1 is bit k; low byte first, keys 9..11 in
                                         * the high byte's bits 0..2) */
    uint8_t master[NMS];                /* fx.h MS_*: one contiguous array for every reader; [0..15] are the head's
                                         * (mst_head), [16..] the section MSTX's. RAM only: at the tail so the head and
                                         * the tracks keep their offsets */
} settings_t;
enum { MIX_ON, MIX_MUTE, MIX_WET };
#define RSV_SCENES 8                    /* proj.rsv[RSV_SCENES]: the scenes used when saved, for PROJECTS' rows (LOOM 4a71af8;
                                         * 0: a project saved before the count was kept) */
/* settings_t rsv[2]'s flags (proj_flag sets one) */
#define REC_REPLACE 1u                  /* REC's mode: replace (0 overdub) */
#define SCENES_AT_END 2u                /* a scene's key waits for T1's pattern's end (0: the next bar; with rsv[3]'s
                                         * SCENES_AT_BARS: every 4 bars) */
#define AUTOSAVE_OFF 4u                 /* LOOM-8 saves only when SAVE is pressed */
#define LOOP_FREE 8u                    /* a loop throw let go drifts (seq.loop_free) */
#define CC_OUT_OFF 16u                  /* no MIDI CCs out (midicc.c; on by default) */
#define SCENES_OUT 32u                  /* a scene change's Program Change out (midicc.c; off by default, old and new
                                         * projects alike) */
#define BT_AUDIO_ON 64u                 /* Bluetooth audio on (bt.c: the last device at power-on) */
#define BT_MIDI_OFF 128u                /* Bluetooth MIDI off (bt.c: no advertising, no links) */
#define CC_IN_ENDLESS 1u                /* proj.rsv[3]: CCs in from endless encoders, each a turn (midicc.c cc_delta; absolute by default) */
#define AUDIO_FM1 4u                    /* proj.rsv[3]: AUDIO TO is the FM-1 (bt.c; wins over BT_AUDIO_ON; neither bit: the computer) */
#define BT_FOLLOW 8u                    /* proj.rsv[3]: Bluetooth audio follows MASTER (0: full level; bt.c audio_bt_full) */
#define MOD_VIEW_OFF 2u                 /* proj.rsv[3]: no MOD VIEW (pages.c; on by default, an old project's too) */
#define SCENES_AT_BARS 16u              /* proj.rsv[3]: a scene's key waits for every 2 bars, with rsv[2]'s SCENES_AT_END 4 (pages.c
                                         * scene_at; upstream's bits 8 and 16, but 8 is BT_FOLLOW here). A build before it reads the
                                         * next bar and T1's end */
#define REC_EXTEND 32u                  /* proj.rsv[3]: REC's MODE extend (rsv[2] REC_REPLACE replace; seq.rec_extend) */
#define REC_OVERDUB 64u                 /* proj.rsv[3]: REC's MODE overdub (none of the three: auto) */
#define OTHER_CH_OFF 128u               /* proj.rsv[3]: MIDI on channels no track, FX or master is on is ignored (Setup's
                                         * OTHER CHANNELS; LOOM cf8c86b7, its issue #68) */
#define USB_HOST_ON 2u                  /* proj.rsv[9]: USB PORT host (LOOM b733cd4c); an older store has no bit: standard */
#define AUD_ALWAYS 4u                   /* proj.rsv[9]: AUDITION on, 8: off; neither: when stopped (pages/state.c audition; LOOM 3f5a8341's
                                         * setting; here it governs the kit audition alone, there is no sample audition) */
#define AUD_NEVER 8u
#define SYNC_AT 16u                     /* proj.rsv[9] / SYNC_AT (its high four bits): Setup's SYNC, SYNC_MS's index; 0 auto:
                                         * 75 ms before a Bluetooth clock (it comes that late), else 0 (LOOM 624c6806) */
extern const int16_t SYNC_MS[16];
/* proj.usb_full, SETTINGS' USB AUDIO: bit 0 full level, bit 1 stereo (the FM-1 a two-channel input, the mix alone). Stereo is
 * full level too, so a build from before it (bit 0 the word on the screen, not 0 the level) reads it as full level */
enum { USBA_FOLLOW = 0, USBA_FULL = 1, USBA_STEREO = 3 };
#define USBA_AT(v) ((v) & 2u ? 2u : (v) & 1u)   /* its place in the row: follows volume, full level, stereo */
#define DEV_FLAGS (AUTOSAVE_OFF | LOOP_FREE | CC_OUT_OFF | SCENES_OUT | BT_AUDIO_ON | BT_MIDI_OFF)   /* the FM-1's, not
                                         * the project's (project.c project_device_get / put) */

/* a user preset as saved: an element of an OBJ_UP object's PRES section (project.c user_preset_get / set). Name "" is an
 * empty slot. PRESETS_FORMAT is its layout's number, the one a preset pack carries (USER_PUT) */
typedef struct {
    char name[NAME_LEN];
    uint8_t engine;
    uint8_t par[NTP_SOUND];
    uint8_t o2fine;                     /* the osc 2 fine (TP_O2FINE, past par[]) */
    uint8_t hpf;                        /* the low cut (TP_HPF) */
    uint8_t me[NTP_ME];                 /* the mod envelopes (TP_ME0 .., in order) */
    uint8_t s1mode, s1k3, s1x[4];       /* Insert 1's six past its first four (TP_S1MODE, TP_S1K3, TP_S1X1..X4, in par[]'s
                                         * order; landing 3 of 90): upstream's s1k3 and s1x, and the mode ours */
} user_preset_t;
#define PRESETS_FORMAT 3u               /* user_preset_t's layout (upstream's presets format, which is 21 there: its own):
                                         * 3 the engines' numbers in their order (2 converts: synth.h eg_from_v2), 2 with Insert 1's six (74 B), 1 without (68 B, never on a unit) */

extern settings_t proj;                 /* the project's settings (RAM) */
/* CONTENT LED: the content indicators on SEQ, ARP, FX and LFO. proj.swing stores it (0 on, so an old project's byte is
 * on; 1 off); this helper is its list's order: 0 off, 1 on */
static inline int content_led(void)
{
    return proj.swing == 1u ? 0 : 1;
}
static inline void content_led_set(int v)
{
    proj.swing = (uint8_t)(v == 0 ? 1u : 0u);
}
#define NCIN 4                          /* the count-in's choices (proj.rsv[0]): off, 1 bar, 2 bars, on note */
#define CIN_NOTE 3
static inline int count_in(void) { return proj.rsv[0] < NCIN ? proj.rsv[0] : 0; }
static inline void proj_flag(uint8_t f, int on) { proj.rsv[2] = (uint8_t)(on ? proj.rsv[2] | f : proj.rsv[2] & ~f); }
/* REC's MODE: 0 auto (no bit: a project saved before it was there opens in it), 1 overdub (proj.rsv[3] REC_OVERDUB),
 * 2 replace (rsv[2] REC_REPLACE), 3 extend (rsv[3] REC_EXTEND): seq.rec_auto, rec_replace, rec_extend */
#define NRECMODE 4
static inline int rec_mode(void)
{
    return proj.rsv[2] & REC_REPLACE ? 2 : proj.rsv[3] & REC_EXTEND ? 3 : proj.rsv[3] & REC_OVERDUB ? 1 : 0;
}
static inline void rec_mode_set(int m)
{
    proj_flag(REC_REPLACE, m == 2);
    proj.rsv[3] = (uint8_t)((proj.rsv[3] & ~(REC_EXTEND | REC_OVERDUB)) | (m == 3 ? REC_EXTEND : m == 1 ? REC_OVERDUB : 0));
}
extern __attribute__((aligned(4))) uint8_t proj_par[NALLTRK][NTP];   /* the tracks' par[] as one contiguous array: what
                                         * the synth and the sequencer read (engine_init gets it), on a word's boundary
                                         * (synth.c dk_word); engine_set / engine_set_all
                                         * keep it in step with proj.trk[].par (the UI writes those) */
extern patterns_t pats;                 /* its patterns, lanes, scenes, song (pool) */
extern char user_name[NUSER_PRESETS][NAME_LEN];   /* the user presets' names ("" none), in RAM; the presets in the
                                                    * flash (OBJ_UP0, OBJ_UP1: user_preset_get) */
extern uint8_t user_engine[NUSER_PRESETS];        /* and their engines */
extern uint8_t user_inst[NUSER_PRESETS];          /* and their h1 instruments (par[TP_X1]: PRESETS keeps to the track's) */
int user_preset_get(int k, user_preset_t *u);     /* preset k from the flash: 0, or -1 (none) */
int user_preset_set(int k, const user_preset_t *u);   /* preset k saved: 0, or the store's error */
int user_preset_from(user_preset_t *u, const uint8_t *src, uint32_t fmt);   /* as saved in fmt: one now (0), or -1 */
int user_preset_put(int k, const uint8_t *src, uint32_t fmt, uint32_t len);   /* USER_PUT: into slot k, saved: 0 or rc */
/* the user kits (a kit track's SELECT list: SAVE KIT, KIT): a kit is its name, the track's sound (par[0..NTP_SOUND):
 * the kit's envelope, bus filter, sends, LFO, character, volume) and its keys (par[TP_DRUM0..TP_O2FINE)); not the mix, the
 * players or MIDI OUT. They live in the presets object's KITS section (the user presets are in OBJ_UP0/1), in flash only: RAM keeps their
 * names */
#define NUSER_KITS 8
#define KIT_KEYS (TP_O2FINE - TP_DRUM0)          /* (the keys and their knobs 5..8: not knit's osc 2 fine after them) */
#define KIT_LEN (NAME_LEN + NTP_SOUND + KIT_KEYS)   /* (the stored element, KITS: the drums' filter envelopes ride in its
                                                * key bytes' top bits, project.c kit_load / kit_save) */
#define KIT_IMG (KIT_LEN + NTP_DFE)             /* the in-RAM image (upstream's KIT_LEN): the stored bytes, then the
                                                * drums' filter envelopes (par[TP_DFE0 ..], 22 B) */
/* the sections' full sizes, which a reader may take less of (zero-padding) and a writer always writes: the presets
 * object's CT_KITS, and an OBJ_UP object's CT_PRES (app/container.h) */
#define UP_PER 32                                                     /* user presets an object (OBJ_UP0, OBJ_UP1) */
#define UP_LEN ((uint32_t)sizeof(user_preset_t) * UP_PER)             /* 32 x 74 B */
#define KITS_LEN ((uint32_t)KIT_LEN * NUSER_KITS)                     /* 8 x 315 B */
extern char user_kit_name[NUSER_KITS][NAME_LEN];   /* "" = an empty slot */
int kit_load(int slot, uint8_t *img);  /* img: KIT_IMG bytes; 0 = the slot holds a kit, -1 = none (empty, unreadable
                                        * or not a kit's bytes) */
int kit_save(int slot, const uint8_t *img);   /* 0 = saved (the presets object: the kits) */
extern uint8_t proj_slot;               /* the slot loaded */

void project_blank(void);                    /* no band yet: a kit and seven pianos, for a band or a load to go on */
void project_defaults(void);                 /* what an empty or refused slot opens as: the recipe's first band */
uint8_t project_master_def(int m);      /* a master value as a new project has it */
void project_device_get(void);         /* the FM-1's own settings (Setup's, the theme) noted, and put back */
void project_device_put(void);         /* into proj: a project loaded keeps them */
uint32_t project_random_sound(int t, int role, uint32_t r);   /* T2-T8: a random factory preset with role (-1, or a role with
                                             * one preset: the part a new band gives the track: bass, poly, pad, lead,
                                             * keys, fx, pluck); r, moved on */
void kit_factory_sound(int k, uint8_t *par);   /* par (NTP): factory kit k's sound and keys (0 Loom, then gen_kits.py's) */
int project_band_pick(uint32_t seed, int last);   /* a new project's band: one other than last (-1: none yet) */
void project_band_apply(int b);              /* band b over project_blank's project: T1's kit, T2..T8, the mix */
int project_mem_pct(void);              /* how full the patterns' room in flash is, % (the last save or load) */
int project_load(int slot);             /* 0 = loaded; else defaults are in place (-2: a newer container version) */
/* the audition: a project taken from memory, with no slot (project.c) */
int project_take_obj0(const uint8_t *b, uint32_t n);   /* object 0 as project_load reads it: 0 = taken */
int project_take_arena(const uint8_t *p, uint32_t n, int first);   /* the arena's objects as stored, whole or in pieces
                                                                    * (first: the arena's start); 0 = taken */
int project_take_end(void);             /* 0 = the arena is whole and is the PATT entry's: the project is in RAM */
const char *project_load_why(void);     /* why not (the simulator's dump; the FM-1 has its own words) */
int project_save(int slot);             /* 0 = saved and verified; -1 = full / failed */
void project_apply(void);               /* every value to the engine (boot, load) */
#ifdef PLAT_HOST
extern void (*proj_host_load_hook)(void);   /* (the host's: a call inside a load, where an audio interrupt's drain lands
                                             * -- after the load's tracks, FX and master commands are queued and its
                                             * tempo told, and before its groove, clock and scene commands are
                                             * queued; 0 in the firmware) */
#endif
int project_exists(int slot);
int project_slot_info(int slot, uint16_t *tempo_x10, uint8_t *scenes);   /* a slot's tempo and scenes (as saved):
                                                                           * 1, or 0 for an empty slot; a project this
                                                                           * build cannot read: 1, tempo 0 */
int project_delete(int slot);           /* the slot emptied: 0; -1: it is still there */
int project_last_slot(void);            /* the slot saved or loaded last (0 when none holds a project) */
int project_store_err(void);           /* why the last save failed ("flash error N"): project.c store_err, 0 unknown */
int project_touch(int slot);            /* the loaded slot the last: its settings saved again, its count the next */
int presets_load(void);
const char *presets_load_why(void);     /* why not (the simulator's presetsreload says it) */

void ui_init(void);
void ui_frame(void);
void aud_tick(void);                    /* the audition's timeout (audition.c) */
void ui_input_only(void);
void ui_redraw(void);
void ui_input_swallow(void);
void ui_keys_quiet(void);                       /* app_panic: no key plays until the next prediction (ui.c) */
void ui_clear(void);
int ui_dirty(void);
int ui_asking(void);                             /* a question is up (the host's expect ask) */
void ui_say(text_in a, text_in b);
