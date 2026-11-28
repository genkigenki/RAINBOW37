/* SPDX-License-Identifier: GPL-3.0-only */
/* Rainbow mode's songs with a band (firmware/src/kid.c: FOLLOW, LISTEN), through the browser build's device
 * (web/emu/felucca_web.c) built natively, a millisecond at a time:
 *   LISTEN   starts by itself; a bar of drums, then every step of the melody (track 3) and the bass (track 2) as the
 *            song says, in time with the drums (a bar of 16 or 12 steps), the pickup in the count-in's last beat; the
 *            friend's notes sound on track 3; the note playing lights its key; a party after the last note; the song
 *            again after a bar's rest; SEQ: the next song from the top, at its tempo
 *   FOLLOW   leaving LISTEN stops it; PLAY: the drums and the bass on the chord of the note she played last, the
 *            melody silent; her right keys move the chord on; a wrong key does not
 *   leaving  CHORDS: the friend's own beat back (16 steps), track 3 empty; nothing left sounding after STOP
 *   cc -O2 -ffp-contract=off -w -Ibuild/gen -Ifirmware/src -o build/host/kid_listen_test tests/kid_listen_test.c -lm */
#include "../web/emu/felucca_web.c"

static int fails;
static void check(const char *what, int ok)
{
    printf("kid songs: %-92s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok)
        fails++;
}

static void run_ms(uint32_t ms)
{
    while (ms--) {
        web_ms();
        ring_r = ring_w;                                  /* (the samples are not needed) */
    }
}

static void press(uint32_t b)
{
    web_buttons(1u << b);
    run_ms(40);
    web_buttons(0);
    run_ms(40);
}

static void turn(uint32_t role, int32_t n)               /* (ALGORITHM moves a mode a frame: a detent at a time) */
{
    for (; n; n += n > 0 ? -1 : 1) {
        web_enc(role, n > 0 ? 1 : -1);
        run_ms(40);
    }
}

static uint32_t voices(uint32_t t)
{
    uint32_t i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += trk[t].v[i].active && trk[t].v[i].stage != 4u;
    return n;
}

/* the song's step a, as the song says it (independent of kid.c's ks_u): the melody's note (0 rest) and whether it
 * starts there; the bar's chord root (pitch class + 1, 0 none) */
static void want_at(const kid_song_t *g, int32_t a, uint32_t *note, int *start)
{
    int32_t end = ks.at[ks.n], nb = (end - g->pick + g->bar - 1) / g->bar, cyc = (nb + 1) * g->bar;
    int32_t u = a - ((int32_t)g->bar - g->pick);
    uint32_t j;
    *note = 0;
    *start = 0;
    if (u < 0)
        return;
    u %= cyc;
    for (j = 0; j < ks.n; j++)
        if ((int32_t)ks.at[j] <= u && u < (int32_t)ks.at[j + 1u]) {
            if (ks.key[j] != 0xFFu) {
                *note = 53u + ks.key[j];
                *start = u == (int32_t)ks.at[j];
            }
            return;
        }
}

/* play LISTEN for ms: every step that starts on the melody and bass tracks against the song; returns the steps seen */
static uint32_t listen_for(uint32_t ms, const kid_song_t *g, uint32_t *mel_bad, uint32_t *sync_bad, uint32_t *bass_bad,
                           uint32_t *lit_bad, uint32_t *heard, uint32_t *party)
{
    uint32_t last = KS_RING - 1u, steps = 0;                     /* (from the top: seq_start puts every track on its */
    int32_t a = -1;                                               /* last step, the first block on step 0) */
    uint32_t party0;
    if (song.playing)
        press(B_PLAY);
    press(B_PLAY);
    party0 = kid.party_ms;
    *mel_bad = *sync_bad = *bass_bad = *lit_bad = *heard = *party = 0;
    while (ms--) {
        run_ms(1);
        if (!song.playing)
            break;
        if (trk[2].seq_idx != last) {
            const step_t *s = &trk[2].step[trk[2].seq_idx], *b = &trk[1].step[trk[1].seq_idx];
            uint32_t note;
            int start;
            if (trk[2].seq_idx != (last + 1u) % KS_RING)
                (*sync_bad)++;                                    /* (a step skipped: not seen) */
            a++;
            last = trk[2].seq_idx;
            steps++;
            want_at(g, a, &note, &start);
            if (note ? (s->time != (start ? ST_NOTE : ST_TIE) || s->note[0] != note) : s->time != ST_REST)
                (*mel_bad)++;
            if (trk[3].seq_idx != (uint32_t)a % g->bar || trk[1].seq_idx != trk[2].seq_idx)
                (*sync_bad)++;
            if ((uint32_t)a % g->bar == 0u) {                     /* a bar's first step: the bass on its chord's root */
                int32_t u = a - ((int32_t)g->bar - g->pick);
                int32_t end = ks.at[ks.n], nb = (end - g->pick + g->bar - 1) / g->bar;
                uint32_t r = 0;
                if (u >= 0) {
                    u %= (nb + 1) * g->bar;
                    if (u < end && u >= g->pick && (u - g->pick) / g->bar < (int32_t)KS_MAXB)
                        r = ks.ch[(u - g->pick) / g->bar][0];
                }
                if (r ? b->time != ST_NOTE || b->note[0] != 35u + r : b->time != ST_REST)
                    (*bass_bad)++;
            }
        }
        if (voices(2))
            (*heard)++;
        {   /* the lit key: the note playing (after the frame has seen it) */
            uint32_t lit = led_keys(fm1_led);
            if (kid.s_cur != 0xFFu && ks.key[kid.s_cur] != 0xFFu && fm1_ms - web_last_frame == 1u && !fm1_in.notes &&
                !(lit & (1u << ks.key[kid.s_cur])))
                (*lit_bad)++;
        }
        if (kid.party_ms != party0) {
            party0 = kid.party_ms;
            (*party)++;
        }
    }
    return steps;
}

/* FOLLOW + PLAY: the bass note on the next bar's first step (TWINKLE: bars of 16), 0 a rest. The band writes the
 * KS_AHEAD steps ahead of the one playing again each tick, so that step is what will play; the rest of the ring still
 * holds the song before's steps */
static uint32_t next_bar_bass(void)
{
    uint32_t k = ((trk[1].seq_idx + 2u + 15u) / 16u * 16u) % KS_RING;
    return trk[1].step[k].time == ST_NOTE ? trk[1].step[k].note[0] : 0u;
}

int main(void)
{
    uint32_t mel, syn, bass, lit, heard, party, steps, i;
    char what[160];
    web_nor_erase();
    web_boot();
    run_ms(1500);
    check("Rainbow mode is on from power-up", KID_ON() && kid.ready);

    turn(EN_ALGO, KM_LISTEN - kid.mode);
    run_ms(100);
    check("ALGORITHM: LISTEN", kid.mode == KM_LISTEN);
    check("LISTEN: the song's band loaded (TWINKLE: 92 bpm, a bar of 16 on the drums, rings of 64)",
          kid.s_band && kid.f_song == 0 && song.g[G_BPM] == 92 && trk[3].p[P_SLEN] == 16 && trk[1].p[P_SLEN] == 64 &&
          trk[2].p[P_SLEN] == 64);
    run_ms(1000);
    check("LISTEN plays by itself", song.playing);

    {   /* TWINKLE twice round: 12 bars + a bar's rest each, and the count-in */
        const kid_song_t *g = &KID_SONGS[0];
        uint32_t ms = (uint32_t)((1 + 2 * 13) * 16 * 60000u / 92u / 4u) + 500u;
        ks_decode(0);
        steps = listen_for(ms, g, &mel, &syn, &bass, &lit, &heard, &party);
        snprintf(what, sizeof what, "TWINKLE: %u steps of the melody as the song says (%u wrong)", steps, mel);
        check(what, steps > 400u && !mel);
        snprintf(what, sizeof what, "TWINKLE: melody, bass and drums on the same step (%u apart)", syn);
        check(what, !syn);
        snprintf(what, sizeof what, "TWINKLE: the bass on each bar's chord root (%u wrong)", bass);
        check(what, !bass);
        snprintf(what, sizeof what, "TWINKLE: the friend sings on track 3 (%u ms)", heard);
        check(what, heard > ms / 2u);
        snprintf(what, sizeof what, "TWINKLE: the note playing lights its key (%u frames not)", lit);
        check(what, !lit);
        snprintf(what, sizeof what, "TWINKLE: a party after each round (%u)", party);
        check(what, party == 2u);
    }

    for (i = 1; i < KID_NSONGS; i++) {                            /* SEQ: each song from the top, at its tempo */
        const kid_song_t *g = &KID_SONGS[i];
        uint32_t ms;
        int again;
        press(B_SEQ);
        run_ms(300);
        again = song.playing && kid.s_abs >= 0 && kid.s_abs < 8;          /* (SEQ: the new song from its top, by itself) */
        ks_decode(i);
        ms = (uint32_t)((ks.at[ks.n] + 2u * g->bar) * 60000u / g->bpm / 4u);
        steps = listen_for(ms, g, &mel, &syn, &bass, &lit, &heard, &party);
        snprintf(what, sizeof what, "%s: %u bpm, %u-step drums; %u steps: melody %u, sync %u, bass %u, lit %u wrong; party %u",
                 g->name, song.g[G_BPM], trk[3].p[P_SLEN], steps, mel, syn, bass, lit, party);
        check(what, again && kid.f_song == i && song.g[G_BPM] == g->bpm && trk[3].p[P_SLEN] == g->bar && steps > 16u && !mel &&
                    !syn && !bass && !lit && heard && party == 1u);
    }

    /* FOLLOW: back one; LISTEN's song stops with it */
    press(B_SEQ);                                                 /* (TWINKLE again) */
    run_ms(300);
    turn(EN_ALGO, -1);
    run_ms(300);
    check("FOLLOW: leaving LISTEN stops its song, the band stays the song's", kid.mode == KM_FOLLOW && !song.playing &&
          kid.s_band && kid.f_song == 0);
    press(B_PLAY);
    run_ms(2000);
    {
        uint32_t m3 = 0, r = 0, k;
        for (k = 0; k < 64u; k++)
            m3 |= trk[2].step[k].n;
        r = next_bar_bass();
        check("FOLLOW + PLAY: drums and bass (C: the first note's chord), no melody", song.playing && !m3 && r == 36u);
    }
    {   /* she plays C C G G A: the A is the F chord's (bar 2) */
        static const uint8_t KEYS[5] = {7, 7, 14, 14, 16};   /* C4 C4 G4 G4 A4 */
        uint32_t k, r = 0;
        web_keys(1u << 2);                                        /* (a wrong key first: nothing moves) */
        run_ms(80);
        web_keys(0);
        run_ms(80);
        check("FOLLOW: a wrong key does not move the song", kid.f_pos == 0);
        for (k = 0; k < 5u; k++) {
            web_keys(1u << KEYS[k]);
            run_ms(80);
            web_keys(0);
            run_ms(80);
        }
        run_ms(1500);
        r = next_bar_bass();
        snprintf(what, sizeof what, "FOLLOW + PLAY: after C C G G A the bass is on F (%u, f_pos %u)", r, kid.f_pos);
        check(what, kid.f_pos == 5 && r == 41u);
    }
    press(B_PLAY);
    run_ms(1500);
    check("PLAY again: stopped, nothing left sounding", !song.playing && !voices(1) && !voices(2));

    turn(EN_ALGO, 2);                                             /* (past LISTEN to CHORDS) */
    run_ms(300);
    {
        uint32_t m3 = 0, k;
        for (k = 0; k < 64u; k++)
            m3 |= trk[2].step[k].n;
        check("CHORDS: the friend's beat back (16 steps), track 3 empty, the song's band gone",
              kid.mode == KM_CHORDS && !kid.s_band && trk[3].p[P_SLEN] == 16 && trk[2].p[P_SLEN] == 16 && !m3);
    }
    turn(EN_ALGO, -1);
    run_ms(1200);
    check("back to LISTEN: it starts again by itself", kid.mode == KM_LISTEN && song.playing);
    press(B_PLAY);
    run_ms(100);
    check("LISTEN: PLAY stops it", !song.playing);
    printf(fails ? "kid songs: %d FAILED\n" : "kid songs: all ok\n", fails);
    return fails ? 1 : 0;
}
