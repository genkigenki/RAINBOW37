/* SPDX-License-Identifier: GPL-3.0-only
 * SMK-37 port: Copyright (C) 2026 M. Geisler (makkuro) */
/* RAINBOW37: Rainbow mode (kid.c) on the SMK-37 (BOARD_SMK37). Included by kid.c, before its input.
 *   keys F3..G5  the FM-1's 27 keys, as in kid.c; fixed velocity (seq.c key_vel)
 *   outer keys   C3..E3 and G#5..C6: more notes on the friend's track (seq.c ext_keys_block); the friend hops,
 *                the band shows the note's letter
 *   pads         the 16 white keys F3..G5 (low row bottom), each in its note's colour: dim at rest, bright while held
 *                or while FOLLOW, GUESS, CHORDS or a recorded playback lights the key
 *   FADER BANK   tap: toggles faders 1..4 between SOUND SHAPER (BRIGHT, SWELL, TAIL, FAT) and BAND MIXER (MAIN,
 *                LAYER 2, BASS, DRUMS); held + < / > or K4 (PRESETS): picks any of the 73 friends as Layer 2
 *   faders 1..4  soft-takeover sliders for the active fader bank (K5..K8 stay BIG/SMALL, DAY/NIGHT, ECHO, WIGGLE)
 *   SEQ REC      standalone recording (no computer needed):
 *                - while stopped: arms free-time recording (red LED lit, starts timing on your first note); press
 *                  SEQ PLAY (or SEQ REC) to finish and play back your performance (pads light, friend hops, play live
 *                  on top or swap friends/sliders!)
 *                - while a beat is playing: records / overdubs a 4-bar beat-synced loop; press SEQ PLAY (or SEQ REC)
 *                  to disarm overdub and keep playing
 *                - held 1.5 s: clears the recording / loop with confetti
 *   KNOB BANK    the next sky (WRITE: a surprise friend)
 *   pitch wheel  a slide of +-2 semitones (seq.c smk_wheels_block: the channel's bend range)
 *   mod wheel    adds to WIGGLE
 *   < / >        the friend before / after (with FADER BANK held: Layer 2 friend before / after)
 *   K1           MASTER, never above the grown-ups' VOLUME (kid_master)
 * No menu is reachable from the toy; HOME held 1 s and HOME + SAVE held 3 s stay the grown-ups' (kid.c). */

#define KID_JELLYFISH 52u                      /* default Layer 2 friend: JELLYFISH (floating strings) */
#define KID_REC_CLEAR_MS 1500u                 /* SEQ REC held this long clears the recording / loop */
#define KTAPE_MAX 384u                         /* standalone free-time recorder: up to 384 key edges (~192 notes) */

static int8_t kid_outer = -1;                  /* the outer key whose letter shows (fm1_in.keys: C3 = 0), -1 none */
static uint32_t kid_outer_ms;
#define KID_OUTER_PC(now) (kid_outer >= 0 && (now) - kid_outer_ms < 900u && !drum_track(&trk[0]) ? \
                           (int32_t)((48u + (uint32_t)kid_outer) % 12u) : -1)

static uint8_t kid_mwig;                       /* the mod wheel's WIGGLE, 0..8 (added to KNOB 4's) */
#define KID_WIG ((uint8_t)(kid.wiggle + kid_mwig > 8u ? 8u : kid.wiggle + kid_mwig))

static int32_t kid_smk_turn;                   /* < / > + K4 this frame (0 while FADER BANK steals it for Layer 2) */
#define KID_PRESET_TURN() kid_smk_turn
#define KID_KEEP_BEAT() ((song.playing && (ksmk.loop_has || (song.rec & 1u))) || ksmk.tplay)

static uint16_t ktape_dt[KTAPE_MAX];           /* 4 ms ticks since previous event */
static uint8_t ktape_ev[KTAPE_MAX];            /* bit 7: 1 press, 0 release; bits 0..5: SMK key 0..36 */
static uint8_t ktape_snd[FM1_NKEY][CHORD_MAX], ktape_sn[FM1_NKEY];   /* bit 7 of sn: on track 3 (accord), bits 0..3: n */
static uint8_t ktape_lsnd[FM1_NKEY][CHORD_MAX], ktape_lsn[FM1_NKEY];

