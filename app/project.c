/* SPDX-License-Identifier: MPL-2.0 */
/* LOOM-8 project: the settings (tempo, tracks' sounds and mix, master), the patterns, lanes, scenes
 * and song, and the user presets; eight slots in flash.
 *
 * A project is one container (container.h): object 0 holds the frame and the table, the SETG section
 * inline (the settings before the tracks, unpacked, then the tracks packed with lz.c) and a PATT entry
 * whose body is the patterns, lanes, scenes and song (~64 KB, mostly empty steps) packed across the
 * slot's other six objects, the arena. Object 0's header carries the arena's raw length and CRC, so a
 * stream torn by a power cut between two objects, or one that does not unpack, is never loaded as
 * garbage. The store passes over arena objects whose save never reached object 0 (app.h
 * APP_STORE_POOL_COMMIT), so a save cut off gives the save before; a stream that does not check out all the
 * same is tried from the objects' previous copies; only when no mix of copies does, the defaults. A save packs once to measure
 * (nothing is written if it would not fit: "MEMORY FULL") and once to write, writes the arena first and
 * object 0 last — the commit point — and an object whose bytes did not change is not written again.
 *
 * The format is defined once (format v1, docs/superpowers/specs/2026-11-17-format-v1-design.md): a
 * later field is a new section with its own length and CRC, never a bump. The sections this build does
 * not know are inline ones, and they survive a save (written: kept_sections, from the object the project came
 * from).
 *
 * Aux tracks keep their settings in the same par[] as the instruments: FX 1 / 2: TP_ENGINE the effect (the catalog's
 * id, efx.h EF_*) and TP_FXMODE its reverb mode (together fx.h's one pick, synth.h fx_pick_stored), TP_E1..E4 its four
 * knobs, TP_FENV its high-pass, TP_CUT its low-pass, TP_LEVEL the return, TP_SEND2 of FX 1 its feed into FX 2; BRAIN:
 * TP_E1..E4 mode, key, scale, degree; PUNCH: TP_E1 latch; a track's Insert 2: TP_I2EF .. TP_I2X4 (the section CT_SLOT,
 * below).
 * Part of the unity build, after app.h and engine.h. */
#include <stddef.h>
#include "app.h"
#include "engine.h"
#include "dsp/drumline.h"
#include "lz.c"
#include "container.h"

settings_t proj CR_PROJ;
__attribute__((aligned(4))) uint8_t proj_par[NALLTRK][NTP] PLAT_POOL;
patterns_t pats PLAT_POOL;
uint32_t pat_lock(void) { return plat_lock(); }   /* (pattern.c's page allocator: the interrupt's recording takes pages too) */
void pat_unlock(uint32_t f) { plat_unlock(f); }
char user_name[NUSER_PRESETS][NAME_LEN];     /* the user presets' names ("" none), engines and h1 instruments, in RAM;
                                              * the presets in the flash (OBJ_UP0, OBJ_UP1: user_preset_get) */
uint8_t user_engine[NUSER_PRESETS];
uint8_t user_inst[NUSER_PRESETS];
char user_kit_name[NUSER_KITS][NAME_LEN];
uint8_t proj_slot;

#define NSTREAM (PROJ_NOBJ - 1)
#define ARENA_HDR 16u                   /* the arena's first object: its mark, the packed length, two words at 0 */
#define STREAM_CAP ((uint32_t)NSTREAM * (PLAT_STORE_MAX - 4u) - (ARENA_HDR - 4u))
#define RAW_LEN sizeof(patterns_t)
/* the store before the tricks' chances (LOOM 5f622c09: pats.tcond, last): this layout less it; an older store loads with
 * every trick always (ours: upstream's format 40, here the length says it) */
#define RAW_LEN_NTC ((uint32_t)RAW_LEN - sizeof pats.tcond)
/* formats 18..31: the store without the MOD track (pats.mod, pats.scene_mod, last: an empty MOD track then), in the
 * layout before the pool */
#define RAW_LEN31_OLD ((uint32_t)RAW_LEN_OLD - sizeof pats.mod - sizeof pats.scene_mod)
/* Before the page pool every pattern held its 64 steps (776 B: the steps, then the eight setting bytes), PATT was this
 * one's less PAT_GROW, and the MOD track's two sections stood last as now. load_stream moves either old length to pages
 * (pages_from_old); a build before the pool reads neither of this one's, and refuses a project this build saved (the
 * length says it: PROJ_FORMAT is the container's and did not change) */
#define OLD_TPAT 776u
#define OLD_PATS ((uint32_t)NSEQT * NPATT * OLD_TPAT)
#define PAT_GROW ((uint32_t)offsetof(patterns_t, weave) - OLD_PATS)
#define RAW_LEN_OLD (RAW_LEN_NTC - PAT_GROW)
/* Only this format loads. RESON-8 is a fresh firmware: an older LOOM store is refused, never converted (owner,
 * 2026-11-15). RESON-8's own saves move forward by the store's rules (above project_load), not by this word. */
#define FORMAT_OK(f) ((f) == (uint32_t)PROJ_FORMAT)
typedef char raw_fits[(RAW_LEN < 0x100000u) ? 1 : -1];   /* (lz.c packs up to 16 MB; the header's length is a u32) */
typedef char pats_then[(offsetof(patterns_t, page) == sizeof pats.pat && sizeof pats.page == NPAGE * 768u &&
                        PAT_GROW == NSEQT * NPATT * NQUART && TPAT_SET == 8u && OLD_TPAT == 768u + TPAT_SET) ? 1 : -1];
typedef char ntc_last[(RAW_LEN_NTC == offsetof(patterns_t, tcond)) ? 1 : -1];   /* (the tricks' chances last, nothing after) */
typedef char lens_apart[(RAW_LEN != RAW_LEN_NTC && RAW_LEN != RAW_LEN_OLD && RAW_LEN != RAW_LEN31_OLD && RAW_LEN_NTC != RAW_LEN_OLD &&
                         RAW_LEN_NTC != RAW_LEN31_OLD && RAW_LEN_OLD != RAW_LEN31_OLD) ? 1 : -1];   /* (a
                                                   * length says which layout: no two alike) */
/* the old layout's MOD track after its hits, nothing between: the pre-MOD store is its prefix */
typedef char mod_last[(offsetof(patterns_t, hit) - offsetof(patterns_t, weave) + OLD_PATS +
                       sizeof pats.hit == RAW_LEN31_OLD) ? 1 : -1];
/* a PATT length this build reads: its own, the old layout's, the old layout's before MOD (docs/project-format.md) */
static int patt_len_known(uint32_t n) { return n == RAW_LEN || n == RAW_LEN_NTC || n == RAW_LEN_OLD || n == RAW_LEN31_OLD; }
_Static_assert(offsetof(patterns_t, scene_mod) == offsetof(patterns_t, mod) + sizeof pats.mod,
               "the MOD patterns and the scenes' MOD column are one run: ui/stages.c's U_MOD stage holds both as one region");
#ifdef PLAT_HOST
static uint32_t host_pattlen;                     /* (the host's pattlen: the next save's PATT length in place of
                                                   * RAW_LEN, then forgotten; 0 none. A test hook) */
#define SAVE_LEN (host_pattlen ? host_pattlen : (uint32_t)RAW_LEN)
static uint32_t host_setglen;                     /* (the host's setglen: the next save's SETG packs each track's first N
                                                   * par bytes, the stride an older build saved; 0 none. A test hook) */
#else
#define SAVE_LEN RAW_LEN
#endif
/* the settings section (SETG): the settings before the tracks (SET_HDR) without their magic and format words — the
 * container authorises the object — then the packed tracks' length, then the tracks packed (lz.c: a synth track's kit
 * keys and an aux track's sound are mostly defaults) */
#define SET_HDR ((uint32_t)offsetof(settings_t, trk))
#define SETG_HEAD (SET_HDR - 8u)        /* the section's own head: the settings from name[] on, 50 B */
typedef char settings_words_at[(offsetof(settings_t, magic) == 0u && offsetof(settings_t, format) == 4u &&
                                offsetof(settings_t, rsv) == 32u) ? 1 : -1];
typedef char setg_head_fits[(CT_HEAD + 2u * CT_ENT + SETG_HEAD + 4u + 64u <= PLAT_STORE_MAX) ? 1 : -1];
/* a version 1 project's track: the same three parts, the enum's v1 end (synth.h NTP_V1) in place of NTP. Packed, as
 * today's is -- the fields are bytes and chars -- so the stride is the sum and nothing else */
#define TRK_V1 (NTP_V1 + NAME_LEN + 4u)
/* a version 2 project saved before the low cut (landing 7c): TP_HPF was not there yet, so its tracks are one id
 * shorter. It loads with the low cut off (the projects on unit 1 saved before 7c, as upstream's
 * older formats load) */
#define NTP_V2LC TP_HPF
#define TRK_V2LC (NTP_V2LC + NAME_LEN + 4u)
typedef char trk_layout[(offsetof(trk_t, name) == NTP && sizeof(trk_t) == NTP + NAME_LEN + 4u && offsetof(trk_t, wv_from) == NTP + NAME_LEN && offsetof(trk_t, wv_plays) == NTP + NAME_LEN + 3u) ? 1 : -1];
typedef char trk_layout_v1[(TRK_V1 > 0u && TRK_V1 <= sizeof(trk_t)) ? 1 : -1];   /* (the enum grew: v1's is the shorter) */
typedef char trk_layout_v2lc[(NTP_V2LC + 1 == TP_ME0 && TRK_V1 < TRK_V2LC) ? 1 : -1];   /* (the low cut is the last id before the envelopes) */
typedef char trk_layout_older[(NTP_V1 < NTP_V2LC && NTP_V2LC < TP_ME0 && TP_ME0 < TP_DFE0 && TP_DFE0 < TP_S1MODE &&
                               TP_S1MODE < NTP) ? 1 : -1];   /* (the older
                                         * strides distinct and increasing: settings_unpack's older[] and tracks_from's
                                         * ntp <= TP_ME0 rest on it) */
/* a track's Insert 2, the section CT_SLOT: ten bytes a track in the ids' order (synth.h TP_I2EF .. TP_I2X4), for the
 * tracks that have an insert. The section is par[]'s copy -- a save writes it from the tracks, a load puts it back into
 * them (settings_unpack) -- and its presence is what tells a version 2 project from a version 1 one, so a v1 image's
 * absence of it is the converter's one key (project_upgrade). (NTRK, not NALLTRK: the aux tracks are the sends, the
 * conductor, the throws and the weave, and an insert is a track's) */
#define SLOT_LEN ((uint32_t)NTP_INS2 * NTRK)
/* what a save writes after the sections it keeps: SETG's head and the packed length's word, and the bodies of CT_SLOT,
 * CT_MIXR and CT_MSTX whole.
 * A kept section is admitted only while it still leaves this much room behind it (settings_pack); a kept section that
 * does not is dropped, not turned into MEMORY FULL */
#define MIXR_LEN (3u * NTRK)             /* CT_MIXR's body (container.h): the states, then the masks, a u16 each */
#define MSTX_LEN ((uint32_t)NMS - MS_HEAD)   /* CT_MSTX's body (container.h): master[16..], a byte each (9) */
typedef char mst_head_at[(offsetof(settings_t, mst_head) + MS_HEAD == offsetof(settings_t, trk) &&
                          offsetof(settings_t, trk) == 58u) ? 1 : -1];   /* (the head's sixteen end where the tracks begin) */
/* the sections a project writes itself, each its own count and no other (a bare number would drift): SETG, PATT, CT_SLOT,
 * CT_MIXR and CT_MSTX. kept_sections' room for the sections it keeps is CT_MAX less these. The presets object has one,
 * KITS, and an OBJ_UP object one, PRES */
#define PROJ_OWN 5u
#define PRES_OWN 1u
#define UP_OWN 1u
#define SETG_RESERVE (SETG_HEAD + 4u + SLOT_LEN + MIXR_LEN + MSTX_LEN)
typedef char preset_packed[(sizeof(user_preset_t) == NAME_LEN + 3u + NTP_SOUND + NTP_ME + NTP_S1 && NTP_ME == 14 &&
                            NTP_S1 == 6 && TP_S1K3 == TP_S1MODE + 1 && TP_S1X1 == TP_S1MODE + 2) ? 1 : -1];   /* (no
                                         * padding: 74 B; Insert 1's six in par[]'s order) */
typedef char presets_fit[(CT_HEAD + (uint32_t)PRES_OWN * CT_ENT + KITS_LEN <= PLAT_STORE_MAX &&
                          CT_HEAD + (uint32_t)UP_OWN * CT_ENT + UP_LEN <= PLAT_STORE_MAX &&
                          NUSER_PRESETS == 2 * UP_PER && OBJ_UP1 == OBJ_UP0 + 1) ? 1 : -1];

static uint32_t packed_len;             /* the last save's (or load's) packed stream, bytes */
static uint8_t loading_v1;              /* the object being loaded is a version 1 one (no CT_SLOT): settings_unpack
                                          * undid its stride and project_upgrade carries its meanings */
int project_mem_pct(void) { return (int)((packed_len * 100u + STREAM_CAP - 1u) / STREAM_CAP); }

/* Object 0 (a project's container) is assembled here, not in io_buf: io_buf IS the platform's store buffer
 * (base/include/plat.h plat_store_buf, the alias below), and a save needs the new object and the arena's chunks at
 * once. 3,840 B of the free SRAM.
 *
 * The sections this build does not know are inline ones, and they must survive a save (a later build's data an older
 * one would otherwise delete): a save reads object 0 of the slot the project came from again (io_buf, which is a
 * different buffer from proj_stage) and copies those sections into the new object, before SETG. That way an addition
 * is additive in both directions, no second buffer is needed, and nothing of them is cached in proj_stage, which the
 * presets object's own image uses. An unknown section whose body is in the arena is not kept: v1 has none, and the
 * design states it.
 *
 * It is also lent to a restore and to a resource write (app.h APP_BACKUP_BUF, fm1-base backup.c and res.c). They run
 * from the main loop between the app's calls, with its frame stopped, and every use here fills it and saves it within
 * one call, so there is nothing in it to keep. */
uint8_t proj_stage[PLAT_STORE_MAX] __attribute__((aligned(4)));   /* (also a restore's buffer: app.h APP_BACKUP_BUF) */
static struct {
    uint8_t valid;                              /* the words below are what the loaded slot's object 0 said */
    uint8_t have_src;                           /* object 0 of slot `slot` was this build's (the sections' source) */
    uint8_t slot;
    uint32_t patt_len, patt_crc;                /* the arena's entry: PATT's two words... */
    uint32_t arena_len, arena_crc;              /* ...and the header's, the same two by the format's rule */
} loaded;

/* ---- defaults ------------------------------------------------------------------------------- */

static void apply_preset(trk_t *t, int k)
{
    preset_t pr;
    int i;
    if (!preset_get(k, &pr))                     /* (none, or not in this build's set: the track keeps its sound) */
        return;
    for (i = 0; i < NTP_SOUND; i++)
        t->par[i] = pr.par[i];
    slot1_defaults(t->par);                      /* (Insert 1's six at its effect's defaults, as ui/sound.c load_preset) */
    t->par[TP_O2FINE] = 64;
    t->par[TP_HPF] = 0;                          /* a preset is the sound: no low cut (as ui/sound.c load_preset) */
    menv_defaults(t->par);                       /* and no mod envelopes */
    for (i = 0; i < NAME_LEN - 1 && pr.name[i]; i++)
        t->name[i] = pr.name[i];
    t->name[i] = 0;
}

static int preset_named(int engine, const char *word)   /* the engine's first preset whose name has the word */
{
    int k, first = preset_first(engine);
    for (k = 0; k < NPRESETS; k++) {
        char n[PRESET_NAME];
        const char *w;
        int j;
        if (preset_eg(k) != engine)
            continue;
        preset_text(k, n);
        for (j = 0; n[j]; j++) {
            int m = 0;
            for (w = word; w[m] && n[j + m]; m++) {
                char a = n[j + m], b = w[m];
                if (a >= 'A' && a <= 'Z')
                    a = (char)(a + 32);
                if (a != b)
                    break;
            }
            if (!w[m])
                return k;
        }
    }
    return first;
}

static void set_name(trk_t *t, text_in name)
{
    char u[TXT_MAX];
    const char *s = txt(name, u);
    int i;
    for (i = 0; i < NAME_LEN - 1 && s[i]; i++)
        t->name[i] = s[i];
    t->name[i] = 0;
}

