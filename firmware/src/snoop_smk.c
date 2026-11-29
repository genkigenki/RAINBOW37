/* SPDX-License-Identifier: GPL-3.0-only */
/* SNOOP37 ("Dad Mode"): 4-track live performance groovebox on the M-Vave SMK-37 Pro.
 * Shares Felucca's 4-track engine, 64-step sequencer, presets, and perform.c punch-in FX,
 * while giving the SMK-37's 16 RGB pads, 4 faders, 8 knobs, and 37 keys a fast SLOOP-style
 * hands-on groovebox layout.
 *
 * Mode switching:
 *   Power-on normal            -> Rainbow mode (kids)
 *   Power-on holding SEQ       -> SNOOP37 Dad Mode
 *   Rainbow: PATCH + BT (3 s)  -> SNOOP37 Dad Mode
 *   SNOOP37: KNOB BANK         -> Full Felucca UI (deep editor/menus)
 *   Felucca: PATCH + BT (1.5s) -> SNOOP37 Dad Mode
 *   SNOOP37: PATCH + BT (1.5s) -> Rainbow mode (kids, no reboot needed)
 */
#if BOARD_SMK37 && FELUCCA_KID

enum { SP_GROOVE = 0, SP_STEP = 1, SP_DRUM = 2, SP_COUNT = 3 };

static const uint8_t SNOOP_PF[8] = {
    PF_R8, PF_R16, PF_R32, PF_REV, PF_LPF, PF_HPF, PF_TAPE, PF_FRZ
};
static const char *const SNOOP_FX_NAME[8] = {
    "1/8", "1/16", "1/32", "REV", "LPF", "HPF", "TAPE", "FRZ"
};
static const char *const SNOOP_LANE_NAME[NLANE] = {
    "KICK", "SNAR", "CLAP", "CH", "OH", "TOM", "RIM", "BELL"
};
static const char *const SNOOP_MODE_NAME[SP_COUNT] = { "GROOVE", "STEP", "DRUM" };
static const char *const SNOOP_FBANK_NAME[4] = { "LVL", "PAN", "REV", "DLY" };

/* Track accent colors: T1 Cyan, T2 Amber, T3 Magenta, T4 Coral */
static const uint8_t SNOOP_RGB[NTRK][3] = {
    {  0, 210, 255 },
    { 255, 180,  20 },
    { 235,  60, 235 },
    { 255,  75,  65 },
};
static const uint16_t SNOOP_COL[NTRK] = {
    RGB(0, 210, 255),
    RGB(255, 180, 20),
    RGB(235, 60, 235),
    RGB(255, 75, 65),
};
static const uint16_t SNOOP_DIM[NTRK] = {
    RGB(10, 56, 70),
    RGB(72, 48, 8),
    RGB(66, 18, 66),
    RGB(74, 22, 18),
};

/* Dark studio palette */
#define SN_BG      RGB(10, 12, 18)
#define SN_CARD    RGB(20, 24, 34)
#define SN_CARD_HI RGB(30, 36, 52)
#define SN_HEAD    RGB(16, 20, 30)
#define SN_RULE    RGB(38, 44, 60)
#define SN_TEXT    RGB(238, 242, 250)
#define SN_MID     RGB(140, 152, 174)
#define SN_DIM     RGB(72, 82, 102)
#define SN_RED     RGB(255, 68, 68)
#define SN_GREEN   RGB(64, 230, 130)
#define SN_YEL     RGB(255, 210, 60)
#define SN_CYAN    RGB(60, 220, 255)

static struct {
    uint8_t on;
    uint8_t pad_mode;          /* SP_GROOVE, SP_STEP, SP_DRUM */
    uint8_t step_page;         /* 0..3 (steps 1..16, 17..32, 33..48, 49..64) */
    uint8_t drum_lane;         /* 0..NLANE-1 in STEP mode on a drum track */
    uint8_t latch;             /* 0 = momentary punch-in FX, 1 = toggle latch */
    uint8_t fx_mask;           /* bits 0..7: active SNOOP_PF[0..7] */
    uint8_t fx_shimmer;        /* 1 = PF_OUP shimmer active on pad 15 + GLOBE */
    uint8_t fbank;             /* 0 LVL, 1 PAN, 2 REV, 3 DLY */
    uint8_t flast[4];          /* fader soft-takeover last raw value (0xFF = wait) */
    uint8_t rec_down, rec_cleared;
    uint32_t rec_ms;
    uint8_t leave_down;
    uint32_t leave_ms;
    uint8_t roll_on;           /* SP_DRUM pad 6 momentary roll */
    uint8_t dirty;
    uint32_t last_draw_ms;
    char toast[28];
    uint32_t toast_ms;
} snoop = {
    .flast = { 0xFF, 0xFF, 0xFF, 0xFF },
};

#define SNOOP_ON() (snoop.on)

static void kid_reenter(void);          /* defined in kid.c */
static int autosave_boot(int allowed);  /* defined in project.c */

static void snoop_say(const char *msg)
{
    str_cpy(snoop.toast, msg, sizeof snoop.toast);
    snoop.toast_ms = fm1_ms | 1u;
    snoop.dirty = 1;
}

