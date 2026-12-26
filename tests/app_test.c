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
    render(FS / 2u / CTL * CTL);                 /* half a second: the attractor steps (F01, ~126 steps/s) */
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
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT past the last page: HOME", ui.page == PG_HOME);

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
        coef_text(b, 1045);
        check("shown: +1.045, +0.005, -0.050; 64 mHz as 0.064 HZ", !strcmp(b, "+1.045") && (coef_text(b, 5), !strcmp(b, "+0.005")) &&
                                                                       (coef_text(b, -50), !strcmp(b, "-0.050")) &&
                                                                       (fix(b, 64, 1000, 3), !strcmp(b, "0.064")));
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
    check("... and round to CLOCK", ui.page == PG_CLOCK);
    press(B_HOME);

    press(B_ARP);
    render(CTL);                                 /* (CCs leave from the ISR: midi_out has one context) */
    check("ARP: HOLD on, its LED, CC 64 sent", prm[P_HOLD] && host_led[panel.btn[B_ARP]] && host_midi_out(&pkt) &&
                                                pkt == (0x0Bu | 0xB0u << 8 | 64u << 16 | 127u << 24));
    press(B_ARP);
    drain_out();
    check("ARP again: HOLD off", !prm[P_HOLD] && !host_led[panel.btn[B_ARP]]);
    press(B_PLAY);
    check("PLAY: FREEZE (its LED off)", !prm[P_RUN] && !host_led[panel.btn[B_PLAY]]);
    n = hist_n;
    render(FS / 4u / CTL * CTL);
    check("frozen: no steps", hist_n == n);
    press(B_PLAY);
    render(FS / 4u / CTL * CTL);
    check("PLAY again: running, the steps go on", prm[P_RUN] && hist_n > n + 20u);
    press(B_SEQ);
    check("SEQ: MIDI NOTES on, its LED", prm[P_SEQ] && host_led[panel.btn[B_SEQ]]);
    press(B_SEQ);
    drain_out();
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
    check("PRESETS back past F01: the last (F16)", prm[P_PRESET] == 15u);
    host_turn(EN_ALGO, 1);
    host_frame();
    check("ALGORITHM: one in v0.1, the screen says more come", prm[P_ALGO] == 0u && msg_on());

    for (n = 0; n < NCOEF; n++)
        before[n] = coef_m[n];
    press(B_REC);
    for (n = 0; n < SEARCH_TRIES && srch.active; n++)
        host_frame();
    found = srch.result == 1 && memcmp(before, (const void *)coef_m, sizeof before) != 0;
    check("REC: SEARCH finds a chaotic attractor (L >= 0.05)", found && srch.lyap_m >= LY_MIN_M);
    check("... no preset any more, FOUND shown", prm[P_PRESET] == PRE_NONE && msg_on() && !srch.active);
    {
        int ok = 0;
        check("... and its L is what EDIT 2 measures", attr_lyap_m(0, (const int16_t *)coef_m, &ok) == srch.lyap_m && ok);
    }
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
    check("power-on: MASTER read before the audio starts", snd.master_q8 == 256);
    host_frame();
    quiet();
    render(1024);
    check("silence with nothing held", peak(buf, 1024) == 0);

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
        render(2048);
        check("MASTER at 0: silent", peak(buf, 2048) == 0);
        host_adc[FM1_ADC_MASTER] = 1023;
        for (k = 0; k < 400u; k++)
            host_frame();
        render(2048);
        check("MASTER back up: full again", snd.master_q8 == 256);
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
        check("DEPTH 64 -> 16: one state a block, faded (no larger step than steady)", snd.filled == 16u && snd.depth == 16u &&
                                                                                          jump <= steady + steady / 4);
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
        double t1, t2, t_small, cor = 0, el = 0, er = 0;
        int32_t steady = 0, jump = 0, d;
        prm[P_DEPTH] = 4;
        prm[P_RATE] = 80;
        prm[P_SPREAD] = 0;                       /* (the dry the same in both: any difference is the reverb) */
        prm[P_RVMIX] = 60;
        prm[P_RVSIZE] = 80;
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
        for (k = 0; k < 26u; k++)
            render(FS);
        for (i = 0, d = 0; i < RV_TOTAL; i++)
            d |= rv_buf[i] != 0.0f;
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

    preset_apply(0);                             /* the steps' rate: RATE 80 = 0.5 x 1000^0.8 = 125.6 a second */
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
    render(4096);
    check("MAX VOICES 30: 10 states", snd.depth == 10u && snd.sines == 30u);
    prm[P_MAXV] = MAXV_MAX;
    fm1_in.notes = 1u;
    prm[P_DEPTH] = 64;
    prm[P_LEVEL] = 100;
    prm[P_FADE] = 0;
    render(frames);
    check("64 states, LEVEL 100, no fade: saturated to Q15, never beyond", peak(buf, frames) <= 32767);
    quiet();

    /* MIDI notes out: SEQ, every NOTE DIV steps, X Y Z on channels 1 2 3, each on its off */
    preset_apply(0);
    prm[P_SEQ] = 1;
    prm[P_NDIV] = 2;
    prm[P_OUTAXES] = 2;
    prm[P_OUTCH] = 0;
    drain_out();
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
        check("SEQ, NOTE DIV 2, XYZ: ~63 notes a second x 3", ons >= 180u && ons <= 192u && chans == 7u);
    }
    check("... each followed by its off (LENGTH 50 %)", offs >= ons - 3u && offs <= ons);
    prm[P_NDIV] = 64;                            /* long notes (64 steps, LENGTH 100 %): only SEQ off can end them */
    prm[P_NLEN] = 100;
    for (i = 0, ons = 0; i < 400u && !ons; i++) {   /* until a new, long note starts (~0.5 s) */
        render(256);
        while (host_midi_out(&pkt))
            ons += ((pkt >> 8) & 0xF0u) == 0x90u;
    }
    render(256);
    drain_out();
    ons = snd.n_on;
    prm[P_SEQ] = 0;
    render(256);
    n0 = offs = 0;
    while (host_midi_out(&pkt)) {
        n0 += ((pkt >> 8) & 0xF0u) == 0x90u;
        offs += ((pkt >> 8) & 0xF0u) == 0x80u;
    }
    check("SEQ off while 3 notes sound: their offs at once", ons == 3u && offs == 3u);
    check("SEQ off: the last offs sent, no new notes", n0 == 0u && snd.n_on == 0u);
    quiet();

    /* MIDI in: CCs and Program Change, through the main loop */
    host_midi(0xB0, 15, 0);                      /* RANGE: CC 15 at 0 -> 1 */
    host_midi(0xB0, 64, 127);                    /* HOLD */
    host_midi(0xC0, 2, 0);                       /* F03 */
    render(256);
    host_frame();
    check("CC 15: RANGE; CC 64: HOLD; Program Change 2: F03", prm[P_HOLD] == 1u && prm[P_PRESET] == 2u);
    host_midi(0xB0, 15, 127);
    render(256);
    host_frame();
    check("CC 15 at 127: RANGE 72", prm[P_RANGE] == 72u);
    host_midi(0xB0, 64, 0);
    render(256);
    host_frame();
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
    puts(failed ? "APP TEST FAILED" : "app test passed");
    return failed ? 1 : 0;
}