static struct {
    uint8_t fbank;                             /* 0: SOUND SHAPER, 1: BAND MIXER */
    uint8_t fb_down, fb_used;                  /* FADER BANK held; used with < / > or K4 to pick Layer 2 */
    uint8_t layer_fr, ldly0, lrev0;            /* Layer 2 friend (0..KID_N-1) and its base sends */
    uint8_t sh_mask;                           /* bit i: Sound Shaper fader i moved since the friend was picked */
    uint8_t sh[4];                             /* Sound Shaper values 0..127: BRIGHT, SWELL, TAIL, FAT */
    int16_t base_cut, base_atk, base_dec, base_sus, base_rel, base_dist, base_chor, base_det;
    uint8_t mix[4];                            /* Band Mixer 0..127 (108 = nominal): MAIN, LAYER 2, BASS, DRUMS */
    uint8_t last[4];                           /* fader soft-takeover last seen (0xFF: wait for movement) */
    uint8_t rec_down, rec_cleared, loop_has;   /* SEQ REC button & beat-loop state */
    uint16_t loop_step;
    uint32_t rec_ms;
    uint8_t trec, tplay, t_active;             /* free-time tape: trec 0/1(ready)/2(rec), tplay, t_active (PLAY owns it) */
    uint16_t tn, ti, tend_dt;                  /* recorded event count, playback cursor, tail pause (4 ms ticks) */
    uint32_t t_ms;                             /* timestamp of last recorded / played tape event */
    uint64_t t_keys0;                          /* 37-bit key+pad state seen last frame while recording */
    uint32_t t_pad_mask;                       /* 27-bit F3..G5 mask currently lit by tape playback */
    char htxt[28];                             /* KH_SMK band hint text, value (-1..8), sprite flag and signature */
    int8_t hval;
    uint8_t hsig, hlay;
} ksmk = {
    .layer_fr = KID_JELLYFISH,
    .mix = {108, 0, 108, 108},
    .last = {0xFF, 0xFF, 0xFF, 0xFF},
    .hval = -1,
};

static void kid_hint(uint32_t h);
static void kid_size(int32_t d);
static void kid_knobs(void);
static void kid_friend(uint32_t f);
static void kid_sound_to(track_t *t, uint32_t fr);
static void kid_mode_set(uint32_t m);
static int kid_song_mode(void);
static void kid_browse_step(int32_t dir);
static const kid_beat_t *kid_active_beat(void);
static void kw_stamp(uint32_t fr);

/* all 37 physical keys + the 16 pads mapped onto their F3..G5 positions (bits 5..31) */
static uint64_t kid_smk_all_keys(void)
{
    uint64_t km = fm1_in.keys & ((1ull << FM1_NKEY) - 1u);
    uint64_t pm = (uint64_t)(fm1_in.notes & 0x7FFFFFFu) << SMK_KEY_F3;
    return km | pm;
}

static void kid_smk_master_cap(int32_t cap)
{
    while (smk_master > 0 && (smk_master * smk_master) >> 8 > cap)
        smk_master--;
}

static void kid_smk_say(const char *s, int32_t val, uint32_t lay)
{
    str_cpy(ksmk.htxt, s, sizeof ksmk.htxt);
    ksmk.hval = (int8_t)clamp(val, -1, 8);
    ksmk.hlay = (uint8_t)lay;
    ksmk.hsig++;
    kid_hint(KH_SMK);
}

/* ------------------------------------------------ standalone tape playback --- */
static int ktape_note_held(uint32_t trki, uint32_t note)
{
    uint32_t k, i;
    for (k = 0; k < FM1_NKEY; k++) {
        uint32_t sn = ktape_sn[k], kt = (sn & 0x80u) ? 2u : 0u, n = sn & 0x7Fu;
        if (kt == trki)
            for (i = 0; i < n; i++)
                if (ktape_snd[k][i] == note)
                    return 1;
    }
    return 0;
}

static int ktape_lnote_held(uint32_t note)
{
    uint32_t k, i;
    for (k = 0; k < FM1_NKEY; k++)
        for (i = 0; i < ktape_lsn[k]; i++)
            if (ktape_lsnd[k][i] == note)
                return 1;
    return 0;
}

static void ktape_key_off(uint32_t k)
{
    uint32_t sn, trki, n, i;
    if (k >= FM1_NKEY)
        return;
    if (k >= SMK_KEY_F3 && k < SMK_KEY_F3 + 27u)
        ksmk.t_pad_mask &= ~(1u << (k - SMK_KEY_F3));
    sn = ktape_sn[k];
    ktape_sn[k] = 0;
    trki = (sn & 0x80u) ? 2u : 0u;
    n = sn & 0x7Fu;
    for (i = 0; i < n; i++) {
        uint32_t x = ktape_snd[k][i];
        if (!ktape_note_held(trki, x)) {
            fm1_irq_off();
            trk_note_off(&trk[trki], x);
            fm1_irq_on();
        }
    }
    n = ktape_lsn[k];
    ktape_lsn[k] = 0;
    for (i = 0; i < n; i++) {
        uint32_t x = ktape_lsnd[k][i];
        if (!ktape_lnote_held(x)) {
            fm1_irq_off();
            trk_note_off(&trk[2], x);
            fm1_irq_on();
        }
    }
}

static void ktape_all_off(void)
{
    uint32_t k;
    for (k = 0; k < FM1_NKEY; k++)
        if (ktape_sn[k] || ktape_lsn[k])
            ktape_key_off(k);
    ksmk.t_pad_mask = 0;
}