static void snoop_fx_clear(void)
{
    uint32_t i;
    fm1_irq_off();
    for (i = 0; i < 8u; i++)
        if ((snoop.fx_mask >> i) & 1u)
            perf_press(SNOOP_PF[i], 0);
    if (snoop.fx_shimmer)
        perf_press(PF_OUP, 0);
    if (snoop.roll_on)
        perf_press(PF_R16, 0);
    fm1_irq_on();
    snoop.fx_mask = 0;
    snoop.fx_shimmer = 0;
    snoop.roll_on = 0;
}

static void snoop_fx_set(uint32_t idx, int on)
{
    uint8_t bit = (uint8_t)(1u << idx);
    if (on && !(snoop.fx_mask & bit)) {
        snoop.fx_mask |= bit;
        fm1_irq_off();
        perf_press(SNOOP_PF[idx], 1);
        fm1_irq_on();
    } else if (!on && (snoop.fx_mask & bit)) {
        snoop.fx_mask &= (uint8_t)~bit;
        fm1_irq_off();
        perf_press(SNOOP_PF[idx], 0);
        fm1_irq_on();
    }
    snoop.dirty = 1;
}

static int snoop_any_steps(void)
{
    uint32_t t, i;
    for (t = 0; t < NTRK; t++)
        for (i = 0; i < NSTEP; i++)
            if (trk[t].step[i].n || trk[t].step[i].hit)
                return 1;
    return 0;
}

/* If all 4 tracks are blank on first entry, seed a ready-to-jam 4-track groovebox kit */
static void snoop_seed_groovebox(void)
{
    uint32_t i;
    set_engine_of(&trk[0], 0);          /* T1: ANALOG Bass */
    apply_preset_to(&trk[0], 0);
    set_engine_of(&trk[1], 2);          /* T2: FM6 Electric Piano / Chords */
    apply_preset_to(&trk[1], 0);
    set_engine_of(&trk[2], 0);          /* T3: ANALOG Lead */
    apply_preset_to(&trk[2], 1 < ENGINES[0]->npresets ? 1 : 0);
    set_engine_of(&trk[3], ENGI_DRUM);  /* T4: DRUMS */
    apply_preset_to(&trk[3], 0);
    for (i = 0; i < NTRK; i++) {
        trk[i].p[P_SLEN] = 16;
        trk[i].p[P_MUTE] = 0;
        trk[i].p[P_LEVEL] = 108;
    }
    /* Simple punchy 16-step house/funk starter beat on T4 so PLAY grooves right away */
    for (i = 0; i < 16u; i++) {
        step_t *st = &trk[3].step[i];
        step_clear(st);
        if (i == 0 || i == 4 || i == 8 || i == 12)
            st->hit |= 1u << 0;         /* KICK on 1, 5, 9, 13 */
        if (i == 4 || i == 12)
            st->hit |= 1u << 1;         /* SNARE on 5, 13 */
        if (i == 2 || i == 6 || i == 10 || i == 14)
            st->hit |= 1u << 3;         /* CH on offbeats */
        if (i == 14)
            st->hit |= 1u << 4;         /* OH pickup */
        if (st->hit) {
            st->time = ST_NOTE;
            st->vel = 104;
        }
    }
    trk[3].seq_active = 1;
    song.g[G_BPM] = 116;
    song.sel = 0;
}

static void snoop_enter(int from_kid)
{
    uint32_t i;
    if (from_kid) {
        if (kw.on)
            kw_leave();
        kid_smk_leave();
        kid_mode_set(KM_ONE);
        kid.on = 0;
        kid_fx_set(0);
        trk[0].p[P_AMODE] = 0;
        if (song.playing)
            transport_req = 2;
        autosave_boot(1);
    }
    snoop.on = 1;
    snoop.pad_mode = SP_GROOVE;
    snoop.step_page = 0;
    snoop.latch = 0;
    snoop.fx_mask = 0;
    snoop.fx_shimmer = 0;
    snoop.roll_on = 0;
    snoop.rec_down = 0;
    snoop.rec_cleared = 0;
    snoop.leave_down = 0;
    for (i = 0; i < 4u; i++)
        snoop.flast[i] = 0xFF;
    perf_kill = 0;
    perf_latch_on = 0;
    perf_solo = 0;
    for (i = 0; i < 4u; i++)
        perf_k[i] = 0;
    song.grid = 0;
    smk_pad_grid = 0;
    smk_pad_piano = 0;
    smk_pad_raw = 1;
    fm1_irq_off();
    smk_pad_hit = 0;
    smk_pad_rel = 0;
    fm1_irq_on();
    (void)fm1_input_edges(0);
    (void)fm1_input_note_edges();
    for (i = 0; i < FM1_NENC; i++)
        (void)fm1_enc_take(i);
    if (!snoop_any_steps())
        snoop_seed_groovebox();
    lcd_fill(0, 0, 240, 240, SN_BG);
    snoop.dirty = 1;
    snoop_say("SNOOP37 DAD MODE");
}