/* the shared LFO's knobs (synth.h: the conductor's LFO slots) at their start: off, 1 bar, no amount, the cutoff,
 * no track, on a kit every sound */
static void glfo_defaults(uint8_t *p)
{
    p[TP_LTYPE] = 0;
    p[TP_LSPEED] = 4;
    p[TP_LAMT] = 64;
    p[TP_LDEST] = GD_CUT;
    p[TP_LX] = p[TP_LX2] = 0;
    p[TP_P1] = 0;                                         /* (on a kit: every sound) */
}
static void aux_defaults(void)
{
    int t, k;
    for (t = NTRK; t < NALLTRK; t++) {
        uint8_t *p = proj.trk[t].par;
        sound_default(p, EG_HYBRID);                     /* mix and sends at their defaults */
        for (k = TP_ENGINE; k <= TP_E4; k++)
            p[k] = 0;
        p[TP_LEVEL] = 100;
        p[TP_PAN] = 64;
        p[TP_SEND1] = p[TP_SEND2] = 0;
        p[TP_CHAN] = 0;
        p[TP_BRAIN] = 0;
    }
    proj.trk[AUX_BRAIN].par[TP_BSNAP] = 0;               /* SNAP off (sound_default left the hybrid's 64 there) */
    glfo_defaults(proj.trk[AUX_BRAIN].par);
    set_name(&proj.trk[AUX_BRAIN], "conductor");
    set_name(&proj.trk[AUX_PUNCH], "throws");
    set_name(&proj.trk[AUX_FX1], "delay");
    set_name(&proj.trk[AUX_FX2], "reverb");
    /* the notebook's default project: FX 1 a delay, FX 2 the lush S reverb (LOOM e1bbf4ea; lush until 2026-12-18), each
     * with its printed defaults (fx.h FXT_DEFAULT, RV_LUSH_DEFAULT: lush S's the same four); the FX 1 track's second
     * send feeds its return into FX 2. The two bytes a project keeps: the catalog's id, and the reverb's mode (fx.h's
     * one pick, split: efx_pick, fx_pick_stored) */
    proj.trk[AUX_FX1].par[TP_ENGINE] = EF_DELAY;
    proj.trk[AUX_FX2].par[TP_ENGINE] = EF_REVERB;
    proj.trk[AUX_FX2].par[TP_FXMODE] = RV_LUSH_S;
    for (k = 0; k < 4; k++) {
        proj.trk[AUX_FX1].par[TP_E1 + k] = FXT_DEFAULT[FXT_DELAY][k];
        proj.trk[AUX_FX2].par[TP_E1 + k] = RV_LUSH_DEFAULT[k];
    }
    proj.trk[AUX_FX1].par[TP_CUT] = 127;                 /* low-pass open */
    proj.trk[AUX_FX1].par[TP_FENV] = 40;                 /* the high-pass: the echoes from 130 Hz (no mud) */
    proj.trk[AUX_FX2].par[TP_CUT] = 127;
    proj.trk[AUX_FX2].par[TP_FENV] = 52;                 /* the reverb from 230 Hz: the kick and the bass stay dry */
    proj.trk[AUX_FX1].par[TP_FX_WIDTH] = proj.trk[AUX_FX2].par[TP_FX_WIDTH] = 127;   /* the delay's bounce: full */
}

/* track t (T2-T8) a random factory preset with that role, main or second; -1, or a role fewer than two have: one whose
 * main role is of the part it has in a new band,
 * so the tracks make one: a bass, a polyphonic synth, a pad, a mono lead, keys, an effect, a pluck or bell, with that
 * part's voice mode. r: the random state, returned moved on. The track keeps its mix, player and following (a preset is the sound part) */
uint32_t project_random_sound(int t, int role, uint32_t r)
{
#define RL_3(a, b, c) (1u << (a) | 1u << (b) | 1u << (c))
    static const uint16_t ROLES[NTRK - 1] = {
        1u << RL_BASS, RL_3(RL_CHORD, RL_STAB, RL_BRASS), 1u << RL_PAD | 1u << RL_STRINGS, 1u << RL_LEAD, 1u << RL_KEYS,
        1u << RL_FX, RL_3(RL_PLUCK, RL_BELL, RL_VOICE)};
#undef RL_3
    static const uint8_t VMODE[NTRK - 1] = {VM_MONO, VM_POLY, VM_POLY, VM_MONO, VM_POLY, 0xFF, 0xFF};   /* 0xFF: its own */
    int n = 0, pick = -1;
    if (!r)
        r = 0x9E3779B9u;
    for (int k = 0; k < NPRESETS; k++) {                 /* reservoir: one of the matching presets, evenly */
        const int roles = preset_roles(k);
        if (preset_eg(k) < 0 || !(role < 0 ? (int)(ROLES[t - 1] >> role_main(roles) & 1u) : role_has(roles, role)))
            continue;
        n++;
        r ^= r << 13, r ^= r >> 17, r ^= r << 5;
        if (r % (uint32_t)n == 0)
            pick = k;
    }
    if (n < 2 && role >= 0)                              /* (none but the one it has) */
        return project_random_sound(t, -1, r);
    if (pick >= 0) {
        apply_preset(&proj.trk[t], pick);
        if (role < 0 && VMODE[t - 1] != 0xFF)
            proj.trk[t].par[TP_VMODE] = VMODE[t - 1];
    }
    return r;
}
_Static_assert(NRL <= 16, "project_random_sound's ROLES hold every role");

/* the FM-1's own settings, not a project's: Setup's list (the lights, the content LED, the clock, MIDI notes, USB audio,
 * the autosave, loop throws, CC IN, OTHER CHANNELS, SYNC, CC OUT, SCENES OUT, MOD VIEW, Bluetooth, AUDIO TO) and the
 * theme. A new project starts with them and a project loaded takes them (app.h project_device_get / put around the load) */
#define DEV_BITS3 (CC_IN_ENDLESS | MOD_VIEW_OFF | AUDIO_FM1 | BT_FOLLOW | OTHER_CH_OFF)   /* rsv[3] (AUDIO_FM1: AUDIO TO,
                                                        * with BT_AUDIO_ON in rsv[2]; BT_FOLLOW: Bluetooth's audio level) */
#define DEV_BITS9 (USB_HOST_ON | AUD_ALWAYS | AUD_NEVER | 15u * SYNC_AT)   /* rsv[9]: USB PORT, AUDITION, SYNC (the FM-1's, as
                                                               * upstream's) */
static struct { uint8_t theme, bits, bits3, bits9, lights, content_led, clock, notes, usb; } dev;
void project_device_get(void)
{
    dev.theme = proj.rsv[1];
    dev.bits = (uint8_t)(proj.rsv[2] & DEV_FLAGS);
    dev.bits3 = (uint8_t)(proj.rsv[3] & DEV_BITS3);
    dev.bits9 = (uint8_t)(proj.rsv[9] & DEV_BITS9);
    dev.lights = proj.lights;
    dev.content_led = proj.swing;
    dev.clock = proj.clock;                               /* (Setup sets them and seq's together) */
    dev.notes = proj.send_notes;
    dev.usb = proj.usb_full;
}
void project_device_put(void)
{
    proj.rsv[1] = dev.theme;
    proj.rsv[2] = (uint8_t)((proj.rsv[2] & ~DEV_FLAGS) | dev.bits);
    proj.rsv[3] = (uint8_t)((proj.rsv[3] & ~DEV_BITS3) | dev.bits3);
    proj.rsv[9] = (uint8_t)((proj.rsv[9] & ~DEV_BITS9) | dev.bits9);
    proj.lights = dev.lights;
    proj.swing = dev.content_led;
    proj.clock = dev.clock;
    proj.send_notes = dev.notes;
    proj.usb_full = dev.usb;
}

/* the master as a new project has it (HOME + a knob sets one back to it): the EQ flat and CLIP's drive 0, Master FX off
 * (when on: knobs 1/2 at 40 / 64, knob 3 and the four extras 0, all wet), the groups at unity, a touch of compression,
 * the pump off (when on: by the kick, X0X's release, accented hits deeper) */
uint8_t project_master_def(int m)
{
    static const uint8_t DEF[NMS] = {[MS_EQ_LO] = 64, [MS_EQ_MID] = 64, [MS_EQ_HI] = 64, [MS_CLIP] = 0,
                                     [MS_CTYPE] = EF_OFF, [MS_CAMT] = 40, [MS_CTONE] = 64, [MS_CMIX] = 127,
                                     [MS_PERC] = 100, [MS_MEL] = 100, [MS_COMP] = 30, [MS_PUMP] = 0,
                                     [MS_PUMP_BY] = PB_KICK, [MS_PUMP_REL] = MS_PUMP_REL_DEF, [MS_PUMP_ACC] = 1,
                                     [MS_LEVEL] = 100, [MS_CK3] = 0, [MS_CX1] = 0, [MS_CX2] = 0, [MS_CX3] = 0, [MS_CX4] = 0,
                                     [MS_DFILT] = MS_FILT_OFF, [MS_MELF] = MS_FILT_OFF, [MS_MFILT] = MS_FILT_OFF, [MS_FRES] = 0};
    return m >= 0 && m < NMS ? DEF[m] : 0;
}
/* a project with no band yet: the kit, seven pianos, the mix, the sends. What a load is laid over (a band's mix must not
 * show through what a section lacks) and what a band goes on */
void project_blank(void)
{
    static const uint8_t ORDER[NTRK] = {EG_DRUMLINE, EG_HYBRID, EG_HYBRID, EG_HYBRID, EG_HYBRID, EG_HYBRID,
                                        EG_HYBRID, EG_HYBRID};
    int t, k;
    uint8_t *z = (uint8_t *)&proj, keep = proj.magic == PROJ_MAGIC;   /* (a project before it: the FM-1's settings
                                                                     * carried over; at the first start, none) */
    if (keep)
        project_device_get();
    for (k = 0; k < (int)sizeof proj; k++)
        z[k] = 0;
    proj.magic = PROJ_MAGIC;
    proj.format = PROJ_FORMAT;
    loaded.have_src = 0;                                  /* a new project inherits nothing of the last one's sections */
    loaded.slot = NPROJ;
    proj.name[0] = 'N';
    proj.name[1] = 'E';
    proj.name[2] = 'W';
    proj.name[3] = 0;
    proj.tempo_x10 = 1200;
    proj.swing = 0;                                       /* CONTENT LED on (app.h content_led: the default) */
    proj.groove = GR_SWING;                               /* the project's groove type; each track's amount is 0 */
    proj.metronome = SEQ_METRO_REC;                       /* while recording */
    proj.lights = 1;
    proj.clock = SEQ_CLK_RECEIVE;                         /* follows a MIDI clock in (0.7: sent clock, followed one) */
    proj.send_notes = 1;                                  /* MIDI notes out (each track on its channel: below) */
    proj.core_rsv = 0;
    proj.usb_full = 0;
    if (keep)
        project_device_put();
    proj.scene = 0;
    proj.trk_sel = 0;
    for (t = 0; t < NTRK; t++) {
        trk_t *tr = &proj.trk[t];
        sound_default(tr->par, ORDER[t]);
        if (ORDER[t] == EG_DRUMLINE) {
            for (k = 0; k < DL_NSOUND; k++) {
                int j;
                for (j = 0; j < DP_N; j++)
                    tr->par[TP_DRUM(k, j)] = DL_DEFAULT_KIT[k][j];
            }
            tr->par[TP_A] = 0;                            /* the track-wide drum envelope, neutral (drumline.c): */
            tr->par[TP_D] = 0;                            /* funk 0, attack 0, random 0, length 64 */
            tr->par[TP_S] = 0;
            tr->par[TP_R] = 64;
            set_name(tr, "kit");
        } else if (t == 1) {
            apply_preset(tr, preset_first(EG_HYBRID));         /* a piano under everything */
        } else {
            apply_preset(tr, preset_first(ORDER[t]));
        }
        if (!tr->name[0])
            set_name(tr, nm_at(EG_NAME, ORDER[t]));
        tr->par[TP_ENGINE] = ORDER[t];                    /* (a preset carries its engine; the kit keeps its own) */
        tr->par[TP_BRAIN] = t ? 1 : 0;                    /* the melodic tracks follow the brain from the start
                                                           * (the notebook: "several tracks are routed by default") */
        tr->wv_plays = (ARP_STEPS - 1) << 4;              /* (the arp's STEPS) */
        tr->par[TP_CHAN] = 1;                             /* MIDI OUT on: track N's notes on channel N
                                                           * (with Setup's NOTES) */
    }
    aux_defaults();
    for (k = 0; k < NMS; k++)
        proj.master[k] = project_master_def(k);
    patterns_init(&pats);
}

/* ---- validation ----------------------------------------------------------------------------- */

/* the settings came whole (CRC): what the engine indexes with is checked, a knob out of its range
 * (a build whose ranges moved) is clamped, not a reason to lose the project */
/* development builds had 21 more kit models (11..31, removed 2026-10-23): a key saved with one, in a project before format
 * 17 or a kit before presets format 10 (dev: those numbers are now the x models, sophie and clang), gets the built-in model
 * for its part, from its defaults (an open hat's long). Any other number past the models: a kick */
/* (local fork, rated-320, 2026-11-04) the FM drum models 34..44 were dropped (their render over the kits' load ceiling): a
 * key saved on one gets the x model (or built-in) for its part, at its defaults */
/* a user kit's key models come from flash: any model this build does not play (a number past the tables, or a hole a
 * subtraction left: 10, the sample model) becomes the kick, with that model's own defaults, so a stray index can never
 * run past the model tables and a key saved on a removed model still sounds */
void kit_models_fix(uint8_t *p)
{
    int key, k;
    for (key = 0; key < DL_NSOUND; key++) {
        int m = p[TP_DRUM(key, DP_MODEL)];
        if (dm_ok(m))
            continue;
        p[TP_DRUM(key, DP_MODEL)] = DM_KICK;
        for (k = 0; k < 4; k++) {
            p[TP_DRUM(key, DP_K1 + k)] = DM_DEFAULT[DM_KICK][k];
            p[TP_DRUMX(key, k)] = DM_DEFAULT2[DM_KICK][k];
        }
    }
}

/* the factory kits (a kit track's SELECT list, pages.c; a new project's band below): Loom, the default kit, then
 * tools/gen_kits.py's (kits.h GKIT, packed: each key's model, its head byte, the knobs it gives of 1..8, volume, then
 * pan, play mode and the key's decay where they are not 64, one-shot and 127; upstream LOOM 779eb444) */
#include "kits.h"
#define NFKITS (1 + NGKITS)
static text_t kit_name(int k) { return k == 0 ? T(Loom) : nm_at(GKIT_NAME, k - 1); }
void kit_factory_sound(int k, uint8_t *par)
{
    sound_default(par, EG_DRUMLINE);
    if (k < 1)
        return;
    const uint8_t *g = GKIT + GKIT_AT[k - 1];
    for (int key = 0; key < DL_NSOUND; key++) {
        const unsigned model = *g++, head = *g++, nk = head & 15u;
        par[TP_DRUM(key, DP_MODEL)] = (uint8_t)model;
        for (unsigned j = 0; j < 8; j++) {
            const uint8_t v = j < nk ? *g++ : 0;
            par[j < 4 ? TP_DRUM(key, DP_K1 + j) : TP_DRUMX(key, j - 4)] = v;
        }
        par[TP_DRUM(key, DP_VOLUME)] = *g++;
        par[TP_DRUM(key, DP_PAN)] = head & 16u ? *g++ : 64;
        par[TP_DRUM(key, DP_MODE)] = head & 32u ? *g++ : PM_ONESHOT;
        par[TP_DRUM(key, DP_DECAY)] = head & 64u ? *g++ : 127;
    }
}

/* a new project's band (docs/superpowers/specs/2026-11-18-new-project-bands-design.md): T1 a factory kit, T2..T8
 * factory presets, each track's mix where the band sets it. tools/bands.py names them,
 * tools/gen_bands.py resolves the names into PROJ_BANDS (build/gen/bands.h) and refuses a typo */
typedef struct {
    const char *name;
    uint8_t kit;                                   /* a factory kit, NFKITS's numbering */
    uint8_t pre[NTRK - 1];                         /* T2..T8: PRESETS[] */
    uint8_t level[NTRK], pan[NTRK], send1[NTRK], send2[NTRK];   /* T1..T8; 0xFF: as the new project has it */
} proj_band_t;
#include "bands.h"                                 /* build/gen: NPROJ_BANDS, PROJ_BANDS (tools/gen_bands.py) */

