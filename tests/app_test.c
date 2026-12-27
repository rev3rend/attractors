/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 R. Luke DuBois */
/* Host test of Attractors (firmware/app/, docs/SPEC.md) on the host platform (tests/host_platform.h):
 *   screens  every page and the SAVE screen drawn, lazy, redrawn after app_redraw, the layout lint at the widest
 *            values (PNGs in build/shots/)
 *   controls the controls table's main rows: pages, views, HOLD, RUN / FREEZE, MIDI NOTES, SEARCH, OCT, PRESETS,
 *            knobs and coefficients, their LEDs and CCs
 *   storage  the settings (SAVE held, power cycle), user presets (the SAVE screen), another app's record, damage,
 *            no flash
 *   sound    the pitches of a known state, the gate (attack without a click, silence after the release), HOLD, MIDI
 *            notes in and channels, MIDI_LOST, app_audio_stop, the steps' rate, freeze, sync to MIDI clock, DEPTH
 *   MIDI out every note-on its note-off, CCs, Program Change in
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/app_test tests/app_test.c -lm */
#include "host_platform.h"
#include <math.h>

static int failed;
static void check(const char *what, int ok)
{
    printf("%-66s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

/* ---------------------------------------------------------------- helpers --- */
#define SECS 1u
static int32_t buf[2u * (FS * SECS + CTL)];       /* (+ a block: renders go in whole blocks of CTL) */

static uint32_t ink_rows(uint32_t y0, uint32_t y1)   /* rows in y0..y1 with anything but the background */
{
    uint32_t x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = 0; x < 240u; x++)
            if (host_fb[y * 240u + x] != T_BG) {
                n++;
                break;
            }
    return n;
}

static void press(uint32_t b)                    /* a tap */
{
    host_press(b, 1);
    host_frame();
    host_press(b, 0);
    host_frame();
}

static void render(uint32_t frames) { host_render(buf, frames); }

static double rms(const int32_t *b, uint32_t frames)   /* both channels */
{
    double e = 0;
    uint32_t i;
    for (i = 0; i < 2u * frames; i++)
        e += (double)b[i] * b[i];
    return sqrt(e / (2.0 * frames));
}

static int32_t peak(const int32_t *b, uint32_t frames)
{
    int32_t m = 0;
    uint32_t i;
    for (i = 0; i < 2u * frames; i++)
        m = abs(b[i]) > m ? abs(b[i]) : m;
    return m;
}

static int32_t max_step(const int32_t *b, uint32_t frames)   /* the largest jump between two samples: a click */
{
    int32_t m = 0;
    uint32_t i, c;
    for (c = 0; c < 2u; c++)
        for (i = 1; i < frames; i++)
            m = abs(b[2u * i + c] - b[2u * (i - 1u) + c]) > m ? abs(b[2u * i + c] - b[2u * (i - 1u) + c]) : m;
    return m;
}

static double goertzel(const int32_t *b, uint32_t frames, uint32_t ch, double f)   /* magnitude at f, normalised */
{
    double w = 2.0 * M_PI * f / FS, c = 2.0 * cos(w), s0, s1 = 0, s2 = 0;
    uint32_t i;
    for (i = 0; i < frames; i++) {
        s0 = b[2u * i + ch] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) / (frames / 2.0);
}

static void drain_out(void)
{
    uint32_t pkt;
    while (host_midi_out(&pkt))
        ;
}

/* the energy above fc against the whole, in dB (an 8-pole Butterworth high-pass; the first 4096 frames left out) */
static double hf_db(const int32_t *x, uint32_t frames, double fc)
{
    static const double q[4] = {0.5098, 0.6013, 0.9000, 2.5629};
    double w = tan(M_PI * fc / FS), e = 0, t = 0, z[4][2] = {{0}};
    uint32_t i;
    int s;
    for (i = 0; i < frames; i++) {
        double v = x[2u * i], in = v;
        for (s = 0; s < 4; s++) {                /* (a high-pass biquad a pole pair, transposed direct form II) */
            double k = 1.0 / (1.0 + w / q[s] + w * w), a0 = k, a1 = -2.0 * k, b1 = 2.0 * (w * w - 1.0) * k,
                   b2 = (1.0 - w / q[s] + w * w) * k, y = a0 * v + z[s][0];
            z[s][0] = a1 * v - b1 * y + z[s][1];
            z[s][1] = a0 * v - b2 * y;
            v = y;
        }
        if (i >= 4096u) {
            e += v * v;
            t += in * in;
        }
    }
    return 10.0 * log10(e / (t + 1e-9) + 1e-30);
}

static double d2_max(const int32_t *b, uint32_t frames)   /* the largest second difference (left): a step's mark */
{
    double m = 0, d;
    uint32_t i;
    for (i = 2; i < frames; i++) {
        d = fabs((double)b[2u * i] - 2.0 * b[2u * (i - 1u)] + b[2u * (i - 2u)]);
        m = d > m ? d : m;
    }
    return m;
}

static void quiet(void)                          /* nothing held, silence, the notes stack empty */
{
    fm1_in.notes = 0;
    prm[P_HOLD] = 0;
    app_audio_stop();
    render(1024);
    drain_out();
}

static void set_coefs(int a, int b, int c, int d, int e)
{
    coef_m[0] = (int16_t)a;
    coef_m[1] = (int16_t)b;
    coef_m[2] = (int16_t)c;
    coef_m[3] = (int16_t)d;
    coef_m[4] = (int16_t)e;
    snd.reset_req = 1;
}

/* ---------------------------------------------------------------- screens --- */
static void screens(void)
{
    uint32_t p, i;
    host_boot();
    host_frame();
    check("boot: the top bar drawn", ink_rows(0, 22) > 10u);
    check("boot: HOME's footer: the four knobs", ink_rows(198, 240) > 10u);
    {   /* the large face is sparse (tools/gen_aa_font.py L_CHARS): the name must be drawable in it */
        const char *c = APP_NAME;
        int all = 1;
        for (; *c; c++)
            all &= glyph_at(&AF_L, (uint8_t)*c) >= 0;
        check("APP_NAME: every character in the large font", all);
    }
    for (i = 0; i < 4u; i++)                     /* four seconds: the attractor steps (F01, 12 steps/s) */
        render(FS / CTL * CTL);
    host_frame();
    check("the attractor stepped: the trail drawn in the view", hist_n > 40u && ink_rows(40, 196) > 40u);
    host_png("build/shots/home.png");
    prm[P_VIEW] = 1;                             /* XY: no spin; frozen: nothing moves */
    prm[P_RUN] = 0;
    host_frame();
    host_frame();
    check("lazy: nothing changed, nothing sent to the panel", host_blits == 0u);
    prm[P_RUN] = 1;
    render(4096);
    host_frame();
    check("new states: the view redrawn", host_blits > 0u);
    host_png("build/shots/home_xy.png");
    for (p = 1; p < NPAGES; p++) {               /* every page by SELECT */
        char path[64];
        host_turn(EN_SELECT, 1);
        host_frame();
        check(PAGE_NAME[p], ui.page == p && ink_rows(40, 60) > 6u);
        snprintf(path, sizeof path, "build/shots/page_%02u.png", p);
        host_png(path);
    }
    host_turn(EN_SELECT, 3);                     /* WAVE, the last page: SELECT moves its window first */
    host_frame();
    check("WAVE: SELECT moves the window of four (H13-H16)", ui.page == PG_WAVE && wave_win == 3u);
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT past WAVE's last window: HOME", ui.page == PG_HOME);
    wave_win = 0;

    memset(host_fb, 0, sizeof host_fb);          /* the platform drew over the screen (UBOOT countdown) */
    app_redraw = 1;
    host_frame();
    check("app_redraw: the whole screen drawn again", ink_rows(0, 22) > 10u && ink_rows(198, 240) > 10u && !app_redraw);

    /* the widest values: every setting at its longest text, every page, long messages */
    for (i = 0; i < NPRM; i++)
        if (i != P_PRESET && i != P_VIEW && i != P_RUN)
            prm[i] = PRM[i].max;
    prm[P_RATE] = 85;                            /* "158/S" is wider than "500/S"? both drawn below */
    for (i = 0; i < NCOEF; i++)
        coef_m[i] = -1888;
    prm[P_PRESET] = PRE_USER + 31u;
    host_clipped = 0;
    for (p = 0; p < NPAGES; p++) {
        ui.page = (uint8_t)p;
        prm[P_RATE] = (uint8_t)(p & 1u ? 100u : 85u);
        prm[P_REL] = (uint8_t)(p & 1u ? 100u : 74u);
        prm[P_ATK] = (uint8_t)(p & 1u ? 100u : 74u);
        prm[P_LRATE] = (uint8_t)(p & 1u ? 100u : 26u);
        msg("SEARCH: NONE FOUND AT ALL");
        app_redraw = 1;
        host_frame();
    }
    prm[P_VIEW] = 0;
    ui.page = PG_HOME;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/widest_home.png");
    ui.page = PG_EDIT2;
    srch.lyap_m = -12345;
    srch.lyap_sig = ui.coef_sig;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/widest_edit2.png");
    ui.page = PG_SAVE;
    ui.save_slot = 30;
    users.used[29] = users.used[30] = 1;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/widest_save.png");
    users.used[29] = users.used[30] = 0;
    check("layout: nothing cut or outside its canvas, at the widest values", host_clipped == 0u);
    if (host_clipped)
        printf("  (%u, the last: %s)\n", host_clipped, host_clip_what);
    ui.page = PG_HOME;
}

/* ---------------------------------------------------------------- controls --- */
static void controls(void)
{
    uint32_t pkt, n, found;
    int16_t before[NCOEF];
    host_nor_erase();
    memset(&ui, 0, sizeof ui);
    host_boot();
    host_frame();
    drain_out();
    check("power-on (nothing stored): F01, HOME, running", prm[P_PRESET] == 0u && ui.page == PG_HOME && prm[P_RUN] == 1u);
    check("F01: tools/find_strange.py's first attractor", coef_m[0] == -894 && coef_m[4] == 1045);
    {   /* the values as shown: decimals padded right */
        char b[24];
        coef_show(b, AL_STRANGE, 4, 1045);
        check("shown: +1.045, +0.005, -0.050; 64 mHz as 0.064 HZ",
              !strcmp(b, "+1.045") && (coef_show(b, AL_STRANGE, 0, 5), !strcmp(b, "+0.005")) &&
              (coef_show(b, AL_STRANGE, 0, -50), !strcmp(b, "-0.050")) && (fix(b, 64, 1000, 3), !strcmp(b, "0.064")));
        coef_show(b, AL_LORENZ, 1, 2800);
        check("... LORENZ: RHO 28.00 (hundredths, no sign), DT 0.010, LOGISTIC R 3.700",
              !strcmp(b, "28.00") && (coef_show(b, AL_LORENZ, 3, 10), !strcmp(b, "0.010")) &&
              (coef_show(b, AL_LOGISTIC, 0, 3700), !strcmp(b, "3.700")));
    }

    prm[P_VIEW] = 0;
    press(B_HOME);
    check("HOME on HOME: the next view (XY)", prm[P_VIEW] == 1u);
    press(B_HOME);
    press(B_HOME);
    press(B_HOME);
    check("... and round to 3D", prm[P_VIEW] == 0u);
    press(B_EDIT);
    check("EDIT: the coefficients", ui.page == PG_EDIT && host_led[panel.btn[B_EDIT]]);
    press(B_EDIT);
    check("EDIT again: EDIT 2", ui.page == PG_EDIT2);
    press(B_SCL);
    press(B_ENV);
    check("SCL, ENV jump to theirs", ui.page == PG_ENV && host_led[panel.btn[B_ENV]] && !host_led[panel.btn[B_SCL]]);
    press(B_GLO);
    check("GLO: CLOCK", ui.page == PG_CLOCK);
    press(B_GLO);
    press(B_GLO);
    press(B_GLO);
    check("GLO again: MIDI, NOTES OUT, OUTPUT", ui.page == PG_OUT);
    press(B_GLO);
    check("... DISPLAY, GLO's LED still on", ui.page == PG_DISP && host_led[panel.btn[B_GLO]]);
    press(B_GLO);
    check("... and round to CLOCK", ui.page == PG_CLOCK);
    press(B_HOME);

    press(B_ARP);
    check("ARP: WAVE, its LED", ui.page == PG_WAVE && host_led[panel.btn[B_ARP]]);
    press(B_HOME);
    check("... HOME: its LED off", !host_led[panel.btn[B_ARP]]);
    render(CTL);
    drain_out();                                 /* (HOME on HOME before: the view's CC) */
    press(B_SEQ);
    render(CTL);                                 /* (CCs leave from the ISR: midi_out has one context) */
    check("SEQ: HOLD on, its LED, CC 64 sent", prm[P_HOLD] && host_led[panel.btn[B_SEQ]] && host_midi_out(&pkt) &&
                                                pkt == (0x0Bu | 0xB0u << 8 | 64u << 16 | 127u << 24));
    press(B_SEQ);
    drain_out();
    check("SEQ again: HOLD off", !prm[P_HOLD] && !host_led[panel.btn[B_SEQ]]);
    press(B_PLAY);
    check("PLAY: FREEZE (its LED off)", !prm[P_RUN] && !host_led[panel.btn[B_PLAY]]);
    n = hist_n;
    render(FS / 4u / CTL * CTL);
    check("frozen: no steps", hist_n == n);
    press(B_PLAY);
    render(FS / 4u / CTL * CTL);
    check("PLAY again: running, the steps go on", prm[P_RUN] && hist_n > n + 2u);
    press(B_OCTUP);
    check("OCT+: +1, its LED", prm[P_OCT] == 4u && host_led[panel.btn[B_OCTUP]]);
    press(B_OCTDN);
    press(B_OCTDN);
    check("OCT-: -1", prm[P_OCT] == 2u && host_led[panel.btn[B_OCTDN]]);
    press(B_OCTUP);
    render(CTL);
    drain_out();

    host_turn(EN_K2, -10);                       /* HOME KNOB 2: RANGE 60 -> 50 */
    host_frame();
    render(CTL);
    check("KNOB 2 on HOME: RANGE -10, said in the top bar", prm[P_RANGE] == 50u && msg_on());
    check("... and sent as CC 15", host_midi_out(&pkt) && ((pkt >> 16) & 0x7Fu) == 15u);
    drain_out();
    check("F01 changed: EDITED", edited());
    press(B_EDIT);
    host_turn(EN_K1, 25);                        /* A: -0.894 + 0.25 */
    host_frame();
    render(CTL);
    check("EDIT KNOB 1: coefficient A +0.25", coef_m[0] == -644);
    check("... sent as CC 108", host_midi_out(&pkt) && ((pkt >> 16) & 0x7Fu) == 108u);
    host_turn(EN_K1, 1000);
    host_frame();
    check("A clamped at +2.000", coef_m[0] == 2000);
    drain_out();
    press(B_HOME);

    host_turn(EN_PRESET, 1);
    host_frame();
    check("PRESETS: F02 loaded, not edited", prm[P_PRESET] == 1u && coef_m[0] == -902 && !edited());
    host_turn(EN_PRESET, -2);
    host_frame();
    check("PRESETS back past F01: the last (F60, a SPROTT)", prm[P_PRESET] == NFACT - 1u && prm[P_ALGO] == AL_SPROTT);
    host_turn(EN_PRESET, 1);
    host_frame();
    check("... and on, round to F01 (STRANGE)", prm[P_PRESET] == 0u && prm[P_ALGO] == AL_STRANGE);
    drain_out();
    host_turn(EN_ALGO, 1);
    host_frame();
    render(CTL);
    {
        uint32_t pkt, got = 0;
        while (host_midi_out(&pkt))
            got |= ((pkt >> 8) & 0xF0u) == 0xB0u && ((pkt >> 16) & 0x7Fu) == 81u && ((pkt >> 24) & 0x7Fu) == 16u;   /* (1 of 0..8) */
        check("ALGORITHM: LOGISTIC, R at its default 3.700, no preset, the name shown, CC 81 sent",
              prm[P_ALGO] == AL_LOGISTIC && coef_m[0] == 3700 && coef_m[1] == 0 && prm[P_PRESET] == PRE_NONE &&
              msg_on() && !strcmp(ui.msg, "LOGISTIC") && got);
    }
    host_turn(EN_ALGO, -5);
    host_frame();
    check("... back to STRANGE: its defaults (F01's coefficients)", prm[P_ALGO] == AL_STRANGE && coef_m[0] == -894 &&
          coef_m[4] == 1045);

    for (n = 0; n < NCOEF; n++)
        before[n] = coef_m[n];
    press(B_REC);
    for (n = 0; n < SEARCH_TRIES && srch.active; n++)
        host_frame();
    found = srch.result == 1 && memcmp(before, (const void *)coef_m, sizeof before) != 0;
    check("REC: SEARCH finds a chaotic attractor (L >= 0.05)", found && srch.lyap_m >= ALG[AL_STRANGE].ly_min);
    check("... no preset any more, FOUND shown", prm[P_PRESET] == PRE_NONE && msg_on() && !srch.active);
    {
        int ok = 0;
        check("... and its L is what EDIT 2 measures", attr_lyap_m(0, (const int16_t *)coef_m, &ok) == srch.lyap_m && ok);
    }
    press(B_REC);                                /* SEARCH, then a preset before it finds: the preset stays */
    host_midi(0xC0, 4, 0);
    render(256);
    for (n = 0; n < 40u; n++)
        host_frame();
    check("SEARCH, then Program Change 4: F05 stays (the search stopped)", prm[P_PRESET] == 4u && !srch.active &&
          coef_m[0] == 598);
    press(B_REC);
    host_turn(EN_ALGO, 1);
    for (n = 0; n < 40u; n++)
        host_frame();
    check("... SEARCH, then ALGORITHM: LOGISTIC's default stays", prm[P_ALGO] == AL_LOGISTIC && !srch.active &&
          coef_m[0] == 3700);
    algo_set(AL_STRANGE, 0);
    preset_apply(0);
    set_coefs(0, 0, 0, 0, 0);                    /* a fixed point: not chaotic */
    press(B_EDIT);
    press(B_EDIT);
    for (n = 0; n < 30u; n++)
        host_frame();
    check("EDIT 2: all zero measured as not chaotic", srch.lyap_sig == ui.coef_sig && srch.lyap_m <= 0);
    host_png("build/shots/edit2.png");
    press(B_HOME);
    preset_apply(0);
}

/* ---------------------------------------------------------------- storage --- */
static void power_cycle(void)                    /* the app's RAM gone, the flash kept */
{
    memset((void *)prm, 0, sizeof prm);
    memset((void *)coef_m, 0, sizeof coef_m);
    memset(&ui, 0, sizeof ui);
    memset(&users, 0, sizeof users);
    memset(&snd, 0, sizeof snd);
    memset(&codes, 0, sizeof codes);
    memset(sp_code, 0, sizeof sp_code);
    memset(&sp_main, 0, sizeof sp_main);
    memset(&sp_isr, 0, sizeof sp_isr);
    host_boot();
    host_frame();
}

static void hold_save(void)                      /* SAVE held 1 s: the settings */
{
    uint32_t i;
    host_press(B_SAVE, 1);
    for (i = 0; i < 70u; i++)
        host_frame();
    host_press(B_SAVE, 0);
    host_frame();
}

static void storage(void)
{
    uint32_t n;
    host_nor_erase();
    power_cycle();
    prm[P_RANGE] = 33;
    prm[P_TEMPO] = 99;
    coef_m[2] = 1234;
    hold_save();
    check("SAVE held: SETTINGS SAVED, not the SAVE screen", msg_on() && ui.page == PG_HOME && host_erases > 0u);
    power_cycle();
    check("power-on: the settings back", prm[P_RANGE] == 33u && prm[P_TEMPO] == 99u && coef_m[2] == 1234);

    preset_apply(4);                             /* F05 into user slot 3 */
    press(B_SAVE);
    check("SAVE tapped: the SAVE screen, its LED", ui.page == PG_SAVE && host_led[panel.btn[B_SAVE]]);
    host_png("build/shots/save.png");
    host_turn(EN_PRESET, 3);
    host_frame();
    press(B_SAVE);
    check("SAVE on its screen: U04 stored, the sound now from it", users.used[3] && prm[P_PRESET] == PRE_USER + 3u &&
                                                                        ui.page == PG_HOME);
    press(B_SAVE);
    press(B_PLAY);
    check("another button cancels: nothing stored, the button not acted on", ui.page == PG_HOME && prm[P_RUN] == 1u &&
                                                                                  preset_count() == NFACT + 1u);
    power_cycle();
    check("power-on: U04 kept, the list F01..F16 U04", users.used[3] && preset_count() == NFACT + 1u &&
                                                         preset_at(NFACT) == PRE_USER + 3u);
    check("U04 holds F05's coefficients", preset_apply(PRE_USER + 3u) && coef_m[0] == 598);

    {   /* the unit ran another firmware since: its records in the same slots read as empty */
        uint8_t other[200];
        memset(other, 7, sizeof other);
        host_nor_erase();
        store_save(DATA_SLOT, 0x12345678u, other, sizeof other);
        store_save(PRE_SLOT, 0x12345678u, other, sizeof other);
        power_cycle();
        check("another app's records: ignored (F01, no user presets)", prm[P_PRESET] == 0u && prm[P_RANGE] == 60u &&
                                                                          preset_count() == NFACT);
    }
    {   /* a record of ours with values out of range (an older version, a bug, damage): clamped */
        data_t d;
        memset(&d, 0xEE, sizeof d);
        d.coef[0] = 9999;
        store_save(DATA_SLOT, APP_ID, &d, sizeof d);
        power_cycle();
        check("damaged settings: every value in range", prm[P_RANGE] >= 1u && prm[P_RANGE] <= 72u &&
                                                           prm[P_DEPTH] <= DEPTH_MAX && coef_m[0] == 2000);
        for (n = 0; n < NPRM; n++)
            if (prm[n] < PRM[n].min || prm[n] > PRM[n].max)
                break;
        check("... all of them", n == NPRM);
    }
    {   /* an older, shorter record: the newer settings at their defaults */
        data_t d;
        host_nor_erase();
        memset(&d, 0, sizeof d);
        d.coef[0] = 500;
        d.prm[P_RATE] = 40;
        store_save(DATA_SLOT, APP_ID, &d, sizeof d.coef + P_RATE + 1u);
        power_cycle();
        check("an older record: what it has, the rest the defaults", coef_m[0] == 500 && prm[P_RATE] == 40u &&
                                                                       prm[P_RANGE] == 60u);
    }
    flash_ok = 0;
    hold_save();
    check("no flash: SAVE FAILED shown", msg_on() && !strcmp(ui.msg, "SAVE FAILED"));
    flash_ok = 1;
    host_nor_erase();
    power_cycle();
}

/* ---------------------------------------------------------------- sound --- */
static void sound(void)
{
    uint32_t i, frames = FS / CTL * CTL, n0, pkt, ons, offs;
    double f0 = 174.614, lo, off;
    host_nor_erase();
    memset((void *)&snd, 0, sizeof snd);
    memset(&ui, 0, sizeof ui);
    host_boot();                                 /* (app_init only: no frame yet) */
    check("power-on: MASTER read before the audio starts", snd.master_q16 == 65536);
    host_frame();
    quiet();
    render(1024);
    check("silence with nothing held", peak(buf, 1024) == 0);

    {   /* the sine table: read as the bank reads it (the phase's top SINE_BITS), against the true sine: the worst error
         * a step's slope (2 pi / 16384 of full scale: 12.6 LSB) and rounding, under 14 LSB (-67 dB peak; the spurs lower) */
        uint32_t k, ph = 12345u;
        double worst = 0;
        for (k = 0; k < 200000u; k++) {
            double e;
            ph = ph * 1664525u + 1013904223u;
            e = fabs(sintab[ph >> (32u - SINE_BITS)] - 32767.0 * sin(6.283185307179586 * (double)ph / 4294967296.0));
            worst = e > worst ? e : worst;
        }
        printf("   (sine table: %u entries, worst error %.1f LSB)\n", 1u << SINE_BITS, worst);
        check("sine table: 16384 entries, worst error under 14 LSB (-67 dB)", worst < 14.0);
    }
    /* a known state: A = 1, the rest 0, a fixed point (strange.js: Y' = -cos 0 = -1, Z' = 0 sin x = 0,
     * X' = sin(1 x -1) - 0 = -0.841): RANGE 48 = 12 semitones a unit, so x 10.1 semitones below the key, y an
     * octave below, z on the key */
    set_coefs(1000, 0, 0, 0, 0);
    prm[P_RANGE] = 48;
    prm[P_DEPTH] = 1;                            /* one state: exactly three sines, each at LEVEL_FULL x 0.7 / sqrt 3 */
    prm[P_FADE] = 0;
    prm[P_SPREAD] = 100;
    prm[P_GLIDE] = 0;
    prm[P_ATK] = 0;
    prm[P_REL] = 0;
    prm[P_LDEPTH] = 0;
    prm[P_OCT] = 3;
    fm1_in.notes = 1u;                           /* F3: 174.6 Hz */
    render(4096);
    render(frames);
    {
        double fx = f0 * pow(2.0, -12.0 * sin(1.0) / 12.0), zl = goertzel(buf, frames, 0, f0),
               zr = goertzel(buf, frames, 1, f0), xl = goertzel(buf, frames, 0, fx), xr = goertzel(buf, frames, 1, fx);
        lo = goertzel(buf, frames, 0, f0 / 2.0);
        off = goertzel(buf, frames, 0, 130.0);
        check("F3 held: z on the key (174.6 Hz), on the right (SPREAD 100)", zr > 2500.0 && zr > 50.0 * off && zl < zr * 0.05);
        check("... x 10.1 semitones below (97.5 Hz), on the left", xl > 2500.0 && xr < xl * 0.05);
        check("... y an octave below (RANGE 48, y = -1), half in each", lo > 2000.0 && goertzel(buf, frames, 1, f0 / 2.0) > 2000.0);
        {   /* equal power: y's L^2 + R^2 as x's L^2 (within 1 dB) */
            double lr = goertzel(buf, frames, 1, f0 / 2.0), py = lo * lo + lr * lr, px = xl * xl + xr * xr;
            check("SPREAD equal power: y (half in each) as loud as x (left)", py > px * 0.79 && py < px * 1.26);
        }
    }
    {   /* MASTER: the pot scales the output, an audio taper (half way: a quarter), down to silence */
        double full = goertzel(buf, frames, 1, f0), half;
        uint32_t k;
        host_adc[FM1_ADC_MASTER] = 512;
        for (k = 0; k < 400u; k++)
            host_frame();
        render(frames);
        half = goertzel(buf, frames, 1, f0);
        check("MASTER half way: a quarter of the level (-12 dB, +-1.5 dB)", half > full * 0.21 && half < full * 0.30);
        host_adc[FM1_ADC_MASTER] = 0;
        for (k = 0; k < 400u; k++)
            host_frame();
        render(4096);                            /* (the level glides: exactly 0 within ~50 ms) */
        render(2048);
        check("MASTER at 0: silent", peak(buf, 2048) == 0);
        host_adc[FM1_ADC_MASTER] = 1023;
        for (k = 0; k < 400u; k++)
            host_frame();
        render(4096);
        render(2048);
        check("MASTER back up: full again", snd.master_q16 == 65536 && snd.master_now == 65536);
        {   /* MASTER turned: the level glides, no steps (in steps of 1/256 until 2026-12-26: a zipper, and a click
             * whenever the reading moved by two) */
            double still, swept;
            uint32_t off;
            host_adc[FM1_ADC_MASTER] = 300;
            for (k = 0; k < 400u; k++)
                host_frame();
            render(frames);
            still = d2_max(buf, frames);
            for (k = 0, off = 0; off + 256u <= frames; k++, off += 256u) {
                host_adc[FM1_ADC_MASTER] = 300 + (int32_t)k * 2;   /* (300 .. 640 in 1 s) */
                host_frame();
                host_render(buf + 2u * off, 256);
            }
            swept = d2_max(buf, off);
            printf("   (the largest second difference: %.0f held, %.0f with MASTER turned)\n", still, swept);
            check("MASTER turned: no step (the largest second difference within 1.5 x the held sound's)",
                  swept < still * 1.5 + 2.0);
            host_adc[FM1_ADC_MASTER] = 1023;
            for (k = 0; k < 400u; k++)
                host_frame();
            render(4096);
            render(frames);
        }
    }
    check("1 state x 3 axes sounding", snd.sines == 3u);
    check("peak within Q15, not too quiet", peak(buf, frames) <= 32767 && peak(buf, frames) > 4000);
    fm1_in.notes = 0;
    render(2048);
    check("released (RELEASE 1 ms): silent, exactly", peak(buf + 2u * 1024u, 1024) == 0);
    {   /* the bank's size: DEPTH down fades the oldest out one at a time (no click); load shedding above 80 % CPU */
        uint32_t k, i, n = 2048;
        int32_t steady = 0, jump = 0, d;
        prm[P_DEPTH] = 64;
        prm[P_FADE] = 0;                         /* (all states equally loud: the oldest's leaving is the loudest) */
        prm[P_RATE] = 100;                       /* 500 steps/s: the ring full in 0.13 s */
        fm1_in.notes = 1u;
        render(FS / 2u);
        check("DEPTH 64: 192 sines", snd.filled == 64u && snd.sines == 192u);
        prm[P_RATE] = 0;                         /* (0.5 a second: the pitches hold still, only the size changes) */
        render(FS / 2u);
        render(n);
        for (i = 1; i < n; i++)
            if ((d = abs(buf[2u * i] - buf[2u * i - 2u])) > steady)
                steady = d;
        prm[P_DEPTH] = 16;
        for (k = 0; k < 8u; k++) {
            render(n);
            for (i = 1; i < n; i++)
                if ((d = abs(buf[2u * i] - buf[2u * i - 2u])) > jump)
                    jump = d;
        }
        printf("  (the largest step: %d held still, %d as DEPTH falls)\n", (int)steady, (int)jump);
        /* (unfaded, a state's removal jumps 20 x and more: 1127 against 26 held still, measured 2026-12-26; faded: 51.
         * The held sound's step depends on where the attractor is: a quiet low cloud steps little) */
        check("DEPTH 64 -> 16: one state a block, faded (no step over 3 x the held sound's)", snd.filled == 16u &&
              snd.depth == 16u && jump <= 3 * steady);
        prm[P_DEPTH] = 64;
        prm[P_RATE] = 100;
        render(FS / 2u);
        check("... and back to 64", snd.filled == 64u);
        audio_cpu_q8 = 240u;                     /* 93 %: shed */
        for (k = 0; k < 64u; k++) {
            host_frame();
            render(706);
        }
        check("CPU 93 % for 1 s: states shed, said by SHEDDING", snd.depth < 40u && snd.depth >= 4u && snd.shedding &&
                                                                    snd.sines == snd.filled * 3u);
        audio_cpu_q8 = 128u;                     /* 50 %: back, one state each 200 ms */
        for (k = 0; k < 700u; k++) {
            host_frame();
            render(706);
        }
        check("CPU 50 %: back to DEPTH, the limit gone", snd.depth == 64u && snd.filled == 64u && !snd.shedding && !snd.shed_lim);
        audio_cpu_q8 = 0;
        prm[P_FADE] = 50;
        prm[P_DEPTH] = 1;
        fm1_in.notes = 0;
        render(FS / 2u);
    }
    {   /* the reverb (fx.c): a tail after the release, decaying, wide from a mono dry; SIZE; REVERB 0 without a click;
         * the tail ends in exact silence and stops costing; app_audio_stop cuts it */
        uint32_t i, k, q = FS / 4u;
        char path_b[24];
        double t1, t2, t_small, cor = 0, el = 0, er = 0;
        int32_t steady = 0, jump = 0, d;
        prm[P_DEPTH] = 4;
        prm[P_RATE] = 80;
        prm[P_SPREAD] = 0;                       /* (the dry the same in both: any difference is the reverb) */
        prm[P_RVMIX] = 60;
        prm[P_RVSIZE] = 40;                      /* (a 3.0 s tail: about the old SIZE 80) */
        prm[P_RVDAMP] = 30;
        fm1_in.notes = 1u;
        render(FS);
        fm1_in.notes = 0;
        render(q);                               /* (the release, RELEASE 1 ms) */
        render(q);
        t1 = rms(buf, q);
        for (i = 0; i < q; i++) {
            cor += (double)buf[2u * i] * buf[2u * i + 1u];
            el += (double)buf[2u * i] * buf[2u * i];
            er += (double)buf[2u * i + 1u] * buf[2u * i + 1u];
        }
        check("REVERB 60: a tail after the release (0.25 .. 0.5 s)", t1 > 200.0);
        check("... wide: left and right differ (correlation < 0.7)", cor / sqrt(el * er + 1.0) < 0.7);
        render(FS);
        render(FS / 2u);
        render(q);
        t2 = rms(buf, q);
        check("... decaying (2 s: quieter than 0.25 s)", t2 < t1 * 0.7 && t2 > 0.0);
        for (i = 1; i < q; i++)
            if ((d = abs(buf[2u * i] - buf[2u * i - 2u])) > steady)
                steady = d;
        prm[P_RVMIX] = 0;
        for (k = 0; k < 8u; k++) {
            render(CTL);
            for (i = 0; i < CTL; i++)
                if ((d = abs(buf[2u * i] - (i ? buf[2u * i - 2u] : 0))) > jump && i)
                    jump = d;
        }
        render(FS / 5u);
        check("REVERB to 0: the wet gone in 0.2 s, exactly, without a click", peak(buf + FS / 10u * 2u, FS / 10u) == 0 &&
                                                                              jump <= steady + steady / 2 + 2);
        for (k = 0; k < 9u; k++)                 /* (2 x 3.0 s + 2 s) */
            render(FS);
        for (i = 0, d = 0; i < RV_TOTAL; i++)
            d |= rv_buf[i] != 0;
        check("... runs on until its lines are silent, exactly, then stops", rv.tail == 0 && !d);
        prm[P_RVSIZE] = 10;                      /* SIZE: a small room's tail against a large one's, 0.5 s on */
        prm[P_RVMIX] = 60;
        fm1_in.notes = 1u;
        render(FS);
        fm1_in.notes = 0;
        render(FS / 2u);
        render(q);
        t_small = rms(buf, q);
        for (k = 0; k < 4u; k++)
            render(FS);
        prm[P_RVSIZE] = 90;
        fm1_in.notes = 1u;
        render(FS);
        fm1_in.notes = 0;
        render(FS / 2u);
        render(q);
        check("SIZE 90's tail at 0.5 s louder than SIZE 10's (by 10 dB)", t_small > 0.0 && rms(buf, q) > 3.16 * t_small);
        render(CTL);
        d = peak(buf, CTL);
        app_audio_stop();
        render(CTL);
        check("app_audio_stop: the tail cut at once", d > 100 && peak(buf, CTL) == 0);
        {   /* the long tail: SIZE 100 (60 s) still rings 10 s after the release, SIZE 60 (8 s) far less; a drone held
             * in it no louder than in a 5 s tail (the input scaled) */
            double t_long, t_mid, h_long, h_mid;
            prm[P_RVMIX] = 60;
            prm[P_RVSIZE] = 40;                  /* (3.0 s: below the 5 s where the input is scaled) */
            fm1_in.notes = 1u;
            for (k = 0; k < 6u; k++)
                render(FS);
            fm1_in.notes = 0;
            render(FS / 4u);                     /* (the release, then the tail's start: the wet a drone built) */
            render(FS / 4u);
            h_mid = rms(buf, FS / 4u);
            for (k = 0; k < 10u; k++)
                render(FS);
            t_mid = rms(buf, FS);
            app_audio_stop();
            render(CTL);
            prm[P_RVSIZE] = 100;
            fm1_in.notes = 1u;
            for (k = 0; k < 6u; k++)
                render(FS);
            fm1_in.notes = 0;
            render(FS / 4u);
            render(FS / 4u);
            h_long = rms(buf, FS / 4u);
            for (k = 0; k < 10u; k++)
                render(FS);
            t_long = rms(buf, FS);
            printf("   (10 s after: SIZE 40 %.1f, SIZE 100 %.1f; held: %.0f vs %.0f)\n", t_mid, t_long, h_mid, h_long);
            check("SIZE 100: a 60 s tail, still ringing 10 s on (and 10 dB above SIZE 40's)",
                  t_long > 30.0 && t_long > 3.16 * t_mid);
            check("... the wet a 6 s drone built in it not piled up (within 6 dB of a 3 s tail; unscaled: +15 dB)",
                  h_long < 2.0 * h_mid);
            prm[P_RVMIX] = 0;                    /* REVERB 0 after a 60 s tail: its lines run on until they are 0 */
            for (k = 0; k < 125u; k++)
                render(FS);
            for (i = 0, d = 0; i < RV_TOTAL; i++)
                d |= rv_buf[i] != 0;
            check("  REVERB 0 after it: the lines run on to exact silence (2 x 60 s + 2 s), then stop", rv.tail == 0 && !d);
            check("SIZE's text: the tail in seconds (400 MS, 4.88 S, 60.0 S)",
                  (prm[P_RVSIZE] = 0, prm_text(path_b, P_RVSIZE), !strcmp(path_b, "400 MS")) &&
                      (prm[P_RVSIZE] = 50, prm_text(path_b, P_RVSIZE), !strcmp(path_b, "4.88 S")) &&
                      (prm[P_RVSIZE] = 100, prm_text(path_b, P_RVSIZE), !strcmp(path_b, "60.0 S")));
            app_audio_stop();
            render(CTL);
        }
        prm[P_RVMIX] = 0;
        prm[P_RVSIZE] = 50;
        prm[P_RVDAMP] = 50;
        prm[P_SPREAD] = 70;
        prm[P_DEPTH] = 1;
    }
    fm1_in.notes = 1u;
    render(2048);
    check("the attack: no click (largest step < 1500)", max_step(buf, 2048) < 1500);
    prm[P_REL] = 40;
    fm1_in.notes = 0;
    render(2048);
    check("a slower release: no click either", max_step(buf, 2048) < 1500);
    quiet();

    fm1_in.notes = 1u << 12;                     /* F4 */
    render(2048);
    fm1_in.notes = 1u << 12 | 1u;                /* F3 added: last-note priority */
    render(8192);
    render(frames);
    check("two keys: the last pressed (F3) is the centre", goertzel(buf, frames, 1, f0) > 2000.0 && snd.note_now == 53u);
    fm1_in.notes = 1u << 12;                     /* F3 up: back to F4 */
    render(8192);
    check("F3 released: back to F4", snd.note_now == 65u);
    quiet();

    prm[P_HOLD] = 1;
    fm1_in.notes = 1u;
    render(2048);
    fm1_in.notes = 0;
    render(8192);
    check("HOLD: still sounding after the release", peak(buf + 2u * 4096u, 4096) > 2000 && snd.note_now == 53u);
    prm[P_HOLD] = 0;
    prm[P_REL] = 0;
    render(4096);
    check("HOLD off: silent", peak(buf + 2u * 2048u, 2048) == 0);

    host_midi(0x90, 69, 100);                    /* A4 */
    render(8192);
    render(frames);
    check("MIDI A4: the centre at 440 Hz", snd.note_now == 69u && goertzel(buf, frames, 1, 440.0) > 2000.0);
    host_midi(0x80, 60, 0);
    render(1024);
    check("another note's off: A4 goes on", peak(buf + 2u * 512u, 512) > 2000);
    host_midi(0x90, 69, 0);
    render(2048);
    check("note-on velocity 0: off", peak(buf + 2u * 1024u, 1024) == 0);
    prm[P_MCHAN] = 2;
    host_midi(0x90, 57, 100);
    render(2048);
    check("CHANNEL 2: channel 1 ignored", peak(buf, 2048) == 0);
    host_midi(0x91, 57, 100);
    render(2048);
    check("... channel 2 plays", peak(buf + 2u * 1024u, 1024) > 2000);
    midi_in_overflow = 1;
    render(2048);
    check("MIDI ring overflow: every MIDI note released", peak(buf + 2u * 1024u, 1024) == 0 && !midi_in_overflow);
    prm[P_MCHAN] = 0;
    fm1_in.notes = 1u;
    render(1024);
    host_midi(0x90, 64, 100);
    app_audio_stop();
    fm1_in.notes = 0;
    render(1024);
    check("app_audio_stop: silent at once, the notes forgotten", peak(buf, 1024) == 0 && snd.nst == 0u);
    quiet();

    preset_apply(0);                             /* the steps' rate: F01's RATE 46 = 0.5 x 1000^0.46 = 12.0 a second */
    render(4096);
    n0 = snd.steps;
    render(frames);
    check("F01: RATE 46, 12.0 steps a second (+-1)", prm[P_RATE] == 46u && abs((int)(snd.steps - n0) - 12) <= 1);
    prm[P_RATE] = 80;                            /* ... and RATE 80 = 0.5 x 1000^0.8 = 125.6 */
    render(4096);
    n0 = snd.steps;
    render(frames);
    check("RATE 80: 125.6 steps a second (+-2)", abs((int)(snd.steps - n0) - 126) <= 2);
    prm[P_RATE] = 100;
    n0 = snd.steps;
    render(frames);
    check("RATE 100: 500 a second (+-5)", abs((int)(snd.steps - n0) - 500) <= 5);
    prm[P_RMODE] = 1;                            /* SYNC 1/16 to MIDI clock: a step every 6 ticks */
    prm[P_RSYNC] = 11;
    prm[P_CLKSRC] = 1;
    render(1024);
    n0 = snd.steps;
    for (i = 0; i < 48u; i++) {
        host_midi(0xF8, 0, 0);
        render(256);
    }
    check("SYNC 1/16, EXTERNAL: 48 ticks, 8 steps", snd.steps - n0 == 8u && snd.following);
    n0 = snd.steps;
    render(frames);
    check("EXTERNAL and the clock gone: the steps wait", snd.steps == n0);
    prm[P_CLKSRC] = 2;                           /* AUTO: internal 0.5 s after the clock stops, 120 BPM: 8 a second */
    render(frames);
    n0 = snd.steps;
    render(frames);
    check("AUTO with no clock: the internal tempo (8 a second at 120)", snd.steps - n0 == 8u && !snd.following);
    prm[P_RMODE] = 0;
    prm[P_RATE] = 80;
    prm[P_CLKOUT] = 1;                           /* CLOCK OUT: 24 a quarter at 120 BPM, 48 a second */
    drain_out();
    n0 = 0;
    for (i = 0; i < FS / 1024u; i++) {
        render(1024);
        while (host_midi_out(&pkt))
            n0 += pkt == (0x0Fu | 0xF8u << 8);
    }
    check("CLOCK OUT at 120 BPM: 48 ticks a second (+-1)", n0 >= 47u && n0 <= 49u);
    prm[P_CLKOUT] = 0;

    for (i = 1; i <= 8u; i *= 2) {               /* DEPTH: the sines sounding */
        prm[P_DEPTH] = (uint8_t)(i * 8u);
        render(frames);
        if (snd.sines != i * 24u)
            break;
    }
    check("DEPTH 8..64: 24..192 sines (3 an attractor state)", i > 8u);
    prm[P_MAXV] = 30;
    render(4096 * 3);                            /* (54 states fewer, each faded over ~3 ms: ~0.2 s) */
    check("MAX VOICES 30: 10 states", snd.depth == 10u && snd.sines == 30u);
    prm[P_MAXV] = MAXV_MAX;
    fm1_in.notes = 1u;
    prm[P_DEPTH] = 64;
    prm[P_LEVEL] = 100;
    prm[P_FADE] = 0;
    render(frames);
    check("64 states, LEVEL 100, no fade: saturated to Q15, never beyond", peak(buf, frames) <= 32767);
    quiet();

    /* MIDI notes out, always: every NOTE DIV steps while the gate is open, X Y Z on channels 1 2 3, each on its off */
    preset_apply(0);
    prm[P_RATE] = 80;                            /* (~126 steps/s: F01's until 2026-12-26) */
    prm[P_NDIV] = 2;
    prm[P_OUTCH] = 0;
    render(FS / 4u);
    drain_out();
    for (i = 0, ons = 0; i < FS / 2048u; i++) {
        render(1024);
        while (host_midi_out(&pkt))
            ons += ((pkt >> 8) & 0xF0u) == 0x90u;
    }
    check("nothing held: the attractor runs, no MIDI notes", ons == 0u && prm[P_RUN]);
    fm1_in.notes = 1u;
    ons = offs = 0;
    {
        uint32_t chans = 0, k;
        for (k = 0; k < FS / 1024u; k++) {       /* a second, read as it comes (the out ring holds 64) */
            render(1024);
            while (host_midi_out(&pkt)) {
                uint32_t st = (pkt >> 8) & 0xF0u;
                if (st == 0x90u)
                    ons++, chans |= 1u << ((pkt >> 8) & 15u);
                else if (st == 0x80u)
                    offs++;
            }
        }
        check("a key held, NOTE DIV 2, XYZ: ~63 notes a second x 3", ons >= 180u && ons <= 192u && chans == 7u);
    }
    check("... each followed by its off (LENGTH 50 %)", offs >= ons - 3u && offs <= ons);
    prm[P_NDIV] = 64;                            /* long notes (64 steps, LENGTH 100 %): only the release can end them */
    prm[P_NLEN] = 100;
    for (i = 0, ons = 0; i < 400u && !ons; i++) {   /* until a new, long note starts (~0.5 s) */
        render(256);
        while (host_midi_out(&pkt))
            ons += ((pkt >> 8) & 0xF0u) == 0x90u;
    }
    render(256);
    drain_out();
    ons = snd.n_on;
    fm1_in.notes = 0;                            /* the key let go (HOLD off): the gate closes */
    render(256);
    n0 = offs = 0;
    while (host_midi_out(&pkt)) {
        n0 += ((pkt >> 8) & 0xF0u) == 0x90u;
        offs += ((pkt >> 8) & 0xF0u) == 0x80u;
    }
    check("released while 3 notes sound: their offs at once", ons == 3u && offs == 3u);
    check("released: the last offs sent, no new notes", n0 == 0u && snd.n_on == 0u);
    quiet();

    /* SEND: NRPN 0..2 on OUT CH (99 0, then 98 axis, 6 MSB, 38 LSB each), 14 bits over -2..+2; NOTES; BOTH */
    {
        uint32_t m, k, cc[4] = {0}, nrpn[3] = {0}, notes, last98 = 99u, msb = 0, ok = 1, vals[3][2] = {{0}}, lsb = 0;
        for (m = 0; m < 3u; m++) {
            preset_apply(0);
            prm[P_RATE] = 80;
            prm[P_NDIV] = 4;
            prm[P_OUTCH] = 5;
            prm[P_MSEND] = (uint8_t)m;
            fm1_in.notes = 1u;
            render(FS / 8u);
            drain_out();
            memset(cc, 0, sizeof cc);
            memset(nrpn, 0, sizeof nrpn);
            notes = 0;
            for (k = 0; k < FS / 2048u; k++) {   /* half a second */
                render(1024);
                while (host_midi_out(&pkt)) {
                    uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
                    if ((st & 0xF0u) == 0x90u)
                        notes++;
                    if (st != 0xB5u)
                        continue;
                    cc[0] += d1 == 99u && d2 == 0u;
                    if (d1 == 98u)
                        last98 = d2, cc[1]++;
                    else if (d1 == 6u)
                        msb = d2, cc[2]++;
                    else if (d1 == 38u && last98 < 3u) {
                        uint32_t v = msb << 7 | d2;
                        nrpn[last98]++;
                        lsb += d2 != 0u;
                        if (!vals[last98][0] || v < vals[last98][0])
                            vals[last98][0] = v ? v : 1u;
                        vals[last98][1] = v > vals[last98][1] ? v : vals[last98][1];
                        cc[3]++;
                    }
                }
            }
            printf("   (SEND %s: %u notes, NRPN x %u y %u z %u, x %u..%u)\n", SEND_N[m], notes, nrpn[0], nrpn[1],
                   nrpn[2], vals[0][0], vals[0][1]);
            if (m == SEND_NOTES)
                ok &= notes > 40u && cc[1] == 0u;
            else
                ok &= nrpn[0] > 12u && nrpn[0] == nrpn[1] && nrpn[1] == nrpn[2] && cc[0] == nrpn[0] &&
                      cc[1] == 3u * nrpn[0] && (m == SEND_NRPN ? notes == 0u : notes == 3u * nrpn[0]);
            check(SEND_N[m], ok);
            fm1_in.notes = 0;
            quiet();
        }
        check("NRPN: 14 bits, the whole state's spread (x over thousands of the 16384), the LSB used",
              vals[0][1] - vals[0][0] > 2000u && vals[0][1] <= 16383u &&
                  lsb > 40u);
        prm[P_CCOUT] = 0;                        /* (the retired switch off, as an older record may hold it) */
        drain_out();
        send_cc(P_RANGE);
        render(CTL);
        check("every CC sent, always (CC OUT retired)", host_midi_out(&pkt) && ((pkt >> 16) & 0x7Fu) == 15u);
        prm[P_CCOUT] = 1;
        algo_set(AL_HENON, 0);                   /* 2D: x and y only */
        prm[P_MSEND] = SEND_BOTH;
        prm[P_NDIV] = 4;
        prm[P_RATE] = 80;
        fm1_in.notes = 1u;
        render(FS / 8u);
        drain_out();
        memset(nrpn, 0, sizeof nrpn);
        notes = 0;
        last98 = 99u;
        for (k = 0; k < FS / 4096u; k++) {       /* (read as it comes: the out ring holds 64) */
            render(1024);
            while (host_midi_out(&pkt)) {
                uint32_t d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
                notes += ((pkt >> 8) & 0xF0u) == 0x90u;
                if (d1 == 98u && ((pkt >> 8) & 0xF0u) == 0xB0u && d2 < 3u)
                    nrpn[d2]++;
            }
        }
        check("2D (HENON): x and y, notes and NRPN, never z", nrpn[0] > 4u && nrpn[1] == nrpn[0] && !nrpn[2] &&
                                                               notes == 2u * nrpn[0]);
        fm1_in.notes = 0;
        for (m = 0; m < 2u; m++) {               /* nothing held: the NRPNs go on (BOTH: no notes); frozen: nothing */
            quiet();
            prm[P_RUN] = (uint8_t)!m;
            render(FS / 8u);
            drain_out();
            memset(nrpn, 0, sizeof nrpn);
            notes = 0;
            for (k = 0; k < FS / 4096u; k++) {
                render(1024);
                while (host_midi_out(&pkt)) {
                    uint32_t d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
                    notes += ((pkt >> 8) & 0xF0u) == 0x90u;
                    if (d1 == 98u && ((pkt >> 8) & 0xF0u) == 0xB0u && d2 < 3u)
                        nrpn[d2]++;
                }
            }
            printf("   (nothing held, %s: NRPN x %u, %u notes)\n", m ? "frozen" : "running", nrpn[0], notes);
            check(m ? "  frozen: no NRPN either" : "nothing held, BOTH: the NRPNs go on whenever it runs, no notes",
                  notes == 0u && (m ? nrpn[0] == 0u : nrpn[0] > 4u && nrpn[1] == nrpn[0]));
        }
        prm[P_RUN] = 1;
        prm[P_MSEND] = SEND_NOTES;
        quiet();
    }

    /* MIDI in: CCs and Program Change, through the main loop */
    host_midi(0xB0, 15, 0);                      /* RANGE: CC 15 at 0 -> 1 */
    host_midi(0xB0, 64, 127);                    /* HOLD */
    host_midi(0xC0, 2, 0);                       /* F03 */
    render(256);
    host_frame();
    check("CC 15: RANGE; CC 64: HOLD; Program Change 2: F03", prm[P_HOLD] == 1u && prm[P_PRESET] == 2u);
    host_midi(0xC0, NFACT, 0);                   /* past the factory list, below the user slots: nothing */
    render(256);
    host_frame();
    check("Program Change 60 (no preset there): F03 kept", prm[P_PRESET] == 2u);
    preset_from_fact(&users.p[0], 5);
    harm_sine(users.harm[0]);
    users.used[0] = 1;
    host_midi(0xC0, 96, 0);                      /* the user slots: 96.., however many factory ones */
    render(256);
    host_frame();
    check("Program Change 96: U01", prm[P_PRESET] == PRE_USER);
    users.used[0] = 0;
    host_midi(0xC0, 2, 0);
    render(256);
    host_frame();
    host_midi(0xB0, 15, 127);
    render(256);
    host_frame();
    check("CC 15 at 127: RANGE 72", prm[P_RANGE] == 72u);
    host_midi(0xB0, 64, 0);
    render(256);
    host_frame();
    quiet();
}

static int reader_alive;                         /* the reader test: a HELLO every 2 s, as a real reader sends */
static void sr_hello(void);

static void frames(uint32_t n)
{
    while (n--) {
        if (reader_alive && fm1_ms % 2000u < 16u && !host_sx_ready)   /* (not over a frame still waiting) */
            sr_hello();
        host_frame();
    }
}

/* ---------------------------------------------------------------- WAVE --- */
static double wave_err(const uint8_t *a)         /* the bank's table now against a direct GEN10 sum, peak-normalised */
{
    static double e[1u << SINE_BITS];
    const int16_t *t = wave_table_now();
    double pk = 0, worst = 0;
    uint32_t i, k, n = 1u << SINE_BITS;
    for (i = 0; i < n; i++) {
        e[i] = 0;
        for (k = 0; k < NHARM; k++)
            e[i] += a[k] * sin(6.283185307179586 * (double)(k + 1u) * i / n);
        pk = fabs(e[i]) > pk ? fabs(e[i]) : pk;
    }
    for (i = 0; i < n; i++) {
        double d = fabs(t[i] - (pk > 0 ? e[i] * 32767.0 / pk : 0.0));
        worst = d > worst ? d : worst;
    }
    return worst;
}

static uint32_t wave_unsafe;                     /* frames a fill ran into the table the bank was reading */
static uint32_t wave_settle(void)                /* frames (and blocks) until the table asked for is the bank's */
{
    uint32_t f = 0;
    do {
        wave_unsafe += wv.busy && (uint32_t)wv.dst + 1u == snd.wt;
        host_frame();
        render(CTL);
        f++;
    } while ((wv.busy || snd.wt_req) && f < 200u);
    return f;
}

static void wave(void)
{
    uint8_t a[NHARM];
    uint32_t i, f, safe = 1, k;
    int32_t steady, jump;
    char b[48];
    host_nor_erase();
    power_cycle();
    check("WAVE: the fundamental alone by default, the bank on the sine table", prm[P_H1] == 100u && snd.wt == 0u &&
                                                                               !wv.busy && wave_table_now() == sintab);
    memset(a, 0, sizeof a);
    a[0] = 100;
    a[1] = 50;
    a[4] = 30;
    prm[P_H1 + 1] = 50;
    prm[P_H1 + 4] = 30;
    host_frame();
    render(CTL);
    check("H2 50 %, H5 30 %: a new table, filled over frames (not at once)", wv.busy && snd.wt == 0u);
    for (f = 1; (wv.busy || snd.wt_req) && f < 200u; f++) {
        safe &= !wv.busy || (uint32_t)wv.dst + 1u != snd.wt;   /* never the table the bank reads */
        host_frame();
        render(CTL);
    }
    printf("   (a table in %u frames)\n", f);
    check("... ready within 20 frames, then the bank's (a swap at a block)", f <= 20u && snd.wt != 0u && !snd.wt_req);
    check("... never written while the bank reads it", safe);
    check("... the table: GEN10's sum, peak at full scale (within 8 LSB)", wave_err(a) < 8.0);

    prm[P_H1 + 2] = 70;                          /* a change mid-fill: the fill starts again, with it */
    host_frame();
    prm[P_H1 + 2] = 0;
    prm[P_H1 + 7] = 100;
    a[7] = 100;
    wave_settle();
    check("changed while filling: the table follows the latest harmonics", wave_err(a) < 8.0);

    /* the sound: the fixed point (A = 1), one state: z on the key; H2 alone: an octave up, no fundamental */
    set_coefs(1000, 0, 0, 0, 0);
    prm[P_RANGE] = 48;
    prm[P_DEPTH] = 1;
    prm[P_FADE] = 0;
    prm[P_SPREAD] = 100;
    prm[P_GLIDE] = 0;
    prm[P_ATK] = 0;
    prm[P_REL] = 0;
    prm[P_LDEPTH] = 0;
    prm[P_OCT] = 3;
    for (k = 0; k < NHARM; k++)
        prm[P_H1 + k] = 0;
    prm[P_H1 + 1] = 100;
    wave_settle();
    fm1_in.notes = 1u;                           /* F3: 174.6 Hz */
    render(4096);
    render(32768);
    {
        /* x (left, SPREAD 100): 10.1 semitones under the key; y's H2 lands on the key itself, z's an octave over */
        double fx = 174.614 * pow(2.0, -sin(1.0)), oct = goertzel(buf, 32768, 0, 2.0 * fx), fund = goertzel(buf, 32768, 0, fx);
        printf("   (x: at 2 fx %.0f, at fx %.0f)\n", oct, fund);
        check("H2 alone: x an octave above its pitch, nothing at its pitch", oct > 2000.0 && fund < oct * 0.02);
    }
    for (k = 0; k < NHARM; k++)                  /* all down: silence */
        prm[P_H1 + k] = 0;
    wave_settle();
    render(2048);
    check("every drawbar down: silent", peak(buf, 2048) == 0);
    prm[P_H1] = 100;                             /* the sine again, then a small change: no click at the swap */
    wave_settle();
    render(4096);
    render(4096);
    steady = max_step(buf, 4096);
    prm[P_H1 + 1] = 10;
    host_frame();
    for (jump = 0, f = 0; f < 40u; f++) {
        host_frame();
        render(256);
        i = (uint32_t)max_step(buf, 256);
        jump = (int32_t)i > jump ? (int32_t)i : jump;
    }
    printf("   (the swap H2 0 -> 10 %%: largest step %d, steady %d)\n", jump, steady);
    check("a drawbar moved 10 %: no click at the swap (no step over 1.5 x steady)", snd.wt != 0u &&
                                                                                    jump * 2 <= steady * 3);
    fm1_in.notes = 0;
    render(FS / 4u);

    /* the page: ARP; SELECT moves the window; the knobs set its four; CCs in and out */
    prm[P_H1 + 1] = 0;
    page_to(PG_HOME);
    host_frame();
    press(B_ARP);
    host_turn(EN_SELECT, 1);
    host_frame();
    check("WAVE: SELECT, the window H5-H8", ui.page == PG_WAVE && wave_win == 1u && page_knob(PG_WAVE, 0) == P_H1 + 4u);
    drain_out();
    host_turn(EN_K3, 40);                        /* H7 0 -> 40 */
    host_frame();
    render(CTL);
    {
        uint32_t pkt = 0;
        int got = host_midi_out(&pkt);
        check("KNOB 3 on H5-H8: H7 40 %, sent as CC 118", prm[P_H1 + 6] == 40u && got && ((pkt >> 16) & 0x7Fu) == 118u);
    }
    wave_foot(b);
    check("... the footer: H5-H8:  0  0  40  0 %", !strcmp(b, "H5-H8:  0  0  40  0 %"));
    drain_out();
    host_midi(0xB0, 95, 127);                    /* CC 95: H16 */
    host_midi(0xB0, 103, 64);                    /* CC 103: H2 */
    render(256);
    host_frame();
    check("CC 95 in: H16 100 %; CC 103 at 64: H2 50 %", prm[P_H16] == 100u && prm[P_H1 + 1] == 50u);
    wave_settle();
    frames(2);
    host_clipped = 0;
    host_png("build/shots/wave.png");
    for (k = 0; k < NHARM; k++)
        prm[P_H1 + k] = 100;
    wave_win = 3;
    app_redraw = 1;
    wave_settle();
    frames(2);
    host_png("build/shots/widest_wave.png");
    check("layout: WAVE at its widest (every bar 100 %), nothing cut", host_clipped == 0u);

    /* stored: a user preset keeps its harmonics; factory presets are sines; EDITED; the settings keep them */
    for (k = 0; k < NHARM; k++)
        prm[P_H1 + k] = (uint8_t)(k * 6u);
    check("harmonics changed: EDITED", edited());
    check("U05 saved with its harmonics", preset_store(4) == 0);
    preset_apply(0);
    check("F01: a sine", prm[P_H1] == 100u && prm[P_H1 + 1] == 0u && prm[P_H16] == 0u);
    presets_load();
    preset_apply(PRE_USER + 4u);
    for (k = 0, safe = 1; k < NHARM; k++)
        safe &= prm[P_H1 + k] == k * 6u;
    check("U05 loaded (after a power cycle of the record): its 16 harmonics", safe && !edited());
    {   /* a presets record from before WAVE (USERS_V1 bytes): its slots load, as sines */
        static user_rec_t old;
        memset(&old, 0, sizeof old);
        old.used[2] = 1;
        preset_from_fact(&old.p[2], 5);
        store_save(PRE_SLOT, APP_ID, &old, USERS_V1);
        presets_load();
        check("an older presets record: its slot kept, as a sine", users.used[2] && users.p[2].coef[0] == FACT[5].c[0] &&
                                                                    users.harm[2][0] == 100u && users.harm[2][1] == 0u);
    }
    {   /* a settings record from before WAVE (shorter: no harmonics): a sine */
        data_t d;
        for (k = 0; k < NCOEF; k++)
            d.coef[k] = coef_m[k];
        for (k = 0; k < NPRM; k++)
            d.prm[k] = prm[k];
        store_save(DATA_SLOT, APP_ID, &d, sizeof d.coef + P_H1);
        power_cycle();
        check("an older settings record: WAVE a sine", prm[P_H1] == 100u && prm[P_H1 + 5] == 0u);
    }
    for (k = 0; k < NHARM; k++)
        prm[P_H1 + k] = (uint8_t)(100u - k * 5u);
    check("the harmonics: kept by SAVE held", data_save() == 0);
    power_cycle();
    for (k = 0, safe = 1; k < NHARM; k++)
        safe &= prm[P_H1 + k] == 100u - k * 5u;
    check("... back at power-on", safe);
    wave_settle();
    check("... and the table built from them", snd.wt != 0u);
    check("every fill (a dozen): never into the table the bank reads", wave_unsafe == 0u && wv.fills >= 8u);
    wave_win = 0;
    host_nor_erase();
    power_cycle();
}

/* the USB audio input (usb.c, Felucca's) fed by the app (sound.c snd_usb_tap): a simulated host takes a packet a ms
 * (44 / 45 frames, +-1 to hold the ring) while the renders run in halves, as audio.c and TIMER5 do on the unit */
#define UH_MAX (2u * 44100u)
static uint32_t uh_got[UH_MAX];                          /* the frames the host received (L | R << 16) */
static uint32_t uh_34[UH_MAX];                           /* ... their channels 3 | 4 << 16 */
static uint32_t uh_n;
static int32_t uh_out[2u * UH_MAX];                     /* what the codec got, in the same time */
static uint32_t uh_out_n;
static void usb_run(uint32_t halves)
{
    static uint64_t rendered, taken_ms;
    uint32_t h, k;
    for (h = 0; h < halves; h++) {
        uac_render_start();
        host_render(uh_out + 2u * uh_out_n, HALF_FRAMES);
        uh_out_n += HALF_FRAMES;
        rendered += HALF_FRAMES;
        while (taken_ms < rendered * 1000u / 44100u) {  /* the host's 1 ms frames in that time */
            uint32_t d[64 * UA_W], n = uac_packet(d);
            for (k = 0; k < n && uh_n < UH_MAX; k++) {
                uh_got[uh_n] = d[k * UA_W];
                uh_34[uh_n++] = UA_W > 1u ? d[k * UA_W + 1u] : 0u;
            }
            taken_ms++;
        }
    }
}
static void uh_start(void)                              /* a host selects alt 1 and reads */
{
    usb.up = 1;
    usb.config = 1;
    uac_stream(1);
    uac.flowing = 1;
    uh_n = uh_out_n = 0;
}
static int16_t uh_l(uint32_t i) { return (int16_t)(uh_got[i] & 0xFFFFu); }
static int16_t uh_r(uint32_t i) { return (int16_t)(uh_got[i] >> 16); }
static double uh_rms(uint32_t from)                     /* the stream's left RMS from frame from on */
{
    double e = 0;
    uint32_t i;
    for (i = from; i < uh_n; i++)
        e += (double)uh_l(i) * uh_l(i);
    return uh_n > from ? sqrt(e / (uh_n - from)) : 0.0;
}
static int32_t uh_peak(uint32_t from)                   /* the stream's left peak from frame from on */
{
    int32_t pk = 0;
    uint32_t i;
    for (i = from; i < uh_n; i++)
        if (abs(uh_l(i)) > pk)
            pk = abs(uh_l(i));
    return pk;
}
static void master(uint32_t v)                          /* the MASTER pot, read and settled */
{
    host_adc[FM1_ADC_MASTER] = v;
    frames(400);
}
static int32_t cpeak(uint32_t from)                     /* the codec's peak (both channels) from frame from on */
{
    return uh_out_n > from ? peak(uh_out + 2u * from, uh_out_n - from) : 0;
}

/* a decoder as a computer's would be (docs/SCREEN_STREAM.md), from the host's words alone: find a block's sync, check
 * the header and the Fletcher-32 (plain mod 65535 here, not the firmware's folds), draw its half from the palette */
static uint16_t dec_img[240 * 240];
static uint16_t dec_w[2][UH_MAX];
/* 1-bit (FELUCCA_SCROUT_BITS 1, version 2): a block of 1838 words a half, the colours of 0 and 1, 16 pixels a word */
static int dec_half(const uint16_t *w, uint32_t n, uint32_t from, uint32_t want_half, uint32_t *frame, uint32_t *at)
{
    uint32_t p, i;
    for (p = from; p + SO_BLOCK <= n; p++) {
        uint32_t s1 = 0, s2 = 0;
        if (w[p] != 0x464Du || w[p + 1] != 0x3120u || w[p + 2] != 0x5343u || w[p + 3] != 0x524Eu)
            continue;
        if (w[p + 4] != (2u << 8 | want_half) || w[p + 6] != 120u * want_half || w[p + 7] != 120u)
            continue;
        for (i = 4; i < 1810u; i++) {
            s1 = (s1 + w[p + i]) % 65535u;
            s2 = (s2 + s1) % 65535u;
        }
        if (w[p + 1810] != s1 || w[p + 1811] != s2)
            continue;
        for (i = 0; i < 1800u; i++) {
            uint32_t word = w[p + 10 + i], k;
            for (k = 0; k < 16u; k++)
                dec_img[(120u * want_half + i / 15u) * 240u + (i % 15u) * 16u + k] = w[p + 8 + ((word >> (15 - k)) & 1u)];
        }
        *frame = w[p + 5];
        *at = p;
        return 1;
    }
    return 0;
}

static uint16_t ss_expect(uint16_t c)                  /* the rule: a fifth of the way from the background to white */
{
    uint32_t lb = so_lum(so_token(0));
    return so_lum(c) > lb + (255u - lb) / 5u ? (uint16_t)FELUCCA_SCROUT_FG : so_token(0);
}

static void ss_words(void)                             /* the capture's channels 3 and 4 as words */
{
    uint32_t i;
    for (i = 0; i < uh_n; i++) {
        dec_w[0][i] = (uint16_t)(uh_34[i] & 0xFFFFu);
        dec_w[1][i] = (uint16_t)(uh_34[i] >> 16);
    }
}

static void ss_capture(uint32_t halves)
{
    uh_n = uh_out_n = 0;
    usb_run(halves);
    ss_words();
}

static void ss_mid_block(void)                         /* a fresh capture, run on to the middle of a block begun in it */
{
    uint32_t f = so.frame;
    uh_n = uh_out_n = 0;
    while (so.frame == f)
        usb_run(1);
    while (so.pos < 600u)
        usb_run(1);
}

static int ss_frame(uint32_t want, uint16_t *img)      /* frame want (both halves) from the capture into img */
{
    uint32_t a = 0, f = 0, got = 0, h;
    for (h = 0; h < 2u; h++)
        for (a = 0; dec_half(dec_w[h], uh_n, a, h, &f, &a); a++)
            if (f == (want & 0xFFFFu)) {
                memcpy(img + 120u * 240u * h, dec_img + 120u * 240u * h, 120u * 240u * sizeof *img);
                got++;
                break;
            }
    return got == 2u;
}

static void screen_stream(void)
{
    static uint16_t before[240 * 240], img[240 * 240];
    uint32_t i, f0 = 0, f1 = 0, a0 = 0, a1 = 0, f0b = 0, a0b = 0, same = 0, ones = 0, ok0, ok1, fr;
    prm[P_SCROUT] = 1;                                 /* SCREEN OUT (off by default) */
    frames(4);                                          /* the page drawn into the copy */
    ss_capture(60);                                     /* 7 680 frames: four blocks and more */
    {   /* the capture as a 4-channel WAV, for tools/scrout_decode.py (run_tests.sh decodes it) */
        FILE *f = fopen("build/screen_stream.wav", "wb");
        uint32_t bytes = uh_n * 8u, v;
        if (f) {
            fwrite("RIFF", 1, 4, f);
            v = 36u + bytes; fwrite(&v, 4, 1, f);
            fwrite("WAVEfmt ", 1, 8, f);
            v = 16; fwrite(&v, 4, 1, f);
            v = 1u | 4u << 16; fwrite(&v, 4, 1, f);                 /* PCM, 4 channels */
            v = 44100; fwrite(&v, 4, 1, f);
            v = 44100u * 8u; fwrite(&v, 4, 1, f);
            v = 8u | 16u << 16; fwrite(&v, 4, 1, f);                /* block 8 bytes, 16-bit */
            fwrite("data", 1, 4, f);
            fwrite(&bytes, 4, 1, f);
            for (i = 0; i < uh_n; i++) {
                fwrite(&uh_got[i], 4, 1, f);
                fwrite(&uh_34[i], 4, 1, f);
            }
            fclose(f);
        }
    }
    ok0 = (uint32_t)dec_half(dec_w[0], uh_n, 0, 0, &f0, &a0);
    ok1 = (uint32_t)dec_half(dec_w[1], uh_n, 0, 1, &f1, &a1);
    check("screen stream (1-bit): both halves found by sync, version 2 header and checksum", ok0 && ok1);
    check("screen stream: a frame's halves side by side (same sample, frame)", a0 == a1 && f0 == f1);
    check("screen stream: the next block 1838 samples on (24 a second), frame + 1",
          dec_half(dec_w[0], uh_n, a0 + 1u, 0, &f0b, &a0b) && a0b == a0 + 1838u && f0b == ((f0 + 1u) & 0xFFFFu));
    for (i = 0; i < 240u * 240u; i++) {
        same += dec_img[i] == ss_expect(host_fb[i]);
        ones += dec_img[i] != so_token(0);
    }
    printf("   (screen: %u of 57600 pixels as the rule says, %u lit)\n", same, ones);
    check("screen stream: every pixel 1 or 0 as its colour's brightness says (a fifth of the way to white)",
          same == 240u * 240u && ones > 2000u && ones < 30000u);
    check("screen stream: the colours sent: 0 the background, 1 FELUCCA_SCROUT_FG",
          dec_w[1][a1 + 8u] == so_token(0) && dec_w[1][a1 + 9u] == (uint16_t)FELUCCA_SCROUT_FG &&
          so_token(0) == T_BG && dec_w[1][a1 + 9u] != dec_w[1][a1 + 8u]);
    host_png("build/shots/screen_stream_panel.png");
    memcpy(before, host_fb, sizeof before);
    memcpy(host_fb, dec_img, sizeof host_fb);
    host_png("build/shots/screen_stream_decoded.png");
    memcpy(host_fb, before, sizeof host_fb);
    dec_w[0][a0 + 500u] ^= 0x0100u;                     /* one pixel changed in transit: the checksum says so */
    check("screen stream: one damaged word fails the checksum", !dec_half(dec_w[0], a0 + 1838u, a0, 0, &f0b, &a0b));

    /* tear-free: the frame being sent when the screen changes is the screen before it, whole; the next one after */
    ss_mid_block();
    fr = so.frame;
    lcd_fill(0, 0, 240, 240, 0xFFFFu);                  /* (the copy all 1, as the panel will be white) */
    usb_run(40);
    ss_words();
    for (i = 0, same = 1; ss_frame(fr, img) && i < 240u * 240u; i++)
        same &= img[i] == ss_expect(before[i]);
    check("tear-free: the frame sent while the screen changed is the screen before it, whole",
          i == 240u * 240u && same);
    for (i = 0, same = 1; ss_frame(fr + 1u, img) && i < 240u * 240u; i++)
        same &= img[i] == (uint16_t)FELUCCA_SCROUT_FG;
    check("  and the next frame the screen after it", i == 240u * 240u && same);
    ss_mid_block();
    fr = so.frame;
    lcd_fill(0, 0, 240, 240, so_token(0));              /* (the copy all 0 ...) */
    so_busy = 1;                                        /* (... and still being written when the next block starts) */
    usb_run(40);
    so_busy = 0;
    ss_words();
    for (i = 0, same = 1; ss_frame(fr + 1u, img) && i < 240u * 240u; i++)
        same &= img[i] == (uint16_t)FELUCCA_SCROUT_FG;
    check("tear-free: a block starting mid-write sends the last snapshot again (never a half-written one)",
          i == 240u * 240u && same);
    app_redraw = 1;                                     /* (the panel again) */
    frames(2);
    {   /* the algorithm's hue: the stream's foreground colour follows it */
        uint32_t alg0 = prm[P_ALGO], f = 0, a = 0;
        uint16_t fg0 = dec_w[1][a1 + 9u];
        algo_set(prm[P_ALGO] == AL_LORENZ ? AL_HENON : AL_LORENZ, 0);
        frames(2);
        ss_capture(30);
        check("screen stream: a new ALGORITHM, its hue sent as the foreground (word 9)",
              dec_half(dec_w[1], uh_n, 0, 1, &f, &a) && dec_w[1][a + 9u] == ALGO_HUE[prm[P_ALGO]] &&
              dec_w[1][a + 9u] != fg0);
        algo_set(alg0, 0);
        frames(2);
    }

    prm[P_SCROUT] = 0;
    frames(1);
    uh_n = uh_out_n = 0;
    usb_run(20);
    for (i = 1024u; i < uh_n && !uh_34[i]; i++)      /* (after what the ring held at the switch, ~3 ms) */
        ;
    check("screen stream off: channels 3-4 send 0", i == uh_n && uh_n > 2000u);
    prm[P_SCROUT] = 1;
    app_redraw = 0;
    frames(1);
    check("screen stream on again: a full redraw asked for", so_on);
    prm[P_SCROUT] = 0;
    frames(1);
}

static void usb_audio(void)
{
    uint32_t i, j, first = 0, same = 1, w0;
    int32_t pk;
    char b[32];
    host_nor_erase();
    power_cycle();
    check("USB: OUTPUT BOTH, SCREEN OUT off by default", prm[P_OUTPUT] == OUT_BOTH && prm[P_SCROUT] == 0u && !so_on);
    master(1023);
    check("USB: no host, no stream", !uac.feed);
    prm[P_RVMIX] = 30;                                  /* (the reverb on: the stream is after it) */
    fm1_in.notes = 1u;                                  /* a held note: sound all through */
    w0 = ua_w;                                          /* no host: nothing written, nothing computed */
    uac_render_start();
    host_render(buf, HALF_FRAMES);
    check("USB: the ring untouched while no host records", ua_w == w0 && !uac.feed);

    uh_start();
    usb_run(400);                                       /* ~1.16 s */
    usb_text(b, sizeof b);
    check("USB: OUTPUT's footer says RECORDING while a host records", str_eq(b, "USB: RECORDING"));
    for (i = 0; i < uh_n && !uh_got[i]; i++)
        ;
    first = i;
    for (j = 0; j < uh_out_n && uh_out[2u * j] == 0 && uh_out[2u * j + 1u] == 0; j++)
        ;
    for (i = first; i < uh_n && j < uh_out_n; i++, j++)
        if (uh_l(i) != uh_out[2u * j] || uh_r(i) != uh_out[2u * j + 1u])
            same = 0;
    check("USB: full MASTER pot: the codec's samples (reverb and all), frame for frame", same && uh_n - first > 30000u);
    check("USB: no glitch (no underrun, overrun or empty frame)", !uac.underruns && !uac.overruns && !uac.missed);
    check("USB: the ring's fill stays in its band", uac.fill_lo >= UA_LO - 45u && uac.fill_hi <= UA_HI + HALF_FRAMES);
    page_to(PG_OUT);                                    /* (the OUTPUT page on screen for the stream) */
    frames(2);
    screen_stream();
    set_coefs(1000, 0, 0, 0, 0);                        /* (a fixed point, one state, no reverb: a steady level) */
    prm[P_DEPTH] = 1;
    prm[P_FADE] = 0;
    prm[P_LDEPTH] = 0;
    prm[P_RVMIX] = 0;
    usb_run(400);
    uh_n = uh_out_n = 0;
    usb_run(400);
    {   /* (RMS over ~1 s: the three sines beat, ~10 Hz) */
        double lvl = uh_rms(uh_n / 8u), now;
        master(0);                                      /* the pot down: the speaker silent, the host still gets it */
        uh_n = uh_out_n = 0;
        usb_run(400);
        now = uh_rms(uh_n / 8u);
        check("USB: MASTER pot at 0 silences the codec", cpeak(4096u) == 0);   /* (after its ~50 ms glide) */
        check("USB: ... not the stream: the same level (RMS +-3 %)", lvl > 1000.0 && fabs(now - lvl) * 33.0 < lvl);
    }
    master(1023);

    prm[P_OUTPUT] = OUT_INTERNAL;                       /* OUTPUT INTERNAL: the host gets silence (the stream runs) */
    uh_n = uh_out_n = 0;
    usb_run(100);
    for (i = 1024u, pk = 0; i < uh_n; i++)              /* (after what the ring held at the switch, ~3 ms) */
        pk |= (int32_t)uh_got[i];
    check("OUTPUT INTERNAL: the stream silent, the codec plays", pk == 0 && uh_n > 4000u && cpeak(2048u) > 1000);
    prm[P_OUTPUT] = OUT_USB;                            /* OUTPUT USB: the speaker silent at full MASTER */
    uh_n = uh_out_n = 0;
    usb_run(100);
    check("OUTPUT USB: the codec silent at full MASTER, the stream plays", cpeak(4096u) == 0 && uh_peak(1024u) > 1000);
    prm[P_OUTPUT] = OUT_BOTH;
    fm1_in.notes = 0;
    prm[P_RVMIX] = 0;

    uac.underruns += 3;                                 /* a glitch shows as a count */
    usb_text(b, sizeof b);
    check("USB: glitches show as RECORDING !n", str_eq(b, "USB: RECORDING !3"));
    frames(4);
    host_png("build/shots/output_usb.png");
    check("layout: OUTPUT with USB: RECORDING !3, nothing cut", host_clipped == 0u);
    uac_stream(0);                                      /* the host stops */
    uac.flowing = 0;
    usb_run(4);
    usb_text(b, sizeof b);
    check("USB: NOT RECORDING when the host stops", str_eq(b, "USB: NOT RECORDING") && !uac.feed);
    uac.underruns = 0;

    /* the OUTPUT page: K1 OUTPUT, K2 SCREEN OUT; SAVE held keeps them */
    host_nor_erase();
    power_cycle();
    page_to(PG_OUT);
    frames(1);
    host_turn(EN_K1, -1);
    host_turn(EN_K2, 1);
    frames(2);
    check("OUTPUT: K1 BOTH -> USB, K2 SCREEN OUT on", prm[P_OUTPUT] == OUT_USB && prm[P_SCROUT] == 1u && so_on);
    host_turn(EN_K1, -9);
    frames(1);
    check("OUTPUT: clamped at INTERNAL", prm[P_OUTPUT] == OUT_INTERNAL);
    host_turn(EN_K1, 9);
    frames(1);
    check("OUTPUT: clamped at BOTH", prm[P_OUTPUT] == OUT_BOTH);
    host_turn(EN_K1, -1);
    frames(1);
    {
        uint8_t keep_out = prm[P_OUTPUT], keep_scr = prm[P_SCROUT];
        int r = data_save();
        power_cycle();
        check("OUTPUT, SCREEN OUT: stored with the settings, back at power-on",
              r == 0 && prm[P_OUTPUT] == keep_out && prm[P_SCROUT] == keep_scr && so_on);
    }
    prm[P_SCROUT] = 0;
    frames(1);
    so_set_on(0);

    /* the safe mode: HOME held 0.5 s within 3 s of power-on -> the plain MIDI device until power-off */
    host_nor_erase();
    power_cycle();
    usb.up = 0;                                         /* (detached: the switch has no SIE to turn off here) */
    usb.config = 1;
    host_press(B_HOME, 1);
    frames(40);
    host_press(B_HOME, 0);
    frames(2);
    page_to(PG_OUT);
    frames(2);
    usb_text(b, sizeof b);
    check("safe mode: HOME held at power-on: the plain MIDI device", !usb_uac_on && !usb.config && !uac.alt);
    check("safe mode: said, and shown (USB: MIDI ONLY)", str_eq(b, "USB: MIDI ONLY") && str_eq(ui.msg, "USB: MIDI ONLY (AUDIO OFF)"));
    host_png("build/shots/output_safe.png");
    {   /* every message whole in the top bar (MSG_W), the longest of each kind */
        static const char *const M[] = {"USB: MIDI ONLY (AUDIO OFF)", "MIDI NOTES: ALWAYS SEMITONES", "MORE ALGORITHMS: SOON",
                                        "MIDI NOTES OFF", "SETTINGS SAVED", "FOUND L=12.345", "U32 SAVE FAILED", "F16 LOADED", "LFO TARGET: SOON"};
        uint32_t k, ok = 1;
        for (k = 0; k < sizeof M / sizeof M[0]; k++)
            ok &= text_w(&AF_S, M[k]) <= MSG_W;
        check("messages: each whole in the top bar (none cut)", ok);
    }
    usb_uac_switch(1);
    power_cycle();
    frames(220);                                        /* past the window */
    host_press(B_HOME, 1);
    frames(40);
    host_press(B_HOME, 0);
    frames(2);
    check("safe mode: HOME held later: nothing but HOME, the audio stays", usb_uac_on && !str_eq(ui.msg, "USB: MIDI ONLY (AUDIO OFF)"));
    usb.up = 1;
    usb.config = 1;
    host_nor_erase();
    power_cycle();
}


/* ------------------------------------------------------------ the screen reader (fm1-reader) --- */
static void sr_hello(void)
{
    static const uint8_t HELLO[5] = {0x7D, 0x53, 0x52, 1, 1};   /* (between F0 and F7) */
    host_sysex_in(HELLO, sizeof HELLO);
}

/* the SAYs sent since the last call, joined with " | " into out; the flags of the last one */
static uint32_t sr_heard(char *out, uint32_t max, uint32_t *flags)
{
    static uint32_t pos;
    uint32_t i = pos, n = 0, says = 0;
    out[0] = 0;
    if (pos > host_sx_out_len)
        pos = i = 0;
    while (i + 6u < host_sx_out_len) {
        if (host_sx_out[i] == 0xF0 && host_sx_out[i + 1u] == 0x7D && host_sx_out[i + 4u] == 16u) {
            uint32_t j = i + 6u;
            if (flags)
                *flags = host_sx_out[i + 5u];
            if (says++ && n + 3u < max)
                out[n++] = ' ', out[n++] = '|', out[n++] = ' ';
            while (j < host_sx_out_len && host_sx_out[j] != 0xF7 && n + 1u < max)
                out[n++] = (char)host_sx_out[j++];
            out[n] = 0;
            i = j;
        }
        i++;
    }
    pos = host_sx_out_len;
    return says;
}

static uint32_t sr_bad_words(const char *d)      /* the rules: full words; spelled letters (A, C P U) and MIDI only */
{
    uint32_t i, bad = 0;
    for (i = 0; d[i]; i++) {
        if (strchr("/%#=+*<>_[]{}~^@&$", d[i]))
            bad++;
        if (d[i] >= 'A' && d[i] <= 'Z' && d[i + 1u] >= 'A' && d[i + 1u] <= 'Z' &&
            !(i >= 1u && d[i - 1u] >= 'A' && d[i - 1u] <= 'Z') && strncmp(d + i, "MIDI", 4))
            bad++;
    }
    return bad;
}

static void reader(void)
{
    char said[2048];
    uint32_t fl = 0;
    host_nor_erase();
    power_cycle();
    host_sx_out_len = 0;
    frames(10);
    check("no reader: nothing sent (a DAW on the port sees no bytes)", host_sx_out_len == 0u);
    sr_hello();
    frames(2);
    check("HELLO: answered with the name and version", host_sx_out_len > 10u && host_sx_out[4] == 1u &&
          !memcmp(host_sx_out + 6, APP_NAME " " APP_VERSION, sizeof(APP_NAME " " APP_VERSION) - 1u));
    reader_alive = 1;
    frames(30);
    sr_heard(said, sizeof said, &fl);
    printf("  (on HELLO: \"%s\")\n", said);
    check("then the whole screen: HOME, its view and values, the preset, octave, hold, run, the oscillators, C P U",
          strstr(said, "home page, view 3 D.") && strstr(said, "rate 12.0 steps per second") &&
          strstr(said, "range 60 semitones") && strstr(said, "level 70 percent") &&
          strstr(said, "strange, factory 1") && strstr(said, "octave 0, hold off, running") &&
          strstr(said, " oscillators") && strstr(said, "C P U ") && !strstr(said, "  "));
    press(B_ENV);
    frames(20);
    sr_heard(said, sizeof said, &fl);
    printf("  (a page: \"%s\")\n", said);
    check("a page: its name and values in full words (envelope page. attack ... milliseconds)",
          strstr(said, "envelope page. attack ") && strstr(said, " milliseconds, release ") &&
          strstr(said, "age fade 50 percent, glide ") && !sr_bad_words(said));
    host_turn(EN_K3, 7);
    frames(20);
    sr_heard(said, sizeof said, &fl);
    printf("  (a knob: \"%s\")\n", said);
    check("a knob: said once it settles, once (age fade 57 percent)", !strcmp(said, "age fade 57 percent") && fl == SR_NOW);
    press(B_SEQ);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("SEQ: \"hold on\"", !strcmp(said, "hold on"));
    press(B_SEQ);
    frames(20);
    sr_heard(said, sizeof said, 0);
    press(B_ARP);
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (WAVE: \"%s\")\n", said);
    check("ARP: the WAVE page, its window and the four harmonics, the others off",
          !strcmp(said, "wave page, harmonics 1 to 4. harmonic 1 100 percent, harmonic 2 0 percent, harmonic 3 0 "
                        "percent, harmonic 4 0 percent. the others off"));
    host_turn(EN_K2, 40);
    frames(20);
    host_turn(EN_SELECT, 1);
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (SELECT on WAVE: \"%s\")\n", said);
    check("WAVE: the knob (harmonic 2 40 percent), then SELECT: harmonics 5 to 8",
          strstr(said, "harmonic 2 40 percent") && strstr(said, "harmonics 5 to 8"));
    {
        char d[SPK_D];
        d[0] = 0;
        spk_page(d, sizeof d);
        check("the WAVE page read on H5-H8: the others that sound (also harmonic 1 ..., harmonic 2 40 percent)",
              strstr(d, "harmonics 5 to 8.") && strstr(d, ". also harmonic 1 100 percent, harmonic 2 40 percent"));
    }
    host_turn(EN_SELECT, -1);
    host_turn(EN_K2, -40);
    frames(20);
    press(B_EDIT);
    frames(20);
    sr_heard(said, sizeof said, 0);
    host_turn(EN_K1, 3);
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (a coefficient: \"%s\")\n", said);
    check("EDIT: a coefficient's knob (coefficient A plus or minus a number)",
          !strncmp(said, "coefficient A ", 14) && (strstr(said, " plus ") || strstr(said, " minus ")) &&
          !sr_bad_words(said));
    press(B_EDIT);
    frames(4);
    sr_heard(said, sizeof said, 0);
    printf("  (EDIT 2: \"%s\")\n", said);
    check("EDIT 2: at once, in parts: E, L, the equations in words",
          strstr(said, "edit 2 page. coefficient E ") && strstr(said, ", Lyapunov exponent ") &&
          strstr(said, "X equals sine of A times Y") && strstr(said, "Z equals E times sine of X.") &&
          strstr(said, " | "));
    host_turn(EN_K1, 2);                         /* E: L measuring, then measured once E rests */
    frames(40);
    sr_heard(said, sizeof said, &fl);
    printf("  (E turned, L measured: \"%s\")\n", said);
    check("EDIT 2: E turned, then L said once measured (after it, not cutting in)",
          !strncmp(said, "coefficient E plus ", 19) && strstr(said, " | Lyapunov exponent ") &&
          !strstr(said, "measuring") && fl == 0u);
    press(B_HOME);
    frames(20);
    sr_heard(said, sizeof said, 0);
    press(B_HOME);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("HOME on HOME: the next view (view X Y)", !strcmp(said, "view X Y"));
    {
        uint32_t pkt, got = 0;
        drain_out();
        press(B_HOME);
        render(CTL);
        while (host_midi_out(&pkt))
            got |= ((pkt >> 8) & 0xF0u) == 0xB0u && ((pkt >> 16) & 0x7Fu) == 85u;
        check("the view: its CC (85) sent, as every knob's", got);
        press(B_HOME);
        press(B_HOME);
        press(B_HOME);
        frames(20);
        sr_heard(said, sizeof said, 0);
    }
    press(B_HOME);
    press(B_HOME);
    press(B_HOME);
    frames(20);
    sr_heard(said, sizeof said, 0);
    host_turn(EN_PRESET, 1);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("PRESETS: \"factory 2 loaded\"", !strcmp(said, "factory 2 loaded"));
    {
        static const uint8_t WHERE[4] = {0x7D, 0x53, 0x52, 3};
        fm1_in.notes = 1u << 12;
        render(CTL);
        host_sysex_in(WHERE, sizeof WHERE);
        frames(30);
        sr_heard(said, sizeof said, 0);
        printf("  (WHERE: \"%s\")\n", said);
        check("WHERE: the whole screen again, with the note playing",
              strstr(said, "home page, view 3 D.") && strstr(said, "strange, factory 2") && strstr(said, "playing F 4, ") &&
              !sr_bad_words(said));
        fm1_in.notes = 0;
        quiet();
    }
    press(B_SAVE);
    frames(10);
    sr_heard(said, sizeof said, 0);
    printf("  (SAVE: \"%s\")\n", said);
    check("SAVE: the screen said (the slot, empty, the controls)",
          strstr(said, "save the sound to user 1, empty. presets knob: the slot, save: store") != 0);
    host_turn(EN_PRESET, 2);
    frames(30);
    sr_heard(said, sizeof said, 0);
    check("SAVE: the slot as it changes (user 3, empty)", !strcmp(said, "user 3, empty"));
    press(B_PLAY);
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (cancelled: \"%s\")\n", said);
    check("SAVE cancelled: said, then the page it returns to", !strncmp(said, "cancelled. home page", 20));
    flash_ok = 0;
    press(B_SAVE);
    press(B_SAVE);
    frames(4);
    sr_heard(said, sizeof said, &fl);            /* (said at once, KEEP: a warning is not debounced) */
    flash_ok = 1;
    printf("  (a failure: \"%s\")\n", said);
    check("a failure: said at once as a warning (KEEP), on its own", strstr(said, "| user 1 save failed") &&
          fl == SR_KEEP);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("then the page it returns to", !strncmp(said, "home page", 9));
    flash_ok = 0;
    hold_save();                                 /* SAVE held: the settings; no page change with it */
    frames(2);
    sr_heard(said, sizeof said, &fl);
    flash_ok = 1;
    check("SAVE held, the flash failing: \"save failed\" at once, as a warning", !strcmp(said, "save failed") &&
          fl == SR_KEEP);
    {   /* every page's readout and every value of every knob: no abbreviation or symbol left */
        uint32_t p2, k, v, bad = 0;
        uint8_t keep_page = ui.page, keep_win = wave_win;
        for (p2 = 0; p2 < NPAGES; p2++) {
            char d[SPK_D];
            ui.page = (uint8_t)p2;
            for (wave_win = 0; wave_win < (p2 == PG_WAVE ? 4u : 1u); wave_win++) {
                d[0] = 0;
                spk_page(d, sizeof d);
                if (sr_bad_words(d))
                    bad++, printf("  (page %u: \"%s\")\n", p2, d);
                for (k = 0; k < 4u; k++) {
                    uint32_t id = page_knob(p2, k);
                    uint8_t keep;
                    if (id == NONE || id >= K_COEF)
                        continue;
                    keep = prm[id];
                    for (v = PRM[id].min; v <= PRM[id].max; v++) {
                        prm[id] = (uint8_t)v;
                        d[0] = 0;
                        spk_label(d, sizeof d, id);
                        spk_value(d, sizeof d, id);
                        if (sr_bad_words(d))
                            bad++, printf("  (%s = %u: \"%s\")\n", PRM[id].name, v, d);
                    }
                    prm[id] = keep;
                }
            }
        }
        ui.page = keep_page;
        wave_win = keep_win;
        check("every page and every value of its knobs: full words (no abbreviation or symbol)", bad == 0u);
    }
    {   /* the messages the screen shows, spoken */
        static const char *const M[][2] = {
            {"FOUND L=0.123", "found Lyapunov exponent 0.123"},
            {"USB: MIDI ONLY (AUDIO OFF)", "U S B, MIDI only audio off"},
            {"MIDI NOTES: ALWAYS SEMITONES", "MIDI notes, always semitones"},
            {"RATE 1/16T", "rate sixteenth note triplets"},
            {"ROOT C#", "root C sharp"},
            {"OCTAVE -2", "octave minus 2"},
            {"DEPTH +-0.250", "depth plus or minus 0.250"},
            {"H13-H16", "harmonics 13 to 16"},
            {"U12 SAVED", "user 12 saved"},
            {"VELOCITY FROM Y", "velocity from Y"},
            {"SEND NRPN", "send N R P N"},
        };
        uint32_t i, bad = 0;
        for (i = 0; i < sizeof M / sizeof M[0]; i++) {
            char d[200];
            d[0] = 0;
            spk(d, sizeof d, M[i][0]);
            if (strcmp(d, M[i][1]))
                bad++, printf("  (\"%s\": \"%s\")\n", M[i][0], d);
        }
        check("messages spoken (found L, U S B, sync rates, notes, signs, harmonics, presets, axes)", bad == 0u);
    }
    host_sx_out_len = 0;
    sr_heard(said, sizeof said, 0);
    reader_alive = 0;
    frames(400);                                 /* 6.4 s without a HELLO: the reader is gone */
    {
        uint32_t before = host_sx_out_len;
        press(B_SEQ);
        frames(20);
        check("no HELLO for 5 s: the reader gone, nothing more sent", !sr_on() && host_sx_out_len == before);
        press(B_SEQ);
    }
    page_to(PG_HOME);
    frames(4);
    quiet();
}

/* ---------------------------------------------------------------- the algorithms (milestone 9) --- */
static uint32_t period_of(uint32_t algo, const int16_t *m)   /* distinct x values after the start is forgotten */
{
    float c[NCOEF], st[4], seen[64];
    uint32_t i, k, n = 0;
    attr_coefs(algo, m, c);
    attr_start(algo, st);
    for (i = 0; i < 3000u; i++)
        attr_map(algo, c, &sp_main, st);
    for (i = 0; i < 200u; i++) {
        attr_map(algo, c, &sp_main, st);
        for (k = 0; k < n && fabsf(seen[k] - st[0]) > 1e-4f; k++)
            ;
        if (k == n) {
            if (n == 64u)
                return 999u;
            seen[n++] = st[0];
        }
    }
    return n;
}

static const char *const ALGO_SHOT[ALGO_MAX + 1u] = {"strange", "logistic", "henon", "lorenz", "dejong", "clifford",
                                                     "rossler", "thomas", "sprott"};

static void algos(void)
{
    uint32_t f, a, i, bad = 0, chaotic = 0;
    char b[64];
    /* every factory preset: loads its algorithm, stays bounded, sounds, its trail in its window */
    for (f = 0; f < NFACT; f++) {
        int ok = 0;
        int32_t l;
        int16_t m[NCOEF];
        uint32_t peakh = 0, k;
        quiet();
        preset_apply(f);
        for (i = 0; i < NCOEF; i++)
            m[i] = coef_m[i];
        l = attr_lyap_m(prm[P_ALGO], m, &ok);
        chaotic += l >= attr_ly_min(prm[P_ALGO]);
        fm1_in.notes = 1u << 12;
        render(FS / 2u);
        for (i = 0; i < 64u; i++)
            for (k = 0; k < 3u; k++) {
                uint32_t v = (uint32_t)abs(hist[(hist_n - 1u - i) % HN][k]);
                peakh = v > peakh ? v : peakh;
            }
        if (l == LY_NONE || !ok || peak(buf, FS / 2u) < 500 || peakh > (uint32_t)(6.0f * HQ) ||
            snd.sines != snd.filled * attr_axes(prm[P_ALGO]))
            bad++, printf("  (F%02u %s: L %d, spread %d, peak %d, trail %u, sines %u)\n", f + 1u, ALGO_N[prm[P_ALGO]],
                          (int)l, ok, (int)peak(buf, FS / 2u), peakh, snd.sines);
        fm1_in.notes = 0;
    }
    printf("  (%u of %u factory presets chaotic, the rest periodic on purpose)\n", chaotic, NFACT);
    check("every factory preset: bounded, spreading, sounding, its trail in its window, a sine an axis", bad == 0u);
    check("... 57 chaotic, 3 periodic (LOGISTIC's 4 and 3, HENON's 7)", chaotic == NFACT - 3u);
    {
        psound_t p;
        uint32_t p17, p18, p24;
        preset_get(16, &p);
        p17 = period_of(AL_LOGISTIC, p.p.coef);
        preset_get(17, &p);
        p18 = period_of(AL_LOGISTIC, p.p.coef);
        preset_get(23, &p);
        p24 = period_of(AL_HENON, p.p.coef);
        printf("  (periods: F17 %u, F18 %u, F24 %u)\n", p17, p18, p24);
        check("F17 LOGISTIC 3.5: a loop of 4; F18 3.83: of 3; F24 HENON 1.3: of 7", p17 == 4u && p18 == 3u && p24 == 7u);
    }
    {   /* F17 at DEPTH 1: the four pitches in turn, as MIDI notes too */
        uint32_t pkt, notes[16], n = 0;
        quiet();
        preset_apply(16);
        prm[P_NDIV] = 1;
        fm1_in.notes = 1u << 12;
        render(FS / 2u);
        drain_out();
        render(FS / 2u);
        while (host_midi_out(&pkt) && n < 16u)
            if (((pkt >> 8) & 0xF0u) == 0x90u && ((pkt >> 24) & 0x7Fu))
                notes[n++] = (pkt >> 16) & 0x7Fu;
        for (i = 4, a = 1; i < n; i++)
            a &= notes[i] == notes[i - 4u];
        check("F17 played: a loop of four notes out (each step's note the one four before)", n >= 12u && a &&
              notes[0] != notes[1] && notes[1] != notes[2]);
        fm1_in.notes = 0;
        prm[P_NDIV] = PRM[P_NDIV].def;
    }
    {   /* SPREAD by the axes: a 1D map in the middle (left = right), a 2D map x left, y right */
        uint32_t same = 1;
        double l2 = 0, r2 = 0;
        quiet();
        preset_apply(19);                        /* F20: LOGISTIC */
        prm[P_SPREAD] = 100;
        prm[P_RVMIX] = 0;
        fm1_in.notes = 1u << 12;
        render(FS / 2u);
        for (i = 0; i < FS / 2u; i++)
            same &= buf[2u * i] == buf[2u * i + 1u];
        quiet();
        preset_apply(20);                        /* F21: HENON */
        prm[P_SPREAD] = 100;
        prm[P_RVMIX] = 0;
        fm1_in.notes = 1u << 12;
        render(FS / 2u);
        for (i = 0; i < FS / 2u; i++) {
            l2 += (double)buf[2u * i] * buf[2u * i];
            r2 += (double)buf[2u * i + 1u] * buf[2u * i + 1u];
        }
        printf("  (HENON at SPREAD 100: left %.0f, right %.0f RMS)\n", sqrt(l2 / (FS / 2u)), sqrt(r2 / (FS / 2u)));
        check("SPREAD: LOGISTIC (1D) in the middle; HENON (2D): both sides, x and y apart", same && l2 > 1e6 && r2 > 1e6);
        fm1_in.notes = 0;
    }
    /* SEARCH for each algorithm: finds one (a flow: its DT kept) */
    for (a = 0, bad = 0; a <= ALGO_MAX; a++) {
        int16_t now[NCOEF] = {0}, out[NCOEF];
        uint32_t tries = 0;
        int got = 0;
        for (i = 0; i < attr_ncoef(a); i++)
            now[i] = ALG[a].c[i].def;
        if (ALG[a].flow)
            now[ALG[a].flow - 1u] = (int16_t)(ALG[a].c[ALG[a].flow - 1u].min + 7);
        while (tries++ < SEARCH_TRIES && !got)
            got = attr_search_try(a, now, out);
        printf("  (SEARCH %s: %s in %u)\n", ALGO_N[a], got ? "found" : "NONE", tries);
        if (!got || (ALG[a].flow && out[ALG[a].flow - 1u] != now[ALG[a].flow - 1u]))
            bad++;
    }
    check("SEARCH: finds one for every algorithm (a flow keeps its DT)", bad == 0u);
    {   /* a flow glides, a map jumps: the largest move a step, in the window */
        float dmax[4] = {0, 0, 0, 0};
        for (a = 0; a < 4u; a++) {
            static const uint8_t F[4] = {20, 24, 33, 36};   /* F21 HENON, F25 LORENZ, F34 ROSSLER, F37 THOMAS */
            quiet();
            preset_apply(F[a]);
            fm1_in.notes = 1u << 12;
            render(FS / 2u);
            for (i = 1; i < 32u; i++) {
                int16_t *p0 = hist[(hist_n - 1u - i) % HN], *p1 = hist[(hist_n - i) % HN];
                float d = fabsf((float)(p1[0] - p0[0])) / HQ;
                dmax[a] = d > dmax[a] ? d : dmax[a];
            }
        }
        printf("  (the largest move a step in x: HENON %.2f, LORENZ %.3f, ROSSLER %.3f, THOMAS %.3f of the window's "
               "4)\n", dmax[0], dmax[1], dmax[2], dmax[3]);
        check("the flows glide (a step < 0.25 of the window's 4, but moving), HENON jumps (> 1)",
              dmax[1] < 0.25f && dmax[2] < 0.25f && dmax[3] < 0.25f && dmax[2] > 0.001f && dmax[3] > 0.001f &&
              dmax[0] > 1.0f);
        fm1_in.notes = 0;
    }
    /* the knobs and the CCs, in each coefficient's range; stored past STRANGE's -2..+2 */
    quiet();
    preset_apply(24);                            /* F25: LORENZ classic */
    page_to(PG_EDIT);
    frames(2);
    check("EDIT on LORENZ: SIGMA, RHO, BETA, DT", page_knob(PG_EDIT, 0) == K_COEF && page_knob(PG_EDIT, 3) == K_COEF + 3u &&
          page_knob(PG_EDIT2, 0) == NONE);
    host_turn(EN_K2, 5);
    frames(2);
    check("RHO: 0.1 a detent, 28.00 -> 28.50, shown so", coef_m[1] == 2850 && msg_on() && !strcmp(ui.msg, "RHO 28.50"));
    host_turn(EN_K4, -100);
    frames(2);
    check("DT: down to its least, 0.001 (never 0)", coef_m[3] == 1);
    host_midi(0xB0, CC_COEF0 + 1u, 127);
    host_midi(0xB0, CC_COEF0 + 2u, 0);
    render(CTL);
    frames(1);
    check("CC in: RHO 127 = 100.00, BETA 0 = 0.10", coef_m[1] == 10000 && coef_m[2] == 10);
    coef_m[1] = 4592;
    coef_m[3] = 5;
    preset_store(4);
    coef_m[1] = 0;
    power_cycle();
    preset_apply(PRE_USER + 4u);
    check("a user slot keeps LORENZ's RHO 45.92 (past STRANGE's 2.000)", prm[P_ALGO] == AL_LORENZ && coef_m[1] == 4592 &&
          coef_m[3] == 5);
    hold_save();
    power_cycle();
    check("the settings too (SAVE held, power cycle)", prm[P_ALGO] == AL_LORENZ && coef_m[1] == 4592);
    prm[P_LTARGET] = 1;
    prm_text(b, P_LTARGET);
    check("LFO TARGET named by the algorithm: RHO", !strcmp(b, "RHO"));
    preset_apply(20);                            /* HENON: two coefficients */
    prm[P_LTARGET] = 2;
    prm_text(b, P_LTARGET);
    check("... HENON's third: NONE (it has two)", !strcmp(b, "NONE"));
    page_to(PG_EDIT);
    frames(2);
    check("EDIT on HENON: A and B only", page_knob(PG_EDIT, 1) == K_COEF + 1u && page_knob(PG_EDIT, 2) == NONE);
    {   /* LOGISTIC with the drift on R: R moves (the sweep), stays below 4 */
        float c[NCOEF], lo = 9, hi = 0;
        int16_t m[NCOEF];
        quiet();
        preset_apply(18);                        /* F19: the route to chaos */
        prm[P_LRATE] = 100;                      /* (fast, to see a whole sweep) */
        fm1_in.notes = 1u << 12;
        for (i = 0; i < 40u; i++) {
            render(FS / 8u);
            for (a = 0; a < NCOEF; a++)
                m[a] = coef_m[a];
            attr_coefs(AL_LOGISTIC, m, c);
            c[0] += f_sin(snd.drift_ph * 6.2831853f) * (float)prm[P_LDEPTH] * 0.01f * 0.125f * 1.2f;   /* (SINE) */
            lo = c[0] < lo ? c[0] : lo;
            hi = c[0] > hi ? c[0] : hi;
        }
        printf("  (LOGISTIC's R under the drift: %.3f .. %.3f)\n", lo, hi);
        check("F19: the LFO sweeps R from a loop of 8 (< 3.56) to the window of 3 (> 3.83)", lo < 3.56f && hi > 3.83f);
        fm1_in.notes = 0;
    }
    {   /* HOME for a factory preset of each (build/shots/home_<algo>.png): the trail as it plays, XY for the 2D ones */
        static const uint8_t F[9] = {0, 19, 20, 24, 27, 30, 33, 36, 38};
        char path[64];
        for (a = 0; a <= ALGO_MAX; a++) {
            quiet();
            preset_apply(F[a]);
            prm[P_VIEW] = (uint8_t)(attr_axes(a) < 3u ? 1u : 0u);
            page_to(PG_HOME);
            fm1_in.notes = 1u << 12;
            for (i = 0; i < 60u; i++) {
                render(FS / 60u / CTL * CTL);
                host_frame();
            }
            app_redraw = 1;
            host_frame();
            snprintf(path, sizeof path, "build/shots/home_%s.png", ALGO_SHOT[a]);
            host_png(path);
            fm1_in.notes = 0;
        }
        prm[P_VIEW] = 0;
    }
    /* the screens for every algorithm at its widest coefficients: nothing cut; EDIT 2's equations */
    host_clipped = 0;
    for (a = 0; a <= ALGO_MAX; a++) {
        uint32_t p2;
        char path[64];
        algo_set(a, 0);
        for (i = 0; i < attr_ncoef(a); i++)
            coef_m[i] = ALG[a].c[i].min < 0 ? (int16_t)(-ALG[a].c[i].max + 112) : ALG[a].c[i].max;
        for (p2 = 0; p2 < 6u; p2++) {
            ui.page = (uint8_t)(p2 == 0 ? PG_HOME : p2 == 1 ? PG_EDIT : p2 == 2 ? PG_EDIT2 : p2 == 3 ? PG_LFO : PG_HOME);
            prm[P_LTARGET] = (uint8_t)(p2 & 1u ? 0u : 4u);
            msg(ALGO_N[a]);
            app_redraw = 1;
            host_frame();
            if (p2 == 2) {
                snprintf(path, sizeof path, "build/shots/edit2_%s.png", ALGO_SHOT[a]);
                host_png(path);
            }
        }
        page_to(PG_EDIT);
        app_redraw = 1;
        host_frame();
        snprintf(path, sizeof path, "build/shots/edit_%s.png", ALGO_SHOT[a]);
        host_png(path);
    }
    printf("  (layout: %u cut)\n", host_clipped);
    check("every algorithm's EDIT, EDIT 2, LFO, HOME at its widest values: nothing cut (build/shots/edit*_*.png)",
          host_clipped == 0u);
    {   /* the screen reader: the names and the equations in words */
        char d[SPK_D];
        algo_set(AL_LORENZ, 0);
        ui.page = PG_EDIT2;
        d[0] = 0;
        spk_page(d, sizeof d);
        check("spoken: LORENZ's EDIT 2 (a flow, sigma, rho, beta, the time step)",
              strstr(d, "Z changes by X times Y, minus beta times Z") != 0);
        ui.page = PG_EDIT;
        d[0] = 0;
        spk_page(d, sizeof d);
        printf("  (EDIT on LORENZ: \"%s\")\n", d);
        check("... its EDIT: coefficient sigma 10.00, rho 28.00, beta 2.67, time step 0.010",
              strstr(d, "coefficient sigma 10.00, coefficient rho 28.00, coefficient beta 2.67, coefficient time step "
                        "0.010") != 0);
        d[0] = 0;
        spk(d, sizeof d, "HENON");
        check("... HENON and ROSSLER said as names, DE JONG as words", !strcmp(d, "Henon") &&
              (d[0] = 0, spk(d, sizeof d, "DE JONG"), !strcmp(d, "de jong")) &&
              (d[0] = 0, spk(d, sizeof d, "ROSSLER"), !strcmp(d, "Rossler")));
        for (a = 0, bad = 0; a <= ALGO_MAX; a++)     /* (SPROTT: its code instead) */
            bad += a != AL_SPROTT && (!SPK_EQ[a] || !ALG[a].eq[0]);
        algo_set(AL_THOMAS, 0);
        ui.page = PG_EDIT2;
        d[0] = 0;
        spk_page(d, sizeof d);
        check("... every algorithm's equations, shown and spoken; THOMAS's: sine of Y, minus B times X",
              bad == 0u && strstr(d, "X changes by sine of Y, minus B times X") != 0);
    }
    algo_set(AL_STRANGE, 0);
    preset_apply(0);
    page_to(PG_HOME);
    frames(2);
    quiet();
}

/* ---------------------------------------------------------------- SPROTT --- */
static int32_t sp_l(const char *shorthand)       /* a code's L as the firmware measures it (-1000000: not a code) */
{
    char b[CODE_N];
    sprott_t p;
    float c[NCOEF] = {0};
    int ok;
    if (!sp_expand(shorthand, b) || !sp_parse(b, &p))
        return LY_NONE;
    c[0] = (float)sp_type_idx(p.t);
    c[1] = 1.0f;
    c[2] = (float)(uint8_t)b[1];
    c[3] = 0.1f;
    return attr_lyap(AL_SPROTT, c, &p, &ok);
}

static void sprott(void)
{
    char b[CODE_N], v[32], d[SPK_D];
    uint32_t t, i, bad, n;
    sprott_t p;
    /* his shorthand, his types */
    check("SPROTT shorthand: EWM?MPM2WM4 (Henon) is EWM?MPMMWMMMM", sp_expand("EWM?MPM2WM4", b) &&
          !strcmp(b, "EWM?MPMMWMMMM"));
    check("... a digit after a count is a coefficient: Rossler's ...M30M ends MMM0M",
          sp_expand("QM5IM2IM2QM3NM4NM3QM30M", b) && str_len(b) == 31u && !strcmp(b + 26, "MMM0M"));
    check("... not a code: a type not offered (K: 105 coefficients), too short, too long",
          !sp_expand("KMM", b) && !sp_expand("EMM", b) && !sp_expand("EWM?MPM2WM5", b));
    {
        static const uint8_t M[NSPT] = {3, 4, 5, 6, 12, 20, 30, 42, 30, 60, 60, 30, 60, 60, 10, 14, 14, 18, 6, 9};
        for (bad = 0, t = 0; t < NSPT; t++)
            bad += !sp_info((uint8_t)SP_TYPES[t], &p) || p.m != M[t];
        check("the types' coefficients as Appendix E: A 3 .. H 42, I 30, J 60, M 60, Q 30, R 60, U 60, Y .. ^",
              bad == 0u);
        check("... I: 3 axes; M, U: 4 dimensions, 3 heard; Q, U, ^: flows",
              sp_info('I', &p) && p.nax == 3u && !p.flow && sp_info('M', &p) && p.d == 4u && p.nax == 3u &&
              sp_info('U', &p) && p.flow && p.d == 4u && sp_info('Q', &p) && p.flow && p.d == 3u &&
              sp_info('^', &p) && p.flow && p.nax == 2u);
    }
    {   /* L: as a reference model (tools: Appendix E in Python, doubles) measures it; the book's beside */
        static const struct { const char *code, *name; int32_t ref, book; } BK[] = {
            {"EMVWMGCMaMaRM", "Tinkerbell", 285, 270}, {"YWMW<M2RM3", "Lozi", 664, 680},
            {"YCMC2M2WM3", "gingerbread man", 80, 110}, {"\\MWM4dWqMW2M3dWq", "Chirikov", 30, 40},
            {"QMCM3WM5iM2L2M7NM4JM", "Lorenz", 12, 15}, {"^W2CM2KMRD", "Duffing", 13, 15},
            {"EWM?MPM2WM4", "Henon", 588, 600}};
        for (bad = 0, i = 0; i < sizeof BK / sizeof BK[0]; i++) {
            int32_t l = sp_l(BK[i].code), tol = BK[i].ref / 4 + 3;   /* (1200 steps in float: within ~25 %) */
            printf("  (L %s: %d, the model %d, the book %d)\n", BK[i].name, (int)l, (int)BK[i].ref, (int)BK[i].book);
            bad += l < BK[i].ref - tol || l > BK[i].ref + tol;
        }
        check("SPROTT's L: Tinkerbell, Lozi, gingerbread man, Chirikov, Lorenz, Duffing, Henon as the model (+-25 %)",
              bad == 0u);
    }
    /* F39: his strongest 2D quadratic map; EDIT's four */
    quiet();
    preset_apply(38);
    page_to(PG_EDIT);
    frames(2);
    sp_expand(SP_DEF, b);
    check("F39: SPROTT, its code; TYPE E, AT 1, VALUE its first", prm[P_ALGO] == AL_SPROTT && !strcmp(sp_code, b) &&
          coef_m[0] == 4 && coef_m[1] == 1 && coef_m[2] == b[1]);
    knob_value(K_COEF, v);
    check("EDIT: TYPE \"E 2D MAP\"", !strcmp(v, "E 2D MAP"));
    knob_value(K_COEF + 1u, v);
    check("... AT \"1 OF 12\"", !strcmp(v, "1 OF 12"));
    knob_value(K_COEF + 2u, v);
    check("... VALUE \"M +0.0\" (M: 0)", !strcmp(v, "M +0.0"));
    knob_value(K_COEF + 3u, v);
    check("... DT \"-\" (a map has none)", !strcmp(v, "-"));
    fm1_in.notes = 1u << 12;
    render(FS / 2u);
    {
        uint32_t peakh = 0, k, moved = 0;
        for (i = 0; i < 64u; i++)
            for (k = 0; k < 3u; k++) {
                uint32_t a = (uint32_t)abs(hist[(hist_n - 1u - i) % HN][k]);
                peakh = a > peakh ? a : peakh;
                moved += hist[(hist_n - 1u - i) % HN][k] != hist[(hist_n - 2u - i) % HN][k];
            }
        check("... the ISR plays the code (its copy, the window measured: the trail within +-2.1, moving)",
              sp_isr.t == 'E' && !memcmp(sp_isr.a, sp_main.a, sizeof sp_isr.a) && peakh <= (uint32_t)(2.1f * HQ) &&
              moved > 20u && peak(buf, FS / 2u) > 500);
    }
    host_turn(EN_K2, 2);
    frames(2);
    check("AT +2: 3, VALUE shows the third (P +0.3)", coef_m[1] == 3 && coef_m[2] == 'P' && msg_on() &&
          !strcmp(ui.msg, "AT 3 OF 12"));
    host_turn(EN_K3, 5);
    frames(2);
    render(FS / 10u);                            /* (a step or more: the ISR takes the new code at its next) */
    printf("  (VALUE turned: \"%s\", the code %s, edited %d, the ISR's a3 %.2f)\n", ui.msg, sp_code, edited(),
           sp_isr.a[2]);
    check("VALUE +5: the code's third is U (+0.8), shown, edited; the ISR has it",
          sp_code[3] == 'U' && !strcmp(ui.msg, "VALUE U +0.8") && edited() && sp_isr.a[2] > 0.79f &&
          sp_isr.a[2] < 0.81f);
    host_midi(0xB0, CC_COEF0 + 2u, 127);
    render(CTL);
    frames(2);
    check("CC 110 (VALUE) 127: ~ (+4.9)", sp_code[3] == '~' && coef_m[2] == 126);
    prm[P_LTARGET] = 1;
    prm_text(v, P_LTARGET);
    prm[P_LTARGET] = 2;
    prm_text(b, P_LTARGET);
    check("LFO TARGET: AT never drifts (NONE), VALUE does", !strcmp(v, "NONE") && !strcmp(b, "VALUE"));
    prm[P_LTARGET] = 0;
    /* TYPE: a code of the new type, then SEARCH finds one (a frame's budget of candidates at a time) */
    host_turn(EN_K1, 4);                         /* E -> I: 3D quadratic */
    frames(1);
    check("TYPE +4: I (3D), the code all M, SEARCH on", sp_code[0] == 'I' && str_len(sp_code) == 31u && srch.active);
    for (n = 0; srch.active && n < 2u * SEARCH_TRIES; n++)
        host_frame();
    printf("  (SEARCH I: %u frames, %s, L %d)\n", n, sp_code, (int)srch.lyap_m);
    check("... found: a chaotic 3D code, its L measured", srch.result == 1 && sp_code[0] == 'I' &&
          srch.lyap_m >= 10 && attr_axes(AL_SPROTT) == 3u);
    for (bad = 0, t = 0; t < NSPT; t++) {        /* every type within SEARCH's frames */
        int16_t now[NCOEF] = {(int16_t)t, 1, 77, 100}, out[NCOEF];
        for (n = 0; n < SEARCH_TRIES && !attr_search_try(AL_SPROTT, now, out); n++)
            ;
        printf("  (SEARCH %c: %u frames)\n", SP_TYPES[t], n);
        bad += n >= SEARCH_TRIES || (uint32_t)(uint8_t)sp_found[0] != (uint8_t)SP_TYPES[t];
    }
    check("SEARCH finds a code of every type within its frames", bad == 0u);
    /* stored: a user slot, the settings, another app's codes, a damaged one */
    preset_apply(40);                            /* F41: Tinkerbell */
    sp_expand("EMVWMGCMaMaRM", b);
    preset_store(6);
    power_cycle();
    preset_apply(PRE_USER + 6u);
    check("a user slot keeps its code (power cycle): Tinkerbell", prm[P_ALGO] == AL_SPROTT && !strcmp(sp_code, b));
    preset_apply(47);                            /* F48: Lorenz's code */
    sp_expand("QMCM3WM5iM2L2M7NM4JM", b);
    hold_save();
    power_cycle();
    check("the settings keep it (SAVE held, power cycle): Lorenz, a flow at DT 0.100",
          prm[P_ALGO] == AL_SPROTT && !strcmp(sp_code, b) && sp_main.flow && coef_m[3] == 100);
    {
        uint8_t other[300];
        memset(other, 7, sizeof other);
        store_save(CODE_SLOT, 0x12345678u, other, sizeof other);   /* (both copies: the slot's A and B) */
        store_save(CODE_SLOT, 0x12345678u, other, sizeof other);
        power_cycle();
        sp_expand(SP_DEF, b);
        check("another app's codes: the default code (the settings still SPROTT)", prm[P_ALGO] == AL_SPROTT &&
              !strcmp(sp_code, b) && users.used[6]);
        memcpy(codes.user[6], "KXXX", 5);
        preset_apply(PRE_USER + 6u);
        check("a slot's code that is none: the default", !strcmp(sp_code, b));
    }
    /* EDIT 2: the type and the code, shown and spoken */
    preset_apply(45);                            /* F46: 3D cubic, the longest */
    page_to(PG_EDIT2);
    frames(2);
    host_clipped = 0;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/edit2_sprott_j.png");
    check("EDIT 2 with a 61-character code: nothing cut (build/shots/edit2_sprott_j.png)", host_clipped == 0u);
    preset_apply(38);
    d[0] = 0;
    spk_page(d, sizeof d);
    printf("  (EDIT 2 on F39: \"%s\")\n", d);
    check("spoken: the type in words, then the code character by character",
          strstr(d, "E, 2 D quadratic map. code E, M, Q, P, U, K") != 0);
    sp_expand("EWM?MPM2WM4", b);
    sp_set_code(b);
    coef_m[1] = 3;
    frames(2);
    d[0] = 0;
    spk_value(d, sizeof d, K_COEF + 2u);
    check("... a character that is no letter: VALUE \"? -1.4\" said \"question mark minus 1.4\"",
          !strcmp(d, "question mark minus 1.4"));
    fm1_in.notes = 0;
    algo_set(AL_STRANGE, 0);
    preset_apply(0);
    page_to(PG_HOME);
    frames(2);
    quiet();
}

/* DISPLAY: 1D and 2D algorithms flat (no turn, no tilt), LINES, each algorithm its hue */
static void display(void)
{
    static int16_t px0[TRAIL], py0[TRAIL];
    uint32_t a, b, i, k, n, m, same, lit;
    float dist[4];
    quiet();
    /* the hues: one each, all different, light enough for the 1-bit stream; drawn at once, a preset or CC too */
    page_to(PG_EDIT);                            /* (the values' bars: the theme's colour) */
    for (a = 0; a <= ALGO_MAX; a++) {
        algo_set(a, 0);
        ui.msg[0] = 0;
        host_frame();
        for (i = 0, lit = 0; i < 240u * 240u; i++)
            lit += host_fb[i] == ALGO_HUE[a];
        check(ALGO_N[a], T_THEME == ALGO_HUE[a] && lit > 20u &&
                             so_lum(ALGO_HUE[a]) > so_lum(T_BG) + (255u - so_lum(T_BG)) / 5u + 40u);
        for (b = 0; b < a; b++)
            if (ALGO_HUE[b] == ALGO_HUE[a])
                check("  a hue of its own", 0);
    }
    preset_apply(24);                            /* (F25: LORENZ) */
    host_frame();
    check("a preset of another algorithm: its hue", T_THEME == ALGO_HUE[AL_LORENZ] && ui.hue_algo == AL_LORENZ);
    check("  the selection and tint follow it", T_SEL == ux_mix(T_BG, ALGO_HUE[AL_LORENZ], UI_SEL_PCT));

    /* the flat view */
    algo_set(AL_HENON, 0);
    check("view: HENON 2D, LOGISTIC 1D, LORENZ 3D",
          !strcmp(view_name(), "2D") && (algo_set(AL_LOGISTIC, 0), !strcmp(view_name(), "1D")) &&
              (algo_set(AL_LORENZ, 0), prm[P_VIEW] = 0, !strcmp(view_name(), "3D")));
    for (a = 0; a <= ALGO_MAX; a++) {            /* (SPROTT's types: by their axes) */
        algo_set(a, 0);
        if ((attr_axes(a) < 3u) != view_flat())
            check("  flat exactly when it has fewer than 3 axes", 0);
    }
    algo_set(AL_HENON, 0);
    prm[P_SPIN] = 100;
    prm[P_VIEW] = 0;
    prm[P_LINES] = 0;
    page_to(PG_HOME);
    fm1_in.notes = 1u << 12;
    for (i = 0; i < 30u; i++) {
        render(FS / 60u / CTL * CTL);
        host_frame();
    }
    prm[P_RUN] = 0;                              /* (still: only the turn could move it) */
    render(CTL);
    project(0, 240, AREA_H, &ui.scale, 1000u);
    memcpy(px0, ui.px, sizeof px0);
    memcpy(py0, ui.py, sizeof py0);
    project(2, 240, AREA_H, &ui.scale, 1500u);  /* (another time, another VIEW) */
    check("2D: the same picture at any time and any VIEW (no turn)",
          ui.npts > 20u && !memcmp(px0, ui.px, sizeof px0) && !memcmp(py0, ui.py, sizeof py0));
    {
        float a0, b0, a1, b1;
        const int16_t *q = hist[(hist_n - 1u) % HN];
        view_ab(0, 1, q, 0.6f, 0.8f, &a0, &b0);
        view_ab(1, 0, q, 0.6f, 0.8f, &a1, &b1);
        check("2D: x across, y up, no tilt (as XY)", a0 == a1 && b0 == b1);
    }
    n = sig_view();
    fm1_ms += 100u;
    check("2D with 3D SPIN: no new picture every frame", sig_view() == n);
    press(B_HOME);
    check("HOME on HOME, 2D: the view stays, \"2D: ONE FLAT VIEW\"", prm[P_VIEW] == 0u && !strcmp(ui.msg, "2D: ONE FLAT VIEW"));
    algo_set(AL_LORENZ, 0);
    for (i = 0; i < 30u; i++) {
        prm[P_RUN] = 1;
        render(FS / 60u / CTL * CTL);
        host_frame();
    }
    prm[P_RUN] = 0;
    project(0, 240, AREA_H, &ui.scale, 1000u);
    memcpy(px0, ui.px, sizeof px0);
    project(0, 240, AREA_H, &ui.scale, 1500u);
    check("3D still turns", memcmp(px0, ui.px, sizeof px0) != 0);

    /* LINES: LINEAR the states; SPLINE through every one; CUBIC and QUARTIC near them, QUARTIC the smoother */
    prm[P_SPIN] = 0;
    for (m = 0; m < 4u; m++) {
        int32_t x0 = 32767, x1 = -32767, y0 = 32767, y1 = -32767, inside = 1;
        uint32_t hit = 0;
        float sum = 0.0f;
        prm[P_LINES] = (uint8_t)m;
        project(0, 240, AREA_H, &ui.scale, 0u);
        for (k = 0; k < ui.npts; k++) {
            uint32_t best = 0xFFFFFFFFu;
            x0 = ui.px[k] < x0 ? ui.px[k] : x0;
            x1 = ui.px[k] > x1 ? ui.px[k] : x1;
            y0 = ui.py[k] < y0 ? ui.py[k] : y0;
            y1 = ui.py[k] > y1 ? ui.py[k] : y1;
            for (i = 0; i < ui.nl; i++) {
                int32_t dx = ui.lx[i] - ui.px[k], dy = ui.ly[i] - ui.py[k];
                uint32_t d = (uint32_t)(dx * dx + dy * dy);
                best = d < best ? d : best;
            }
            hit += best == 0u;
            sum += (float)best;
        }
        dist[m] = sum / (float)ui.npts;
        for (i = 0; i < ui.nl; i++)
            inside &= ui.lx[i] >= x0 - 1 && ui.lx[i] <= x1 + 1 && ui.ly[i] >= y0 - 1 && ui.ly[i] <= y1 + 1;
        for (i = 0, same = 1; i + 1u < ui.nl; i++)
            same &= ui.lk[i] <= ui.lk[i + 1u] && ui.lk[i] < ui.npts;
        printf("   (%s: %u points for %u states, %u passed through, %.1f px^2 from them on average)\n", LINES_N[m],
               ui.nl, ui.npts, hit, (double)dist[m]);
        check(LINES_N[m], ui.npts > 30u && ui.nl <= TRAIL * LINE_SUB + 1u && same &&
                              (m == 0u ? ui.nl == ui.npts && !memcmp(ui.lx, ui.px, ui.npts * 2u) && hit == ui.npts
                               : m == 1u ? ui.nl > ui.npts && hit == ui.npts
                                         : ui.nl > ui.npts && inside && hit < ui.npts));
    }
    check("QUARTIC smoother than CUBIC (further from the corners), both off the states", dist[3] > dist[2] && dist[2] > 0.0f);
    {   /* build/shots/lines_<algo>_<mode>.png: a flow and a map as they play, each way of joining */
        static const uint8_t F[2] = {24, 30};    /* (F25 LORENZ, F31 CLIFFORD) */
        static const char *const NM[2] = {"lorenz", "clifford"};
        char path[64];
        for (a = 0; a < 2u; a++) {
            quiet();
            preset_apply(F[a]);
            prm[P_RUN] = 1;
            page_to(PG_HOME);
            fm1_in.notes = 1u << 12;
            for (i = 0; i < 90u; i++) {
                render(FS / 60u / CTL * CTL);
                host_frame();
            }
            prm[P_RUN] = 0;
            for (m = 0; m < 4u; m++) {
                prm[P_LINES] = (uint8_t)m;
                host_clipped = 0;
                app_redraw = 1;
                host_frame();
                check("  drawn inside the screen", host_clipped == 0);
                snprintf(path, sizeof path, "build/shots/lines_%s_%s.png", NM[a], LINES_N[m]);
                host_png(path);
            }
            fm1_in.notes = 0;
        }
    }
    prm[P_LINES] = 3;
    page_to(PG_DISP);
    host_frame();
    host_png("build/shots/page_display.png");
    check("DISPLAY: VIEW, 3D SPIN, LINES", page_knob(PG_DISP, 0) == P_VIEW && page_knob(PG_DISP, 1) == P_SPIN &&
                                                page_knob(PG_DISP, 2) == P_LINES && PRM_CC[P_LINES] == 9u);
    algo_set(AL_CLIFFORD, 0);
    host_frame();
    {
        char b[16];
        prm_text(b, P_VIEW);
        check("DISPLAY: VIEW on a 2D algorithm says 2D", !strcmp(b, "2D"));
    }
    prm[P_LINES] = 0;
    prm[P_SPIN] = PRM[P_SPIN].def;
    prm[P_RUN] = 1;
    fm1_in.notes = 0;
    page_to(PG_HOME);
    quiet();
}

/* DELAY (fx.c dly_block): an impulse through it; its time, repeats, ping-pong, sync; off and on; presets; the pages */
static uint32_t dly_run(int32_t *outl, int32_t *outr, uint32_t len, int32_t imp_l, int32_t imp_r, float spq)
{   /* an impulse at sample 0, len samples out (outl / outr), in blocks of CTL; the first nonzero after 0 */
    static int32_t lr[2u * CTL];
    uint32_t i, b, first = 0;
    for (b = 0; b < len / CTL; b++) {
        memset(lr, 0, sizeof lr);
        if (!b) {
            lr[0] = imp_l;
            lr[1] = imp_r;
        }
        dly_block(lr, CTL, spq);
        for (i = 0; i < CTL; i++) {
            outl[b * CTL + i] = lr[2u * i];
            outr[b * CTL + i] = lr[2u * i + 1u];
            if (!first && b * CTL + i > 0u && (lr[2u * i] || lr[2u * i + 1u]))
                first = b * CTL + i;
        }
    }
    return first;
}

static uint32_t dly_peak_at(const int32_t *o, uint32_t at, int32_t *v)   /* the largest |sample| within +-8 of at */
{
    uint32_t i, best = at;
    int32_t m = 0;
    for (i = at > 8u ? at - 8u : 0u; i <= at + 8u; i++)
        if (abs(o[i]) > m)
            m = abs(o[i]), best = i;
    *v = m;
    return best;
}

/* the bank clean: no hiss of 192 roundings, no zipper of states coming and going at high RATEs (LORENZ's sines stay
 * under ~1.2 kHz at C4: whatever is over 3 kHz is the engine's own noise) */
static void clean(void)
{
    double fl, z80, z46;
    uint32_t k;
    quiet();
    prm_defaults();
    algo_set(AL_LORENZ, 0);
    prm[P_DEPTH] = 64;
    prm[P_RATE] = 100;                           /* (500 a second: the cloud full at once ...) */
    for (k = 0; k < 4u; k++)
        host_frame();
    fm1_in.notes = 1u << 7;                      /* C4 */
    render(FS);
    prm[P_RUN] = 0;                              /* (... then frozen: the pitches hold, only the floor heard) */
    render(FS);
    render(FS);
    fl = hf_db(buf, FS, 3000.0);
    check("frozen: the cloud stays full (64 states, 192 sines)", snd.filled == 64u && snd.sines == 192u);
    prm[P_RUN] = 1;
    prm[P_RATE] = 46;                            /* 12 a second */
    render(FS);
    render(FS);
    z46 = hf_db(buf, FS, 3000.0);
    prm[P_RATE] = 80;                            /* 126 a second */
    render(FS);
    render(FS);
    z80 = hf_db(buf, FS, 3000.0);
    printf("   (over 3 kHz: %.1f dB held, %.1f at 12/s, %.1f at 126/s; unfaded and rounded each: -60, -65, -57)\n", fl,
           z46, z80);
    check("the bank's floor: over 3 kHz < -70 dB (192 sines, the sum 4 bits finer)", fl < -70.0);
    check("LORENZ at 126/s, DEPTH 64: no zipper (over 3 kHz < -65 dB; each state faded in and out)", z80 < -65.0 &&
                                                                                                  z46 < -70.0);
    for (k = 0; k < 20u; k++) {                  /* shedding at 500/s: a step comes in every removal's fade */
        snd.shed_lim = (uint8_t)(k & 1u ? 0u : 48u);
        prm[P_RATE] = 100;
        render(4096);
        if (!(k & 1u) && snd.depth > 56u)
            break;
    }
    snd.shed_lim = 0;
    check("shedding at 500/s: the bank shrinks all the same (a step ends a removal)", k == 20u);
    quiet();
    prm_defaults();
    algo_set(AL_STRANGE, 0);
    host_frame();
}

static void delay(void)
{
    static int32_t ol[3u * FS], orr[3u * FS];
    uint32_t t, first, i, p1, p2, p3;
    int32_t v1, v2, v3, w1, w2;
    psound_t ps;
    quiet();
    app_audio_stop();
    render(CTL);
    prm[P_DMIX] = 100;
    prm[P_DFB] = 0;
    prm[P_DTONE] = 100;
    prm[P_DMODE] = 0;
    prm[P_DSYNC] = 0;
    prm[P_DTIME] = 70;
    t = (uint32_t)dly_target(0.0f);
    rv.dmix = 0.01f * 100.0f * DLY_OUT;          /* (the mix at once: no fade-in under the first echo) */
    first = dly_run(ol, orr, FS, 20000, 0, 0.0f);
    printf("   (TIME 70: %u samples, %.1f ms; first echo at %u)\n", t, 1000.0 * t / FS, first);
    for (i = 1, v1 = 0; i < FS; i++)             /* (beside it only the DC kept out of the line: a faint 10 Hz) */
        if (i < first || i > first + 2u)
            v1 = abs(ol[i]) > v1 ? abs(ol[i]) : v1;
    check("DELAY: one echo of an impulse at TIME (252 ms at 70), left only, FEEDBACK 0: no more",
          abs((int)first - (int)t) <= 2 && t > 11000u && t < 11300u && v1 < 40 && orr[first] == 0);
    dly_peak_at(ol, t, &v1);
    printf("   (echo peak %d)\n", v1);
    check("  at about the level that went in (MIX 100 %, TONE open: within 3 dB)", v1 > 14000 && v1 < 28000);

    app_audio_stop();                            /* FEEDBACK 50: a second echo at 2 x TIME, about half */
    prm[P_DFB] = 50;
    rv.dmix = DLY_OUT;
    dly_run(ol, orr, 3u * FS / 2u / CTL * CTL, 20000, 0, 0.0f);
    dly_peak_at(ol, t, &v1);
    p2 = dly_peak_at(ol, 2u * t, &v2);
    check("FEEDBACK 50: the second echo at 2 x TIME, half the first (+-20 %)",
          abs((int)p2 - (int)(2u * t)) <= 3 && v2 > v1 * 4 / 10 && v2 < v1 * 6 / 10);

    app_audio_stop();                            /* PING-PONG: L, R, L */
    prm[P_DMODE] = 1;
    rv.dmix = DLY_OUT;
    dly_run(ol, orr, 3u * FS / CTL * CTL, 20000, 0, 0.0f);
    p1 = dly_peak_at(ol, t, &v1);
    dly_peak_at(orr, t, &w1);
    p2 = dly_peak_at(orr, 2u * t, &v2);
    dly_peak_at(ol, 2u * t, &w2);
    p3 = dly_peak_at(ol, 3u * t, &v3);
    check("PING-PONG: the repeats cross, left, right, left", v1 > 2000 && !w1 && v2 > v1 / 3 && !w2 && v3 > v2 / 3 &&
                                                              abs((int)p1 - (int)t) <= 2 && abs((int)p3 - (int)(3u * t)) <= 4);
    (void)p2;
    prm[P_DMODE] = 0;

    /* SYNC: the time from the tempo (a quarter's samples): 1/8 at 120 BPM = 11025; 1/2 at 40 BPM, 3 s, halved to fit */
    prm[P_DSYNC] = 6;
    check("SYNC 1/8 at 120 BPM: 250 ms", (uint32_t)dly_target((float)FS * 0.5f) == FS / 4u);
    prm[P_DSYNC] = 1;
    check("SYNC 1/2 at 40 BPM: 3 s halved until it fits, 750 ms", (uint32_t)dly_target((float)FS * 1.5f) == FS * 3u / 4u);
    prm[P_DSYNC] = 0;
    prm[P_DTIME] = 100;
    check("TIME 100: 1 s (the line's length)", dly_target(0.0f) > (float)FS * 0.99f && dly_target(0.0f) <= (float)DLY_MAX);
    prm[P_DTIME] = 0;
    check("TIME 0: 10 ms", (uint32_t)dly_target(0.0f) >= 440u && (uint32_t)dly_target(0.0f) <= 442u);

    /* tails end in exact silence; off costs nothing; on again: nothing old comes back */
    app_audio_stop();
    rv.dmix = DLY_OUT;
    dly_run(ol, orr, FS, 20000, 0, 0.0f);
    for (i = FS / 2u, v1 = 0; i < FS; i++)
        v1 |= ol[i] | orr[i];
    check("FEEDBACK 50, 10 ms: the tail ends in exact silence within 0.5 s", !v1 && rv.lp2[0] == 0.0f &&
                                                                              rv.dc[0] == 0.0f && rv.lp2[1] == 0.0f);
    for (i = 0; i < DLY_LEN; i++)                /* (old sound in the lines, as from long ago) */
        dly_buf[0][i] = dly_buf[1][i] = 12345;
    prm[P_DMIX] = 0;
    rv.dmix = 0.0f;
    first = dly_run(ol, orr, FS / 4u / CTL * CTL, 0, 0, 0.0f);
    check("MIX 0: off, the sound untouched", !first && rv.fresh == 0u);
    prm[P_DMIX] = 100;
    prm[P_DTIME] = 70;
    first = dly_run(ol, orr, FS / 2u / CTL * CTL, 0, 0, 0.0f);
    check("on again: nothing old comes back (only what it wrote since)", !first);
    first = dly_run(ol, orr, FS / CTL * CTL, 10000, 0, 0.0f);
    check("  and its own echo as before", abs((int)first - (int)t) <= 2);
    memset(dly_buf, 0, sizeof dly_buf);
    app_audio_stop();
    render(CTL);

    /* through the instrument: a key, an echo after the release */
    quiet();
    preset_apply(0);
    prm[P_DEPTH] = 1;
    prm[P_REL] = 0;
    prm[P_DMIX] = 80;
    prm[P_DTIME] = 70;
    prm[P_DFB] = 30;
    fm1_in.notes = 1u;
    render(FS / 2u / CTL * CTL);
    fm1_in.notes = 0;
    render(FS / 8u / CTL * CTL);                 /* (the dry gone, the echo of its end still to come) */
    render(FS / 4u / CTL * CTL);
    check("a key released: its echo after it", rms(buf, FS / 4u / CTL * CTL) > 100.0);
    app_audio_stop();
    render(CTL);
    check("app_audio_stop: the echoes cut at once", peak(buf, CTL) == 0);

    /* presets: a sound keeps its delay; a factory one has it off; a slot from before reads it off */
    preset_capture(&ps);
    users.p[5] = ps.p;
    users.used[5] = 1;
    preset_apply(0);
    check("a factory preset: the delay off (MIX 0)", prm[P_DMIX] == 0u && prm[P_DTIME] == PRM[P_DTIME].def);
    preset_apply(PRE_USER + 5u);
    check("a user slot: its delay back (MIX 80, TIME 70, FEEDBACK 30)",
          prm[P_DMIX] == 80u && prm[P_DTIME] == 70u && prm[P_DFB] == 30u && !preset_differs(PRE_USER + 5u));
    prm[P_DFB] = 31;
    check("  a delay change: EDITED", preset_differs(PRE_USER + 5u));
    for (i = 0; i < NDLY; i++)
        users.p[5].prm[PRE_DLY + i] = 0;         /* (a slot from before the delay) */
    preset_check(&users.p[5], users.harm[5]);
    preset_apply(PRE_USER + 5u);
    check("a slot from before the delay: off, the defaults", prm[P_DMIX] == 0u && prm[P_DFB] == PRM[P_DFB].def);
    users.used[5] = 0;

    /* the pages: FX, again DELAY, again DELAY 2, again FX; TIME in SYNC is the division */
    page_to(PG_HOME);
    press(B_FX);
    check("FX: FX", ui.page == PG_FX);
    press(B_FX);
    check("FX again: DELAY (MIX, TIME, FEEDBACK, TONE), FX's LED on", ui.page == PG_DLY && host_led[panel.btn[B_FX]] &&
                                                                       page_knob(PG_DLY, 1) == P_DTIME);
    host_png("build/shots/page_delay.png");
    press(B_FX);
    check("again: DELAY 2 (MODE, SYNC)", ui.page == PG_DLY2 && page_knob(PG_DLY2, 1) == P_DSYNC);
    host_png("build/shots/page_delay2.png");
    press(B_FX);
    check("again: FX", ui.page == PG_FX);
    prm[P_DSYNC] = 6;
    {
        char b[16];
        prm_text(b, page_knob(PG_DLY, 1));
        check("SYNC on: DELAY's TIME knob sets the division (1/8)", page_knob(PG_DLY, 1) == P_DSYNC && !strcmp(b, "1/8"));
        prm[P_DSYNC] = 0;
        prm[P_DTIME] = 70;
        prm_text(b, page_knob(PG_DLY, 1));
        check("SYNC FREE: TIME in milliseconds (252 MS)", !strcmp(b, "252 MS"));
    }
    for (i = 0; i < NDLY; i++)
        prm[P_DMIX + i] = PRM[P_DMIX + i].def;
    page_to(PG_HOME);
    quiet();
}

int main(void)
{
    if (system("mkdir -p build/shots"))
        return 1;
    host_adc[FM1_ADC_MASTER] = 1023;             /* MASTER all the way up (the levels below are at full scale) */
    screens();
    controls();
    storage();
    sound();
    wave();
    algos();
    sprott();
    display();
    delay();
    clean();
    usb_audio();
    reader();
    puts(failed ? "APP TEST FAILED" : "app test passed");
    return failed ? 1 : 0;
}