static void snoop_leave(int to_kid)
{
    uint32_t i;
    snoop_fx_clear();
    perf_solo = 0;
    for (i = 0; i < 4u; i++)
        perf_k[i] = 0;
    song.rec = 0;
    smk_pad_raw = 0;
    snoop.on = 0;
    (void)fm1_input_edges(0);
    (void)fm1_input_note_edges();
    if (to_kid) {
        if (song.playing)
            transport_req = 2;
        kid_reenter();
    } else {
        lcd_fill(0, 0, 240, 240, T_BG);
        ui.menu = 0;
        ui.home = 1;
        ui.force = 1;
    }
}

/* ----------------------------------------------------------- helpers --- */
static uint16_t snoop_pad_edges(uint16_t *rel)
{
    uint16_t h, r;
    fm1_irq_off();
    h = smk_pad_hit;
    r = smk_pad_rel;
    smk_pad_hit = 0;
    smk_pad_rel = 0;
    fm1_irq_on();
    if (rel)
        *rel = r;
    return h;
}

static void snoop_toggle_mute(uint32_t ti)
{
    char b[24];
    if (ti >= NTRK)
        return;
    trk[ti].p[P_MUTE] = trk[ti].p[P_MUTE] ? 0 : 1;
    b[0] = 'T';
    b[1] = (char)('1' + ti);
    b[2] = ' ';
    str_cpy(b + 3, trk[ti].p[P_MUTE] ? "MUTED" : "UNMUTED", sizeof b - 3);
    snoop_say(b);
}

static void snoop_toggle_solo(uint32_t ti)
{
    uint8_t bit = (uint8_t)(1u << ti);
    char b[24];
    if (ti >= NTRK)
        return;
    perf_solo = (perf_solo == bit) ? 0u : bit;
    b[0] = 'T';
    b[1] = (char)('1' + ti);
    b[2] = ' ';
    str_cpy(b + 3, perf_solo ? "SOLO" : "SOLO OFF", sizeof b - 3);
    snoop_say(b);
}

static void snoop_select_track(uint32_t ti)
{
    char b[28];
    if (ti >= NTRK)
        return;
    if (song.rec)
        song.rec = (uint8_t)(1u << ti);
    song.sel = (uint8_t)ti;
    b[0] = 'T';
    b[1] = (char)('1' + ti);
    b[2] = ' ';
    str_cpy(b + 3, ENGINES[trk[ti].engine]->name, sizeof b - 3);
    snoop_say(b);
}

static void snoop_step_toggle(uint32_t pad)
{
    track_t *t = TSEL;
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP);
    uint32_t idx = (uint32_t)snoop.step_page * 16u + pad;
    uint32_t shift = (fm1_in.buttons >> panel.btn[B_GLO]) & 1u;
    step_t *st;
    if (idx >= NSTEP)
        return;
    if (idx >= len) {
        uint32_t nlen = ((idx / 16u) + 1u) * 16u;
        if (nlen > NSTEP)
            nlen = NSTEP;
        t->p[P_SLEN] = (int16_t)nlen;
    }
    st = &t->step[idx];
    if (drum_track(t)) {
        uint8_t bit = (uint8_t)(1u << snoop.drum_lane);
        if (shift) {
            if (!(st->hit & bit)) {
                st->hit |= bit;
                st->time = ST_NOTE;
                st->vel = 110;
            }
            st->acc ^= bit;
            snoop_say((st->acc & bit) ? "ACCENT ON" : "ACCENT OFF");
        } else {
            st->hit ^= bit;
            if (st->hit) {
                st->time = ST_NOTE;
                if (!st->vel)
                    st->vel = 104;
                t->seq_active = 1;
            } else if (!st->n) {
                st->acc = 0;
            }
        }
    } else {
        uint64_t km = fm1_in.keys & ((1ull << FM1_NKEY) - 1u);
        if (km) {
            /* Stamp currently held keys on the 37-keybed directly into this step */
            uint32_t k, cnt = 0;
            step_clear(st);
            for (k = 0; k < FM1_NKEY && cnt < 4u; k++) {
                if ((km >> k) & 1ull) {
                    int32_t n = 48 + (int32_t)k + song.octave * 12;
                    st->note[cnt++] = (uint8_t)clamp(n, 0, 127);
                }
            }
            st->n = (uint8_t)cnt;
            st->time = ST_NOTE;
            st->vel = 108;
            t->seq_active = 1;
            snoop_say("STEP STAMPED");
        } else if (st->n) {
            step_clear(st);
        } else {
            int32_t root = 48 + t->p[P_ROOT] + song.octave * 12;
            step_clear(st);
            st->note[0] = (uint8_t)clamp(root, 24, 96);
            st->n = 1;
            st->time = ST_NOTE;
            st->vel = 104;
            t->seq_active = 1;
        }
    }
    snoop.dirty = 1;
}

static void snoop_drum_hit(uint32_t lane, uint32_t vel)
{
    uint32_t ti = drum_track(TSEL) ? song.sel : 3u;
    track_t *dt = &trk[ti];
    uint32_t note = DRUM_LANE_NOTE[lane & 7u];
    uint32_t v = vel ? vel : 108u;
    if (!drum_track(dt)) {
        uint32_t i;
        for (i = 0; i < NTRK; i++)
            if (drum_track(&trk[i])) {
                dt = &trk[i];
                break;
            }
    }
    fm1_irq_off();
    trk_note_on(dt, note, v);
    if (song.playing && (song.rec & (1u << (uint32_t)(dt - trk))))
        rec_note(dt, note, v);
    fm1_irq_on();
    snoop.drum_lane = (uint8_t)(lane & 7u);
    snoop.dirty = 1;
}