static void ktape_key_on(uint32_t k)
{
    uint8_t notes[CHORD_MAX], lnotes[CHORD_MAX];
    uint32_t n = 0, ln = 0, i, trki = 0, acc = 0, vel = 100u;
    track_t *tt;
    if (k >= FM1_NKEY)
        return;
    if (ktape_sn[k] || ktape_lsn[k])
        ktape_key_off(k);
    if (k >= SMK_KEY_F3 && k < SMK_KEY_F3 + 27u) {
        uint32_t nk = k - SMK_KEY_F3, pc = (53u + nk) % 12u, m;
        acc = kb_accord && ((0x54Au >> pc) & 1u) && !ENGINES[eng_idx(trk[0].eng_req)]->keys;
        trki = acc && kb_accord_trk ? 2u : 0u;
        tt = &trk[trki];
        if (acc) {
            n = accord_chord(tt, nk, song.octave, notes);
            vel = n > 3u ? 52u : 60u;
        } else {
            m = kb_map(tt, nk);
            if (m != KB_SILENT)
                n = chord_build(tt, m, notes);
        }
        ksmk.t_pad_mask |= 1u << nk;
        if (!fm1_in.notes) {
            kid.key = (int8_t)nk;
            kid.key_ms = fm1_ms;
            kid.hop_ms = fm1_ms;
            kid_outer = -1;
        }
        if (kb_layer_trk && trki == 0u) {
            track_t *lt = &trk[2];
            if (drum_track(lt)) {
                m = kb_map(lt, nk);
                if (m != KB_SILENT) lnotes[ln++] = (uint8_t)m;
            } else if (acc) {
                ln = accord_chord(lt, nk, song.octave, lnotes);
            } else if (drum_track(tt)) {
                m = kb_map(lt, nk);
                if (m != KB_SILENT) ln = chord_build(lt, m, lnotes);
            } else {
                for (i = 0; i < n; i++) lnotes[ln++] = notes[i];
            }
        }
    } else {
        uint32_t m = kb_map(&trk[0], (uint32_t)((int32_t)k - (int32_t)SMK_KEY_F3));
        tt = &trk[0];
        if (m != KB_SILENT)
            notes[n++] = (uint8_t)m;
        if (!fm1_in.notes) {
            kid_outer = (int8_t)k;
            kid_outer_ms = fm1_ms;
            kid.hop_ms = fm1_ms;
            kid.key = -1;
        }
        if (kb_layer_trk) {
            uint32_t lm = kb_map(&trk[2], (uint32_t)((int32_t)k - (int32_t)SMK_KEY_F3));
            if (lm != KB_SILENT) lnotes[ln++] = (uint8_t)lm;
        }
    }
    for (i = 0; i < n; i++) {
        ktape_snd[k][i] = notes[i];
        if (!ktape_note_held(trki, notes[i])) {
            fm1_irq_off();
            trk_note_on(tt, notes[i], vel);
            fm1_irq_on();
        }
    }
    ktape_sn[k] = (uint8_t)((trki ? 0x80u : 0u) | n);
    for (i = 0; i < ln; i++) {
        ktape_lsnd[k][i] = lnotes[i];
        if (!ktape_lnote_held(lnotes[i])) {
            fm1_irq_off();
            trk_note_on(&trk[2], lnotes[i], vel);
            fm1_irq_on();
        }
    }
    ktape_lsn[k] = (uint8_t)ln;
}

static void ktape_push(uint32_t k, int on, uint32_t now)
{
    uint32_t dt4;
    if (ksmk.tn >= KTAPE_MAX)
        return;
    if (ksmk.trec == 1u) {
        if (!on)
            return;                            /* ignore releases of keys held before REC was tapped */
        ksmk.trec = 2u;
        ksmk.t_ms = now;
        dt4 = 0;
        kid_smk_say("RECORDING", 8, 0);
    } else {
        dt4 = (now - ksmk.t_ms) / 4u;
        if (dt4 > 65535u)
            dt4 = 65535u;
        ksmk.t_ms = now;
    }
    ktape_dt[ksmk.tn] = (uint16_t)dt4;
    ktape_ev[ksmk.tn] = (uint8_t)((on ? 0x80u : 0u) | (k & 0x3Fu));
    ksmk.tn++;
}

static void ktape_finish_rec(uint32_t now)
{
    uint32_t k, tail;
    if (!ksmk.trec)
        return;
    if (ksmk.trec == 2u) {
        for (k = 0; k < FM1_NKEY; k++)
            if ((ksmk.t_keys0 >> k) & 1u)
                ktape_push(k, 0, now);
        tail = (now - ksmk.t_ms) / 4u;
        ksmk.tend_dt = (uint16_t)clamp((int32_t)tail, 100, 450);   /* 0.4 s .. 1.8 s breath before looping */
    }
    ksmk.trec = 0;
    ksmk.t_active = ksmk.tn > 0u;
}

static void ktape_stop_play(void)
{
    ksmk.tplay = 0;
    ktape_all_off();
}

