/* SPDX-License-Identifier: GPL-3.0-only */
/* RAINBOW37: Rainbow mode's uploaded songs (firmware/src/kid.c KU_*, storage.c OBJ_KSONGS, editor.c KSONG_*), through
 * the browser build's device (web/emu/felucca_web.c) built natively. The FM-1 has no place for them in its flash; this
 * test gives it one (ST_FM1_KSONGS, the emulator's NOR has no allow-list), the SMK-37's place is smk_flash_test's.
 *   a record put into a slot: saved, FOLLOW's and LISTEN's song at once, LISTEN plays every step of it as it says
 *   kept over a power-off (the slots read from the flash again), SEQ: after the old songs, then TWINKLE again
 *   records that would not play: refused, nothing written; another slot leaves the first as it was
 *   a slot emptied: its song gone, TWINKLE chosen again; a torn save: the bank before it
 *   the page's record of AMAZING GRACE (tests/kid_grace_rec.hex, web/test_songs.mjs) is this test's, byte for byte
 *   cc -O2 -ffp-contract=off -w -DKID_USONGS=1 -DST_FM1_KSONGS=0xF0000u -Ibuild/gen -Ifirmware/src \
 *      -o build/host/kid_usong_test tests/kid_usong_test.c -lm */
#include "../web/emu/felucca_web.c"