/* ------------------------------------------------------------- input --- */
static void snoop_faders(void)
{
    uint32_t i;
    for (i = 0; i < 4u && i < NTRK; i++) {
        uint32_t v = fm1_in.fader[i];
        int16_t *pv;
        if (snoop.flast[i] == 0xFF || fm1_in.frames < 200u) {
            snoop.flast[i] = (uint8_t)v;
            continue;
        }
        if (v == snoop.flast[i])
            continue;
        snoop.flast[i] = (uint8_t)v;
        pv = snoop.fbank == 1 ? &trk[i].p[P_PAN] :
             snoop.fbank == 2 ? &trk[i].p[P_REV] :
             snoop.fbank == 3 ? &trk[i].p[P_DLY] : &trk[i].p[P_LEVEL];
        *pv = (int16_t)(snoop.fbank == 1 ? (int32_t)v - 64 : (int32_t)v);
        snoop.dirty = 1;
    }
}

static void snoop_knobs(uint32_t fx_held)
{
    int32_t s;
    uint32_t k;
    /* K1: Master Volume (uncapped in Dad Mode) */
    s = fm1_enc_take(0);
    if (s) {
        smk_master = clamp(smk_master + s * 32, 0, 1023);
        snoop.dirty = 1;
    }
    /* K2: BPM */
    s = fm1_enc_take(panel.enc[EN_SELECT]);
    if (s) {
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + s, 40, 240);
        snoop.dirty = 1;
    }
    /* K3: Track Select */
    s = fm1_enc_take(panel.enc[EN_ALGO]);
    if (s) {
        uint32_t nt = (uint32_t)clamp((int32_t)song.sel + (s > 0 ? 1 : -1), 0, (int32_t)NTRK - 1);
        if (nt != song.sel)
            snoop_select_track(nt);
    }
    /* K4: Preset Browse */
    s = fm1_enc_take(panel.enc[EN_PRESET]);
    if (s) {
        preset_step(s > 0 ? 1 : -1);
        snoop_say(ENGINES[TSEL->engine]->presets[TSEL->preset].name);
    }
    /* K5..K8: Track home parameters, or Master Perf FX macros while FX is held */
    for (k = 0; k < 4u; k++) {
        s = fm1_enc_take(panel.enc[EN_K1 + k]);
        if (!s)
            continue;
        if (fx_held) {
            if (k == 0)
                perf_k[0] = (int8_t)clamp(perf_k[0] + s * 5, -100, 100);
            else
                perf_k[k] = (int8_t)clamp(perf_k[k] + s * 5, 0, 100);
        } else {
            int16_t *vp = 0;
            const param_desc_t *d = home_param(k, &vp);
            if (d && vp)
                *vp = (int16_t)param_turn(d, *vp, s);
        }
        snoop.dirty = 1;
    }
}

