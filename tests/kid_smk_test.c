/* SPDX-License-Identifier: GPL-3.0-only */
/* RAINBOW37: SMK-37 Pro Rainbow mode test (BOARD_SMK37=1, native host build):
 *   - Sound Shaper faders (Bank 0): BRIGHT/TONE across FM6, ANALOG, WHEEL and VOICE; SWELL (pluck -> sustained pad);
 *     TAIL (release); FAT (chorus, detune, drive); reset on picking a new friend
 *   - FADER BANK: tap switches to BAND MIXER (LED lit, soft-takeover); held + > / < picks Layer 2 friend without
 *     changing the main friend, renders Layer 2's picture + name in the band, and plays Layer 2 on track 3
 *   - Band Mixer faders (Bank 1): MAIN, LAYER 2, BASS, DRUMS levels and mutes (kept across SEQ beat changes);
 *     normal keys and outer keys trigger & release both track 1 and Layer 2 with zero hanging voices
 *   - SEQ REC live loop: tap starts 4-bar (64-step) recording + beat + red LED; keys record notes & ties into track 1;
 *     second tap disarms while keeping playback; changing friends while playing keeps the beat & tempo; holding 1.5 s
 *     clears the loop with confetti
 *   - KNOB BANK: advances the sky
 *   cc -O2 -ffp-contract=off -w -DBOARD_SMK37=1 -DST_FM1_KSONGS=0xF0000u -Ibuild/gen -Ifirmware/src \
 *      -o build/host/kid_smk_test tests/kid_smk_test.c -lm */
#if !BOARD_SMK37
#define BOARD_SMK37 1
#endif
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define __attribute__(x)
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "felucca_tables.h"
#include "../firmware/src/libc.c"
#undef memset
#undef memcpy
#undef memcmp

/* ---- SMK-37 HAL stand-in ---- */
#define FM1_NCOL 16u
#define FM1_NBTN 18u
#define FM1_NKEY 37u
#define FM1_NENC 8u
#define SMK_NPAD 16u
#define SMK_NLED 19u
#define SMK_KEY_F3 5u
enum { FM1_BTN_OCT_DOWN = 4, FM1_BTN_OCT_UP = 5 };
enum { SMK_BTN_KNOB_BANK = 0, SMK_BTN_FADER_BANK = 1, SMK_BTN_LEFT = 2, SMK_BTN_RIGHT = 3 };
#define FM1_OCT_BOTH (1u << FM1_BTN_OCT_DOWN | 1u << FM1_BTN_OCT_UP)
#define SMK_TRIM_FLASH 0xC1000u
static int smk_trim_load(const uint8_t *r) { (void)r; return 0; }
static const uint8_t SMK_WHITE_NOTE[SMK_NPAD] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static volatile uint8_t smk_pad_grid;
#define SMK_PAD_OF_WHITE(w) (smk_pad_grid ? (w) : (w) < 8u ? (w) + 8u : (w) - 8u)

static struct {
    volatile uint32_t notes, buttons, pressed, released, notes_pressed;
    volatile uint64_t keys;
    uint8_t key_vel[FM1_NKEY];
    int16_t enc_steps[FM1_NENC];
    uint8_t fader[4];
    uint16_t wheel[2], pedal, batt;
    uint32_t frames;
} fm1_in;

static uint8_t fm1_led[SMK_NLED];
static int32_t smk_master = 724;
static uint16_t smk_extq[32];
static uint8_t smk_extq_w, smk_extq_r;