static int fails;
static void check(const char *what, int ok)
{
    printf("kid usong: %-92s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok)
        fails++;
}

static void run_ms(uint32_t ms)
{
    while (ms--) {
        web_ms();
        ring_r = ring_w;
    }
}

static void press(uint32_t b)
{
    web_buttons(1u << b);
    run_ms(40);
    web_buttons(0);
    run_ms(40);
}

static void turn(uint32_t role, int32_t n)
{
    for (; n; n += n > 0 ? -1 : 1) {
        web_enc(role, n > 0 ? 1 : -1);
        run_ms(40);
    }
}

/* a record (kid.c: the layout above KU_SLOTS) */
static uint8_t rec[KU_REC];
static void rec_make(const char *name, uint32_t bpm, uint32_t beat, uint32_t bar, uint32_t pick, const uint8_t (*nt)[2],
                     uint32_t n, const uint8_t *chords, uint32_t nbars)
{
    uint32_t i;
    memset(rec, 0, sizeof rec);
    rec[0] = 'K';
    rec[1] = 'S';
    rec[2] = 1;
    rec[3] = (uint8_t)bpm;
    rec[4] = (uint8_t)beat;
    rec[5] = (uint8_t)bar;
    rec[6] = (uint8_t)pick;
    rec[7] = (uint8_t)n;
    for (i = 0; name[i] && i < 15u; i++)
        rec[8 + i] = (uint8_t)name[i];
    for (i = 0; i < nbars; i++)
        rec[KU_CH + 2u * i] = rec[KU_CH + 2u * i + 1u] = chords[i];
    for (i = 0; i < n; i++) {
        rec[KU_NOTE + 2u * i] = nt[i][0] == 0xFFu ? 0xFFu : (uint8_t)(nt[i][0] - 53u);
        rec[KU_NOTE + 2u * i + 1u] = nt[i][1];
    }
}

/* AMAZING GRACE (old, free to use) in 3/4: a quarter's pickup, 7 bars; MIDI note, sixteenths */
static const uint8_t GRACE[][2] = {{62, 4}, {67, 8}, {71, 2}, {67, 2}, {71, 8}, {69, 4}, {67, 8}, {64, 4},
                                   {62, 8}, {62, 4}, {67, 8}, {71, 2}, {67, 2}, {71, 8}, {69, 4}, {74, 12}};
static const uint8_t GRACE_CH[7] = {8, 8, 1, 8, 8, 8, 3};           /* G G C G G G D: root pitch class + 1 */
#define NGRACE (sizeof GRACE / sizeof GRACE[0])
static void grace(void) { rec_make("AMAZING GRACE", 84, KB_WALTZ, 12, 4, GRACE, NGRACE, GRACE_CH, 7); }

/* LISTEN for ms from the top: each melody step against the song (as kid_listen_test), the bass on each bar's root */
static uint32_t listen_for(uint32_t ms, const kid_song_t *g, uint32_t *mel_bad, uint32_t *bass_bad, uint32_t *party)
{
    uint32_t last = KS_RING - 1u, steps = 0, party0;
    int32_t a = -1, end = ks.at[ks.n], nb = (end - g->pick + g->bar - 1) / g->bar, cyc = (nb + 1) * g->bar;
    if (song.playing)
        press(B_PLAY);
    press(B_PLAY);
    party0 = kid.party_ms;
    *mel_bad = *bass_bad = *party = 0;
    while (ms--) {
        run_ms(1);
        if (!song.playing)
            break;
        if (trk[2].seq_idx != last) {
            const step_t *s = &trk[2].step[trk[2].seq_idx], *b = &trk[1].step[trk[1].seq_idx];
            int32_t u;
            uint32_t j, note = 0;
            int start = 0;
            a++;
            last = trk[2].seq_idx;
            steps++;
            u = a - ((int32_t)g->bar - g->pick);
            if (u >= 0) {
                u %= cyc;
                for (j = 0; j < ks.n; j++)
                    if ((int32_t)ks.at[j] <= u && u < (int32_t)ks.at[j + 1u]) {
                        if (ks.key[j] != 0xFFu) {
                            note = 53u + ks.key[j];
                            start = u == (int32_t)ks.at[j];
                        }
                        break;
                    }
            }
            if (note ? (s->time != (start ? ST_NOTE : ST_TIE) || s->note[0] != note) : s->time != ST_REST)
                (*mel_bad)++;
            if ((uint32_t)a % g->bar == 0u && u >= g->pick && u < end) {
                uint32_t r = ks.ch[(u - g->pick) / g->bar][0];
                if (r ? b->time != ST_NOTE || b->note[0] != 35u + r : b->time != ST_REST)
                    (*bass_bad)++;
            }
        }
        if (kid.party_ms != party0) {
            party0 = kid.party_ms;
            (*party)++;
        }
    }
    return steps;
}

static void power_cycle(void)                    /* the slots as a power-on reads them (kid_enter: ku_load) */
{
    memset(ku_song, 0, sizeof ku_song);
    memset(ku_name, 0, sizeof ku_name);
    ks.ok = 0;
    ku_load();
}

int main(void)
{
    uint32_t w, k, mel, bass, party, steps, si = KID_NSONGS;
    char what[160];
    web_nor_erase();
    web_boot();
    run_ms(1500);
    check("Rainbow mode on, no uploaded songs on an empty flash", KID_ON() && kid.ready && !kid_song_there(si) &&
          kid_song_next(KID_NSONGS - 1u) == 0u);

    turn(EN_ALGO, KM_LISTEN - kid.mode);
    run_ms(1200);
    check("LISTEN: TWINKLE plays", kid.mode == KM_LISTEN && song.playing && kid.f_song == 0);

    grace();
    {   /* the page's record of the same song (web/test_songs.mjs: AMAZING GRACE as a .mid, through web/kidsong.js) */
        FILE *f = fopen("tests/kid_grace_rec.hex", "r");
        uint8_t page[KU_REC];
        uint32_t n = 0;
        int c, hi = -1;
        while (f && (c = fgetc(f)) != EOF && n < KU_REC) {
            int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (v < 0)
                continue;
            if (hi < 0)
                hi = v;
            else {
                page[n++] = (uint8_t)(hi << 4 | v);
                hi = -1;
            }
        }
        if (f)
            fclose(f);
        check("the page's record (tests/kid_grace_rec.hex, from a .mid) is byte for byte this test's", n == KU_REC &&
              !memcmp(page, rec, KU_REC));
    }
    w = web_flash_writes_count();
    check("a record into slot 0: saved", kid_usong_put(0, rec) == 0 && web_flash_writes_count() > w);
    check("... it is FOLLOW's and LISTEN's song at once (name, tempo, a waltz)",
          kid.f_song == si && kid_song_there(si) && !strcmp(kid_song(si)->name, "AMAZING GRACE") &&
          kid_song(si)->bpm == 84 && kid_song(si)->bar == 12);
    run_ms(1200);
    check("... LISTEN plays it from the top at its tempo, its waltz on the drums",
          song.playing && kid.s_song == si && song.g[G_BPM] == 84 && trk[3].p[P_SLEN] == 12 && kid.s_abs < 40);
    ks_decode(si);
    check("... decoded as the record says: 16 notes, the last ends after the pickup and 7 bars",
          ks.n == NGRACE && ks.at[ks.n] == 4u + 7u * 12u && ks.key[0] == 62u - 53u && ks.ch[2][0] == 1u);
    steps = listen_for((uint32_t)((4u + 9u * 12u) * 60000u / 84u / 4u), kid_song(si), &mel, &bass, &party);
    snprintf(what, sizeof what, "... every step: %u steps, melody %u, bass %u wrong; a party at its end (%u)", steps, mel,
             bass, party);
    check(what, steps > 90u && !mel && !bass && party == 1u);

    power_cycle();
    check("kept over a power-off: slot 0's song read from the flash again", kid_song_there(si) &&
          !strcmp(kid_song(si)->name, "AMAZING GRACE") && kid_song(si)->pick == 4);
    ks_decode(si);
    check("... and its notes", ks.n == NGRACE && ks.key[NGRACE - 1u] == 74u - 53u && ks.at[ks.n] == 88u);

    kid.f_song = KID_NSONGS - 1u;                                 /* (the last old song) */
    press(B_SEQ);
    run_ms(300);
    k = kid.f_song;
    press(B_SEQ);
    run_ms(300);
    check("SEQ: after the old songs the uploaded one, then TWINKLE", k == si && kid.f_song == 0);

    {   /* records that would not play */
        static const struct { const char *what; uint32_t at, v; } BAD[] = {
            {"not a record", 0, 'X'}, {"another version", 2, 2}, {"a key above G5", KU_NOTE + 2u, 27},
            {"a note with no length", KU_NOTE + 3u, 0}, {"no notes", 7, 0}, {"too many notes", 7, KS_MAXN + 1u},
            {"a 4/4 beat on bars of 12", 4, KB_DANCE}, {"a pickup of a whole bar", 6, 12}, {"a bar of 10", 5, 10},
            {"a tempo of 20", 3, 20}, {"a lower-case name", 8, 'a'}, {"no name", 8, 0}, {"a chord root of 13", KU_CH, 13}};
        uint32_t b, refused = 0;
        w = web_flash_writes_count();
        for (b = 0; b < sizeof BAD / sizeof BAD[0]; b++) {
            grace();
            rec[BAD[b].at] = (uint8_t)BAD[b].v;
            if (kid_usong_put(1, rec) == 1u)
                refused++;
            else
                printf("  not refused: %s\n", BAD[b].what);
        }
        {   /* 33 bars long; all rests */
            static uint8_t nt[KS_MAXN][2];
            for (k = 0; k < 34u; k++) {
                nt[k][0] = 60;
                nt[k][1] = 12;
            }
            rec_make("LONG", 84, KB_WALTZ, 12, 0, nt, 34, GRACE_CH, 0);
            refused += kid_usong_put(1, rec) == 1u;
            for (k = 0; k < 4u; k++)
                nt[k][0] = 0xFF;
            rec_make("QUIET", 84, KB_WALTZ, 12, 0, nt, 4, GRACE_CH, 0);
            refused += kid_usong_put(1, rec) == 1u;
            rec_make("SLOT", 84, KB_WALTZ, 12, 0, GRACE, 2, GRACE_CH, 0);
            refused += kid_usong_put(KU_SLOTS, rec) == 1u;
        }
        snprintf(what, sizeof what, "records that would not play refused (%u of %u), nothing written",
                 refused, (uint32_t)(sizeof BAD / sizeof BAD[0]) + 3u);
        check(what, refused == sizeof BAD / sizeof BAD[0] + 3u && web_flash_writes_count() == w && !kid_song_there(si + 1u));
    }

    {   /* a 4/4 song in the last slot: the first kept */
        static const uint8_t NT[][2] = {{60, 4}, {64, 4}, {67, 4}, {72, 4}, {0xFF, 8}, {67, 8}};
        static const uint8_t CH[2] = {1, 8};
        rec_make("UP AND DOWN", 120, KB_DANCE, 16, 0, NT, 6, CH, 2);
        check("a 4/4 song into slot 11: saved, chosen", kid_usong_put(KU_SLOTS - 1u, rec) == 0 &&
              kid.f_song == KID_NALL - 1u && kid_song(KID_NALL - 1u)->bar == 16);
        power_cycle();
        check("... slot 0 as it was, both read back after a power-off", kid_song_there(si) && kid_song_there(KID_NALL - 1u) &&
              !strcmp(kid_song(si)->name, "AMAZING GRACE") && !strcmp(kid_song(KID_NALL - 1u)->name, "UP AND DOWN"));
        check("SEQ: slot 0, then slot 11 (the empty ones skipped)", kid_song_next(KID_NSONGS - 1u) == si &&
              kid_song_next(si) == KID_NALL - 1u && kid_song_next(KID_NALL - 1u) == 0u);
    }

    {   /* a torn save: the copy it was writing has no commit record */
        uint32_t cur = st_sector(OBJ_KSONGS, 0), oth = st_sector(OBJ_KSONGS, 1);
        st_hdr_t a, b;
        int va = st_head(OBJ_KSONGS, 0, &a) == 0, vb = st_head(OBJ_KSONGS, 1, &b) == 0;
        if (va && vb && b.seq - a.seq < 0x80000000u) {
            uint32_t t = cur;
            cur = oth;
            oth = t;
        }
        check("the bank: both copies saved (A/B)", va && vb);
        nor[cur] = 0;                                             /* (the newest copy's commit record broken) */
        power_cycle();
        check("a torn save: the bank before it (slot 0 there, slot 11 not yet)", kid_song_there(si) &&
              !kid_song_there(KID_NALL - 1u));
        (void)oth;
    }

    kid.f_song = (uint8_t)si;
    w = web_flash_writes_count();
    check("slot 0 emptied while it is chosen: saved, TWINKLE chosen", kid_usong_put(0, 0) == 0 &&
          web_flash_writes_count() > w && !kid_song_there(si) && kid.f_song == 0);
    power_cycle();
    check("... gone after a power-off too", !kid_song_there(si) && kid_song_next(KID_NSONGS - 1u) == 0u);
    ks_decode(si);
    check("an empty slot decodes as TWINKLE (never a song of nothing)", ks.i == 0 && ks.n > 40u);

    printf(fails ? "kid usong: %d FAILED\n" : "kid usong: all ok\n", fails);
    return fails ? 1 : 0;
}