/* a band other than the last one (-1: none yet), evenly among the others */
int project_band_pick(uint32_t seed, int last)
{
    int b = (int)(seed % NPROJ_BANDS);
    if (b == last)
        b = (int)((b + 1 + (seed / NPROJ_BANDS) % (NPROJ_BANDS - 1)) % NPROJ_BANDS);
    return b;
}

/* band b over a project just made by project_blank: the kit as the SELECT list loads it (its sound, keys and drum
 * filter envelopes, its name; the track's mix, players and MIDI OUT stay), the presets with their own voice modes, then the band's mix */
void project_band_apply(int b)
{
    static const uint8_t MIXP[4] = {TP_LEVEL, TP_PAN, TP_SEND1, TP_SEND2};
    const proj_band_t *pb = &PROJ_BANDS[(unsigned)b % NPROJ_BANDS_ALL];
    trk_t *kit = &proj.trk[0];
    uint8_t par[NTP];
    kit_factory_sound(pb->kit, par);
    memcpy(kit->par, par, NTP_SOUND);
    memcpy(kit->par + TP_DRUM0, par + TP_DRUM0, KIT_KEYS);
    memcpy(kit->par + TP_DFE0, par + TP_DFE0, NTP_DFE);   /* (the drums' filter envelopes, as KIT lands them) */
    kit->par[TP_ENGINE] = EG_DRUMLINE;
    kit_models_fix(kit->par);
    memset(kit->name, 0, NAME_LEN);
    set_name(kit, kit_name(pb->kit));
    for (int t = 1; t < NTRK; t++)
        apply_preset(&proj.trk[t], pb->pre[t - 1]);
    for (int t = 0; t < NTRK; t++) {
        const uint8_t *v[4] = {pb->level, pb->pan, pb->send1, pb->send2};
        for (int k = 0; k < 4; k++)
            if (v[k][t] != 0xFF)
                proj.trk[t].par[MIXP[k]] = v[k][t];
    }
}

/* the project with nothing to load: the recipe's first band, RESON-8's own. An empty FM-1 starts on it, and a load that
 * is refused leaves it */
void project_defaults(void)
{
    project_blank();
    project_band_apply(0);
}

static int settings_valid(settings_t *s)
{
    int t, k;
    if (s->magic != PROJ_MAGIC || !FORMAT_OK(s->format))
        return 0;
    if (s->tempo_x10 < 400u || s->tempo_x10 > 3000u || s->scene >= NSCENE)
        return 0;
    if (s->trk_sel > AUX_MOD)                    /* (AUX_MOD: the MOD track picked when it was saved) */
        s->trk_sel = 0;
    if (s->groove >= NGROOVE)
        s->groove = GR_SWING;
    if (s->swing > 1u)                           /* CONTENT LED: 0 on, 1 off (a stray or old breath byte reads on) */
        s->swing = 0;
    s->name[NAME_LEN - 1] = 0;
    for (t = 0; t < NALLTRK; t++) {
        uint8_t *p = s->trk[t].par;
        s->trk[t].name[NAME_LEN - 1] = 0;
        if (t < NTRK && !eg_valid(p[TP_ENGINE]))
            return 0;                            /* (a number this firmware does not have) */
        if (t >= AUX_FX1 && p[TP_ENGINE] >= NEF)     /* (a catalog id: a v1 pick has been carried into one by now) */
            return 0;
        if (t < NTRK) {
            if (p[TP_ENGINE] == EG_LOFI)          /* (a byte stored before 2026-11-21: synth.c lofi_e1_load) */
                p[TP_E1] = lofi_e1_load(EG_LOFI, p[TP_E1]);
            for (k = 0; k < NTP; k++) {
                const tp_info_t *i = tp_info_par(k, p);   /* the ranges depend on the player and LFO type */
                if (i && (p[k] < i->lo || p[k] > i->hi))
                    p[k] = i->def;
            }
        }
    }
    for (k = 0; k < NMS; k++)
        if (s->master[k] > master_max(k))
            s->master[k] = (uint8_t)master_max(k);
    for (t = 0; t < NTRK; t++) {                 /* (the mixer's: a state it knows, the kit's eleven keys) */
        if (s->mixm[t] > MIX_WET)
            s->mixm[t] = MIX_ON;
        s->mixk[t][1] &= (uint8_t)((1u << (NDRUM - 8)) - 1u);
    }
    return 1;
}

/* the top of an aux track's parameter p as its knob holds it, from 0: the conductor's Engine page (key, scale, link
 * off/T1-T8, SNAP), its Follow page (off/T1-T8) and the shared LFO's page (shape, target: their lists; rate and amount
 * the byte's), THROW's and WEAVE's latch; any other (an effect track's, FX 1's and FX 2's) 127, set_tp's byte. The
 * one table: the knobs' turns (ui/knobs.c aux_knob, glfo_knob, throws_knob), set_tp (every writer's own clamp, the host's
 * knob command and a slot page's values included) and lock_range both read it (tools/lint_lock_ranges.py) */
static int aux_top(int t, int p)
{
    if (t == AUX_BRAIN)
        switch (p) {
        case TP_E1:                              /* FOLLOW */
        case TP_E4:                              /* link */
            return NTRK;
        case TP_E2:                              /* key */
            return 11;
        case TP_E3:                              /* scale */
            return NBS - 1;
        case TP_BSNAP:
            return 1;
        case TP_LTYPE:                           /* the shared LFO's shape (0 off) and target; a pump's source and
                                                  * release (synth.h GS_PUMP: as a track's pump) */
            return NGS;
        case TP_LSPEED:
            return proj.trk[AUX_BRAIN].par[TP_LTYPE] == 1 + GS_PUMP ? DUCK_KICK : 127;
        case TP_LDEST:
            return proj.trk[AUX_BRAIN].par[TP_LTYPE] == 1 + GS_PUMP ? 127 : NGD - 1;
        default:
            return 127;
        }
    return (t == AUX_PUNCH || t == AUX_WEAVE) && p == TP_E1 ? 1 : 127;
}
/* the range a lock on track t's parameter p is held to (the load, a paste, a MOD lane): an instrument's from tp_info_par,
 * an aux track's (the conductor, the throws, FX 1, FX 2, WEAVE) 0 to its knob's top (aux_top). tp_info_par reads an
 * instrument's par: an effect track's TP_ENGINE is a catalog id it takes for an engine number, and it ranged FX 1's
 * delay time by the hybrid's set list; the conductor's key was held to 0..127 where its knob stops at B
 * (tools/lint_lock_ranges.py). Where a parameter's range hangs on another a step can lock too, the step's own decides
 * what the value means, not the track's (LOOM f062895f for the players): the widest of them holds a saved lock whatever
 * the track is set to now, the lock editor offers the shown knob's own (ui/steps_rec.c lock_knob), and what plays or draws
 * one past its own list reads it as none or as another of that list, never past its end. Those are a player's settings, the LFO's by its type and target, and a kit key's
 * knobs by its model (tests/scenarios/lock_ranges.xy tries every parameter of every engine) */
_Static_assert(NLT <= NPL, "lock_range's one loop tries every player and every LFO type");
static void lock_range(int t, int p, int *lo, int *hi)
{
    const tp_info_t *in = t >= NTRK ? 0 : tp_dkey(p) >= 0 ? tp_info(p, EG_DRUMLINE)   /* (any model's: 0..127) */
                                        : tp_info_par(p, proj.trk[t].par);
    *lo = in ? in->lo : 0;
    *hi = in ? in->hi : aux_top(t, p);
    if (t < NTRK && ((p > TP_PLAYER && p <= TP_AP4) || p == TP_RUP || (p > TP_LTYPE && p <= TP_LX2))) {
        uint8_t pp[NTP];
        memcpy(pp, proj.trk[t].par, NTP);
        for (int k = 0; k < NPL; k++) {          /* (the LFO's target too: a wobble's and a pump's 0..127 hold any) */
            pp[TP_PLAYER] = pp[TP_LTYPE] = (uint8_t)k;
            in = tp_info_par(p, pp);
            if (in->hi > *hi || !k)
                *hi = in->hi;
            if (in->lo < *lo || !k)
                *lo = in->lo;
        }
    }
}

/* a project saved before the arp had HITS (its STEPS never set: 0, on every track alike): TP_RUP was the random player's
 * octaves up and an arp left it alone, so what is there of it for an arp, its knob's or a lane's on a step an arp plays,
 * is cleared, or it would be HITS now. A step locked to random keeps its own */
static void hits_from_old(void)
{
    if (proj.trk[0].wv_plays >> 4)
        return;
    for (lane_t *l = pats.lane; l < pats.lane + NLANE; l++) {
        const int t = lane_is_mod(l) ? lane_mod_tgt(l) : l->trk;
        if (l->used && l->param == TP_RUP && t < NTRK)
            for (int st = 0; st < PAGE_STEPS; st++) {
                const int v = lane_val(pats.lane, NLANE, l->trk, l->pat, TP_PLAYER, lane_page(l) * PAGE_STEPS + st);
                if ((v == LOCK_NONE ? proj.trk[t].par[TP_PLAYER] : v) == PL_ARP)
                    l->val[st] = LOCK_NONE;
            }
    }
    for (int t = 0; t < NTRK; t++) {
        proj.trk[t].wv_plays |= (ARP_STEPS - 1) << 4;
        if (proj.trk[t].par[TP_PLAYER] == PL_ARP)
            proj.trk[t].par[TP_RUP] = 0;
    }
}

/* the patterns came from the flash whole (CRC): only the fields the sequencer indexes with are
 * clamped, so a stray value never reaches past an array */
static void patterns_clamp(void)
{
    uint32_t pg_seen[3] = {0, 0, 0};                  /* the pages named */
    int t, p, k;
    hits_from_old();
    for (t = 0; t < NSEQT; t++)                       /* a page past the pool, or named twice: none */
        for (p = 0; p < NPATT; p++)
            for (k = 0; k < NQUART; k++) {
                uint8_t *g = &pats.pat[t][p].pg[k];
                if (*g > NPAGE || (*g && (pg_seen[(*g - 1) / 32] >> ((*g - 1) % 32) & 1u)))
                    *g = 0;
                else if (*g)
                    pg_seen[(*g - 1) / 32] |= 1u << ((*g - 1) % 32);
            }
    for (k = 0; k < NPAGE; k++)                       /* (ours, S2) a page no pattern names (one a dropped name left, or a
                                                       * store's own stale bytes) is cleared: the store packs free pages too */
        if (!(pg_seen[k / 32] >> (k % 32) & 1u))
            for (uint32_t i = 0; i < sizeof pats.page[k]; i++)
                ((uint8_t *)&pats.page[k])[i] = 0;
    for (t = 0; t < NSEQT; t++)
        for (p = 0; p < NPATT; p++) {
            tpat_t *tp = &pats.pat[t][p];
            if (tp_len(tp) > NSTEP)
                tp_len_set(tp, 16);
            if (TP_SC(tp) >= NTS || tp->scale >> 6)   /* (the scale, and the direction in bits 4-5: pattern.h) */
                tp->scale = (uint8_t)(TP_SC(tp) >= NTS ? TS_1 : TP_SC(tp)) | (uint8_t)(TP_DIR(tp) << 4);
            tp->lstart = tp->lend = 0;                    /* (LOOP BAR's: not kept, a project opens with its
                                                           * patterns whole) */
            if (tp->groove < -99 || tp->groove > 99)      /* the track's groove amount */
                tp->groove = 0;
            if (tp->nlen > 100)                           /* the note length, % of a step */
                tp->nlen = 50;
            if (tp->quant > 100)
                tp->quant = 100;
            for (k = 0; k < PAT_STEPS; k++) {
                if (!pat_has(tp, k))
                    continue;
                step_t *s = pat_stw(&pats, tp, k);
                if (t < NTRK && proj.trk[t].par[TP_ENGINE] == EG_DRUMLINE)
                    kit_set(s, kit_mask(s));              /* a kit step: its sounds' bits only */
                if (SC_OF(s->comp) >= NSC || !SC_OF(s->comp))
                    s->comp = SC_NONE;
                if (SC_OF(s->comp2) >= NSC || !SC_OF(s->comp2))
                    s->comp2 = SC_NONE;
                if (s->cond >= COND_END)
                    s->cond = 0;
            }
        }
    for (k = 0; k < NLANE; k++) {
        lane_t *l = &pats.lane[k];
        if (l->used && lane_is_mod(l)) {             /* a MOD lane: its target a track's parameter or the master's */
            int tg = lane_mod_tgt(l), st, lo, hi;
            if ((tg == MODT_MST ? l->param >= NMS || l->param == MS_CTYPE || l->param == MS_PUMP_BY ||
                                      l->param == MS_PUMP_ACC
                                    : l->param >= NTP || (tg >= NTRK && tg != AUX_FX1 && tg != AUX_FX2)) ||
                (l->pat & ~(LANE_GLIDE | LANE_SHAPE | 7u)) ||
                (lane_page(l) && mod_lane_find(pats.lane, lane_mod_pat(l), tg, l->param) < 0))
                l->used = 0;                 /* (pages/mod_lanes.c mod_target_ok's master rule and its tracks: T1-T8, FX 1/2;
                                              * a later page whose first is gone: no row reaches it, REMOVE LANE left it) */
            else {
                if (tg == MODT_MST)                  /* the master's top; a track's as a lock on it (lock_range) */
                    hi = master_max(l->param);
                else
                    lock_range(tg, l->param, &lo, &hi);
                for (st = 0; st < PAGE_STEPS; st++)
                    if (l->val[st] != LOCK_NONE && l->val[st] > hi)
                        l->val[st] = (uint8_t)hi;
            }
            continue;
        }
        if (l->used && (l->trk >= NALLTRK || l->pat >= NPATT || (l->param >= NTP && !lane_is_note(l->param))))
            l->used = 0;                  /* (a drum step's tune lane is no parameter: kept; it was dropped before 10) */
        if (l->used && l->param == LANE_DLEN) {              /* a kit pattern's drum lengths (pattern.h): one lane, its
                                                      * first page, a track's; each sound's 1..DLEN_MAX, else PAT */
            int any = 0;
            for (int st = 0; st < PAGE_STEPS; st++) {
                if (st >= NDRUM || !l->val[st] || l->val[st] > DLEN_MAX)
                    l->val[st] = LOCK_NONE;
                any |= l->val[st] != LOCK_NONE;
            }
            if (!any || l->trk >= NTRK || lane_page(l) || lane_find(pats.lane, l->trk, l->pat, LANE_DLEN, 0) != k)
                l->used = 0;                 /* (none set, another track's, past its first page, or a second one) */
        }
        if (l->used && l->param == LANE_EUC) {               /* (ours) a pattern's Euclid (pattern.h): one lane, its first
                                                        * page, a track 1..8's; each field in its range, else none */
            int any = 0;
            for (int st = 0; st < PAGE_STEPS; st++) {
                const int f = st % 4, v = l->val[st];
                if (st > EU_NOTE || (st == EU_NOTE ? v > 127 : f == EU_PULSES ? !v : f == EU_LEN ? !v || v > EU_MAX
                                                             : f == EU_VEL ? !v || v > 127 : 0))
                    l->val[st] = LOCK_NONE;
                any |= st < EU_NOTE && f == EU_PULSES && l->val[st] != LOCK_NONE;
            }
            if (!any || l->trk >= NTRK || lane_page(l) || lane_find(pats.lane, l->trk, l->pat, LANE_EUC, 0) != k)
                l->used = 0;
        }
        if (l->used && lane_is_hit(l->param))                   /* a kit hit's settings: an index into pats.hit */
            for (int st = 0; st < PAGE_STEPS; st++)
                if (l->val[st] >= NHIT)
                    l->val[st] = LOCK_NONE;
        if (l->used && !lane_is_note(l->param)) {                /* a value past the parameter's range would reach the voices unclamped */
            int st, lo, hi;
            lock_range(l->trk, l->param, &lo, &hi);
            for (st = 0; st < PAGE_STEPS; st++)
                if (l->val[st] != LOCK_NONE && l->val[st] > hi)
                    l->val[st] = (uint8_t)hi;
        }
    }
    for (k = 0; k < NHIT; k++) {
        hit_t *h = &pats.hit[k];
        if (SC_OF(h->comp) >= NSC || !SC_OF(h->comp))
            h->comp = SC_NONE;
        if (SC_OF(h->comp2) >= NSC || !SC_OF(h->comp2))
            h->comp2 = SC_NONE;
        if (h->cond >= COND_END)
            h->cond = 0;
    }
    for (k = 0; k < NTCOND + 1; k++)              /* (the tricks' conditions: as a step's) */
        if (pats.tcond[k] >= COND_END || k == NTCOND)
            pats.tcond[k] = 0;
    for (k = 0; k < NSCENE; k++) {
        scene_t *sc = &pats.scene[k];
        for (t = 0; t < NSEQT; t++)
            if (sc->pat[t] >= NPATT && !(t < NTRK && sc->pat[t] == PAT_NONE))   /* ("-": tracks 1..8 only) */
                sc->pat[t] = 0;
        if (sc->brain_scale >= NBS)
            sc->brain_scale = 0;
        if (sc->brain_key >= 12)
            sc->brain_key = 0;
    }
    if (pats.song.meter >= NMETER)
        pats.song.meter = MET_44;
    for (k = 0; k < NPATT; k++) {                     /* the MOD track: 1..256 steps, a sixteenth .. a bar each */
        if (md_len(&pats.mod[k]) < 1 || md_len(&pats.mod[k]) > MOD_STEPS)
            md_len_set(&pats.mod[k], 16);
        if (pats.mod[k].scale < TS_1 || pats.mod[k].scale >= NTS)
            pats.mod[k].scale = TS_1;
    }
    for (k = 0; k < NSCENE; k++)
        if (pats.scene_mod[k] > NPATT)
            pats.scene_mod[k] = 0;
    if (pats.song.len > NSONG)
        pats.song.len = NSONG;
    for (k = 0; k < NSONG; k++) {
        if (pats.song.slot[k].rep < 1)
            pats.song.slot[k].rep = 1;
        if (pats.song.slot[k].rep > SONG_BARS)
            pats.song.slot[k].rep = SONG_BARS;
    }
    song_ends(&pats.song);
}