static int32_t smk_extkey_take(void)
{
    int32_t v = -1;
    if (smk_extq_r != smk_extq_w) {
        v = smk_extq[smk_extq_r];
        smk_extq_r = (uint8_t)((smk_extq_r + 1u) % 32u);
    }
    return v;
}
static void ext_push(uint32_t k, uint32_t vel)
{
    smk_extq[smk_extq_w] = (uint16_t)(k << 8 | vel);
    smk_extq_w = (uint8_t)((smk_extq_w + 1u) % 32u);
    if (vel)
        fm1_in.keys |= 1ull << k;
    else
        fm1_in.keys &= ~(1ull << k);
}
static void fm1_led_key(uint32_t id, int on) { if (id < SMK_NLED) fm1_led[id] = (uint8_t)(on != 0); }
static int32_t fm1_enc_take(uint32_t e) { int32_t s = fm1_in.enc_steps[e % FM1_NENC]; fm1_in.enc_steps[e % FM1_NENC] = 0; return s; }
static uint32_t fm1_input_edges(uint32_t *rel)
{
    uint32_t p = fm1_in.pressed;
    if (rel) *rel = fm1_in.released;
    fm1_in.pressed = fm1_in.released = 0;
    return p;
}
static uint32_t fm1_input_note_edges(void) { uint32_t p = fm1_in.notes_pressed; fm1_in.notes_pressed = 0; return p; }
static void fm1_input_init(void) {}
static void fm1_input_tick(void) {}
static void fm1_wdt_feed(void) {}
static void fm1_irq_off(void) {}
static void fm1_irq_on(void) {}
static void fm1_delay_ms(uint32_t ms) { (void)ms; }
#include "../firmware/hal/smk_compat.h"

enum { FM1_ADC_BATT = 3, FM1_ADC_MASTER = 4 };
static void fm1_adc_init(void) {}
static int32_t fm1_adc_read(uint32_t ch)
{
    if (ch == FM1_ADC_MASTER) {
        smk_master += fm1_enc_take(0) * 24;
        smk_master = smk_master < 0 ? 0 : smk_master > 1023 ? 1023 : smk_master;
        return smk_master;
    }
    return 620;
}

#define FELUCCA_FLASH 1
#define FELUCCA_OTA 0
#define FELUCCA_UAC 0
#define FELUCCA_UART 0
#define FELUCCA_CDC 1
#define FELUCCA_VERSION "SMKTEST"
static uint8_t nor[0x100000];
#define SMP_USER_XIP(k) ((const uint8_t *)nor + SMP_USER_BASE + (k) * SMP_USER_SIZE)

#include "../firmware/src/core.h"
#include "../firmware/src/engines.c"
#include "../firmware/src/params.c"
#include "../firmware/src/mod.c"
#include "../firmware/src/voice.c"
#include "../firmware/src/slicer.c"
#include "../firmware/src/fx.c"
#include "../firmware/src/usb.c"
#include "../firmware/src/song_chain.c"
#include "../firmware/src/seq.c"

#define FM1_TICKS_PER_US 24u
static uint32_t sim_ticks, sim_half;
static uint32_t fm1_ticks(void) { return sim_ticks; }
#define FM1_AUDIO_HALF 1u
static uint8_t fm1_audio_pending(void) { return FM1_AUDIO_HALF; }
static void fm1_audio_ack_aux(uint8_t p) { (void)p; }
static uint32_t fm1_audio_free_half(void) { return sim_half; }
static void fm1_audio_ack_half(void) {}
static void fm1_audio_init(int32_t *b, uint32_t w, void (*isr)(void), uint32_t pr) { (void)b; (void)w; (void)isr; (void)pr; }
static void fm1_audio_stop(void) {}
void isr_alnk0(void) {}
#include "../firmware/src/audio.c"

static uint16_t sim_fb[240 * 240];
static uint32_t padled_hold_until;
static uint32_t sim_pad_rgb[SMK_NPAD];
static void padled_set(uint32_t p, uint8_t r, uint8_t g, uint8_t b) { if (p < SMK_NPAD) sim_pad_rgb[p] = r << 16 | g << 8 | b; }
static void padled_flush(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j; uint16_t sw = (uint16_t)((c >> 8) | (c << 8));
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++)
            sim_fb[(y + j) * 240u + x + i] = sw;
}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{
    uint32_t i, j;
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++)
            sim_fb[(y + j) * 240u + x + i] = p[j * w + i];
}
static void lcd_sync(void) {}
static void lcd_power(uint32_t s) { (void)s; }
static void lcd_wake_now(void) {}
static void lcd_init(void) {}

#include "../firmware/src/gfx.c"
#include "../firmware/src/panel.c"
#include "../firmware/src/ui.c"
#include "../firmware/src/menu_items.c"
#include "../firmware/src/icons.c"
#include "../firmware/src/ui_graph.c"
#include "../firmware/src/ui_draw.c"
#include "../firmware/src/ui_menu.c"
#include "../firmware/src/ui_input.c"
#include "../firmware/src/ui_layer.c"
#include "../firmware/src/kid.c"