static void ktape_start_play(uint32_t now)
{
    if (!ksmk.tn)
        return;
    ktape_all_off();
    ksmk.tplay = 1;
    ksmk.t_active = 1;
    ksmk.ti = 0;
    ksmk.t_ms = now;
    kid_knobs();
    while (ksmk.ti < ksmk.tn && ktape_dt[ksmk.ti] == 0u) {
        uint8_t ev = ktape_ev[ksmk.ti++];
        if (ev & 0x80u) ktape_key_on(ev & 0x3Fu);
        else ktape_key_off(ev & 0x3Fu);
    }
}

static void ktape_tick(uint32_t now)
{
    if (ksmk.trec) {
        uint64_t cur = kid_smk_all_keys(), ch = cur ^ ksmk.t_keys0;
        uint32_t k;
        if (ch) {
            for (k = 0; k < FM1_NKEY; k++)
                if ((ch >> k) & 1u)
                    ktape_push(k, (int)((cur >> k) & 1u), now);
            ksmk.t_keys0 = cur;
        }
        return;
    }
    if (!ksmk.tplay || !ksmk.tn)
        return;
    while (ksmk.ti < ksmk.tn) {
        uint32_t need = (uint32_t)ktape_dt[ksmk.ti] * 4u;
        uint8_t ev;
        if (now - ksmk.t_ms < need)
            return;
        ksmk.t_ms += need;
        ev = ktape_ev[ksmk.ti++];
        if (ev & 0x80u) ktape_key_on(ev & 0x3Fu);
        else ktape_key_off(ev & 0x3Fu);
    }
    if (now - ksmk.t_ms >= (uint32_t)ksmk.tend_dt * 4u)
        ktape_start_play(now);                 /* loop cleanly from the start */
}

/* ------------------------------------------- Sound Shaper & Band Mixer --- */
static int32_t kid_smk_tone_id(uint32_t eng)
{
    uint32_t e;
    eng %= NENGINES;
    if (eng == 7u)                             /* WHEEL: upper drawbars (-8..+8) */
        return P_E3;
    if (eng == 5u)                             /* VOICE: glottal buzz / tilt (0..127) */
        return P_E4;
    e = MIDI_CC_ENG[eng] >> 4;
    return e ? (int32_t)(P_E0 + e - 1u) : -1;
}

static int16_t kid_smk_lvl(int32_t base, uint32_t mv)
{
    int32_t d = mv >= 108u ? (int32_t)((mv - 108u) * 6u / 19u) : -(int32_t)((108u - mv) * 72u / 107u);
    return (int16_t)clamp(base + d, 0, 127);
}

static uint8_t kid_smk_steps_any(const track_t *t)
{
    uint32_t i, n = t->p[P_SLEN] > 0 ? (uint32_t)t->p[P_SLEN] : NSTEP;
    if (n > NSTEP)
        n = NSTEP;
    for (i = 0; i < n; i++)
        if ((t->step[i].time == ST_NOTE && t->step[i].n) || t->step[i].hit)
            return 1;
    return 0;
}

static void kid_smk_friend(void)
{
    uint32_t i;
    ktape_all_off();                           /* release old friend's voices before preset swap; tape keeps playing */
    ksmk.sh_mask = 0;
    if (!ksmk.fbank)
        for (i = 0; i < 4u; i++)
            ksmk.last[i] = 0xFF;
}

static void kid_smk_sound_base(void)
{
    const track_t *t = &trk[0];
    int32_t tid = kid_smk_tone_id(t->eng_req);
    ksmk.base_cut = tid >= 0 ? t->p[tid] : 64;
    ksmk.base_atk = t->p[P_ATK];
    ksmk.base_dec = t->p[P_DEC];
    ksmk.base_sus = t->p[P_SUS];
    ksmk.base_rel = t->p[P_REL];
    ksmk.base_dist = t->p[P_DIST];
    ksmk.base_chor = t->p[P_CHOR];
    ksmk.base_det = t->p[P_DETUNE];
}