/* ---- objects -------------------------------------------------------------------------------- */

/* (local fork, rated-320) the objects are built and loaded in the store's own buffer (fm1-base plat.h plat_store_buf,
 * PLAT_STORE_MAX bytes), not a copy of it here: 3,840 B of RAM for the third undo level. Kept only from one store call
 * to the next: a save and the room keep it, a load, head or size refills it */
#define io_buf plat_store_buf

/* what each object last held on the flash (a hash of its payload), so a save writes only the
 * objects that changed: a save of a tweaked pattern usually erases one or two sectors, not seven */
static uint32_t stored_hash[OBJ_NOBJ];
static uint8_t stored_known[OBJ_NOBJ];
/* (local fork) which slots hold a project, as project_exists last read them (a bit a slot): the PROJECTS rows ask every
 * frame (each slot, SAVE TO on another slot), and a store read keeps interrupts off a while, so the LED scan stalls (the
 * black keys' mid level flickered). Forgotten at every write and a restore. With them each slot's tempo and scene
 * count as saved (LOOM 4a71af8: the PROJECTS rows), read in the same read */
static uint8_t slot_known, slot_have;
static uint16_t slot_tempo[NPROJ];
static uint8_t slot_scenes[NPROJ];
static uint32_t hash_of(const uint8_t *p, uint32_t n)        /* FNV-1a */
{
    uint32_t h = 2166136261u;
    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h;
}
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* the object is the n bytes of p (io_buf, or proj_stage, in which a project's object 0 is assembled); written only
 * if they changed. Not while a backup streams (app_backup_hold: it reads the objects one by one) */
static uint8_t store_held;
/* why the last save failed, for the screen's "flash error N" (N = -store_err): the store's own codes (storage.c,
 * felucca-bsp's FL_ERR_*: 7 written but not read back, 8 the pool full, 9 a flash part not known), or the app's 13
 * (held by a backup), 12 (the settings do not pack). 0: no reason recorded (the screen says "flash error") */
static int store_err;
static uint8_t save_open;                             /* the slot + 1 project_write is writing, 0 none */
int project_saving(uint32_t obj) { return APP_STORE_POOL_COMMIT(obj) == (uint32_t)OBJ_PROJ(save_open - 1, 0); }
/* before anything of a slot's project is written: what a save of it that never reached object 0 left is erased (none, as a
 * rule). drop: bit k, object k's current copy is such a leftover without a stamp (project_load found so). The store's
 * room, -1 no pool, less: nothing may be written (store_err says why). Not while a backup streams. Reads into io_buf.
 *
 * Object 0 is read first. The store goes by it, so when it is not what was last read or written (its copy went bad, or
 * that read was wrong), the patterns there may be a cut save's to the store: nothing of the slot is known any more, a save
 * writes every object, and drop, which came from that read, erases nothing */
static int store_begin(int slot, uint32_t drop)
{
    const uint32_t o = OBJ_PROJ(slot, 0);
    int rc;
    if (store_held)
        return store_err = -13, -2;
    if (stored_known[o]) {
        rc = plat_store_load(o, io_buf, sizeof io_buf);
        stored_known[o] = rc > 0 && hash_of(io_buf, (uint32_t)rc) == stored_hash[o];
    }
    if (!stored_known[o]) {
        memset(stored_known + o, 0, PROJ_NOBJ);
        drop = 0;
    }
    rc = plat_store_begin(o, drop);
    if (rc < -1)
        store_err = rc;
    return rc;
}
int project_store_err(void) { return -store_err; }
static int save_buf(uint32_t obj, const uint8_t *p, uint32_t n)
{
    uint32_t h = hash_of(p, n);
    int rc;
    if (stored_known[obj] && stored_hash[obj] == h)
        return 0;                                    /* the flash already holds exactly this */
    if (store_held)
        return store_err = -13, -2;
    rc = loom_store_save(obj, p, n);
    if (rc)
        store_err = rc;
    slot_known = 0;
    stored_known[obj] = rc == 0;
    stored_hash[obj] = h;
    return rc;
}

/* ---- the packed stream (the arena) ---------------------------------------------------------- */

static uint8_t stream_obj[NSTREAM];                   /* the slot's arena objects, OBJ_PROJ(slot, 1..) */
static int stream_used;                               /* how many the last save filled */

/* the writer: fills io_buf after the object's head and writes it when full (measure: counts only) */
typedef struct {
    int measure, k, err;
    uint32_t fill, total;
} st_out_t;

static int st_flush(st_out_t *o)
{
    int rc = save_buf(stream_obj[o->k], io_buf, o->fill);
    o->k++;
    o->fill = 4u;
    put32(io_buf, CT_ARENA_MARK);                     /* every later object begins with the mark alone */
    return rc;
}

static int st_put(void *ctx, const uint8_t *p, uint32_t n)
{
    st_out_t *o = ctx;
    o->total += n;
    if (o->measure)
        return o->total > STREAM_CAP ? -1 : 0;
    while (n) {
        if (o->fill == PLAT_STORE_MAX) {
            if (o->k + 1 >= NSTREAM || st_flush(o)) {
                o->err = 1;
                return -1;
            }
        }
        io_buf[o->fill++] = *p++;
        n--;
    }
    return 0;
}

/* the packed stream's length (packed_len); -7: over STREAM_CAP */
static int stream_measure(void)
{
    st_out_t o = {1, 0, 0, 0, 0};
    lz_sink_t sink = {st_put, &o};
    if (lz_compress((const uint8_t *)&pats, SAVE_LEN, &sink))
        return -7;
    packed_len = o.total;
    return 0;
}
/* the objects a save of the settings and a stream of packed_len writes: the pool's room it needs */
static int save_objects(void)
{
    uint32_t first = PLAT_STORE_MAX - ARENA_HDR, rest = PLAT_STORE_MAX - 4u;
    return 2 + (packed_len > first ? (int)((packed_len - first + rest - 1u) / rest) : 0);
}
/* the arena written (stream_measure first: packed_len): the objects the stream needs, and no others — the ones a
 * longer project used are dropped after object 0 commits (stream_drop_tail) */
static int save_stream(void)
{
    const uint8_t *raw = (const uint8_t *)&pats;
    st_out_t o = {0, 0, 0, 0, 0};
    lz_sink_t sink = {st_put, &o};
    o.fill = ARENA_HDR;
    put32(io_buf, CT_ARENA_MARK);
    put32(io_buf + 4, packed_len);                    /* (the project_mem_pct readout; the length and CRC that
                                                       * authorise the arena are in object 0) */
    put32(io_buf + 8, 0);
    put32(io_buf + 12, 0);
    if (lz_compress(raw, SAVE_LEN, &sink) || o.err || st_flush(&o))
        return -3;
    stream_used = o.k;
    return 0;
}
/* the objects past the stream: an empty save, which in a pooled store ERASES every copy of that object
 * (base/device/storage.c st_pool_drop). Only after object 0 has committed: before it, that would delete the previous
 * project's patterns while its object 0 still describes them. A power cut between the two leaves a good project and
 * some stale sectors, which the next save reclaims. */
static int stream_drop_tail(void)
{
    while (stream_used < NSTREAM)
        if (save_buf(stream_obj[stream_used++], io_buf, 0))
            return -3;
    return 0;
}

/* the reader: the objects in turn, from io_buf */
typedef struct {
    int k, n;
    uint32_t pos, left, prev;                         /* prev: bit k, object k from its previous copy */
} st_in_t;

static int stream_obj_load(int k, uint32_t prev)      /* object k of the stream into io_buf, its copy per prev */
{
    return (prev >> k) & 1u ? plat_store_load_prev(stream_obj[k], io_buf, sizeof io_buf)
                            : plat_store_load(stream_obj[k], io_buf, sizeof io_buf);
}

static int st_get(void *ctx)
{
    st_in_t *s = ctx;
    if (!s->left)
        return -1;
    while (s->pos >= (uint32_t)s->n) {
        if (++s->k >= NSTREAM)
            return -1;
        s->n = stream_obj_load(s->k, s->prev);
        if (s->n < 4 || get32(io_buf) != CT_ARENA_MARK)
            return -1;
        stored_known[stream_obj[s->k]] = !((s->prev >> s->k) & 1u);   /* a previous copy: written again next save */
        stored_hash[stream_obj[s->k]] = hash_of(io_buf, (uint32_t)s->n);
        s->pos = 4u;
    }
    s->left--;
    return io_buf[s->pos++];
}

/* a byte copy that may overlap (no memmove in the firmware) */
static void move_bytes(uint8_t *d, const uint8_t *s, uint32_t n)
{
    if (d < s)
        while (n--)
            *d++ = *s++;
    else
        for (d += n, s += n; n--;)
            *--d = *--s;
}
/* a store from before the pool (len bytes in pats, its patterns 776 bytes each) to pages: pattern k's steps onto page k
 * (its first quarter; steps with no notes or tricks anywhere: no page), its settings into its header, the rest of the
 * store PAT_GROW further on. io_buf (its stream read, over by now) keeps the settings meanwhile. Reads and writes RAM
 * only: a power cut in it writes nothing (upstream LOOM 0273206) */
static void pages_from_old(uint32_t len)
{
    uint8_t *raw = (uint8_t *)&pats;
    move_bytes(raw + OLD_PATS + PAT_GROW, raw + OLD_PATS, len - OLD_PATS);
    for (uint32_t k = 0; k < NSEQT * NPATT; k++)
        for (uint32_t i = 0; i < TPAT_SET; i++)
            io_buf[k * TPAT_SET + i] = raw[k * OLD_TPAT + 768u + i];
    for (int k = NSEQT * NPATT - 1; k >= 0; k--)  /* (from the last: each page lands past what is still to move) */
        move_bytes((uint8_t *)pats.page[k].st, raw + (uint32_t)k * OLD_TPAT, 768u);
    for (int k = 0; k < NSEQT * NPATT; k++) {
        tpat_t *tp = &pats.pat[k / NPATT][k % NPATT];
        int any = 0;
        for (uint32_t i = 0; i < TPAT_SET; i++)
            ((uint8_t *)tp)[i] = io_buf[(uint32_t)k * TPAT_SET + i];
        for (int i = 0; i < PAGE_STEPS && !any; i++) {
            const step_t *st = &pats.page[k].st[i];
            any = !step_empty(st) || st->comp || st->comp2 || st->cond;
        }
        for (int q = 0; q < NQUART; q++)
            tp->pg[q] = 0;
        tp->pg[0] = (uint8_t)(any ? k + 1 : 0);
        if (!any)                                 /* (ours, S2) the store packs free pages too: nothing stays in one */
            for (uint32_t i = 0; i < sizeof pats.page[k]; i++)
                ((uint8_t *)&pats.page[k])[i] = 0;
    }
}

/* 0 = loaded; -1 = not there or not good (pats then holds garbage). The arena's length and CRC are the ones object 0's
 * header and PATT's entry agree on, not the ones the arena carries: one source of truth, and a cut that leaves an
 * older arena does not load as this save's patterns */
static int load_stream(uint32_t len, uint32_t crc, uint32_t prev)
{
    uint8_t *raw = (uint8_t *)&pats;
    st_in_t s;
    lz_src_t src;
    int n = stream_obj_load(0, prev);
    uint32_t plen;
    if (n < (int)ARENA_HDR || get32(io_buf) != CT_ARENA_MARK)
        return -1;
    plen = get32(io_buf + 4);
    if (plen > STREAM_CAP || !patt_len_known(len))
        return -1;
    stored_known[stream_obj[0]] = !(prev & 1u);
    stored_hash[stream_obj[0]] = hash_of(io_buf, (uint32_t)n);
    s = (st_in_t){0, n, ARENA_HDR, plen, prev};
    src = (lz_src_t){st_get, &s};
    if (lz_decompress(&src, raw, len) || ct_crc32(raw, len) != crc)
        return -1;
    if (len != RAW_LEN && len != RAW_LEN_NTC)     /* (before the pool: to pages) */
        pages_from_old(len);
    if (len == RAW_LEN31_OLD)                     /* (an older store: no MOD track) */
        modpats_init(&pats);
    if (len != RAW_LEN)                           /* (an older store: no tricks' chances, every trick always) */
        memset(pats.tcond, 0, sizeof pats.tcond);
    packed_len = plen;
    return 0;
}

/* ---- the settings section (SETG) ------------------------------------------------------------ */

typedef struct { uint32_t fill; uint8_t full; } set_out_t;
static int set_put(void *ctx, const uint8_t *p, uint32_t n)
{
    set_out_t *o = ctx;
    if (n > PLAT_STORE_MAX - o->fill) {
        o->full = 1;
        return -1;                                    /* (it would not fit: nothing written) */
    }
    while (n--)
        proj_stage[o->fill++] = *p++;
    return 0;
}
/* a section this build does not write, inline: kept verbatim across a save. An arena one is not kept: a project's
 * arena is PATT's, and v1 adds none there; a presets object has no arena at all */
static int unknown_section(const ct_ent_t *e)
{
    uint32_t tag = e->tag & ~CT_ARENA;
    return !(e->tag & CT_ARENA) && tag != CT_SETG && tag != CT_PATT && tag != CT_PRES && tag != CT_KITS &&
           tag != CT_SLOT && tag != CT_MIXR && tag != CT_PRLC && tag != CT_PRME && tag != CT_MSTX;
}
/* the sections this build does not write, inline in `p`'s object (a container this build already parsed): the ones
 * whose bytes are what their CRC says and that still fit the object. copy: into proj_stage at base, recording their
 * entries in h. Returns how many. */
static unsigned kept_sections(const uint8_t *p, const ct_head_t *src, uint32_t reserve, unsigned own, ct_head_t *h,
                              uint32_t base, uint32_t *at, int copy)
{
    const uint8_t *ob = p + ct_size(src->count);
    uint32_t n = 0, used = 0, i;
    for (i = 0; i < src->count && n < CT_MAX - own; i++) {
        const ct_ent_t *e = &src->ent[i];
        if (!unknown_section(e) || ct_crc32(ob + e->off, e->len) != e->crc)
            continue;                                 /* (not ours, or its bytes are not what it says: not carried) */
        if (ct_size(own + 1u + n) + used + e->len + reserve > PLAT_STORE_MAX)
            continue;                                 /* (no room in the object for this one: not carried. The count is
                                                       * the object's own sections (`own`) plus this candidate's entry;
                                                       * the `n` already kept are in it: kept_sections' callers) */
        if (copy) {
            memcpy(proj_stage + *at, ob + e->off, e->len);
            ct_put(proj_stage, base, h, e->tag, proj_stage + *at, e->len);
            *at += e->len;
        }
        used += e->len;
        n++;
    }
    return n;
}
/* the object 0 the loaded project came from, into io_buf, parsed: 1 = it is this build's container. (A save reads it
 * for the sections this build does not know; the arena's entry and words are cached from the load, so a save neither
 * re-packs nor re-reads the patterns.) */
static int sections_source(ct_head_t *src)
{
    int n;
    if (!loaded.have_src || loaded.slot >= NPROJ)
        return 0;
    n = plat_store_load(OBJ_PROJ(loaded.slot, 0), io_buf, sizeof io_buf);
    return n >= (int)CT_HEAD && ct_parse(io_buf, (uint32_t)n, CT_MAGIC_PROJ, src) == CT_OK;
}
/* proj into proj_stage as the object's sections, and their entries into h: the kept unknown sections (from the object
 * this project came from), then SETG (the settings before the tracks without their magic and format words, the packed
 * tracks' length, then the tracks packed), then CT_SLOT (a track's Insert 2, par[]'s ten bytes each: the section is
 * what makes this object a version 2 one, and a load reads it back into par[]). Returns the object's size, -7 when the
 * tracks or the insert do not fit the object (MEMORY FULL, nothing written), -1 for a compressor error. */
static int settings_pack(ct_head_t *h)
{
    ct_head_t src;
    uint32_t base, at, i;
    int t, j;
    set_out_t o = {0, 0};
    lz_sink_t sink = {set_put, &o};
    int have = sections_source(&src);
    h->count = 0;
    at = 0;
    /* each section that is kept grows the frame by 16 B, so the room is counted per candidate against everything that
     * follows the kept sections and is this build's own: SETG's head and its length word, and CT_SLOT's body (the
     * tracks are packed after this and refused as MEMORY FULL by set_put if they do not then fit, which is why the
     * reserve is a floor and not a promise about them) */
    base = ct_size(PROJ_OWN + (have ? kept_sections(io_buf, &src, SETG_RESERVE, PROJ_OWN, h, 0, &at, 0) : 0u));
    at = base;
    if (have)
        kept_sections(io_buf, &src, SETG_RESERVE, PROJ_OWN, h, base, &at, 1);
    for (i = 0; i < MS_HEAD; i++)                  /* (the master's first sixteen into the head's bytes) */
        proj.mst_head[i] = proj.master[i];
    for (i = 8; i < SET_HDR; i++)
        proj_stage[at + i - 8u] = ((const uint8_t *)&proj)[i];
    o.fill = at + SETG_HEAD + 4u;
#ifdef PLAT_HOST
    if (host_setglen) {                            /* (setglen: the tracks at an older build's stride -- par[] cut to N,
                                                    * then the name and the weave as they are) */
        static uint8_t old[NALLTRK * (sizeof(trk_t) + NTP_DFE)];   /* (or a later build's: N past NTP, those ids 0) */
        uint32_t n = host_setglen, k, stride = n + NAME_LEN + 4u;
        for (k = 0; k < NALLTRK; k++) {
            const uint8_t *src_t = (const uint8_t *)&proj.trk[k];
            for (j = 0; j < (int)stride; j++)
                old[k * stride + (uint32_t)j] = (uint32_t)j >= n ? src_t[NTP + (uint32_t)j - n] : j < NTP ? src_t[j] : 0;
        }
        k = n > NTP ? (uint32_t)sizeof proj.trk : 0;  /* (a later build's: the stream cut where this build's
                                                    * tracks end, so a token ends there -- the one stream a reader that
                                                    * never checks it is used up reads as its own) */
        if (lz_compress(old, k, &sink) || lz_compress(old + k, NALLTRK * stride - k, &sink))
            return o.full ? -7 : -1;
        host_setglen = 0;                          /* (one save) */
    } else
#endif
    if (lz_compress((const uint8_t *)proj.trk, (uint32_t)sizeof proj.trk, &sink))
        return o.full ? -7 : -1;
    put32(proj_stage + at + SETG_HEAD, o.fill - at - SETG_HEAD - 4u);
    ct_put(proj_stage, base, h, CT_SETG, proj_stage + at, o.fill - at);
    if (o.fill + SLOT_LEN + MIXR_LEN + MSTX_LEN > PLAT_STORE_MAX)
        return -7;
    for (t = 0; t < NTRK; t++)                     /* (Insert 2: the ten ids in the order the section holds them) */
        for (j = 0; j < NTP_INS2; j++)
            proj_stage[o.fill + (uint32_t)t * NTP_INS2 + (uint32_t)j] = proj.trk[t].par[TP_I2EF + j];
    ct_put(proj_stage, base, h, CT_SLOT, proj_stage + o.fill, SLOT_LEN);
    at = o.fill + SLOT_LEN;                        /* (the mixer: the eight states, then the eight masks, low byte first) */
    for (t = 0; t < NTRK; t++) {
        proj_stage[at + (uint32_t)t] = proj.mixm[t];
        proj_stage[at + NTRK + 2u * (uint32_t)t] = proj.mixk[t][0];
        proj_stage[at + NTRK + 2u * (uint32_t)t + 1u] = proj.mixk[t][1];
    }
    ct_put(proj_stage, base, h, CT_MIXR, proj_stage + at, MIXR_LEN);
    at += MIXR_LEN;                                /* (the master's values past sixteen: a byte each) */
    for (i = 0; i < MSTX_LEN; i++)
        proj_stage[at + i] = proj.master[MS_HEAD + i];
    ct_put(proj_stage, base, h, CT_MSTX, proj_stage + at, MSTX_LEN);
    return (int)(at + MSTX_LEN);
}
typedef struct { const uint8_t *p; uint32_t left; } set_in_t;
static int set_get(void *ctx)
{
    set_in_t *s = ctx;
    if (!s->left)
        return -1;
    s->left--;
    return *s->p++;
}
/* why a load or the presets' refused what it found: the simulator's alone (its dump and presetsreload say it; the FM-1
 * has its own words), so neither the reasons nor their pointers are in the FM-1's image */
#ifdef PLAT_HOST
static const char *load_why = "nothing", *presets_why = "nothing";
#define WHY(which, text) ((which) = (text))
/* a section's tag as its four letters, for the reasons a reader gives ("KITS: crc") */
static char why_tag[12];
static const char *why_section(uint32_t tag)
{
    int i;
    for (i = 0; i < 4; i++)
        why_tag[i] = (char)(tag >> (8 * i));
    why_tag[4] = ':';
    why_tag[5] = ' ';
    why_tag[6] = 'c';
    why_tag[7] = 'r';
    why_tag[8] = 'c';
    why_tag[9] = 0;
    return why_tag;
}
#else
#define WHY(which, text) ((void)0)
#endif
/* a project's SETG: inline — an arena-flagged one would be read from the wrong space, and ct_parse bounds it against
 * arena_len, not the object — and inside the object's inline space (belt and braces over ct_parse's own bound) */
static const ct_ent_t *setg_section(const ct_head_t *h, uint32_t n)
{
    const ct_ent_t *e = ct_find(h, CT_SETG);
    uint32_t cap = n >= ct_size(h->count) ? n - ct_size(h->count) : 0;
    if (!e || (e->tag & CT_ARENA) || e->off > cap || e->len > cap - e->off)
        return 0;
    return e;
}
/* an older image's tracks, unpacked into today's par[]: the stride. An older SETG is one packed blob of the whole
 * proj.trk, one track after another at ntp + NAME_LEN + 4 bytes each (version 1: NTP_V1; version 2 before the low
 * cut: NTP_V2LC; before the mod envelopes: TP_ME0; before the drum filter envelope: TP_DFE0; before Insert 1's six
 * (landing 3 of 90): TP_S1MODE), and this build's track is
 * longer, so the blob is decompressed into proj.trk as it was written and
 * each track is moved up, from the last down -- a track's destination offset is never below its source's, and a track
 * already moved is never read again. Every id the older project stored keeps its index (the enum appended), so
 * par[0..ntp) is copied as it is; the ids this build added start at 0, which is what the conversion then fills
 * (the drums' filter envelopes are dfe_defaults, as their amp envelopes, and the mod envelopes' bytes menv_defaults,
 * off, each only for a stride that lacks them -- one at TP_DFE0 holds the envelopes as saved, one at TP_S1MODE both;
 * project_upgrade; the low cut's 0 is off, and Insert 1's six at 0 are what every character type ignores) */
static void tracks_from(uint32_t ntp)
{
    uint8_t one[sizeof(trk_t)];
    const uint32_t stride = ntp + NAME_LEN + 4u;
    int t;
    for (t = NALLTRK - 1; t >= 0; t--) {
        const uint8_t *from = (const uint8_t *)proj.trk + (uint32_t)t * stride;
        memcpy(one, from, ntp);
        memset(one + ntp, 0, NTP - ntp);
        if (ntp <= TP_DFE0)
            dfe_defaults(one);                    /* (decay 127, as amp: 0 would be a 1 ms filter envelope) */
        if (ntp <= TP_ME0)
            menv_defaults(one);                   /* (the mod envelopes off at their defaults, not at 0: amount 0 is -100 %) */
        memcpy(one + NTP, from + ntp, NAME_LEN + 4u);
        memcpy((uint8_t *)proj.trk + (uint32_t)t * sizeof(trk_t), one, sizeof one);
    }
}
/* a project's Insert 2 (CT_SLOT) from the object into the tracks: ten bytes a track, in the ids' order, and only the
 * bytes the section has (the element rule: a shorter one leaves the rest as SETG gave them). A version 2 save writes
 * them from par[], so on a load the section is the one that says what the insert is; a version 1 object has none */
static void slot_unpack(const ct_head_t *h, const uint8_t *src)
{
    const ct_ent_t *e = ct_find(h, CT_SLOT);
    uint32_t j, n;
    const uint8_t *b;
    if (!e || (e->tag & CT_ARENA))
        return;
    b = src + ct_size(h->count) + e->off;
    n = e->len < SLOT_LEN ? e->len : SLOT_LEN;
    for (j = 0; j < n; j++)
        proj.trk[j / NTP_INS2].par[TP_I2EF + j % NTP_INS2] = b[j];
}
/* the mixer (CT_MIXR) into proj: present, what the section has (the element rule); absent, project_defaults left every
 * track on and no key muted. settings_valid keeps the states and the masks in range */
static void mixr_unpack(const ct_head_t *h, const uint8_t *src)
{
    const ct_ent_t *e = ct_find(h, CT_MIXR);
    uint32_t j, n;
    const uint8_t *b;
    if (!e || (e->tag & CT_ARENA))
        return;
    b = src + ct_size(h->count) + e->off;
    n = e->len < MIXR_LEN ? e->len : MIXR_LEN;
    for (j = 0; j < n; j++) {
        if (j < NTRK)
            proj.mixm[j] = b[j];
        else
            proj.mixk[(j - NTRK) / 2u][(j - NTRK) % 2u] = b[j];
    }
}
/* the master's values past sixteen: what the section has, the rest the defaults project_defaults set (an object from
 * before it has none) */
static void mstx_unpack(const ct_head_t *h, const uint8_t *src)
{
    const ct_ent_t *e = ct_find(h, CT_MSTX);
    uint32_t j, n;
    const uint8_t *b;
    if (!e || (e->tag & CT_ARENA))
        return;
    b = src + ct_size(h->count) + e->off;
    n = e->len < MSTX_LEN ? e->len : MSTX_LEN;
    for (j = 0; j < n; j++)
        proj.master[MS_HEAD + j] = b[j];
}
/* SETG (its object in src, n bytes, its entry) into proj: 0 = done (proj then needs project_upgrade and
 * settings_valid), -1 = not one (its bytes are not what it says, or the tracks do not unpack), -2 = a version 2
 * object whose stream is none of this build's stride, the one before the drum filter envelope, the one before the mod
 * envelopes and the one before the low cut (its CRC passed: a parameter appended since that this build does not read) */
static int settings_unpack(const ct_head_t *h, const uint8_t *src, uint32_t n)
{
    const ct_ent_t *e = setg_section(h, n);
    const uint8_t *b;
    set_in_t in;
    lz_src_t zs;
    uint32_t i, packed;
    if (!e || e->len < SETG_HEAD + 4u)
        return -1;
    b = src + ct_size(h->count) + e->off;
    if (ct_crc32(b, e->len) != e->crc)
        return -1;
    packed = get32(b + SETG_HEAD);
    if (packed > e->len - SETG_HEAD - 4u)
        return -1;
    for (i = 8; i < SET_HDR; i++)
        ((uint8_t *)&proj)[i] = b[i - 8u];
    for (i = 0; i < MS_HEAD; i++)
        proj.master[i] = proj.mst_head[i];
    proj.magic = PROJ_MAGIC;                          /* (the container authorises the object) */
    proj.format = PROJ_FORMAT;
    in = (set_in_t){b + SETG_HEAD + 4u, packed};
    zs = (lz_src_t){set_get, &in};
    loading_v1 = (uint8_t)(ct_find(h, CT_SLOT) == 0);   /* (the conversion's one key: the section's absence) */
    /* a version 1 image's tracks are the shorter stride. The decompressor stops once it has filled the length it is
     * given, so the blob must be exhausted as well: a longer stream (a version 2 one, whose section went missing) would
     * otherwise leave bytes unread and load as a version 1 object's prefix, every track shifted. The absence of the
     * section alone does not make an object a version 1 one -- its payload must end where the shorter stride does */
    if (loading_v1) {
        if (lz_decompress(&zs, (uint8_t *)proj.trk, (uint32_t)NALLTRK * TRK_V1) || set_get(&in) != -1)
            return -1;
        tracks_from(NTP_V1);
    } else {
        if (lz_decompress(&zs, (uint8_t *)proj.trk, (uint32_t)sizeof proj.trk) || set_get(&in) != -1) {
            /* (not this stride: a save from before Insert 1's six (landing 3 of 90) is TP_S1MODE ids a track, one from
             * before the drum filter envelope TP_DFE0, one from before the
             * mod envelopes (landing 6b) TP_ME0, one from before the low cut (landing 7c) one more short, and each stream
             * must end exactly there, as version 1's does -- this one too: a later build's longer stride, whose stream
             * a token ends in where ours does, is not ours. Anything else is refused whole and never written over; the
             * ids an older stride lacks load at their defaults, the low cut and the envelopes off, the drums' filter
             * envelopes as their amp envelopes) */
            static const uint16_t older[] = {TP_S1MODE, TP_DFE0, TP_ME0, NTP_V2LC};
            uint32_t k;
            for (k = 0; k < sizeof older / sizeof older[0]; k++) {
                in = (set_in_t){b + SETG_HEAD + 4u, packed};
                zs = (lz_src_t){set_get, &in};
                if (!lz_decompress(&zs, (uint8_t *)proj.trk, (uint32_t)NALLTRK * (older[k] + NAME_LEN + 4u)) && set_get(&in) == -1)
                    break;
            }
            if (k == sizeof older / sizeof older[0])
                return -2;
            tracks_from(older[k]);
        }
        slot_unpack(h, src);
    }
    mixr_unpack(h, src);
    mstx_unpack(h, src);
    return 0;
}

/* ---- load, save ----------------------------------------------------------------------------- */

static void slot_objects(int slot)
{
    int k;
    for (k = 0; k < NSTREAM; k++)
        stream_obj[k] = (uint8_t)OBJ_PROJ(slot, k + 1);
}

/* No old saves are kept loading or converted: the arp's 1/4D moved every saved speed's meaning
 * with no converter, so a save from before it reads each arp speed one step slower. (landing 7b)
 *
 * The store's rules (docs/project-format.md).
 * A project and the presets object are containers (container.h), and their version is 3 since the engines' order:
 *   - new data is a new section, with its own length and CRC. A section added after the format is never required: an
 *     object without it is one an older build saved, and its values are their defaults or what project_upgrade
 *     derives. A section this build does not know is carried by a save, verbatim (kept_sections).
 *   - a field whose meaning changes gets a converter that reads the old meaning: project_upgrade, keyed on the section
 *     that carries the new one being absent (ct_find), never on the version.
 *   - the version moves only when no section can carry both meanings -- and it has moved twice. Version 2: a byte of a
 *     version 1 SETG (the FX tracks' pick) holds one effect where it holds the catalog's id, so no section beside it
 *     can say which meaning the object's own bytes have, and the tracks' stride moved with the same change (the ids
 *     the effects list appended). Version 1 objects load and are converted (project_upgrade); a version past
 *     CT_VERSION is refused, never read as something else (an older firmware over a newer store is not a case RESON-8
 *     supports beyond that: owner, 2026-11-27). Version 3: the engines' numbers follow their order, so vox, frames and
 *     h1 each took another's old number. A track's engine and a user preset's convert by the object's version
 *     (eg_from_v2), and every save writes version 3, so an object is converted once.
 *   - a track parameter is appended to par[] and packed in SETG, with no section of its own: the low cut (landing 7c,
 *     TP_HPF) and the mod envelopes (landing 6b, TP_ME0 ..), and a project saved before them loads at the shorter stride with the low cut and the envelopes off
 *     (settings_unpack, tracks_from, against 2026-12-02's "no old saves": unit 1's projects made by
 *     hand; the store test's low cut case pins it). A stride this build does not know is refused with no slot
 *     (settings_unpack's -2: "an older project format"), so nothing writes over it. A user preset's value of one is a
 *     section in the presets object (CT_PRLC), absent = 0.
 *   - a migration is proved by loading a store an older build saved, not by a save read back in the same build:
 *     tests/fixtures/store_v1.bin and store_v2.bin (version 1 both, frozen: a later format adds a fixture beside
 *     them) through tests/host/store_migrate_test.py. A change of meaning adds its converter here and one more
 *     assertion there. */

/* the step after a load's sections are in: a value an older object holds in an older meaning, carried to the new one
 * when the section that holds the new meaning is absent -- here CT_SLOT, whose presence is what makes an object this
 * build's (settings_unpack undid a v1 image's stride, and set loading_v1 from the same one condition). A version 1
 * project is the effects list's predecessor, and two of its fields mean something else now:
 *   - FX 1 / FX 2: TP_ENGINE held fx.h's pick, 0..NFXPICK-1 (chorus, delay, lofi, phaser, then the reverb's modes
 *     FXT_REVERB + RV_*), where it is the catalog's id now (efx.h EF_*) and the reverb's mode has TP_FXMODE of its own.
 *     So the byte is read as the pick it was and written as the two it is now (efx_ef_of_pick / efx_mode_of_pick); the
 *     mode is a reverb's own, 0 for the other four.
 *   - a delay's TIME (TP_E1): the byte was a tenth of a division for the ten of format 1, and 116..127 spelt the 1/4;
 *     the eleven divisions split that top end, 116..121 the 1/4 and 122..127 the 1/4D (fx.h FX_DL_14D). A saved
 *     122..127 was the 1/4 and loads as the 1/4's own byte (121, dl_old); a saved 116..121 is already the 1/4.
 *   - Insert 2: a version 1 project has none. Its ten ids are 0 (no effect, knobs 0) -- what tracks_from left them --
 *     and a save writes them as the CT_SLOT section, so the project becomes a version 2 one.
 * Nothing else of a version 1 project moved: every enum appended, so no index a project holds points at another knob. */
/* a delay's TIME byte from before the eleven divisions: 122..127 was the 1/4's top six, and is the 1/4's own byte now
 * (fx.h FX_DL_14D). Everything below 122 is the tenth it was */
static uint8_t dl_old(uint8_t v) { return v >= FX_DL_14D && v <= 127u ? (uint8_t)(FX_DL_14D - 1) : v; }
static void project_upgrade(const ct_head_t *h)
{
    int t;
    if (h->version < 3u)                             /* (the tracks' engines, as numbered before version 3) */
        for (t = 0; t < NTRK; t++)
            proj.trk[t].par[TP_ENGINE] = eg_from_v2(proj.trk[t].par[TP_ENGINE]);
    if (!loading_v1)
        return;
    for (t = AUX_FX1; t <= AUX_FX2; t++) {
        uint8_t *p = proj.trk[t].par;
        const int pick = p[TP_ENGINE];
        p[TP_ENGINE] = (uint8_t)efx_ef_of_pick(pick);
        p[TP_FXMODE] = (uint8_t)efx_mode_of_pick(pick);
        if (p[TP_ENGINE] == EF_DELAY)
            p[TP_E1] = dl_old(p[TP_E1]);
    }
}

/* why a load did not take what it found (the simulator's dump says it; the FM-1 has its own words) */
#ifdef PLAT_HOST
const char *project_load_why(void) { return load_why; }
#endif

/* object 0's sections into RAM (src, n bytes, parsed as h): every inline body's bytes, known or unknown (the design's
 * 5.4: a mismatch names the section and refuses the object; PATT's is the arena's, checked with it when it is used),
 * then SETG, project_upgrade and settings_valid. 0 = in proj; -1 = refused, -2 = another build's (intact, with
 * a stride or a value this build does not know); load_why says, and the defaults stand. One body for project_load
 * (io_buf) and project_take_obj0 (a USB object) */
static int obj0_apply(const ct_head_t *h, const uint8_t *src, uint32_t n)
{
    const uint8_t *ib = src + ct_size(h->count);
    uint32_t i;
    int rc;
    for (i = 0; i < h->count; i++) {
        const ct_ent_t *se = &h->ent[i];
        if ((se->tag & CT_ARENA) || (se->tag & ~CT_ARENA) == CT_PATT)
            continue;
        if (ct_crc32(ib + se->off, se->len) != se->crc) {
            WHY(load_why, why_section(se->tag));
            project_defaults();
            return -1;
        }
    }
    if ((rc = settings_unpack(h, src, n)) == -2) {
        WHY(load_why, "an older project format");
        project_defaults();
        return -2;
    }
    if (rc) {
        WHY(load_why, "its settings");
        project_defaults();                           /* (an unpack may have left part of it) */
        return -1;
    }
    project_upgrade(h);                               /* (before the check: the meanings are what its ranges are for) */
    if (!settings_valid(&proj)) {
        WHY(load_why, "its settings");
        project_defaults();
        return -2;
    }
    return 0;
}

/* a load refused: the project has no slot, so nothing (autosave, SAVE) writes over what is stored unasked; SAVE TO
 * chooses one. Returns rc */
static int load_refused(int rc)
{
    loaded.have_src = 0;
    loaded.slot = NPROJ;
    proj_slot = NPROJ;
    return rc;
}
/* the defaults, then each section into its place: a load copies only what checks out. 0 = loaded. Anything stored and
 * not loaded leaves NO slot (load_refused), an empty slot keeps it:
 *   -1  empty (proj_slot the slot), or (no slot) another firmware's, or a stride, a PATT length, an engine or an old
 *       version this build does not know: another build's, or a corrupt store
 *   -2  a newer container version (its header's version past CT_VERSION)
 *   -3  damaged: ours, and its bytes are not what they should be. Object 0 damaged, the defaults (never half of it);
 *       its patterns alone, the project's settings and sounds with empty patterns */
int project_load(int slot)
{
    ct_head_t h;
    int bad = 0, n, rc;
    const ct_ent_t *e;
    if (slot < 0 || slot >= NPROJ)
        slot = 0;
    proj_slot = (uint8_t)slot;
    slot_objects(slot);
    project_blank();
    packed_len = 0;
    loaded.valid = 0;
    loaded.have_src = 0;
    loaded.slot = NPROJ;
    WHY(load_why, "no container");
    n = plat_store_load(OBJ_PROJ(slot, 0), io_buf, sizeof io_buf);
    if (n > 0)
        stored_hash[OBJ_PROJ(slot, 0)] = hash_of(io_buf, (uint32_t)n);
    rc = ct_parse(io_buf, (uint32_t)(n > 0 ? n : 0), CT_MAGIC_PROJ, &h);
    if (rc == CT_BAD_MAGIC || rc == CT_BAD_VERSION) {   /* another firmware's project, or one of a format this build
                                                         * does not read: not ours to load, and not ours to overwrite */
        WHY(load_why, rc == CT_BAD_MAGIC ? "another firmware's project" : "a newer project format");
        project_defaults();
        return load_refused(rc == CT_BAD_VERSION && (io_buf[4] | io_buf[5] << 8) > (int)CT_VERSION ? -2 : -1);   /* (-2:
                                                         * a version past this build's, which the panel names; 0 is none) */
    }
    if (rc != CT_OK) {
        WHY(load_why, "its container");
        project_defaults();
        return n > 0 ? load_refused(-3) : -1;         /* (nothing stored: an empty slot) */
    }
    loaded.have_src = 1;                              /* (its sections this build does not know: a save keeps them) */
    loaded.slot = (uint8_t)slot;
    if ((rc = obj0_apply(&h, io_buf, (uint32_t)n)) != 0)
        return load_refused(rc == -2 ? -1 : -3);      /* (-2: another build's) */
    stored_known[OBJ_PROJ(slot, 0)] = 1;
    e = ct_find(&h, CT_PATT);
    WHY(load_why, e ? "its patterns' entry disputes its header" : "no patterns section");
    if (e && (e->tag & CT_ARENA) && (!patt_len_known(e->len) || !patt_len_known(h.arena_len))) {   /* (a patterns
                                                       * length this build does not know, in the entry or in the header,
                                                       * the two agreeing or not: no torn save, which keeps a known length,
                                                       * but another build's or a corrupt store. Refused with no slot, never
                                                       * opened empty and written over) */
        WHY(load_why, "a patterns length this build does not know");
        project_defaults();
        return load_refused(-1);
    }
    if (e && (e->tag & CT_ARENA) && e->len == h.arena_len && e->crc == h.arena_crc) {
        WHY(load_why, "its patterns: every copy is torn");
        uint32_t prev;
        int ok = load_stream(e->len, e->crc, 0) == 0, b;
        for (b = 1; b <= NSTREAM && !ok; b++)         /* broken, or cut mid-save by a build whose copies carry no stamp
                                                       * (storage.c passes over ours): the previous copies, fewest
                                                       * first (the newest save that checks out) */
            for (prev = 1; prev < (1u << NSTREAM) && !ok; prev++) {
                if (__builtin_popcount(prev) != b)
                    continue;
                ok = load_stream(e->len, e->crc, prev) == 0;
                if (ok)                               /* (the copies passed over go now, as LOOM c856ac2f: other saves could
                                                       * take the good ones, a cut save write over them. Not under a backup,
                                                       * nor when the erase fails: loaded all the same) */
                    store_begin(slot, prev << 1);
            }
        if (!ok) {                                    /* nothing checks out: the defaults, not garbage */
            patterns_init(&pats);
            bad = 1;
        } else {
            WHY(load_why, "nothing");
            loaded.patt_len = e->len;
            loaded.patt_crc = e->crc;
            loaded.arena_len = h.arena_len;
            loaded.arena_crc = h.arena_crc;
            loaded.valid = 1;
        }
    } else
        bad = 1;
    patterns_clamp();
    return bad ? load_refused(-3) : 0;
}

/* ---- a project taken from memory (the audition: audition.c) ---------------------------------------------------
 * Object 0 and the arena's objects arrive as bytes, not from the store: nothing here reads or writes it. The project
 * is applied to RAM as project_load applies one (obj0_apply; the arena's length and CRC are the PATT entry's) and
 * ends with no slot: autosave and SAVE see none, so what is taken is never written over a slot unasked. */
static struct {
    lz_push_t z;                                /* the arena's decoder, into pats */
    uint32_t len, crc;                          /* the PATT entry: RAW_LEN or RAW_LEN31, and the CRC of those bytes */
    uint32_t plen, fed;                         /* the packed stream's length (the first object's header), fed so far */
    uint32_t pos;                               /* the bytes of the current arena object taken */
    uint8_t head[ARENA_HDR];                    /* the mark, and the first object's header */
    uint8_t later;                              /* past the first object */
    uint8_t state;                              /* 0 none, 1 object 0 taken, 2 the arena under way, 3 refused */
} take;

static void take_noslot(void)
{
    proj_slot = PROJ_NOSLOT;
    loaded.have_src = 0;
    loaded.valid = 0;
    loaded.slot = NPROJ;
}

/* 0 = object 0 (b, n bytes) is this build's and its settings are in proj; else the defaults stand */
int project_take_obj0(const uint8_t *b, uint32_t n)
{
    ct_head_t h;
    const ct_ent_t *e;
    take.state = 0;
    project_blank();
    packed_len = 0;
    take_noslot();                                    /* (the open project is gone from here: nothing may save it) */
    if (ct_parse(b, n, CT_MAGIC_PROJ, &h) != CT_OK) {
        project_defaults();
        return 1;
    }
    if (obj0_apply(&h, b, n))
        return 2;
    e = ct_find(&h, CT_PATT);
    if (!e || !(e->tag & CT_ARENA) || e->len != h.arena_len || e->crc != h.arena_crc || !patt_len_known(e->len)) {
        project_defaults();
        return 3;
    }
    take.len = e->len;
    take.crc = e->crc;
    take.state = 1;
    return 0;
}

/* the arena's bytes as the store holds them, in order and in pieces of any size: every object but the last is
 * PLAT_STORE_MAX long and begins with the mark, the first going on with the header (the packed length). `first` starts
 * the arena. The packed length bounds what the decoder is fed: an object's tail past it is not. 0 = taken */
int project_take_arena(const uint8_t *p, uint32_t n, int first)
{
    if (first) {
        if (take.state < 1 || take.state == 3)
            return -1;
        take.state = 2;
        take.plen = take.fed = take.pos = take.later = 0;
        lz_push_init(&take.z, (uint8_t *)&pats, take.len);
    }
    if (take.state != 2)
        return -1;
    while (n) {
        uint32_t hdr = take.later ? 4u : ARENA_HDR, k;
        if (take.pos == PLAT_STORE_MAX) {             /* (the next object) */
            take.pos = 0;
            take.later = 1;
            hdr = 4u;
        }
        if (take.pos < hdr) {
            for (; n && take.pos < hdr; n--)
                take.head[take.pos++] = *p++;
            if (take.pos < hdr)
                break;
            if (get32(take.head) != CT_ARENA_MARK || (!take.later && (take.plen = get32(take.head + 4)) > STREAM_CAP)) {
                take.state = 3;
                return -1;
            }
            continue;
        }
        k = PLAT_STORE_MAX - take.pos < n ? PLAT_STORE_MAX - take.pos : n;
        take.pos += k;
        if (take.fed < take.plen) {
            uint32_t m = take.plen - take.fed < k ? take.plen - take.fed : k;
            take.fed += m;
            if (lz_push(&take.z, p, m)) {
                take.state = 3;
                return -1;
            }
        }
        p += k;
        n -= k;
    }
    return 0;
}

/* 0 = the arena is whole and is the PATT entry's (its length and CRC): pats is the project's, as load_stream leaves
 * it */
int project_take_end(void)
{
    uint8_t ok = take.state == 2 && take.fed == take.plen && lz_push_done(&take.z) &&
                 ct_crc32((const uint8_t *)&pats, take.len) == take.crc;
    if (!ok) {
        take.state = 3;
        return -1;
    }
    if (take.len != RAW_LEN && take.len != RAW_LEN_NTC)   /* (before the pool: to pages, as load_stream; io_buf is
                                                       * free here, the audition reads none) */
        pages_from_old(take.len);
    if (take.len == RAW_LEN31_OLD)                    /* (an older store: no MOD track) */
        modpats_init(&pats);
    if (take.len != RAW_LEN)                          /* (an older store: every trick always) */
        memset(pats.tcond, 0, sizeof pats.tcond);
    packed_len = take.plen;
    patterns_clamp();
    take_noslot();
    take.state = 0;
    return 0;
}

static void count_next(void);                         /* (below: the save count) */
/* 0 = saved and verified; -1 = the settings failed; -7 = the patterns do not fit (nothing written) */
static int project_write(int slot);
int project_save(int slot)
{
    uint32_t i;
    store_err = 0;                                    /* (a new attempt: no reason recorded yet) */
    if (slot < 0 || slot >= NPROJ)
        return -1;
    if (slot != proj_slot) {                          /* a new slot: nothing known about its flash */
        for (i = 0; i < PROJ_NOBJ; i++)
            stored_known[OBJ_PROJ(slot, i)] = 0;
    }
    proj_slot = (uint8_t)slot;
    slot_objects(slot);
    proj.clock = seq.clock;
    proj.send_notes = seq.send_notes;
    proj.metronome = seq.metronome;
    proj.scene = seq.scene;
#ifdef PLAT_HOST
    {
        int rc = project_write(slot);
        host_pattlen = 0;                             /* (pattlen: one save) */
        host_setglen = 0;                             /* (setglen: the same) */
        return rc;
    }
#else
    return project_write(slot);
#endif
}
/* the project as it is in proj and pats, into its slot (project_save takes the sequencer's live values first).
 * Order: the sections packed, the stream measured, a cut or failed save's leftovers erased, the room checked (a refusal
 * writes nothing), the arena, then object 0 — the commit point: the arena's new objects are not there for a load before
 * it — and only then the tail objects an older, longer save left */
static int project_write(int slot)
{
    ct_head_t h;
    const ct_ent_t *e;
    int rc, n;
    memset(&h, 0, sizeof h);
    count_next();
    if ((n = settings_pack(&h)) < 0)
        return store_err = -12, n;                    /* (the app's own: the settings do not pack) */
    if (stream_measure())
        return -7;                                    /* would not fit: nothing written (MEMORY FULL) */
    {   /* the store's pool (app.h APP_STORE_POOL): room for every object it writes, else nothing written (MEMORY
         * FULL): the slots' projects share it */
        int room = store_begin(slot, 0);
        if (room < -1)
            return -1;
        if (room >= 0 && room < save_objects())
            return -7;
    }
    ct_put(proj_stage, ct_size(1u + h.count), &h, CT_PATT | CT_ARENA, &pats, SAVE_LEN);   /* (records it: the arena's
                                                                                        * bytes are the flash's; 1 +
                                                                                        * count is the frame's section
                                                                                        * count, + PATT) */
    e = &h.ent[h.count - 1u];
    h.arena_len = e->len;                             /* the same two values: object 0's header is the one source */
    h.arena_crc = e->crc;
    ct_write_head(proj_stage, CT_MAGIC_PROJ, &h);
    save_open = (uint8_t)(slot + 1);
    if ((rc = save_stream()) == 0)
        rc = save_buf(OBJ_PROJ(slot, 0), proj_stage, (uint32_t)n);   /* object 0 last: the commit point */
    save_open = 0;
    if (rc) {                                         /* (what it wrote is not there: the next save writes it again) */
        for (int k = 0; k < NSTREAM; k++)
            stored_known[stream_obj[k]] = 0;
        return -1;
    }
    if (stream_drop_tail())
        return -1;
    loaded.have_src = 1;                              /* (the destination holds the sections now: it is the source) */
    loaded.slot = (uint8_t)slot;
    loaded.valid = 1;
    loaded.patt_len = h.arena_len;
    loaded.patt_crc = h.arena_crc;
    loaded.arena_len = h.arena_len;
    loaded.arena_crc = h.arena_crc;
    return 0;
}

/* the slot emptied (LOOM 33d9ff05): object 0 first, the one that makes it a project, so one cut off by the power leaves
 * none but stale sectors: free to any save, or reclaimed by the slot's next (copies without a stamp). Not while a backup
 * streams */
int project_delete(int slot)
{
    if (slot < 0 || slot >= NPROJ || store_held)
        return -1;
    slot_known = 0;
    for (int k = 0; k < PROJ_NOBJ; k++) {
        stored_known[OBJ_PROJ(slot, k)] = 0;
        if (loom_store_save(OBJ_PROJ(slot, k), io_buf, 0) && !k)
            return -1;
    }
    return 0;
}

/* the save count (settings rsv[4..7], 28 B into SETG's body): every save and every load takes the next, so the
 * highest is the slot used last; app_init opens it */
#define COUNT_AT (offsetof(settings_t, rsv) + 4u - 8u)
#define TEMPO_AT (offsetof(settings_t, tempo_x10) - 8u)         /* (the PROJECTS rows': project_exists) */
#define SCENES_AT (offsetof(settings_t, rsv) + RSV_SCENES - 8u)
static uint32_t count_max;
static uint32_t slot_count(int slot)
{
    ct_head_t h;
    const ct_ent_t *e;
    int n = plat_store_load(OBJ_PROJ(slot, 0), io_buf, sizeof io_buf);
    /* the whole object is here, so the full parse: the frame alone does not bound an inline body, and this reads one
     * (a table that points SETG outside the object must not be followed at boot) */
    if (n < (int)CT_HEAD || ct_parse(io_buf, (uint32_t)n, CT_MAGIC_PROJ, &h) != CT_OK)
        return 0;
    e = setg_section(&h, (uint32_t)n);
    if (!e || e->len < COUNT_AT + 4u)
        return 0;
    return get32(io_buf + ct_size(h.count) + e->off + COUNT_AT);
}
static void count_next(void)
{
    uint32_t c = ++count_max;
    uint8_t ns = 0;
    for (uint32_t i = 0; i < 4u; i++)
        proj.rsv[4 + i] = (uint8_t)(c >> (8u * i));
    for (int s = 0; s < NSCENE; s++)              /* (the PROJECTS rows read it from SETG's head: RSV_SCENES) */
        ns = (uint8_t)(ns + (pats.scene[s].used != 0));
    proj.rsv[RSV_SCENES] = ns;
}
int project_last_slot(void)
{
    int best = 0;
    count_max = 0;
    for (int s = 0; s < NPROJ; s++) {
        uint32_t c = slot_count(s);
        if (c > count_max) {
            count_max = c;
            best = s;
        }
    }
    return best;
}
int project_touch(int slot)                       /* (only the settings change: the patterns' objects stay) */
{
    ct_head_t h;
    int n;
    if (slot < 0 || slot >= NPROJ || !loaded.valid)
        return -1;
    memset(&h, 0, sizeof h);
    count_next();
    n = settings_pack(&h);
    if (n < 0)
        return -1;
    /* the arena's entry and words as they were loaded: a touch writes the settings, never the patterns */
    h.ent[h.count].tag = CT_PATT | CT_ARENA;
    h.ent[h.count].off = 0;
    h.ent[h.count].len = loaded.patt_len;
    h.ent[h.count].crc = loaded.patt_crc;
    h.count++;
    h.arena_len = loaded.arena_len;
    h.arena_crc = loaded.arena_crc;
    ct_write_head(proj_stage, CT_MAGIC_PROJ, &h);
    if (store_begin(slot, 0) < -1 || !stored_known[OBJ_PROJ(slot, 0)])   /* (or object 0's new seq would take a cut
                                                       * save's patterns in; not the one loaded: its patterns may be gone) */
        return -1;
    return save_buf(OBJ_PROJ(slot, 0), proj_stage, (uint32_t)n) < 0 ? -1 : 0;
}

#ifdef PLAT_HOST
static uint32_t slot_reads;                           /* (the simulator's count: expect slot_reads) */
#endif
/* a slot is taken when its object 0 is a project object at all (RSN8): of this build's version, a corrupt one of ours,
 * or a newer one this build cannot read -- "not ours to read" is not "empty" (2026-11-30, on a unit: NEW PROJECT took
 * the lowest slot a build could not read and the autosave wrote over it). Another firmware's object
 * or none is free */
int project_exists(int slot)
{
    int have;
    if (slot < 0 || slot >= NPROJ)
        return 0;
    if (slot_known >> slot & 1u)
        return slot_have >> slot & 1u;
#ifdef PLAT_HOST
    slot_reads++;
#endif
    /* the magic, then the tempo and scene count from SETG's head (a store read checks the whole copy's CRC however
     * little it hands back, so the object comes whole; LOOM 4a71af8 reads the two at fixed places, here SETG is found
     * through the table). A project this build cannot read: held, tempo 0 */
    {
        const int n = plat_store_load(OBJ_PROJ(slot, 0), io_buf, sizeof io_buf);
        ct_head_t h;
        const ct_ent_t *e;
        have = n >= 4 && get32(io_buf) == CT_MAGIC_PROJ;
        slot_tempo[slot] = 0;
        slot_scenes[slot] = 0;
        if (have && ct_parse(io_buf, (uint32_t)n, CT_MAGIC_PROJ, &h) == CT_OK && (e = setg_section(&h, (uint32_t)n)) &&
            e->len > SCENES_AT) {
            const uint8_t *g = io_buf + ct_size(h.count) + e->off;
            slot_tempo[slot] = (uint16_t)(g[TEMPO_AT] | g[TEMPO_AT + 1u] << 8);
            slot_scenes[slot] = g[SCENES_AT];
        }
    }
    slot_known |= (uint8_t)(1u << slot);
    slot_have = (uint8_t)(have ? slot_have | 1u << slot : slot_have & ~(1u << slot));
    return have;
}

int project_slot_info(int slot, uint16_t *tempo_x10, uint8_t *scenes)
{
    if (!project_exists(slot))
        return 0;
    *tempo_x10 = slot_tempo[slot];
    *scenes = slot_scenes[slot];
    return 1;
}

/* ---- the presets object (RSPR) -------------------------------------------------------------- */

/* why presets_load refused: the simulator's presetsreload says it, and a section whose bytes are not what it says is
 * named by its tag */
#ifdef PLAT_HOST
const char *presets_load_why(void) { return presets_why; }
#endif
/* the presets object in p: this build's container, and with no arena section — a presets object has no arena, so an
 * arena-flagged body would be read from the wrong place (and its off/len are bounded only by arena_len) */
static int presets_parse(const uint8_t *p, uint32_t n, ct_head_t *h)
{
    uint32_t i;
    if (ct_parse(p, n, CT_MAGIC_PRES, h) != CT_OK)
        return -1;
    for (i = 0; i < h->count; i++)
        if (h->ent[i].tag & CT_ARENA) {
            WHY(presets_why, "an arena section (there is no arena here)");
            return -1;
        }
    return 0;
}

/* a section's byte by the element rule: past its length zero, so a shorter section reads as zero-padded */
static uint8_t sec_byte(const uint8_t *b, uint32_t len, uint32_t at) { return at < len ? b[at] : 0; }

/* one user preset as saved in format fmt (src: sizeof(user_preset_t) bytes) made one now: the values out of range reset
 * (the osc 2 fine, the low cut, the mod envelopes). 0, or -1 (a format this build does not read, or no sound: its
 * engine; its name cleared). The flash's presets (presets_load, user_preset_get) and a preset sent over USB (USER_PUT,
 * samples.c: preset packs). LOOM 3257221's, with this tree's formats: PRESETS_FORMAT, and 2, whose engines had
 * other numbers */
int user_preset_from(user_preset_t *u, const uint8_t *src, uint32_t fmt)
{
    uint32_t i;
    if (fmt != PRESETS_FORMAT && fmt != 2u)
        return -1;
    memcpy(u, src, sizeof *u);
    if (fmt == 2u)
        u->engine = eg_from_v2(u->engine);
    if (u->o2fine < 14u || u->o2fine > 114u)
        u->o2fine = 64;
    if (u->hpf > 127u)
        u->hpf = 0;
    for (i = 0; i < NTP_ME; i++) {               /* (the mod envelopes' values in their ranges) */
        const tp_info_t *in = tp_info(TP_ME0 + (int)i, u->engine);
        if (in && (int)u->me[i] > in->hi)
            u->me[i] = (uint8_t)menv_def((int)i);
    }
    for (i = 0; i < NTP_S1; i++)                 /* (Insert 1's six: one out of range, all six at the effect's defaults) */
        if ((&u->s1mode)[i] > 127u) {
            uint8_t t[NTP];
            t[TP_CTYPE] = u->par[TP_CTYPE];
            slot1_defaults(t);
            memcpy(&u->s1mode, t + TP_S1MODE, NTP_S1);
            break;
        }
    u->name[NAME_LEN - 1] = 0;
    if (!eg_valid(u->engine)) {
        u->name[0] = 0;                          /* (an engine this firmware does not have: not offered) */
        return -1;
    }
    return 0;
}
/* a user preset sent over USB (samples.c USER_PUT: tools/loom_presets.py, preset packs) into slot k (0..63), saved at
 * once: 0, 1 slot, size or format 0, 5 no sound (its engine, or no name), 9 a format this build does not know (newer), 3 the
 * save failed */
int user_preset_put(int k, const uint8_t *src, uint32_t fmt, uint32_t len)
{
    user_preset_t u;
    if (fmt > PRESETS_FORMAT)
        return 9;
    if (fmt < 1u)
        return 1;
    if (k < 0 || k >= NUSER_PRESETS || len != (uint32_t)sizeof u)
        return 1;
    if (user_preset_from(&u, src, fmt) || !u.name[0])
        return 5;
    return user_preset_set(k, &u) ? 3 : 0;
}
/* the presets format an OBJ_UP object's elements are in: the container's version says it */
static uint32_t up_fmt(const ct_head_t *h) { return h->version < 3u ? 2u : PRESETS_FORMAT; }
/* an OBJ_UP object into io_buf, parsed (h): its PRES section's bytes (*len of them, their CRC checked), or 0 (none, or
 * not one this build reads) */
static const uint8_t *up_load(uint32_t obj, ct_head_t *h, uint32_t *len, int *n)
{
    const ct_ent_t *pe;
    const uint8_t *base;
    *n = plat_store_load(obj, io_buf, sizeof io_buf);
    if (*n < (int)CT_HEAD || presets_parse(io_buf, (uint32_t)*n, h))
        return 0;
    base = io_buf + ct_size(h->count);
    pe = ct_find(h, CT_PRES);
    if (!pe || ct_crc32(base + pe->off, pe->len) != pe->crc)
        return 0;
    *len = pe->len;
    return base + pe->off;
}
/* user preset k (0 .. NUSER_PRESETS - 1) from the flash: 0, or -1 (none) */
int user_preset_get(int k, user_preset_t *u)
{
    ct_head_t h;
    const uint8_t *p;
    uint32_t len, at;
    int n;
    if (k < 0 || k >= NUSER_PRESETS || !user_name[k][0] ||
        !(p = up_load(OBJ_UP0 + (uint32_t)k / UP_PER, &h, &len, &n)))
        return -1;
    at = (uint32_t)(k % UP_PER) * (uint32_t)sizeof *u;
    if (at + sizeof *u > len)
        return -1;
    return user_preset_from(u, p + at, up_fmt(&h)) || !u->name[0] ? -1 : 0;
}
/* OBJ_UP object obj as it will be saved, in proj_stage, with preset k replaced by u: PRES (the flash's other presets,
 * only if its bytes are what its CRC says; none: empty), then the inline sections this build does not know, verbatim.
 * Its length */
static int up_image(uint32_t obj, int k, const user_preset_t *u)
{
    ct_head_t old, out;
    const ct_ent_t *pe;
    const uint8_t *pres = 0;
    uint32_t base, at = 0, i, plen = 0, nkeep = 0;
    const int n = plat_store_load(obj, io_buf, sizeof io_buf);
    const int have = n >= (int)CT_HEAD && presets_parse(io_buf, (uint32_t)n, &old) == 0;
    memset(&out, 0, sizeof out);
    if (have) {
        pe = ct_find(&old, CT_PRES);
        if (pe && ct_crc32(io_buf + ct_size(old.count) + pe->off, pe->len) == pe->crc)
            pres = io_buf + ct_size(old.count) + pe->off, plen = pe->len;
        nkeep = kept_sections(io_buf, &old, UP_LEN, UP_OWN, &out, 0, &at, 0);   /* (count: the frame's size) */
    }
    base = ct_size(UP_OWN + nkeep);
    at = base;
    for (i = 0; i < UP_LEN; i++)                      /* (this build's element size; the rest stays zero: empty) */
        proj_stage[at + i] = i < plen ? pres[i] : 0u;
    if (have && up_fmt(&old) == 2u)                   /* (the other presets move to this version with the object) */
        for (i = 0; i < UP_PER; i++) {
            uint8_t *e = proj_stage + at + i * (uint32_t)sizeof *u + offsetof(user_preset_t, engine);
            *e = eg_from_v2(*e);
        }
    memcpy(proj_stage + at + (uint32_t)(k % UP_PER) * (uint32_t)sizeof *u, u, sizeof *u);
    ct_put(proj_stage, base, &out, CT_PRES, proj_stage + at, UP_LEN);
    at += UP_LEN;
    if (have)
        kept_sections(io_buf, &old, UP_LEN, UP_OWN, &out, base, &at, 1);
    ct_write_head(proj_stage, CT_MAGIC_PRES, &out);
    return (int)at;
}
/* user preset k saved (its object rewritten); its name, engine and instrument kept in RAM: 0, or the store's error */
int user_preset_set(int k, const user_preset_t *u)
{
    uint32_t obj;
    int rc, n;
    store_err = 0;
    if (k < 0 || k >= NUSER_PRESETS)
        return -1;
    obj = OBJ_UP0 + (uint32_t)k / UP_PER;
    n = up_image(obj, k, u);
    rc = save_buf(obj, proj_stage, (uint32_t)n);
    if (rc == 0) {
        memcpy(user_name[k], u->name, NAME_LEN);
        user_name[k][NAME_LEN - 1] = 0;
        user_engine[k] = u->engine;
        user_inst[k] = u->par[TP_X1];
    }
    return rc;
}

/* the user presets' names, engines and instruments (OBJ_UP0, OBJ_UP1), then the presets object's kits' names. -1 when
 * the presets object is refused (presets_load_why says why); the user presets are read either way */
int presets_load(void)
{
    ct_head_t h;
    const ct_ent_t *ke;
    const uint8_t *base, *kb;
    uint32_t i;
    int n, k, rc;
    for (k = 0; k < NUSER_PRESETS; k++) {
        user_name[k][0] = 0;
        user_engine[k] = 0xFFu;
        user_inst[k] = 0;
    }
    for (k = 0; k < NUSER_KITS; k++)
        user_kit_name[k][0] = 0;
    stored_known[OBJ_PRESETS] = stored_known[OBJ_UP0] = stored_known[OBJ_UP1] = 0;   /* (what the flash holds read
                                                  * again: a restore, the simulator's storeload) */
    for (uint32_t ob = 0; ob < 2u; ob++) {
        uint32_t len = 0;
        const uint8_t *p = up_load(OBJ_UP0 + ob, &h, &len, &n);
        for (i = 0; p && i < UP_PER; i++) {
            user_preset_t u;
            const uint32_t j = ob * UP_PER + i;
            if ((i + 1u) * (uint32_t)sizeof u > len || user_preset_from(&u, p + i * (uint32_t)sizeof u, up_fmt(&h)) ||
                !u.name[0])
                continue;
            memcpy(user_name[j], u.name, NAME_LEN);
            user_engine[j] = u.engine;
            user_inst[j] = u.par[TP_X1];
        }
        if (p) {
            stored_known[OBJ_UP0 + ob] = 1;
            stored_hash[OBJ_UP0 + ob] = hash_of(io_buf, (uint32_t)n);
        }
    }
    n = plat_store_load(OBJ_PRESETS, io_buf, sizeof io_buf);
    WHY(presets_why, "nothing");
    if (n < (int)CT_HEAD) {
        WHY(presets_why, "no container");
        return -1;
    }
    rc = ct_parse(io_buf, (uint32_t)n, CT_MAGIC_PRES, &h);
    if (rc == CT_OK && presets_parse(io_buf, (uint32_t)n, &h))
        return -1;                                    /* (an arena section: presets_parse named it) */
    if (rc == CT_BAD_MAGIC) {
        WHY(presets_why, "another firmware's presets");
        return -1;
    }
    if (rc == CT_BAD_VERSION) {
        WHY(presets_why, "a newer presets format");
        return -1;
    }
    if (rc != CT_OK) {
        WHY(presets_why, "its container");
        return -1;
    }
    base = io_buf + ct_size(h.count);
    for (i = 0; i < h.count; i++)                     /* every section's bytes, known or unknown */
        if (ct_crc32(base + h.ent[i].off, h.ent[i].len) != h.ent[i].crc) {
            WHY(presets_why, why_section(h.ent[i].tag));
            return -1;
        }
    ke = ct_find(&h, CT_KITS);
    if (!ke) {
        WHY(presets_why, "no KITS section");
        return -1;
    }
    kb = base + ke->off;
    for (k = 0; k < NUSER_KITS; k++) {
        uint32_t off = (uint32_t)k * KIT_LEN, have = ke->len > off ? ke->len - off : 0;
        const uint8_t *ks = kb + (have ? off : 0);    /* (read only `have` bytes of it) */
        for (i = 0; i < NAME_LEN; i++)
            user_kit_name[k][i] = (char)sec_byte(ks, have, i);
        user_kit_name[k][NAME_LEN - 1] = 0;
        if (sec_byte(ks, have, NAME_LEN + TP_ENGINE) != EG_DRUMLINE)
            user_kit_name[k][0] = 0;
    }
    stored_known[OBJ_PRESETS] = 1;
    stored_hash[OBJ_PRESETS] = hash_of(io_buf, (uint32_t)n);
    return 0;
}

/* the presets object as it will be saved, in proj_stage: KITS (as the flash holds them, only if its bytes are what its
 * CRC says), then the inline sections this build does not know, verbatim (an old PRES, PRLC or PRME is known: dropped).
 * Its length, or -1 */
static int presets_image(void)
{
    ct_head_t old, out;
    const ct_ent_t *ke;
    const uint8_t *obase = io_buf;
    uint32_t base, at, i, nkeep = 0;
    int n = plat_store_load(OBJ_PRESETS, io_buf, sizeof io_buf);
    int have = n >= (int)CT_HEAD && presets_parse(io_buf, (uint32_t)n, &old) == 0;
    memset(&out, 0, sizeof out);
    at = 0;
    if (have) {
        obase = io_buf + ct_size(old.count);
        nkeep = kept_sections(io_buf, &old, KITS_LEN, PRES_OWN, &out, 0, &at, 0);   /* (count: the frame's size) */
    }
    base = ct_size(PRES_OWN + nkeep);
    at = base;
    for (i = 0; i < KITS_LEN; i++)
        proj_stage[at + i] = 0;
    ke = have ? ct_find(&old, CT_KITS) : 0;
    if (ke && ct_crc32(obase + ke->off, ke->len) == ke->crc)
        for (i = 0; i < ke->len && i < KITS_LEN; i++)  /* (this build's element size; the rest stays zero) */
            proj_stage[at + i] = obase[ke->off + i];
    ct_put(proj_stage, base, &out, CT_KITS, proj_stage + at, KITS_LEN);
    at += KITS_LEN;
    if (have)
        kept_sections(io_buf, &old, KITS_LEN, PRES_OWN, &out, base, &at, 1);   /* (they follow KITS) */
    ct_write_head(proj_stage, CT_MAGIC_PRES, &out);
    return (int)at;
}

/* the drum filter envelope in a user kit (the design's "The store", 2026-12-16): KITS keeps its 315 B element, and a
 * drum's two values ride in the top bits of its own key and knob bytes, which are 0..127 (drumline_test holds every
 * DRUMP / DRUMX_P range there). The flag is DP_MODEL's bit 7 (attack != 0 or decay != 127); attack's bits 0..6 go in
 * KIT_FA's bytes and (127 - decay)'s in KIT_FD's, bit i in byte i. KX(j) is the key's knob 5 + j (TP_DRUMX). No bit sits
 * in a byte a parent build plays unclamped -- the level, the pan, the decay, the filter's cut, res and reach, the
 * drive, the sends -- so a parent that reads such a kit plays no key louder, wider or brighter than saved (its
 * kit_models_fix turns a flagged drum into the kick and rewrites K1..K4 and the knobs) */
#define KX(j) (DP_N + (j))
#define KIT_FA_BYTES(X) X(DP_K1) X(DP_K2) X(DP_K3) X(DP_K4) X(KX(0)) X(KX(1)) X(KX(2))
#define KIT_FD_BYTES(X) X(KX(3)) X(DP_RANDOM) X(DP_MODE) X(DP_ATTACK) X(DP_HOLD) X(DP_LAG) X(DP_FTYPE)
#define KB_ID(k) (uint8_t)(k),
#define KB_OR(k) | (1u << (k))
#define KB_ADD(k) + (1u << (k))
#define KB_ONE(k) + 1
static const uint8_t KIT_FENV[2][7] = {{KIT_FA_BYTES(KB_ID)}, {KIT_FD_BYTES(KB_ID)}};   /* [0] attack's, [1] 127 - decay's */
#define KIT_FENV_SET ((1u << DP_MODEL) KIT_FA_BYTES(KB_OR) KIT_FD_BYTES(KB_OR))
#define KIT_FENV_SUM ((1u << DP_MODEL) KIT_FA_BYTES(KB_ADD) KIT_FD_BYTES(KB_ADD))
#define KIT_LOUD (1u << DP_VOLUME | 1u << DP_PAN | 1u << DP_DECAY | 1u << DP_CUT | 1u << DP_RES | 1u << DP_FENV | \
                  1u << DP_DRIVE | 1u << DP_SEND1 | 1u << DP_SEND2)