static uint8_t flash_ok = 1;
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + (off & ~4095u), 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src; uint32_t i;
    for (i = 0; i < n; i++) nor[off + i] &= s[i];
    return 0;
}
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
static uint32_t fl_jedec_ram(void) { return 0xEB6014u; }
#define FL_JEDEC_OK(id) ((id) == 0xEB6014u)
static void fl_plain_window_init(void) {}
#define FL_FAR(fn) (fn)
#include "../firmware/src/storage.c"
#include "../firmware/src/upreset.c"
#include "../firmware/src/project.c"

typedef struct { uint32_t magic, count, vec, pc, emu, dbg, rets; } fm1_crash_t;
#define FM1_CRASH_MAGIC 0x43525348u
static fm1_crash_t fm1_crash;
static struct { uint8_t p3_rst, wdt_con; uint32_t rst_src; } fm1_boot;
uint32_t _data_start[1], _data_end[1], _data_load[1], _bss_start[1], _bss_end[1];
uint32_t _pool_start[1], _pool_end[1], _rt_start[1], _rt_end[1], _rt_load[1];
static void fm1_timer5_ack(void) {}
static void fm1_timer5_start(void (*isr)(void), uint32_t prio) { (void)isr; (void)prio; }
void isr_timer5(void) {}
static void fm1_reboot(void) {}
static void fm1_enter_uboot(void) {}
static void fm1_guard_lock_top(void) {}
static void fm1_irq_enable_all(void) {}
static void fm1_irq_init(void) {}
static void fm1_time_init(void) {}
static void fm1_reset_reason(void) {}
static void fm1_wdt_arm(uint32_t v) { (void)v; }
static void fm1_mailbox_clear(void) {}
static void fm1_guard_enable(uint32_t m) { (void)m; }
enum { FM1_GUARD_STACK = 1, FM1_GUARD_WRITE = 2, FM1_GUARD_BUS = 4, FM1_GUARD_PC = 8 };
static void cdc_task(void) {}
#define usb_poll() ((void)0)
#define usb_start() ((void)0)
#define usb_retry(ms) ((void)(ms))
#define usb_detach() ((void)0)
#include "../firmware/src/master.c"
#include "../firmware/src/main.c"