static void kid_smk_shape_track(track_t *t)
{
    uint32_t eng = eng_idx(t->eng_req);
    int32_t tid = kid_smk_tone_id(eng);
    if ((ksmk.sh_mask & 1u) && tid >= 0) {
        const param_desc_t *d = param_desc_of(eng, (uint32_t)tid);
        if (d->max > d->min)
            t->p[tid] = (int16_t)(d->min + ((int32_t)ksmk.sh[0] * (d->max - d->min) + 63) / 127);
    } else if (tid >= 0) {
        t->p[tid] = ksmk.base_cut;
    }
    if (ksmk.sh_mask & 2u) {
        uint32_t v = ksmk.sh[1];
        t->p[P_ATK] = (int16_t)(v * 112u / 127u);
        if (v > 40u && !drum_track(t)) {
            int16_t wdec = (int16_t)(40u + v / 2u), wsus = (int16_t)((v - 40u) * 96u / 87u);
            t->p[P_DEC] = ksmk.base_dec > wdec ? ksmk.base_dec : wdec;
            t->p[P_SUS] = ksmk.base_sus > wsus ? ksmk.base_sus : wsus;
        } else {
            t->p[P_DEC] = ksmk.base_dec;
            t->p[P_SUS] = ksmk.base_sus;
        }
    } else {
        t->p[P_ATK] = ksmk.base_atk;
        t->p[P_DEC] = ksmk.base_dec;
        t->p[P_SUS] = ksmk.base_sus;
    }
    if (ksmk.sh_mask & 4u) {
        t->p[P_REL] = (int16_t)(4u + ksmk.sh[2] * 114u / 127u);
        if (drum_track(t))
            t->p[P_E3] = (int16_t)(12u + ksmk.sh[2] * 110u / 127u);
    } else {
        t->p[P_REL] = ksmk.base_rel;
    }
    if (ksmk.sh_mask & 8u) {
        uint32_t v = ksmk.sh[3];
        t->p[P_CHOR] = (int16_t)clamp(ksmk.base_chor + (int32_t)(v * 104u / 127u), 0, 127);
        t->p[P_DETUNE] = (int16_t)clamp(ksmk.base_det + (int32_t)(v * 36u / 127u), 0, 127);
        t->p[P_DIST] = (int16_t)clamp(ksmk.base_dist + (int32_t)(v > 32u ? (v - 32u) * 76u / 95u : 0u), 0, 127);
    } else {
        t->p[P_CHOR] = ksmk.base_chor;
        t->p[P_DETUNE] = ksmk.base_det;
        t->p[P_DIST] = ksmk.base_dist;
    }
}

static void kid_smk_apply(void)
{
    track_t *t = &trk[0], *bt = &trk[1], *lt = &trk[2], *dt = &trk[3];
    const kid_beat_t *b = kid_active_beat();
    int lay_ok;
    if (kw.on) {
        kb_layer_trk = 0;
        return;
    }
    kid_smk_shape_track(t);
    if (kb_accord_trk == 2u || (kid.mode == KM_LISTEN && kid.acc_fr == kid.fr)) {
        static const uint8_t CPY[] = {P_ATK, P_DEC, P_SUS, P_REL, P_CHOR, P_DETUNE, P_DIST};
        uint32_t i;
        int32_t tid = kid_smk_tone_id(eng_idx(lt->eng_req));
        for (i = 0; i < sizeof CPY; i++)
            lt->p[CPY[i]] = t->p[CPY[i]];
        if (tid >= 0)
            lt->p[tid] = t->p[tid];
    }
    if ((song.rec & 1u) || ksmk.loop_has || ksmk.trec || ksmk.tplay)
        t->p[P_VOICE] = V_POLY;
    t->p[P_MUTE] = ksmk.mix[0] == 0u;
    if (ksmk.mix[0])
        t->p[P_LEVEL] = kid_smk_lvl(t->p[P_LEVEL], ksmk.mix[0]);
    bt->p[P_MUTE] = ksmk.mix[2] == 0u;
    if (ksmk.mix[2])
        bt->p[P_LEVEL] = kid_smk_lvl(b->blvl, ksmk.mix[2]);
    dt->p[P_MUTE] = ksmk.mix[3] == 0u;
    if (ksmk.mix[3])
        dt->p[P_LEVEL] = kid_smk_lvl(b->dlvl, ksmk.mix[3]);

    lay_ok = kid.mode != KM_LISTEN && !kb_accord_trk && ksmk.mix[1] > 0u;
    if (lay_ok) {
        uint32_t lfr = ksmk.layer_fr % KID_N;
        const kid_sound_t *ls = &KID_SOUND[lfr];
        if (kid.acc_fr != (uint8_t)(0x80u | lfr)) {
            kid_sound_to(lt, lfr);
            ksmk.ldly0 = (uint8_t)lt->p[P_DLY];
            ksmk.lrev0 = (uint8_t)lt->p[P_REV];
            kid.acc_fr = (uint8_t)(0x80u | lfr);
        }
        lt->p[P_DLY] = (int16_t)clamp(ksmk.ldly0 + kid.echo * 14, 0, 127);
        lt->p[P_REV] = (int16_t)clamp(ksmk.lrev0 + kid.echo * 6, 0, 127);
        lt->p[P_LD_PIT] = (int16_t)clamp(ls->vib + KID_WIG * 5, -64, 63);
        lt->p[P_LRATE] = 74;
        lt->p[P_VOICE] = V_POLY;
        lt->p[P_CHRD] = kid.chord && !drum_track(lt) ? CH_DIA3 : CH_OFF;
        lt->p[P_AMODE] = kid.arp ? 3 : 0;
        lt->p[P_ARATE] = 2;
        lt->p[P_MUTE] = 0;
        lt->p[P_LEVEL] = kid_smk_lvl((int32_t)ls->level - (lt->p[P_CHRD] ? 5 : 0), ksmk.mix[1]);
        kb_layer_trk = 2u;
    } else {
        if (kb_layer_trk) {
            kb_layer_trk = 0;
            if (!kb_accord_trk && kid.mode != KM_LISTEN) {
                lt->p[P_MUTE] = 1;
                panic_req |= 1u << 2;
            }
        }
    }
}