typedef char kit_fenv_carriers[(DPX_N == 4 && DP_N + DPX_N <= 32 && 0 KIT_FA_BYTES(KB_ONE) == 7 && 0 KIT_FD_BYTES(KB_ONE) == 7 &&
                                KIT_FENV_SET == KIT_FENV_SUM && !(KIT_FENV_SET & KIT_LOUD) && NTP_DFE == DL_NSOUND * DFE_N)
                               ? 1 : -1];   /* (seven bits each, no byte twice, none of the nine a parent plays unclamped) */
static uint8_t *kit_byte(uint8_t *keys, int s, int k)   /* drum s's key byte k (DP_*, or KX(j)) in a kit's keys */
{
    return keys + (k < DP_N ? TP_DRUM(s, k) : TP_DRUMX(s, k - DP_N)) - TP_DRUM0;
}

/* a user kit into img (KIT_IMG bytes): its 315 stored bytes, then each drum's filter envelope taken from its carriers'
 * top bits (a drum with no flag: attack 0, decay 127, as amp -- a kit saved before this landing has none), and every key
 * and knob byte masked to seven bits (the design's "The store") */
int kit_load(int slot, uint8_t *img)
{
    ct_head_t h;
    const ct_ent_t *ke;
    const uint8_t *base, *ks;
    uint32_t i, off, have;
    int n;
    if (slot < 0 || slot >= NUSER_KITS || !user_kit_name[slot][0])
        return -1;
    n = plat_store_load(OBJ_PRESETS, io_buf, sizeof io_buf);
    if (n < (int)CT_HEAD || presets_parse(io_buf, (uint32_t)n, &h))
        return -1;
    base = io_buf + ct_size(h.count);
    ke = ct_find(&h, CT_KITS);
    if (!ke || ct_crc32(base + ke->off, ke->len) != ke->crc)
        return -1;
    off = (uint32_t)slot * KIT_LEN;
    have = ke->len > off ? ke->len - off : 0;
    ks = base + ke->off + (have ? off : 0);
    for (i = 0; i < KIT_LEN; i++)
        img[i] = sec_byte(ks, have, i);
    for (int s = 0; s < DL_NSOUND; s++) {
        uint8_t *keys = img + NAME_LEN + NTP_SOUND, v[2] = {0, 0};
        const int on = *kit_byte(keys, s, DP_MODEL) >> 7;
        for (int j = 0; j < 2; j++)
            for (int b = 0; b < 7; b++)
                v[j] |= (uint8_t)((*kit_byte(keys, s, KIT_FENV[j][b]) >> 7) << b);
        img[KIT_LEN + s * DFE_N + DFE_A] = on ? v[0] : 0u;
        img[KIT_LEN + s * DFE_N + DFE_D] = on ? (uint8_t)(127u - v[1]) : 127u;
        for (int k = 0; k < DP_N + DPX_N; k++)
            *kit_byte(keys, s, k) &= 0x7Fu;
    }
    img[NAME_LEN - 1] = 0;
    return img[NAME_LEN + TP_ENGINE] != EG_DRUMLINE ? -1 : 0;
}