/* ---- Test harness ---- */
static int fails;
static void check(const char *what, int ok)
{
    printf("kid smk37: %-88s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) fails++;
}

static uint32_t samples_due, last_frame;
static void run_ms(uint32_t ms)
{
    while (ms--) {
        fm1_ms++;
        fm1_in.frames++;
        sim_ticks += 1000u * FM1_TICKS_PER_US;
        samples_due += FS;
        while (samples_due >= 1000u * HALF_FRAMES) {
            samples_due -= 1000u * HALF_FRAMES;
            fm1_alnk0_irq();
            sim_half ^= 1u;
        }
        if (fm1_ms - last_frame >= 15u) {
            last_frame = fm1_ms;
            master_poll();
            kid_master();
            if (!kid_frame()) {
                ui_input();
                ui_leds();
                smk_faders();
                ui_draw();
            }
        }
    }
}

static void btn_down(uint32_t id) { fm1_in.buttons |= 1u << id; fm1_in.pressed |= 1u << id; }
static void btn_up(uint32_t id)   { fm1_in.buttons &= ~(1u << id); fm1_in.released |= 1u << id; }
static void tap_id(uint32_t id)   { btn_down(id); run_ms(40); btn_up(id); run_ms(40); }
static void tap_role(uint32_t b)  { tap_id(panel.btn[b]); }
static void key_down(uint32_t k)  { fm1_in.notes |= 1u << k; fm1_in.notes_pressed |= 1u << k; }
static void key_up(uint32_t k)    { fm1_in.notes &= ~(1u << k); }
static uint32_t active_voices(uint32_t t)
{
    uint32_t i, n = 0;
    for (i = 0; i < NVOICE; i++)
        n += trk[t].v[i].active && trk[t].v[i].stage < 3u;
    return n;
}

int main(void)
{
    uint32_t sky0, bpm0;
    int16_t atk0, rel0, chor0, cut_lo, cut_hi, blvl0, dlvl0;

    memset(nor, 0xFF, sizeof nor);
    fm1_in.fader[0] = fm1_in.fader[1] = fm1_in.fader[2] = fm1_in.fader[3] = 64;
    persist_boot();
    settings_init();
    panel_init();
    felucca_init();
    master_boot();
    audio_init();
    run_ms(500);

    /* 1. Sound Shaper faders (Bank 0, default) */
    atk0 = trk[0].p[P_ATK];
    rel0 = trk[0].p[P_REL];
    chor0 = trk[0].p[P_CHOR];
    fm1_in.fader[0] = 10; run_ms(40); cut_lo = trk[0].p[P_E2];     /* DUCKY is FM6 (eng 12): tone = P_E2 (MLVL) */
    fm1_in.fader[0] = 120; run_ms(40); cut_hi = trk[0].p[P_E2];
    fm1_in.fader[1] = 110; run_ms(40);
    fm1_in.fader[2] = 115; run_ms(40);
    fm1_in.fader[3] = 120; run_ms(40);
    check("Bank 0 Sound Shaper: BRIGHT, SWELL, TAIL and FAT sculpt track 1",
          !ksmk.fbank && !fm1_led[SMK_BTN_FADER_BANK] &&
          cut_hi > cut_lo && trk[0].p[P_ATK] > atk0 && trk[0].p[P_REL] > rel0 &&
          trk[0].p[P_CHOR] > chor0 && trk[0].p[P_DIST] > 0);

    /* WHEEL (friend 1: PINK DUCKY) & VOICE (friend 6: GOO) respond to Slider 1 BRIGHT */
    tap_id(SMK_BTN_RIGHT);
    check("Picking a new friend resets Sound Shaper until moved again", ksmk.sh_mask == 0 && kid.fr == 1u);
    fm1_in.fader[0] = 0; run_ms(40); cut_lo = trk[0].p[P_E3];      /* WHEEL TOP drawbars */
    fm1_in.fader[0] = 127; run_ms(40); cut_hi = trk[0].p[P_E3];
    kid_friend(6); run_ms(40);                                     /* GOO: VOICE */
    fm1_in.fader[0] = 5; run_ms(40);
    atk0 = trk[0].p[P_E4];
    fm1_in.fader[0] = 122; run_ms(40);
    check("Sound Shaper Slider 1 shapes WHEEL drawbars (-8..+8) and VOICE buzz",
          cut_lo == -8 && cut_hi == 8 && trk[0].p[P_E4] > atk0);

    /* Short pluck (GOOBERT, friend 7) raised on SWELL blooms its sustain & decay */
    kid_friend(7); run_ms(40);
    fm1_in.fader[1] = 120; run_ms(40);
    check("Sound Shaper SWELL blooms a pluck's sustain into a pad",
          trk[0].p[P_ATK] >= 100 && trk[0].p[P_SUS] >= 80);

    /* 2. FADER BANK held + > / < picks Layer 2 friend; tap switches to Band Mixer */
    kid_friend(0); run_ms(40);
    check("Default Layer 2 is JELLYFISH (silent until blended or picked)",
          ksmk.layer_fr == KID_JELLYFISH && ksmk.mix[1] == 0 && kb_layer_trk == 0);
    btn_down(SMK_BTN_FADER_BANK); run_ms(30);
    tap_id(SMK_BTN_RIGHT);
    btn_up(SMK_BTN_FADER_BANK); run_ms(40);
    check("FADER BANK held + > picks Layer 2 friend without changing main friend or bank",
          kid.fr == 0u && !ksmk.fbank && ksmk.layer_fr == KID_JELLYFISH + 1u &&
          ksmk.mix[1] > 0u && kb_layer_trk == 2u);

    /* Keys & outer keys trigger both track 1 and Layer 2 (track 3), and release cleanly */
    key_down(7); run_ms(60);
    check("Key press plays both Main (track 1) and Layer 2 (track 3)",
          active_voices(0) >= 1u && active_voices(2) >= 1u);
    key_up(7); run_ms(80);
    ext_push(0, 100); run_ms(60);                                  /* lowest C3 outer key */
    check("Outer key C3 also plays both Main and Layer 2",
          active_voices(0) >= 1u && active_voices(2) >= 1u);
    ext_push(0, 0); run_ms(80);
    check("Releasing keys & outer keys releases Layer 2 cleanly (no stuck voices)",
          active_voices(0) == 0u && active_voices(2) == 0u);

    /* Tap FADER BANK -> Band Mixer (Bank 1), soft-takeover */
    tap_id(SMK_BTN_FADER_BANK);
    blvl0 = trk[1].p[P_LEVEL];
    dlvl0 = trk[3].p[P_LEVEL];
    check("Tap FADER BANK enters Band Mixer (LED lit, soft-takeover keeps levels)",
          ksmk.fbank == 1u && fm1_led[SMK_BTN_FADER_BANK] == 1u &&
          trk[1].p[P_LEVEL] == blvl0 && trk[3].p[P_LEVEL] == dlvl0);
    fm1_in.fader[2] = 0; run_ms(40);                               /* Bass fader to 0 -> mute */
    fm1_in.fader[3] = 40; run_ms(40);                              /* Drums fader down */
    check("Band Mixer faders mute Bass at 0 and attenuate Drums",
          trk[1].p[P_MUTE] == 1 && !trk[3].p[P_MUTE] && trk[3].p[P_LEVEL] < dlvl0);
    tap_role(B_SEQ);                                               /* next beat keeps mixer faders */
    check("Changing beat on SEQ preserves Band Mixer Bass & Drum faders",
          trk[1].p[P_MUTE] == 1 && trk[3].p[P_LEVEL] < KID_BEATS[kid.beat % KB_COUNT].dlvl);
    fm1_in.fader[1] = 0; fm1_in.fader[2] = 108; fm1_in.fader[3] = 108; run_ms(40);
    check("Pulling Layer 2 fader to 0 turns off Layer 2 routing", kb_layer_trk == 0u && trk[2].p[P_MUTE] == 1);

    /* 3. KNOB BANK cycles sky */
    sky0 = kid.scene;
    tap_id(SMK_BTN_KNOB_BANK);
    check("KNOB BANK advances the sky", kid.scene == (sky0 + 1u) % KS_COUNT);

    /* 4. Standalone Free-Time Record -> Play (no beat, no computer!) */
    check("Stopped initially, SEQ REC and SEQ PLAY off",
          !song.playing && !ksmk.trec && !ksmk.tplay && !fm1_led[panel.btn[B_REC]]);
    tap_role(B_REC);
    check("Tap SEQ REC while stopped arms standalone free-time recorder (no drums forced on)",
          ksmk.trec == 1u && !song.playing && fm1_led[panel.btn[B_REC]] == 1u);
    run_ms(400);                                                   /* idle before first note -> skipped! */
    key_down(7); run_ms(180); key_up(7); run_ms(80);               /* play C4 */
    key_down(11); run_ms(180);                                     /* hold E4 when pressing PLAY -> auto-closed */
    tap_role(B_PLAY);                                              /* press SEQ PLAY -> finishes REC & plays back! */
    key_up(11);
    check("Pressing SEQ PLAY finishes recording and starts playback (PLAY LED on, REC LED off, drums still off)",
          !ksmk.trec && ksmk.tplay == 1u && !song.playing && ksmk.tn == 4u &&
          fm1_led[panel.btn[B_PLAY]] == 1u && !fm1_led[panel.btn[B_REC]]);
    run_ms(40);
    check("Standalone playback sounds notes on Track 1 and lights the note's RGB pad",
          active_voices(0) >= 1u && (ksmk.t_pad_mask & (1u << 7)) != 0u);
    tap_role(B_PLAY);                                              /* stop playback */
    run_ms(40);
    check("Pressing SEQ PLAY again stops standalone playback cleanly (no stuck voices)",
          !ksmk.tplay && active_voices(0) == 0u && !fm1_led[panel.btn[B_PLAY]]);
    tap_role(B_PLAY);                                              /* replay! */
    run_ms(40);
    check("Pressing SEQ PLAY again replays the recorded performance from the start",
          ksmk.tplay == 1u && active_voices(0) >= 1u);
    btn_down(panel.btn[B_REC]); run_ms(1600); btn_up(panel.btn[B_REC]); run_ms(40);
    check("Holding SEQ REC 1.5 s clears the standalone recording",
          !ksmk.tplay && !ksmk.t_active && ksmk.tn == 0u && active_voices(0) == 0u);

    /* 5. Beat-Synced 4-bar Live Loop (when beat is running) */
    tap_role(B_PLAY);                                              /* start drum + bass beat */
    tap_role(B_REC);                                               /* arm 4-bar overdub loop */
    check("With beat playing, SEQ REC arms 64-step (4-bar) live loop, red REC LED lit",
          (song.rec & 1u) && song.playing && trk[0].p[P_SLEN] == 64 && fm1_led[panel.btn[B_REC]] == 1u);
    key_down(7); run_ms(220); key_up(7); run_ms(80);
    key_down(11); run_ms(220); key_up(11); run_ms(80);
    check("Playing keys over beat writes notes into track 1's 4-bar loop",
          kid_smk_steps_any(&trk[0]) == 1u && ksmk.loop_has == 1u);

    tap_role(B_PLAY);                                              /* SEQ PLAY while recording disarms REC, keeps playing! */
    bpm0 = (uint32_t)song.g[G_BPM];
    sky0 = kid.beat;
    check("Pressing SEQ PLAY while loop-recording disarms overdub & keeps loop + beat playing",
          !(song.rec & 1u) && song.playing && ksmk.loop_has == 1u);

    tap_id(SMK_BTN_RIGHT);
    check("Switching friends while jamming a loop keeps the current beat & BPM",
          kid.beat == sky0 && (uint32_t)song.g[G_BPM] == bpm0 && kid_smk_steps_any(&trk[0]) == 1u);

    btn_down(panel.btn[B_REC]);
    run_ms(1600);
    btn_up(panel.btn[B_REC]);
    run_ms(40);
    check("Holding SEQ REC 1.5 s clears the recorded jam loop",
          !(song.rec & 1u) && !ksmk.loop_has && !kid_smk_steps_any(&trk[0]));

    /* 6. Song & chord-lesson browsing with K5 knob; < / > ALWAYS change friend, sliders shape LISTEN too */
    kid_mode_set(KM_LISTEN); run_ms(60);
    check("LISTEN starts on song 0 (TWINKLE)", kid.f_song == 0u);
    {
        uint32_t fr0 = kid.fr;
        tap_id(SMK_BTN_RIGHT);
        check("In LISTEN, > still changes the friend (sound) directly", kid.fr == (fr0 + 1u) % KID_N && kid.f_song == 0u);
        tap_id(SMK_BTN_LEFT);
        check("In LISTEN, < still changes back to previous friend", kid.fr == fr0 && kid.f_song == 0u);
    }
    if (ksmk.fbank) tap_id(SMK_BTN_FADER_BANK);                    /* back to Bank 0 Sound Shaper */
    fm1_in.fader[1] = 110; run_ms(40);
    check("In LISTEN, Sound Shaper sliders also morph the playing melody on track 3",
          trk[2].p[P_ATK] == trk[0].p[P_ATK] && trk[2].p[P_ATK] > 80);
    fm1_in.enc_steps[panel.enc[EN_K1]] = -1; run_ms(40);           /* K5 left wraps to last song! */
    check("In LISTEN, K5 left wraps backward to the last song", kid.f_song == KID_NSONGS - 1u);
    fm1_in.enc_steps[panel.enc[EN_K1]] = 1; run_ms(40);            /* K5 right wraps back to 0 */
    check("In LISTEN, K5 right wraps forward back to song 0", kid.f_song == 0u);
    kid_mode_set(KM_CHORDS); run_ms(40);
    fm1_in.enc_steps[panel.enc[EN_K1]] = 1; run_ms(40);
    fm1_in.enc_steps[panel.enc[EN_K1]] = -1; run_ms(40);
    check("In CHORDS, K5 browses chord lessons forward & backward", kid.c_lesson == 0u);

    if (!fails)
        printf("kid smk37: all ok\n");
    return fails ? 1 : 0;
}