static void kid_smk_loop_stop(int clear_steps)
{
    song.rec = 0;
    trk[0].rh_n = 0;
    ksmk.rec_down = ksmk.rec_cleared = 0;
    ksmk.trec = 0;
    ktape_stop_play();
    if (clear_steps) {
        fm1_irq_off();
        seq_release(&trk[0]);
        fm1_irq_on();
        track_defaults_steps(&trk[0]);
        trk[0].p[P_SLEN] = 16;
        trk[0].p[P_SDIV] = 2;
        trk[0].p[P_SGATE] = 100;
        ksmk.loop_has = 0;
        ksmk.tn = 0;
        ksmk.t_active = 0;
    }
}

static void kid_smk_seq_btn(void)              /* B_SEQ pressed: return SEQ PLAY to the chosen beat */
{
    ktape_finish_rec(fm1_ms);
    ktape_stop_play();
    ksmk.t_active = 0;
}

static void kid_smk_enter(void)
{
    uint32_t i;
    song.rec = 0;
    ksmk.loop_has = 0;
    ksmk.trec = ksmk.tplay = ksmk.t_active = 0;
    ksmk.tn = 0;
    ksmk.fb_down = ksmk.fb_used = 0;
    ksmk.rec_down = ksmk.rec_cleared = 0;
    for (i = 0; i < 4u; i++)
        ksmk.last[i] = 0xFF;
}

static void kid_smk_leave(void)
{
    kb_layer_trk = 0;
    kid_smk_loop_stop(1);
}

static void kid_smk_rec_press(void)
{
    ksmk.rec_down = 1;
    ksmk.rec_cleared = 0;
    ksmk.rec_ms = fm1_ms | 1u;
}

/* SEQ PLAY pressed on the SMK-37:
 *  - if free-time recording is armed/running -> finish recording & immediately PLAY it!
 *  - if beat-loop recording is armed -> disarm overdub & keep loop + beat playing!
 *  - if free-time tape is playing -> stop it
 *  - if free-time tape is ready (and beat is stopped) -> play it from the start!
 *  - else return 0 so kid.c starts/stops the drum beat normally. */
static int kid_smk_play_press(void)
{
    if (ksmk.trec) {
        ktape_finish_rec(fm1_ms);
        if (!ksmk.tn) {                        /* nothing played yet: cancel REC and start the beat */
            kid_knobs();
            return 0;
        }
        ktape_start_play(fm1_ms);
        kid_smk_say("PLAY REC", 8, 0);
        return 1;
    }
    if (song.rec & 1u) {
        song.rec = 0;
        trk[0].rh_n = 0;
        ksmk.loop_has = kid_smk_steps_any(&trk[0]);
        kid_knobs();
        kid_smk_say(ksmk.loop_has ? "PLAY LOOP" : "PLAY", 8, 0);
        return 1;
    }
    if (ksmk.tplay) {
        ktape_stop_play();
        kid_knobs();
        kid_smk_say("STOP", 0, 0);
        return 1;
    }
    if (ksmk.t_active && ksmk.tn && !song.playing && !kid_song_mode()) {
        ktape_start_play(fm1_ms);
        kid_smk_say("PLAY REC", 8, 0);
        return 1;
    }
    return 0;
}

static void kid_smk_rec_toggle(void)
{
    if (kid.mode == KM_LISTEN || kid.mode == KM_FOLLOW || kid.mode == KM_GUESS)
        kid_mode_set(KM_ONE);

    /* 1. Currently recording free-time tape -> stop recording (press PLAY to hear, or auto-ready) */
    if (ksmk.trec) {
        ktape_finish_rec(fm1_ms);
        kid_knobs();
        kid_smk_say(ksmk.tn ? "REC SAVED" : "REC OFF", ksmk.tn ? 8 : 0, 0);
        return;
    }
    /* 2. Currently recording beat-synced loop -> disarm overdub, keep playing */
    if (song.rec & 1u) {
        song.rec = 0;
        trk[0].rh_n = 0;
        ksmk.loop_has = kid_smk_steps_any(&trk[0]);
        kid_knobs();
        kid_smk_say(ksmk.loop_has ? "PLAY LOOP" : "REC OFF", ksmk.loop_has ? 8 : 0, 0);
        return;
    }
    /* 3. Beat is running -> record / overdub 4-bar beat-synced loop! */
    if (song.playing) {
        uint32_t bl = KID_BEATS[kid.beat % KB_COUNT].len ? KID_BEATS[kid.beat % KB_COUNT].len : 16u;
        uint32_t want = 4u * bl;
        ktape_stop_play();
        ksmk.t_active = 0;
        if (!ksmk.loop_has) {
            track_defaults_steps(&trk[0]);
            trk[0].p[P_SLEN] = (int16_t)want;
            trk[0].p[P_SDIV] = 2;
            trk[0].p[P_SGATE] = 100;
        }
        song.sel = 0;
        song.rec = 1u;
        kid_knobs();
        kid_smk_say("REC LOOP", 8, 0);
        return;
    }
    /* 4. Stopped (no beat) -> standalone free-time recorder! Waits for first key, then press PLAY to hear */
    ktape_stop_play();
    ksmk.tn = 0;
    ksmk.t_active = 0;
    ksmk.t_keys0 = kid_smk_all_keys();
    ksmk.trec = 1u;
    song.sel = 0;
    kid_knobs();
    kid_smk_say("READY REC", 8, 0);
}