static void snoop_input(void)
{
    uint32_t pressed = fm1_input_edges(0), held = fm1_in.buttons;
    uint16_t prel = 0, phit = snoop_pad_edges(&prel);
    uint32_t home = 1u << panel.btn[B_HOME], save = 1u << panel.btn[B_SAVE];
    uint32_t both = home | save;
    uint32_t shift = (held >> panel.btn[B_GLO]) & 1u;
    uint32_t fx_held = (held >> panel.btn[B_FX]) & 1u;
    uint32_t p, id;

    (void)fm1_input_note_edges();
    fm6_poll();
    snoop_faders();
    snoop_knobs(fx_held);

    /* PATCH + BT held 1.5 s -> jump straight back to Rainbow mode for kids */
    if ((held & both) == both) {
        if (!snoop.leave_down) {
            snoop.leave_down = 1;
            snoop.leave_ms = fm1_ms;
        } else if (fm1_ms - snoop.leave_ms >= 1500u) {
            snoop_leave(1);
            return;
        }
    } else {
        snoop.leave_down = 0;
    }

    /* SEQ REC hold 1.5 s -> clear current track's sequence */
    if ((held >> panel.btn[B_REC]) & 1u) {
        if (!snoop.rec_down) {
            snoop.rec_down = 1;
            snoop.rec_cleared = 0;
            snoop.rec_ms = fm1_ms;
        } else if (!snoop.rec_cleared && fm1_ms - snoop.rec_ms >= 1500u) {
            snoop.rec_cleared = 1;
            song.rec = 0;
            tl_do(TSEL, TL_CLEAR, 0);
            snoop_say("TRACK CLEARED");
        }
    } else {
        snoop.rec_down = 0;
    }

    /* Buttons */
    for (id = 0; id < FM1_NBTN; id++) {
        uint32_t b;
        if (!((pressed >> id) & 1u))
            continue;
        if (id == SMK_BTN_KNOB_BANK) {
            snoop_leave(0);                     /* -> Full Felucca UI */
            return;
        }
        if (id == SMK_BTN_FADER_BANK) {
            uint32_t i;
            snoop.fbank = (uint8_t)((snoop.fbank + 1u) & 3u);
            for (i = 0; i < 4u; i++)
                snoop.flast[i] = 0xFF;
            snoop_say(SNOOP_FBANK_NAME[snoop.fbank]);
            continue;
        }
        if (id == SMK_BTN_LEFT || id == SMK_BTN_RIGHT) {
            int32_t d = (id == SMK_BTN_RIGHT) ? 1 : -1;
            if (snoop.pad_mode == SP_STEP) {
                snoop.step_page = (uint8_t)((snoop.step_page + (d > 0 ? 1u : 3u)) & 3u);
                snoop.dirty = 1;
            } else {
                select_engine(eng_step(TSEL->engine, d));
                snoop_say(ENGINES[TSEL->engine]->name);
            }
            continue;
        }
        b = panel_btn_of(id);
        switch (b) {
        case B_PLAY:
            transport_req = song.playing ? 2 : 1;
            snoop.dirty = 1;
            break;
        case B_REC:
            if (song.rec) {
                song.rec = 0;
                snoop_say("REC OFF");
            } else {
                song.rec = (uint8_t)(1u << song.sel);
                if (!song.playing)
                    transport_req = 1;
                snoop_say("LIVE OVERDUB");
            }
            break;
        case B_FX:
            if (snoop.pad_mode != SP_GROOVE) {
                snoop.pad_mode = SP_GROOVE;
                snoop_say("GROOVE DECK");
            } else if (shift) {
                snoop_fx_clear();
                for (p = 0; p < 4u; p++)
                    perf_k[p] = 0;
                snoop_say("FX RESET");
            }
            break;
        case B_SEQ:
            snoop.pad_mode = SP_STEP;
            snoop_say("STEP GRID");
            break;
        case B_ENV:                             /* printed: CHORD */
            if (snoop.pad_mode == SP_STEP && drum_track(TSEL)) {
                snoop.drum_lane = (uint8_t)((snoop.drum_lane + 1u) % NLANE);
                snoop_say(SNOOP_LANE_NAME[snoop.drum_lane]);
            } else {
                snoop.pad_mode = SP_DRUM;
                snoop_say("DRUM + TOOLS");
            }
            break;
        case B_EDIT:                            /* printed: PARA */
            snoop.pad_mode = (uint8_t)((snoop.pad_mode + 1u) % SP_COUNT);
            snoop_say(SNOOP_MODE_NAME[snoop.pad_mode]);
            break;
        case B_LFO:                             /* printed: NOTE REPEAT */
            snoop.latch ^= 1u;
            if (!snoop.latch)
                snoop_fx_clear();
            snoop_say(snoop.latch ? "FX LATCH ON" : "FX HOLD MODE");
            break;
        case B_ARP:
            TSEL->p[P_AMODE] = TSEL->p[P_AMODE] ? 0 : 1;
            snoop_say(TSEL->p[P_AMODE] ? "ARP ON" : "ARP OFF");
            break;
        case B_SCL:                             /* printed: SCALE */
            TSEL->p[P_QUANT] = TSEL->p[P_QUANT] ? 0 : 1;
            snoop_say(TSEL->p[P_QUANT] ? "SCALE LOCK ON" : "SCALE LOCK OFF");
            break;
        case B_OCTDN:
            song.octave = (int8_t)clamp(song.octave - 1, -2, 2);
            snoop.dirty = 1;
            break;
        case B_OCTUP:
            song.octave = (int8_t)clamp(song.octave + 1, -2, 2);
            snoop.dirty = 1;
            break;
        case B_HOME:                            /* printed: PATCH */
            if (!(held & save)) {
                snoop_fx_clear();
                snoop_say("FX CLEARED");
            }
            break;
        default:
            break;
        }
    }

    /* 16 RGB Pads */
    for (p = 0; p < SMK_NPAD; p++) {
        uint16_t bit = (uint16_t)(1u << p);
        if (phit & bit) {
            if (snoop.pad_mode == SP_GROOVE) {
                if (p < 4u) {
                    snoop_select_track(p);
                } else if (p < 8u) {
                    if (shift)
                        snoop_toggle_solo(p - 4u);
                    else
                        snoop_toggle_mute(p - 4u);
                } else {
                    uint32_t fi = p - 8u;
                    if (fi == 7u && shift) {
                        snoop.fx_shimmer ^= 1u;
                        fm1_irq_off();
                        perf_press(PF_OUP, snoop.fx_shimmer);
                        fm1_irq_on();
                        snoop_say(snoop.fx_shimmer ? "SHIMMER ON" : "SHIMMER OFF");
                    } else if (snoop.latch) {
                        int next = !((snoop.fx_mask >> fi) & 1u);
                        snoop_fx_set(fi, next);
                    } else {
                        snoop_fx_set(fi, 1);
                    }
                }
            } else if (snoop.pad_mode == SP_STEP) {
                snoop_step_toggle(p);
            } else { /* SP_DRUM */
                if (p < 4u) {
                    if (shift)
                        snoop_toggle_solo(p);
                    else
                        snoop_toggle_mute(p);
                } else if (p == 4u) {
                    tl_do(TSEL, TL_COOK, 0);
                    snoop_say("COOKED!");
                } else if (p == 5u) {
                    tl_do(TSEL, drum_track(TSEL) ? TL_BEAT : TL_RANDOM, 0);
                    TSEL->seq_active = 1;
                    snoop_say(drum_track(TSEL) ? "NEW BEAT!" : "NEW RIFF!");
                } else if (p == 6u) {
                    snoop.roll_on = 1;
                    fm1_irq_off();
                    perf_press(PF_R16, 1);
                    fm1_irq_on();
                    snoop.dirty = 1;
                } else if (p == 7u) {
                    tl_do(TSEL, TL_CLEAR, 0);
                    snoop_say("TRACK CLEARED");
                } else {
                    snoop_drum_hit(p - 8u, smk_pad_vel[p]);
                }
            }
        }
        if (prel & bit) {
            if (snoop.pad_mode == SP_GROOVE && p >= 8u && !snoop.latch) {
                uint32_t fi = p - 8u;
                snoop_fx_set(fi, 0);
            } else if (snoop.pad_mode == SP_DRUM && p == 6u && snoop.roll_on) {
                snoop.roll_on = 0;
                fm1_irq_off();
                perf_press(PF_R16, 0);
                fm1_irq_on();
                snoop.dirty = 1;
            }
        }
    }
}