/* img (KIT_IMG bytes) into user kit slot: its 315 bytes, each key and knob byte masked to seven bits and a drum's
 * filter envelope ORed into its carriers' top bits, the flag set when it is not the default (attack 0, decay 127). A
 * drum at its defaults writes no bit, so its bytes are a parent's; img itself is never written (the design's "The
 * store") */
int kit_save(int slot, const uint8_t *img)
{
    ct_head_t h;
    const ct_ent_t *ke;
    uint32_t i;
    unsigned ix;
    int n, rc;
    store_err = 0;
    if (slot < 0 || slot >= NUSER_KITS)
        return -1;
    n = presets_image();
    if (n < 0 || ct_parse(proj_stage, (uint32_t)n, CT_MAGIC_PRES, &h) != CT_OK)
        return -1;
    ke = ct_find(&h, CT_KITS);
    if (!ke || ke->len < ((uint32_t)slot + 1u) * KIT_LEN)
        return -1;
    ix = (unsigned)(ke - h.ent);
    {
        uint8_t *kits = proj_stage + ct_size(h.count) + ke->off;
        uint8_t *kit = kits + (uint32_t)slot * KIT_LEN, *keys = kit + NAME_LEN + NTP_SOUND;
        for (i = 0; i < KIT_LEN; i++)
            kit[i] = img[i];
        for (int s = 0; s < DL_NSOUND; s++) {
            const uint8_t a = img[KIT_LEN + s * DFE_N + DFE_A] & 0x7Fu, d = img[KIT_LEN + s * DFE_N + DFE_D];
            const uint8_t v[2] = {a, (uint8_t)(d < 127u ? 127u - d : 0u)};
            for (int k = 0; k < DP_N + DPX_N; k++)
                *kit_byte(keys, s, k) &= 0x7Fu;
            for (int j = 0; j < 2; j++)
                for (int b = 0; b < 7; b++)
                    *kit_byte(keys, s, KIT_FENV[j][b]) |= (uint8_t)((v[j] >> b & 1u) << 7);
            if (v[0] || v[1])
                *kit_byte(keys, s, DP_MODEL) |= 0x80u;
        }
        h.ent[ix].crc = ct_crc32(kits, ke->len);      /* (the whole section, not the one kit) */
    }
    ct_write_head(proj_stage, CT_MAGIC_PRES, &h);          /* (the section's CRC and the header's, re-stamped) */
    rc = save_buf(OBJ_PRESETS, proj_stage, (uint32_t)n);
    if (rc == 0) {
        for (i = 0; i < NAME_LEN; i++)
            user_kit_name[slot][i] = (char)img[i];
        user_kit_name[slot][NAME_LEN - 1] = 0;
    }
    return rc;
}