static int kid_smk_input(uint32_t pressed)
{
    static uint64_t keys0;
    enum { OUTER = 0x1Fu };
    uint64_t outer = (uint64_t)OUTER | (uint64_t)OUTER << 32, kd;
    uint32_t held = fm1_in.buttons, i, mw;
    int32_t lr = 0, enc;
    int any = 0;

    if (((pressed >> SMK_BTN_RIGHT) & 1u) && smk_btn_free(SMK_BTN_RIGHT))
        lr = 1;
    else if (((pressed >> SMK_BTN_LEFT) & 1u) && smk_btn_free(SMK_BTN_LEFT))
        lr = -1;
    if (!kw.on && !ksmk.fb_down && !kid.vol_open && (kid_song_mode() || kid.mode == KM_CHORDS)) {
        int32_t k5 = panel_enc(EN_K1);
        if (k5) {                              /* K5 browses songs/lessons; < / > and K4 ALWAYS change the friend */
            any = 1;
            kid_browse_step(k5 > 0 ? 1 : -1);
        }
    }
    enc = panel_enc(EN_PRESET) + lr;
    kid_smk_turn = enc;

    if (((pressed >> SMK_BTN_KNOB_BANK) & 1u) && smk_btn_free(SMK_BTN_KNOB_BANK)) {   /* KNOB BANK: next sky */
        any = 1;
        if (kw.on) {
            kid.fr = (uint8_t)((kid.fr + 1u + rng() % (KID_N - 1u)) % KID_N);
            kw_stamp(kid.fr);
        } else {
            kid.scene = (uint8_t)((kid.scene + 1u) % KS_COUNT);
            kid.full = 1;
            kid.hop_ms = fm1_ms;
        }
        kid.party_ms = fm1_ms | 1u;
    }

    /* FADER BANK: tap switches SOUND SHAPER / BAND MIXER; held + < / > or K4 picks Layer 2 friend */
    if (((pressed >> SMK_BTN_FADER_BANK) & 1u) && smk_btn_free(SMK_BTN_FADER_BANK) && !kw.on) {
        any = 1;
        ksmk.fb_down = 1;
        ksmk.fb_used = 0;
    }
    if (ksmk.fb_down && ((held >> SMK_BTN_FADER_BANK) & 1u) && !kw.on) {
        if (enc != 0) {
            any = 1;
            ksmk.fb_used = 1;
            kid_smk_turn = 0;
            ksmk.layer_fr = (uint8_t)(((int32_t)ksmk.layer_fr + (enc > 0 ? 1 : (int32_t)KID_N - 1)) % (int32_t)KID_N);
            if (!ksmk.mix[1]) {
                ksmk.mix[1] = 88u;
                ksmk.last[1] = 0xFF;
            }
            kid.acc_fr = 0xFF;
            kid_knobs();
            kid_smk_say(KID_NAME[kid_art(ksmk.layer_fr)], -1, 1);
        }
        if (kid.hint == KH_SMK && ksmk.hlay)
            kid.hint_ms = fm1_ms;
    } else if (ksmk.fb_down) {
        ksmk.fb_down = 0;
        if (!ksmk.fb_used && !kw.on) {
            ksmk.fbank ^= 1u;
            for (i = 0; i < 4u; i++)
                ksmk.last[i] = 0xFF;
            kid_smk_say(ksmk.fbank ? "FADER MIX" : "FADER SOUND", -1, 0);
        }
    }

    /* SEQ REC: hold 1.5 s clears recording / loop; release < 1.5 s toggles recording */
    if (!kw.on && ksmk.rec_down) {
        if ((held >> panel.btn[B_REC]) & 1u) {
            if (!ksmk.rec_cleared && (fm1_ms | 1u) - ksmk.rec_ms >= KID_REC_CLEAR_MS) {
                any = 1;
                ksmk.rec_cleared = 1;
                kid_smk_loop_stop(1);
                kid_knobs();
                kid.party_ms = fm1_ms | 1u;
                kid_smk_say("REC CLEAR", 0, 0);
            }
        } else {
            ksmk.rec_down = 0;
            if (!ksmk.rec_cleared) {
                any = 1;
                kid_smk_rec_toggle();
            }
        }
    }
    if (!kw.on)
        ktape_tick(fm1_ms);
    if (!kw.on && (song.rec & 1u) && !ksmk.loop_has && kid_smk_steps_any(&trk[0]))
        ksmk.loop_has = 1;
    if (!kw.on && ksmk.loop_has && song.playing && trk[0].seq_idx != ksmk.loop_step) {
        ksmk.loop_step = trk[0].seq_idx;
        if (trk[0].seq_n && !fm1_in.notes)
            kid.hop_ms = fm1_ms;
    }

    /* the 4 faders: soft-takeover in either bank (Bank 0: SOUND SHAPER, Bank 1: BAND MIXER) */
    for (i = 0; i < 4u; i++) {
        uint32_t v = fm1_in.fader[i], dots = (v * 8u + 63u) / 127u;
        if (ksmk.last[i] == 0xFF || fm1_in.frames < 200u) {
            ksmk.last[i] = (uint8_t)v;
            continue;
        }
        if (v == ksmk.last[i])
            continue;
        ksmk.last[i] = (uint8_t)v;
        if (kw.on)
            continue;
        any = 1;
        if (!ksmk.fbank) {
            static const char *const SNAME[4][3] = {
                {"DARK", "TONE", "BRIGHT"},
                {"SNAP", "ATTACK", "SWELL"},
                {"SHORT", "TAIL", "LONG"},
                {"CLEAN", "FAT", "GRIT"},
            };
            ksmk.sh[i] = (uint8_t)v;
            ksmk.sh_mask |= (uint8_t)(1u << i);
            kid_knobs();
            kid_smk_say(SNAME[i][v < 36u ? 0 : v > 92u ? 2 : 1], (int32_t)dots, 0);
        } else {
            static const char *const MNAME[4] = {"MAIN", "LAYER 2", "BASS", "DRUMS"};
            ksmk.mix[i] = (uint8_t)v;
            kid_knobs();
            kid_smk_say(MNAME[i], (int32_t)dots, 0);
        }
    }

    mw = ((uint32_t)smk_modw * 8u + 63u) / 127u;
    if (mw != kid_mwig) {
        if (mw > kid_mwig)
            any = 1;
        kid_mwig = (uint8_t)mw;
        kid_knobs();
        if (mw)
            kid_hint(KH_WIGGLE);
    }
    kd = fm1_in.keys & outer & ~keys0;
    keys0 = fm1_in.keys & outer;
    if (kd) {
        any = 1;
        kid.hop_ms = fm1_ms;
        for (i = 63u; !((kd >> i) & 1u); i--)
            ;
        kid_outer = (int8_t)i;
        kid_outer_ms = fm1_ms;
        kid.key = -1;
    }
    return any;
}