/* -------------------------------------------------------------- LEDs --- */
static void snoop_leds(void)
{
    uint32_t p, c;
    uint32_t br = (fm1_ms >> 2) & 0xFFu;
    br = br < 128u ? br * 2u : (255u - br) * 2u;

    for (c = 0; c < SMK_NLED; c++)
        fm1_led[c] = 0;
    fm1_led[panel.btn[B_PLAY]] = song.playing ? 1 : 0;
    fm1_led[panel.btn[B_REC]] = song.rec ? 1 : 0;
    fm1_led[panel.btn[B_FX]] = snoop.pad_mode == SP_GROOVE;
    fm1_led[panel.btn[B_SEQ]] = snoop.pad_mode == SP_STEP;
    fm1_led[panel.btn[B_ENV]] = snoop.pad_mode == SP_DRUM;
    fm1_led[panel.btn[B_LFO]] = snoop.latch;
    fm1_led[panel.btn[B_ARP]] = TSEL->p[P_AMODE] != 0;
    fm1_led[panel.btn[B_SCL]] = TSEL->p[P_QUANT] != 0;
    fm1_led[SMK_BTN_FADER_BANK] = snoop.fbank != 0;

    if (snoop.pad_mode == SP_GROOVE) {
        /* Top row: 0..3 Track Select, 4..7 Track Mute */
        for (p = 0; p < 4u; p++) {
            uint32_t lv = (p == song.sel) ? 255u : 45u;
            padled_set(p, (uint8_t)(SNOOP_RGB[p][0] * lv >> 8),
                          (uint8_t)(SNOOP_RGB[p][1] * lv >> 8),
                          (uint8_t)(SNOOP_RGB[p][2] * lv >> 8));
            if (trk[p].p[P_MUTE]) {
                padled_set(p + 4u, 220, 14, 14);
            } else if (perf_solo && !((perf_solo >> p) & 1u)) {
                padled_set(p + 4u, 32, 8, 8);
            } else {
                uint32_t ml = (perf_solo & (1u << p)) ? 255u : 52u;
                padled_set(p + 4u, (uint8_t)(SNOOP_RGB[p][0] * ml >> 8),
                                   (uint8_t)(SNOOP_RGB[p][1] * ml >> 8),
                                   (uint8_t)(SNOOP_RGB[p][2] * ml >> 8));
            }
        }
        /* Bottom row: 8..15 Punch-in FX */
        for (p = 0; p < 8u; p++) {
            int act = ((snoop.fx_mask >> p) & 1u) || (p == 7u && snoop.fx_shimmer);
            if (act)
                padled_set(p + 8u, 255, 255, 255);
            else if (p < 4u)
                padled_set(p + 8u, 18, 90, 120);   /* time/repeat FX: cool cyan */
            else
                padled_set(p + 8u, 110, 28, 120);  /* filter/tape/freeze FX: purple */
        }
    } else if (snoop.pad_mode == SP_STEP) {
        const track_t *t = TSEL;
        uint32_t base = (uint32_t)snoop.step_page * 16u;
        uint32_t cur = song.playing ? t->seq_idx : 0xFFFFu;
        for (p = 0; p < 16u; p++) {
            uint32_t idx = base + p;
            const step_t *st = &t->step[idx];
            int on = drum_track(t) ? ((st->hit >> snoop.drum_lane) & 1u) != 0 : st->n != 0;
            if (idx == cur) {
                padled_set(p, 255, 255, 255);
            } else if (on) {
                padled_set(p, SNOOP_RGB[song.sel][0], SNOOP_RGB[song.sel][1], SNOOP_RGB[song.sel][2]);
            } else if ((p & 3u) == 0u) {
                padled_set(p, 24, 28, 40);         /* quarter-note beat guide */
            } else {
                padled_set(p, 0, 0, 0);
            }
        }
    } else { /* SP_DRUM */
        for (p = 0; p < 4u; p++) {
            if (trk[p].p[P_MUTE])
                padled_set(p, 220, 14, 14);
            else
                padled_set(p, (uint8_t)(SNOOP_RGB[p][0] >> 2),
                              (uint8_t)(SNOOP_RGB[p][1] >> 2),
                              (uint8_t)(SNOOP_RGB[p][2] >> 2));
        }
        padled_set(4, 240, 150, 20);               /* COOK: amber */
        padled_set(5, 40, 220, 140);               /* RAND: emerald */
        padled_set(6, snoop.roll_on ? 255 : 40, snoop.roll_on ? 255 : 140, 255); /* ROLL */
        padled_set(7, 160, 24, 24);                /* CLEAR: red */
        for (p = 0; p < 8u; p++) {
            int hit = (smk_pad_held >> (p + 8u)) & 1u;
            if (hit)
                padled_set(p + 8u, 255, 255, 255);
            else if (p == 0 || p == 1)
                padled_set(p + 8u, 180, 45, 35);   /* KICK / SNARE */
            else if (p == 2 || p == 6)
                padled_set(p + 8u, 180, 115, 20);  /* CLAP / RIM */
            else
                padled_set(p + 8u, 30, 130, 160);  /* HATS / TOM / BELL */
        }
    }
    (void)br;
}