#ifdef PLAT_HOST
void (*proj_host_load_hook)(void);              /* (the host's: a call inside a load, where an audio interrupt's drain
                                                 * lands -- after the tracks', FX's and master's commands are queued and
                                                 * the tempo told, before the groove's, clock's and scene's; project_apply's
                                                 * test; 0 in the firmware) */
#endif
/* every value to the engine (boot, load): the tracks, the FX, the master, the transport. The tempo goes first, set at
 * once and queued before any of the load's commands: the audio interrupt steps the sequencer and drains the load,
 * reads the tempo for the block (engine.c render: seq_tempo) and sizes the sends' runs at it before their claims
 * (efx_tempo, efx_place). The set at once is what the interrupt sees if it drains before the queue's tempo reaches it;
 * the queued one is what beats a tempo that was already pending when the load arrived -- the queue is in order, so a
 * pending C_TEMPO (a knob turned before the load) is applied before the load's, and the load's before its C_ALLs. Both
 * are needed: without the set at once an early drain sizes the sends at the old tempo (a 180 -> 120 BPM load: FX 1's
 * 1/4D 23 blocks at 180 against 34 at 120), and without the queued one a pending 180 is applied after the load's 120
 * and wins before its C_ALLs (the review, rounds 3 and 4) */
void project_apply(void)
{
    int t, k;
    seq_set_tempo(&seq, (float)proj.tempo_x10 * 0.1f);   /* at once (a save right after reads it back); a
                                                          * change while playing lands on the next sixteenth */
    engine_tempo(proj.tempo_x10);                        /* (queued before the load's commands: it is applied after
                                                          * anything already pending, and before the load) */
    for (t = 0; t < NALLTRK; t++)
        engine_set_all(t);
    for (k = 0; k < 2; k++) {
        const uint8_t *p = proj.trk[AUX_FX1 + k].par;
        engine_fx(k, p[TP_ENGINE], p[TP_FXMODE], p + TP_E1, p[TP_FENV], p[TP_CUT], p[TP_FX_WIDTH],
                  p[TP_I2X2], p[TP_I2X3], p[TP_I2X4]);
    }
    engine_master_all();
#ifdef PLAT_HOST
    if (proj_host_load_hook)
        proj_host_load_hook();
#endif
    engine_groove(proj.groove);
    seq.clock = proj.clock < SEQ_NCLK ? proj.clock : SEQ_CLK_RECEIVE;
    seq.send_notes = proj.send_notes;
    seq.loop_free = (uint8_t)((proj.rsv[2] & LOOP_FREE) != 0);
    seq.metronome = proj.metronome < SEQ_NMETRO ? proj.metronome : SEQ_METRO_REC;
    engine_scene(proj.scene < NSCENE ? proj.scene : 0, 0);
    engine_metronome(seq.metronome);
}