static uint32_t kid_lit_mask(uint32_t now);
static uint32_t kid_pad_lit;

static void kid_pads(void)
{
    uint32_t c, on = fm1_in.notes | kid_pad_lit | ksmk.t_pad_mask;
    if ((int32_t)(fm1_ms - padled_hold_until) < 0)
        return;
    for (c = 0; c < SMK_NPAD; c++) {
        uint32_t key = SMK_WHITE_NOTE[c], col = KID_NOTE_COL[(53u + key) % 12u];
        uint32_t lv = (on >> key) & 1u ? 160u : 12u;
        uint32_t r = (col >> 11) << 3, g = ((col >> 5) & 0x3Fu) << 2, b = (col & 0x1Fu) << 3;
        padled_set(SMK_PAD_OF_WHITE(c), (uint8_t)(r * lv >> 8), (uint8_t)(g * lv >> 8), (uint8_t)(b * lv >> 8));
    }
    padled_flush();
}

static void kid_smk_leds(void)
{
    uint8_t nl[LED_BUF] = {0};
    uint32_t k, c, rec_lit;
    kid_pad_lit = kid_lit_mask(fm1_ms);
    for (k = 0; k < KX_COUNT; k++)
        led_put(nl, panel.btn[KID_FX_BTN[k]], (kid.fx >> k) & 1u);
    led_put(nl, panel.btn[B_ARP], kid.arp && !kw.on);
    led_put(nl, panel.btn[B_SAVE], kw.on);
    led_put(nl, panel.btn[B_PLAY], song.playing || ksmk.tplay);
    led_put(nl, SMK_BTN_FADER_BANK, ksmk.fbank && !kw.on);
    rec_lit = !kw.on && (ksmk.trec || (song.rec & 1u) || (ksmk.loop_has && song.playing && (trk[0].seq_idx & 15u) < 2u));
    led_put(nl, panel.btn[B_REC], (int)rec_lit);
    for (c = 0; c < SMK_NLED; c++)
        fm1_led[c] = nl[c];
    kid_pads();
}