/* -------------------------------------------------------------- draw --- */
static void snoop_draw(void)
{
    uint32_t now = fm1_ms, t, i, k;
    char buf[32], val[16];
    const char *unit;

    if (!snoop.dirty && !song.playing && (now - snoop.last_draw_ms) < 80u)
        return;
    if (song.playing && !snoop.dirty && (now - snoop.last_draw_ms) < 40u)
        return;
    snoop.dirty = 0;
    snoop.last_draw_ms = now;

    /* ---- Band 1: Header (28 px) + 4 Track Strips (4 x 23 px = 92 px) = 120 px ---- */
    cv_begin(240, 120, SN_BG);

    /* Header bar */
    cv_rect(0, 0, 240, 26, SN_HEAD);
    cv_rect(0, 26, 240, 1, SN_RULE);
    cv_text_on(6, 5, &AF_M, "SNOOP37", SN_CYAN, SN_HEAD);

    /* Play / Rec indicator */
    if (song.rec)
        cv_rrect(82, 5, 34, 16, 4, SN_RED, SN_HEAD),
        cv_text_in(82, 6, 34, &AF_S, "REC", SN_BG, SN_RED);
    else if (song.playing)
        cv_rrect(82, 5, 34, 16, 4, SN_GREEN, SN_HEAD),
        cv_text_in(82, 6, 34, &AF_S, "PLAY", SN_BG, SN_GREEN);
    else
        cv_rrect(82, 5, 34, 16, 4, SN_CARD_HI, SN_HEAD),
        cv_text_in(82, 6, 34, &AF_S, "STOP", SN_MID, SN_CARD_HI);

    /* BPM */
    fmt_int(buf, song.g[G_BPM]);
    cv_text_on(122, 6, &AF_S, buf, SN_TEXT, SN_HEAD);

    /* Pad mode pill */
    cv_rrect(152, 5, 50, 16, 4, SN_CARD_HI, SN_HEAD);
    cv_text_in(152, 6, 50, &AF_S, SNOOP_MODE_NAME[snoop.pad_mode], SN_YEL, SN_CARD_HI);

    /* Fader bank pill */
    cv_rrect(206, 5, 29, 16, 4, SN_CARD_HI, SN_HEAD);
    cv_text_in(206, 6, 29, &AF_S, SNOOP_FBANK_NAME[snoop.fbank], SN_MID, SN_CARD_HI);

    /* 4 Track cards: y = 30, 52, 74, 96 (each 20 px tall) */
    for (t = 0; t < NTRK; t++) {
        int32_t y = 30 + (int32_t)t * 22;
        int sel = (t == song.sel);
        int muted = trk[t].p[P_MUTE] != 0 || (perf_solo && !((perf_solo >> t) & 1u));
        uint16_t bg = sel ? SN_CARD_HI : SN_CARD;
        uint16_t col = muted ? SN_DIM : SNOOP_COL[t];
        int32_t lv = clamp(trk[t].p[P_LEVEL], 0, 127);
        int32_t bw = (lv * 48) / 127;
        uint32_t base = (uint32_t)snoop.step_page * 16u;
        uint32_t cur = song.playing ? trk[t].seq_idx : 0xFFFFu;

        cv_rrect(4, y, 232, 20, 4, bg, SN_BG);
        if (sel)
            cv_rect(4, y + 2, 3, 16, SNOOP_COL[t]);

        /* Track tag */
        buf[0] = 'T';
        buf[1] = (char)('1' + t);
        buf[2] = 0;
        cv_text_on(11, y + 4, &AF_S, buf, col, bg);

        /* Engine / Preset name */
        str_cpy(buf, ENGINES[trk[t].engine]->presets[trk[t].preset].name, sizeof buf);
        cv_text_fit(30, y + 4, &AF_S, buf, muted ? SN_DIM : SN_TEXT, bg, 80);

        /* Mute / Solo badge or Level bar */
        if (trk[t].p[P_MUTE]) {
            cv_rrect(112, y + 3, 36, 14, 3, SN_RED, bg);
            cv_text_in(112, y + 4, 36, &AF_S, "MUTE", SN_BG, SN_RED);
        } else if (perf_solo & (1u << t)) {
            cv_rrect(112, y + 3, 36, 14, 3, SN_YEL, bg);
            cv_text_in(112, y + 4, 36, &AF_S, "SOLO", SN_BG, SN_YEL);
        } else {
            cv_rect(112, y + 7, 48, 6, SN_BG);
            if (bw > 0)
                cv_rect(112, y + 7, bw, 6, col);
        }

        /* 16-step mini strip on the right */
        for (i = 0; i < 16u; i++) {
            uint32_t idx = base + i;
            const step_t *st = &trk[t].step[idx];
            int has = st->n || st->hit;
            int32_t sx = 165 + (int32_t)i * 4;
            uint16_t sc = (idx == cur) ? SN_TEXT : has ? col : ((i & 3u) == 0u ? SN_RULE : SN_BG);
            cv_rect(sx, y + 5, 3, 10, sc);
        }
    }
    cv_blit(0, 0);

    /* ---- Band 2: Knob Cards / FX Strip + Footer (120 px) ---- */
    cv_begin(240, 120, SN_BG);
    cv_rect(0, 0, 240, 1, SN_RULE);

    /* Context sub-header */
    if (snoop.pad_mode == SP_STEP) {
        if (drum_track(TSEL)) {
            str_cpy(buf, "LANE: ", sizeof buf);
            str_cpy(buf + 6, SNOOP_LANE_NAME[snoop.drum_lane], sizeof buf - 6);
        } else {
            str_cpy(buf, "STEP PAGE 1/4", sizeof buf);
            buf[10] = (char)('1' + snoop.step_page);
        }
        cv_text_on(8, 5, &AF_S, buf, SNOOP_COL[song.sel], SN_BG);
        cv_text_r(232, 5, &AF_S, "HOLD KEY+PAD=STAMP", SN_DIM, SN_BG);
    } else if (snoop.pad_mode == SP_DRUM) {
        cv_text_on(8, 5, &AF_S, "PADS: MUTE / COOK / RAND / ROLL", SN_MID, SN_BG);
    } else {
        cv_text_on(8, 5, &AF_S, snoop.latch ? "FX PADS (LATCH)" : "FX PADS (HOLD)", SN_MID, SN_BG);
        if (snoop.fx_mask || snoop.fx_shimmer)
            cv_text_r(232, 5, &AF_S, "ACTIVE", SN_YEL, SN_BG);
    }

    /* 4 Knob cards (K5..K8): y = 22..76 */
    {
        uint32_t fx_held = (fm1_in.buttons >> panel.btn[B_FX]) & 1u;
        static const char *const FXM_LBL[4] = { "FLT", "CRSH", "THRW", "DPTH" };
        for (k = 0; k < 4u; k++) {
            int32_t x = 4 + (int32_t)k * 59;
            cv_rrect(x, 22, 55, 52, 5, SN_CARD, SN_BG);
            if (fx_held) {
                fmt_int(val, perf_k[k]);
                cv_text_in(x, 27, 55, &AF_S, FXM_LBL[k], SN_YEL, SN_CARD);
                cv_text_in(x, 48, 55, &AF_M, val, SN_TEXT, SN_CARD);
            } else {
                int16_t *vp = 0;
                const param_desc_t *d = home_param(k, &vp);
                if (d && vp) {
                    unit = 0;
                    param_format(d, *vp, val, &unit);
                    cv_text_in(x, 27, 55, &AF_S, d->label, SNOOP_COL[song.sel], SN_CARD);
                    cv_text_in(x, 48, 55, &AF_M, val, SN_TEXT, SN_CARD);
                }
            }
        }
    }

    /* Bottom FX badges row (y = 80..96) */
    for (i = 0; i < 8u; i++) {
        int32_t x = 4 + (int32_t)i * 29;
        int act = ((snoop.fx_mask >> i) & 1u) || (i == 7u && snoop.fx_shimmer);
        uint16_t fbg = act ? SN_YEL : SN_CARD;
        uint16_t ffg = act ? SN_BG : SN_DIM;
        cv_rrect(x, 80, 27, 15, 3, fbg, SN_BG);
        cv_text_in(x, 81, 27, &AF_S, SNOOP_FX_NAME[i], ffg, fbg);
    }

    /* Footer toast / shortcut bar (y = 100..118) */
    cv_rect(0, 99, 240, 21, SN_HEAD);
    if (snoop.toast_ms && (now - snoop.toast_ms) < 1600u) {
        cv_text_in(0, 103, 240, &AF_S, snoop.toast, SN_GREEN, SN_HEAD);
    } else {
        cv_text_in(0, 103, 240, &AF_S, "KNOB:FELUCCA   PATCH+BT:KIDS", SN_DIM, SN_HEAD);
    }
    cv_blit(0, 120);
}

static int snoop_frame(void)
{
    if (!snoop.on)
        return 0;
    snoop_input();
    if (!snoop.on)
        return 0;
    settings_poll();
    autosave_poll();
    snoop_leds();
    padled_flush();
    snoop_draw();
    return 1;
}

#else
#define SNOOP_ON() 0
static int snoop_frame(void) { return 0; }
#endif
