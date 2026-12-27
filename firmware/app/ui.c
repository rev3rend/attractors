/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The panel (docs/SPEC.md "Controls", "Screens"). The screen, top to bottom:
 *   TOP     0..22    the algorithm, the preset (or a message for 2 s), the CPU
 *   STATUS  22..38   OCT, HOLD, RUN / FREEZE, CLOCK IN, the sines sounding
 *   AREA    38..198  HOME: the view (the trail, two strips of 80); a page: its title and four rows, a small view;
 *                    WAVE: the table's cycle and 16 drawbars; the SAVE screen: the user slots
 *   FOOT    198..240 HOME: the four knobs; a page: what it does
 * The controls: SELECT turns the pages; HOME, EDIT, SCL, ENV, LFO, FX, GLO jump to theirs (HOME on HOME: the next
 * view; EDIT on EDIT: EDIT 2; GLO again: the next GLOBAL page; ARP: WAVE, where SELECT moves the window of four
 * harmonics the knobs set, and past its ends the page); SEQ: HOLD; PLAY: RUN / FREEZE; REC: SEARCH; OCT- / OCT+; ALGORITHM; PRESETS; KNOB 1..4 the page's four values; SAVE tapped: the SAVE screen (PRESETS
 * picks the slot, SAVE stores, any other button cancels), SAVE held: every setting stored (data.c).
 * Lazy drawing by rows: a row is drawn when its signature changes, every row when the page changes or app_redraw.
 * The view and the trail: projected once a frame (FPU), drawn oldest first so the newest is on top. */
#define PAL_CHAOS 10u            /* tools/gen_ui_palettes.py: CHAOS (black, cyan-green; appended: ids are stored) */
#define TOP_H 22
#define STAT_Y 22
#define STAT_H 16
#define AREA_Y 38
#define AREA_H 160
#define STRIP_H 80
#define FOOT_Y 198
#define MSG_W 232u              /* a message's room in the top bar */
#define HOME_HOLD_MS 500u        /* HOME held this long within SAFE_WINDOW_MS of power-on: the safe mode */
#define SAFE_WINDOW_MS 3000u
#define FOOT_H 42
#define ROW_Y 58                 /* the pages' four rows: from here, 35 px each, 146 px wide */
#define ROW_H 35
#define ROW_W 146
#define MINI_X 150               /* the pages' small view: 88 x 88 */
#define MINI_Y 84
#define MINI 88
#define TRAIL 128u               /* states drawn (the sounding ones, DEPTH, brighter) */
#define LINE_SUB 6u              /* LINES: a curve's pieces between two states at most (one each 3 px) */
#define MSG_MS 2000u
#define SAVE_HOLD_MS 1000u
#define LYAP_IDLE_MS 300u        /* the coefficients still this long: their L measured (EDIT 2) */
#define PG_SAVE NPAGES           /* ui.page for the SAVE screen */
#define DRAW_ALL 0xFFu

static struct {
    uint32_t last_buttons;
    uint8_t page, drawn_page, back_page;
    uint32_t sig[8];
    char msg[40];
    uint32_t msg_until;
    uint32_t save_t0;
    uint8_t save_down, save_long, save_slot;
    uint32_t boot_ms, home_t0;   /* power-on (ui_init), HOME's press: the safe mode's window */
    uint8_t home_down, home_long;
    float scale, mini_scale;     /* the view's fit, smoothed */
    uint32_t coef_sig, coef_t;   /* the coefficients' last change (the Lyapunov estimate waits) */
    int16_t px[TRAIL], py[TRAIL];
    uint32_t npts;
    int16_t lx[TRAIL * LINE_SUB + 1u], ly[TRAIL * LINE_SUB + 1u];   /* LINES: the curve, newest first */
    uint8_t lk[TRAIL * LINE_SUB + 1u];           /* (the state each point belongs to: its colour) */
    uint32_t nl;
    uint8_t hue_algo;                            /* the algorithm the theme's hue is for (theme_algo) */
    int32_t master_avg;          /* the MASTER pot x 16, smoothed (0 with master_n 0: not read yet) */
    uint32_t master_n;           /* frames since ui_init (read every 4th, the first at once) */
    uint32_t shed_t;             /* load shedding's last look */
} ui;

static void msg(const char *s)
{
    str_cpy(ui.msg, s, sizeof ui.msg);
    ui.msg_until = fm1_ms + MSG_MS;
}

static int msg_on(void) { return ui.msg[0] && (int32_t)(ui.msg_until - fm1_ms) > 0; }

static uint32_t hmix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

static uint16_t mix565(uint16_t a, uint16_t b, uint32_t t)   /* a -> b by t / 256 */
{
    uint32_t r = ((a >> 11) * (256u - t) + (b >> 11) * t) >> 8, g = (((a >> 5) & 63u) * (256u - t) + ((b >> 5) & 63u) * t) >> 8,
             bl = ((a & 31u) * (256u - t) + (b & 31u) * t) >> 8;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

/* each ALGORITHM its own hue for the theme's colour (values, the trail, the selection), on CHAOS's black: which one
 * plays, at a glance; and so in SCREEN OUT's stream, whose foreground is the theme's colour (scrout.c). Light
 * enough that the 1-bit stream counts the trail as foreground (> a fifth of the way to white) */
#define RGB565(r, g, b) (uint16_t)(((r) >> 3) << 11 | ((g) >> 2) << 5 | (b) >> 3)
static const uint16_t ALGO_HUE[ALGO_MAX + 1u] = {
    RGB565(44, 226, 192),                        /* STRANGE: CHAOS's own aqua */
    RGB565(255, 220, 60),                        /* LOGISTIC: yellow */
    RGB565(255, 150, 40),                        /* HENON: orange */
    RGB565(90, 150, 255),                        /* LORENZ: blue */
    RGB565(255, 85, 85),                         /* DE JONG: red */
    RGB565(255, 100, 210),                       /* CLIFFORD: pink */
    RGB565(175, 120, 255),                       /* ROSSLER: violet */
    RGB565(150, 230, 60),                        /* THOMAS: lime */
    RGB565(70, 200, 255)};                       /* SPROTT: sky */

static void theme_algo(void)                     /* the palette, its theme colour the algorithm's; every row redrawn */
{
    uint32_t a = prm[P_ALGO] <= ALGO_MAX ? prm[P_ALGO] : 0u;
    palette_set(PAL_CHAOS);
    ux.theme = ALGO_HUE[a];
    ux.sel = ux_mix(ux.bg, ux.theme, UI_SEL_PCT);
    ux.tint = ux_mix(ux.bg, ux.theme, UI_TINT_PCT);
    ux.lane = ux_mix(ux.surf, ux.theme, 10);
    ux.gen++;                                    /* (the screen stream's palette cache: stale) */
    ui.hue_algo = (uint8_t)prm[P_ALGO];
    ui.drawn_page = DRAW_ALL;
}

static uint32_t cpu_pct(void) { return audio_cpu_q8 * 100u / 256u; }

static int edited(void)
{
    return prm[P_PRESET] != PRE_NONE && preset_differs(prm[P_PRESET]);
}

/* ---------------------------------------------------------------- the view --- */
/* the trail projected into a w x h box (FPU): ui.px / ui.py, newest first; the fit follows the trail's extent. A 1D or
 * 2D algorithm: its x and y, flat, whatever VIEW and 3D SPIN say (no turn, no tilt). Then LINES joins them: ui.lx /
 * ui.ly, the curve's points newest first, ui.lk the state each one belongs to (its colour) */
static FM1_FPU void view_ab(uint32_t view, int flat, const int16_t *q, float ct, float st, float *a, float *b)
{
    float x = (float)q[0] * (1.0f / HQ), y = (float)q[1] * (1.0f / HQ), z = (float)q[2] * (1.0f / HQ);
    if (flat) {
        *a = x;
        *b = y;
    } else if (view == 0u) {                     /* (tilt 0.4 rad: the 3D view from a little above) */
        float zr = -x * st + z * ct;
        *a = x * ct + z * st;
        *b = y * 0.921061f - zr * 0.389418f;
    } else {
        *a = view == 3u ? y : x;
        *b = view == 1u ? y : z;
    }
}

static FM1_FPU void curve(uint32_t mode, const float *fx, const float *fy, uint32_t cnt)
{
    uint32_t k, j, n = 0;
    if (mode == 0u || cnt < 3u) {                /* LINEAR (and too few states for a curve) */
        for (k = 0; k < cnt; k++) {
            ui.lx[k] = (int16_t)fx[k];
            ui.ly[k] = (int16_t)fy[k];
            ui.lk[k] = (uint8_t)k;
        }
        ui.nl = cnt;
        return;
    }
    for (k = 0; k + 1u < cnt; k++) {             /* the segment from state k to k + 1, its neighbours clamped */
        uint32_t im2 = k >= 2u ? k - 2u : 0u, im1 = k ? k - 1u : 0u, ip2 = k + 2u < cnt ? k + 2u : cnt - 1u;
        float dx = fx[k + 1u] - fx[k], dy = fy[k + 1u] - fy[k], len;
        uint32_t ns;
        dx = dx < 0.0f ? -dx : dx;
        dy = dy < 0.0f ? -dy : dy;
        len = dx > dy ? dx : dy;
        ns = len < 3.0f ? 1u : len >= (float)(3u * LINE_SUB) ? LINE_SUB : (uint32_t)(len * (1.0f / 3.0f)) + 1u;
        for (j = 0; j < ns + (k + 2u == cnt ? 1u : 0u); j++) {   /* (the last segment: its end too) */
            float t = (float)j / (float)ns, t2 = t * t, t3 = t2 * t, w[5], x = 0.0f, y = 0.0f;
            uint32_t i4[5] = {im2, im1, k, k + 1u, ip2}, i;
            if (mode == 1u) {                    /* SPLINE: Catmull-Rom, through every state */
                w[0] = 0.0f;
                w[1] = 0.5f * (-t3 + 2.0f * t2 - t);
                w[2] = 0.5f * (3.0f * t3 - 5.0f * t2 + 2.0f);
                w[3] = 0.5f * (-3.0f * t3 + 4.0f * t2 + t);
                w[4] = 0.5f * (t3 - t2);
            } else if (mode == 2u) {             /* CUBIC: the uniform cubic B-spline */
                float u = 1.0f - t;
                w[0] = 0.0f;
                w[1] = u * u * u * (1.0f / 6.0f);
                w[2] = (3.0f * t3 - 6.0f * t2 + 4.0f) * (1.0f / 6.0f);
                w[3] = (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) * (1.0f / 6.0f);
                w[4] = t3 * (1.0f / 6.0f);
            } else {                             /* QUARTIC: the uniform quartic B-spline, five states a piece */
                float t4 = t2 * t2;
                w[0] = (1.0f - 4.0f * t + 6.0f * t2 - 4.0f * t3 + t4) * (1.0f / 24.0f);
                w[1] = (11.0f - 12.0f * t - 6.0f * t2 + 12.0f * t3 - 4.0f * t4) * (1.0f / 24.0f);
                w[2] = (11.0f + 12.0f * t - 6.0f * t2 - 12.0f * t3 + 6.0f * t4) * (1.0f / 24.0f);
                w[3] = (1.0f + 4.0f * t + 6.0f * t2 + 4.0f * t3 - 4.0f * t4) * (1.0f / 24.0f);
                w[4] = t4 * (1.0f / 24.0f);
            }
            for (i = 0; i < 5u; i++) {
                x += w[i] * fx[i4[i]];
                y += w[i] * fy[i4[i]];
            }
            ui.lx[n] = (int16_t)x;
            ui.ly[n] = (int16_t)y;
            ui.lk[n] = (uint8_t)(t < 0.5f ? k : k + 1u);
            n++;
        }
    }
    ui.nl = n;
}

static FM1_FPU void project(uint32_t view, int32_t w, int32_t h, float *scale, uint32_t now_ms)
{
    static float fx[TRAIL], fy[TRAIL];
    uint32_t n = hist_n, from = hist_from, k, cnt = n - from;
    int flat = view_flat();
    float th = (float)(now_ms % 1000000u) * (float)prm[P_SPIN] * 0.00002f, ct = f_cos(th), st = f_sin(th),
          ext = 0.05f, fit, a, b;
    if (cnt > TRAIL)
        cnt = TRAIL;
    if (cnt > HN)
        cnt = HN;
    for (k = 0; k < cnt; k++) {                  /* the extent first */
        view_ab(view, flat, hist[(n - 1u - k) % HN], ct, st, &a, &b);
        a = a < 0.0f ? -a : a;
        b = b < 0.0f ? -b : b;
        ext = a > ext ? a : ext;
        ext = b > ext ? b : ext;
    }
    fit = (float)((w < h ? w : h) / 2 - 3) / ext;
    *scale = *scale > 0.0f ? *scale + (fit - *scale) * 0.15f : fit;   /* (smoothed: no jump at each new extreme) */
    if (*scale > fit * 1.02f)
        *scale = fit;                            /* (but never out of the box) */
    for (k = 0; k < cnt; k++) {
        view_ab(view, flat, hist[(n - 1u - k) % HN], ct, st, &a, &b);
        fx[k] = (float)(w / 2) + a * *scale;
        fy[k] = (float)(h / 2) - b * *scale;
        ui.px[k] = (int16_t)fx[k];
        ui.py[k] = (int16_t)fy[k];
    }
    ui.npts = cnt;
    curve(prm[P_LINES], fx, fy, cnt);
}

static void draw_trail(int32_t ox, int32_t oy)   /* into the canvas, offset; oldest first */
{
    uint32_t k, depth = snd.depth ? snd.depth : 1u;
    uint16_t col[TRAIL];
    for (k = 0; k < ui.npts; k++) {
        uint32_t t = k < depth ? 40u + 120u * k / depth : 170u + 70u * (k - depth) / (TRAIL - depth + 1u);
        col[k] = mix565(k < depth ? T_THEME : T_MID, T_BG, t > 240u ? 240u : t);
    }
    for (k = ui.nl; k-- > 1u;)
        cv_line(ox + ui.lx[k], oy + ui.ly[k], ox + ui.lx[k - 1u], oy + ui.ly[k - 1u], col[ui.lk[k]]);
    if (ui.npts)
        cv_rect(ox + ui.px[0] - 1, oy + ui.py[0] - 1, 3, 3, T_ACCENT);
}

static void note_name(char *b, uint32_t n)        /* 60 -> "C4" */
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    b = cat(b, NN[n % 12u]);
    snum(b, (int32_t)(n / 12u) - 1);
}

static void draw_view(void)                      /* HOME: the trail in two strips, the view's name, the note */
{
    uint32_t s;
    char b[16];
    project(prm[P_VIEW], 240, AREA_H, &ui.scale, fm1_ms);
    for (s = 0; s < 2u; s++) {
        cv_begin(240, STRIP_H, T_BG);
        draw_trail(0, -(int32_t)(s * STRIP_H));
        if (!s) {
            cv_text(4, 2, &AF_S, view_name(), T_MID);
            if (snd.note_now) {
                note_name(b, snd.note_now);
                cv_text_r(236, 2, &AF_S, b, T_TEXT, T_BG);
            }
        } else if (srch.active)
            cv_text_in(0, STRIP_H - AF_S.h - 2, 240, &AF_S, "SEARCHING...", T_ACCENT, T_BG);
        else if (!prm[P_RUN])
            cv_text_in(0, STRIP_H - AF_S.h - 2, 240, &AF_S, "FREEZE", T_ACCENT, T_BG);
        cv_blit(0, AREA_Y + s * STRIP_H);
    }
}

static void draw_mini(void)                      /* a page's small view */
{
    project(prm[P_VIEW], MINI, MINI, &ui.mini_scale, fm1_ms);
    cv_begin(MINI, MINI, T_BG);
    cv_frame(0, 0, MINI, MINI, T_LINE);
    draw_trail(0, 0);
    cv_blit(MINI_X, MINI_Y);
}

static uint32_t sig_view(void)
{
    uint32_t h = hmix(2166136261u, hist_n);
    h = hmix(h, hist_from);
    h = hmix(h, prm[P_VIEW] | (uint32_t)view_flat() << 2 | (uint32_t)prm[P_LINES] << 3);
    h = hmix(h, snd.note_now);
    h = hmix(h, (uint32_t)srch.active << 1 | prm[P_RUN]);
    h = hmix(h, snd.depth);
    if (prm[P_VIEW] == 0u && prm[P_SPIN] && !view_flat())   /* turning: a new picture every frame */
        h = hmix(h, fm1_ms);
    return h;
}

/* ---------------------------------------------------------------- the rows --- */
static uint32_t sig_top(void)
{
    uint32_t h = hmix(2166136261u, prm[P_ALGO]);
    h = hmix(h, prm[P_PRESET]);
    h = hmix(h, (uint32_t)edited());
    h = hmix(h, cpu_pct());
    h = hmix(h, msg_on() ? ui.msg_until : 0u);   /* (a new message: a new expiry) */
    return h;
}

static void draw_top(void)
{
    char b[24], *p;
    cv_begin(240, TOP_H, T_SURF);
    if (msg_on()) {                              /* a message (2 s) has the whole bar: MSG_W, every one fits */
        cv_text_fit(4, 4, &AF_S, ui.msg, T_ACCENT, T_SURF, MSG_W);
        cv_blit(0, 0);
        return;
    }
    cv_text_fit(4, 4, &AF_S, ALGO_N[prm[P_ALGO] <= ALGO_MAX ? prm[P_ALGO] : 0], T_THEME, T_SURF, 76);
    p = preset_name(b, prm[P_PRESET]);
    if (prm[P_PRESET] != PRE_NONE && edited())
        cat(p, " EDITED");
    cv_text_fit(84, 4, &AF_S, b, T_TEXT, T_SURF, 108);
    p = cat(b, "CPU ");
    cat(unum(p, cpu_pct()), "%");
    cv_text_r(236, 4, &AF_S, b, cpu_pct() > 80u ? T_REC : T_MID, T_SURF);
    cv_blit(0, 0);
}

static uint32_t sig_status(void)
{
    uint32_t h = hmix(2166136261u, prm[P_OCT]);
    h = hmix(h, (uint32_t)prm[P_HOLD] | (uint32_t)prm[P_RUN] << 1 | (uint32_t)snd.following << 3);
    h = hmix(h, snd.sines | (uint32_t)snd.shedding << 8);
    return h;
}

static int32_t chip(int32_t x, const char *s, int on)
{
    return cv_text(x, 1, &AF_S, s, on ? T_ACCENT : T_DIM) + 8;
}

static void draw_status(void)
{
    char b[16];
    int32_t x = 4;
    cv_begin(240, STAT_H, T_BG);
    cat(snum(cat(b, "OCT "), (int32_t)prm[P_OCT] - 3), "");
    x = chip(x, b, prm[P_OCT] != 3u);
    x = chip(x, "HOLD", prm[P_HOLD]);
    x = chip(x, prm[P_RUN] ? "RUN" : "FREEZE", !prm[P_RUN]);
    chip(x, "CLK", snd.following);
    cat(unum(b, snd.sines), " OSCS");             /* the oscillators sounding */
    cv_text_r(236, 1, &AF_S, b, snd.shedding ? T_ACCENT : T_MID, T_BG);   /* (the accent: load shedding) */
    cv_blit(0, STAT_Y);
}

static uint32_t knob_sig(uint32_t id)
{
    if (id == NONE)
        return 0;
    if (id >= K_COEF)
        return (1u << 16) + (uint32_t)(uint16_t)coef_m[id - K_COEF];
    return id << 8 | prm[id];
}

static const char *knob_label(uint32_t id, char *b)
{
    (void)b;
    if (id >= K_COEF)
        return attr_coef_name(prm[P_ALGO], id - K_COEF);   /* "A", "R", "SIGMA" */
    return PRM[id].name;
}

static void knob_value(uint32_t id, char *b)
{
    if (id >= K_COEF)
        coef_show(b, prm[P_ALGO], id - K_COEF, coef_m[id - K_COEF]);
    else
        prm_text(b, id);
}

/* WAVE (ARP): the title (and the window, FILLING while a new table is computed), the bank's table as one cycle, the 16
 * drawbars (the four the knobs set in the accent, their numbers under them); the footer: the four values */
#define WAVE_CY 58               /* the cycle: 58 .. 118 */
#define WAVE_CH 60
#define WAVE_BY 118              /* the drawbars: 118 .. 198 */
#define WAVE_BH 80
#define WAVE_BAR 56              /* a drawbar at 100 % (the window's line and numbers under it .. 80) */
static uint32_t sig_wave(void)
{
    uint32_t h = hmix(2166136261u, wave_win), k;
    for (k = 0; k < NHARM; k++)
        h = hmix(h, prm[P_H1 + k]);
    h = hmix(h, (uint32_t)snd.wt | (uint32_t)snd.wt_req << 4 | (uint32_t)wv.busy << 8);
    return hmix(h, wv.fills);
}

static void wave_range(char *b)                  /* "H5-H8" */
{
    unum(cat(unum(cat(b, "H"), 4u * wave_win + 1u), "-H"), 4u * wave_win + 4u);
}

static void draw_wave(void)
{
    const int16_t *t = wave_table_now();
    char b[16];
    uint32_t k;
    int32_t x, y, py = 0;
    cv_begin(240, ROW_Y - AREA_Y, T_BG);
    cv_text(4, 2, &AF_M, "WAVE", T_THEME);
    wave_range(b);
    cv_text_r(236, 6, &AF_S, wv.busy ? "FILLING" : b, wv.busy ? T_ACCENT : T_MID, T_BG);
    cv_blit(0, AREA_Y);
    cv_begin(240, WAVE_CH, T_BG);
    cv_rect(4, WAVE_CH / 2, 232, 1, T_LINE);
    for (x = 0; x < 232; x++) {
        y = WAVE_CH / 2 - (int32_t)t[(uint32_t)x * (1u << SINE_BITS) / 232u] * 26 / 32768;
        if (x)
            cv_line(3 + x, py, 4 + x, y, T_THEME);
        py = y;
    }
    cv_blit(0, WAVE_CY);
    cv_begin(240, WAVE_BH, T_BG);
    for (k = 0; k < NHARM; k++) {
        int32_t bx = 4 + (int32_t)k * 29 / 2, lv = (int32_t)prm[P_H1 + k] * WAVE_BAR / 100;
        int sel = k / 4u == wave_win;            /* (the knobs' four: the accent) */
        cv_rect(bx, 2, 10, WAVE_BAR, T_RAISE);
        cv_rect(bx, 2 + WAVE_BAR - lv, 10, lv, sel ? T_ACCENT : T_THEME);
    }
    {   /* the window: a line under its four, its numbers ("13-16") centred under them */
        int32_t x0 = 4 + (int32_t)(4u * wave_win) * 29 / 2, x1 = 4 + (int32_t)(4u * wave_win + 3u) * 29 / 2 + 10;
        cv_rect(x0, 2 + WAVE_BAR + 2, x1 - x0, 2, T_ACCENT);
        unum(cat(unum(b, 4u * wave_win + 1u), "-"), 4u * wave_win + 4u);
        cv_text_in(x0 - 8, 2 + WAVE_BAR + 5, x1 - x0 + 16, &AF_S, b, T_TEXT, T_BG);
    }
    cv_blit(0, WAVE_BY);
}

static void wave_foot(char *b)                   /* "H5-H8:  40  0  100  0 %" */
{
    uint32_t k;
    char *p;
    wave_range(b);
    p = cat(b + str_len(b), ":");
    for (k = 0; k < 4u; k++)
        p = unum(cat(p, "  "), prm[P_H1 + 4u * wave_win + k]);
    cat(p, " %");
}

#if FELUCCA_UAC
static uint32_t usb_glitches(void)               /* glitches since the computer started recording (usb.c's counts) */
{
    static uint32_t starts = 0xFFFFFFFFu, base;
    uint32_t all = uac.underruns + uac.overruns + uac.missed;
    if (uac.starts != starts) {
        starts = uac.starts;
        base = all;
    }
    return all - base;
}
#endif

/* the USB state, the OUTPUT page's footer: "USB: MIDI ONLY" (the safe mode), "USB: RECORDING" ("USB: RECORDING !n":
 * n glitches), "USB: NOT RECORDING" (as Wavegrains) */
static void usb_text(char *b, unsigned max)
{
#if FELUCCA_UAC
    if (!usb_uac_on)
        str_cpy(b, "USB: MIDI ONLY", max);
    else if (uac.alt && uac.flowing) {
        uint32_t g = usb_glitches();
        char *e = cat(b, "USB: RECORDING");      /* (max: 14 + " !" + 10 digits fits the callers' 32) */
        (void)max;
        if (g)
            unum(cat(e, " !"), g);
    } else
        str_cpy(b, "USB: NOT RECORDING", max);
#else
    str_cpy(b, "USB AUDIO: NOT IN THIS BUILD", max);
#endif
}

static uint32_t sig_foot(void)
{
    uint32_t h = hmix(2166136261u, ui.page), k;
    if (ui.page == PG_WAVE)
        h = hmix(hmix(h, wave_win), sig_wave());
    if (ui.page == PG_OUT) {
        char b[32];
        usb_text(b, sizeof b);
        for (k = 0; b[k]; k++)
            h = hmix(h, (uint8_t)b[k]);
    }
    if (ui.page == PG_HOME)
        for (k = 0; k < 4u; k++)
            h = hmix(h, knob_sig(page_knob(PG_HOME, k)));
    else if (ui.page == PG_SAVE)
        h = hmix(h, ui.save_slot);
    return h;
}

static const char *const HINT[NPAGES][2] = {
    {"", ""},
    {"THE ALGORITHM'S COEFFICIENTS", "REC: SEARCH FOR A NEW ONE"},
    {"THE EQUATIONS AND THEIR CHAOS", "L > 0: CHAOTIC (BITS A STEP)"},
    {"PITCHES ON A SCALE OR FREE", "ROOT KEY: THE HELD KEY"},
    {"THE CLOUD'S GATE AND ITS AGE", "AGE FADE: OLDER STATES QUIETER"},
    {"THE COEFFICIENTS DRIFT SLOWLY", "THE ATTRACTOR MORPHS"},
    {"SPREAD: X LEFT, Y MIDDLE, Z RIGHT", "SIZE: THE TAIL  DAMP: ITS DARKNESS"},
    {"ECHOES OF THE CLOUD, UP TO 1 S", "FX AGAIN: MODE AND SYNC"},
    {"PING-PONG: EACH REPEAT CROSSES", "SYNC: TIME FROM THE TEMPO"},
    {"WHAT SETS THE STEPS IN SYNC", "AUTO: MIDI CLOCK WHEN IT COMES"},
    {"SEND: NOTES, NRPN 0-2 (14 BITS), BOTH", "EVERY AXIS, EVERY KNOB AS A CC"},
    {"THE ATTRACTOR PLAYS MIDI NOTES", "CLOCK OUT: THE TEMPO AS MIDI CLOCK"},
    {"", "SCREEN OUT: THE SCREEN ON USB 3-4"},          /* (line 1: the USB state, usb_text) */
    {"HOME AGAIN: THE NEXT VIEW", "1D AND 2D: ONE FLAT VIEW"},
    {"", "SELECT: THE FOUR THE KNOBS SET"},              /* (line 1: the four values, wave_foot) */
};

static void draw_foot(void)
{
    uint32_t k;
    char b[24], l[4];
    cv_begin(240, FOOT_H, T_BG);
    cv_rect(0, 0, 240, 1, T_LINE);
    if (ui.page == PG_HOME)
        for (k = 0; k < 4u; k++) {
            uint32_t id = page_knob(PG_HOME, k);
            int32_t x = (int32_t)k * 60;
            knob_value(id, b);
            cv_text_in(x, 6, 60, &AF_S, knob_label(id, l), T_MID, T_BG);
            cv_text_fit(x + (60 - (text_w(&AF_S, b) < 56 ? text_w(&AF_S, b) : 56)) / 2, 22, &AF_S, b, T_TEXT, T_BG, 56);
        }
    else if (ui.page == PG_SAVE) {
        cv_text_in(0, 6, 240, &AF_S, "PRESETS: THE SLOT    SAVE: STORE", T_MID, T_BG);
        cv_text_in(0, 22, 240, &AF_S, "ANY OTHER BUTTON: CANCEL", T_MID, T_BG);
    } else if (ui.page == PG_WAVE) {
        char u[48];
        wave_foot(u);
        cv_text_in(0, 6, 240, &AF_S, u, T_TEXT, T_BG);
        cv_text_in(0, 22, 240, &AF_S, HINT[ui.page][1], T_MID, T_BG);
    } else if (ui.page == PG_OUT) {
        char u[32];
        usb_text(u, sizeof u);
        cv_text_in(0, 6, 240, &AF_S, u, T_TEXT, T_BG);
        cv_text_in(0, 22, 240, &AF_S, HINT[ui.page][1], T_MID, T_BG);
    } else {
        cv_text_in(0, 6, 240, &AF_S, HINT[ui.page][0], T_MID, T_BG);
        cv_text_in(0, 22, 240, &AF_S, HINT[ui.page][1], T_MID, T_BG);
    }
    cv_blit(0, FOOT_Y);
}

static uint32_t coef_sig(void);

/* a page: its title (and SOON), four rows (name, value, a bar), the small view */
static uint32_t sig_page(void)
{
    uint32_t h = hmix(hmix(2166136261u, ui.page), prm[P_ALGO]), k;   /* (the algorithm: EDIT's names, the equations) */
    for (k = 0; k < 4u; k++)
        h = hmix(h, knob_sig(page_knob(ui.page, k)));
    if (ui.page == PG_EDIT2) {
        h = hmix(h, coef_sig());                 /* (SPROTT's code) */
        h = hmix(h, (uint32_t)srch.lyap_m);
        h = hmix(h, ui.coef_sig != srch.lyap_sig);
    }
    return h;
}

static void draw_row(uint32_t k, uint32_t id, int32_t w)   /* a row in its own strip: name, value, a bar */
{
    char b[24], l[4];
    int32_t bw = w - 8, fill;
    cv_begin((uint32_t)w, ROW_H, T_BG);
    if (id != NONE) {
        cv_text(4, 0, &AF_S, knob_label(id, l), T_MID);
        if (id < K_COEF && prm_soon(id))
            cv_text_r(w - 4, 0, &AF_S, "SOON", T_ACCENT, T_BG);
        knob_value(id, b);
        cv_text_fit(4, 12, &AF_M, b, T_TEXT, T_BG, w - 8);
        cv_rect(4, 30, bw, 2, T_RAISE);
        if (id >= K_COEF) {                      /* a range around 0: from the middle; else from the left */
            const coef_t *c = &alg(prm[P_ALGO])->c[id - K_COEF];
            int32_t m = coef_m[id - K_COEF];
            if (c->min < 0) {
                int32_t half = bw / 2, lim = c->max > -c->min ? c->max : -c->min, f = m * half / lim;
                cv_rect(4 + half + (f < 0 ? f : 0), 30, f < 0 ? -f : f, 2, T_THEME);
            } else
                cv_rect(4, 30, (m - c->min) * bw / (c->max - c->min), 2, T_THEME);
        } else {
            uint32_t span = (uint32_t)(PRM[id].max - PRM[id].min);
            fill = span ? (int32_t)((uint32_t)(prm[id] - PRM[id].min) * (uint32_t)bw / span) : bw;
            cv_rect(4, 30, fill, 2, T_THEME);
        }
    }
    cv_blit(0, ROW_Y + k * ROW_H);
}

static void draw_title(const char *s)            /* a page's name, AREA_Y .. ROW_Y */
{
    cv_begin(240, ROW_Y - AREA_Y, T_BG);
    cv_text(4, 2, &AF_M, s, T_THEME);
    cv_blit(0, AREA_Y);
}

/* SPROTT's EDIT 2 (in the canvas of the equations): what the type is, then the code on a grid (SP_LINE a line, a
 * cell of SP_CELL each: three lines hold the longest), the character at AT selected */
#define SP_LINE 23u
#define SP_CELL 10
static void sp_type_text(char *b)                /* "E: 2D QUADRATIC MAP", "Y: ABS (SPECIAL)" */
{
    char *p = b;
    *p++ = (char)sp_main.t;
    p = cat(p, ": ");
    if (!sp_main.o)
        cat(cat(p, SP_TYPE_N[sp_type_idx(sp_main.t)] + 2), " (SPECIAL)");
    else
        cat(cat(cat(unum(p, sp_main.d), "D "), SP_ORDER_N[sp_main.o]), sp_main.flow ? " FLOW" : " MAP");
}

static void sp_draw_code(void)
{
    char b[40];
    uint32_t n, k, at = (uint32_t)coef_m[1];
    sp_type_text(b);
    cv_text_fit(4, 2, &AF_M, b, T_TEXT, T_BG, 232);
    for (n = 0; n * SP_LINE < str_len(sp_code) && n < 3u; n++)
        for (k = 0; k < SP_LINE && sp_code[n * SP_LINE + k]; k++) {
            char c[2] = {sp_code[n * SP_LINE + k], 0};
            int32_t x = 4 + (int32_t)k * SP_CELL, y = 22 + (int32_t)n * 16;
            if (n * SP_LINE + k == at) {         /* AT: a selected cell */
                cv_rect(x, y - 1, SP_CELL, 16, T_SEL);
                cv_text_on(x + (SP_CELL - text_w(&AF_S, c)) / 2, y, &AF_S, c, T_INK, T_SEL);
            } else
                cv_text(x + (SP_CELL - text_w(&AF_S, c)) / 2, y, &AF_S, c, n + k ? T_TEXT : T_THEME);
        }
}

static void draw_page(void)                      /* the title, four rows, the small view (EDIT 2: L, the equations) */
{
    uint32_t k;
    draw_title(PAGE_NAME[ui.page]);
    if (ui.page == PG_EDIT2) {
        char b[32];
        draw_row(0, page_knob(PG_EDIT2, 0), 240);   /* (E: STRANGE's fifth; the others: none) */
        cv_begin(240, ROW_H, T_BG);
        cv_text(4, 0, &AF_S, "LYAPUNOV L", T_MID);
        if (ui.coef_sig != srch.lyap_sig)
            cat(b, "...");
        else if (srch.lyap_m == LY_NONE)
            cat(b, "NOT BOUNDED");
        else {
            char *p = b;
            if (srch.lyap_m < 0)
                *p++ = '-';
            cat(fix(p, (uint32_t)(srch.lyap_m < 0 ? -srch.lyap_m : srch.lyap_m), 1000u, 3u),
                srch.lyap_m > 0 ? "  CHAOTIC" : "  NOT CHAOTIC");
        }
        cv_text_fit(4, 12, &AF_M, b, srch.lyap_m > 0 ? T_TEXT : T_MID, T_BG, 232);
        cv_blit(0, ROW_Y + ROW_H);
        cv_begin(240, 2u * ROW_H, T_BG);
        if (prm[P_ALGO] == AL_SPROTT)
            sp_draw_code();
        else
            for (k = 0; k < 3u; k++)
                if (alg(prm[P_ALGO])->eq[k])
                    cv_text_fit(4, 6 + (int32_t)k * 18, &AF_M, alg(prm[P_ALGO])->eq[k], T_TEXT, T_BG, 232);
        cv_blit(0, ROW_Y + 2u * ROW_H);
        return;
    }
    for (k = 0; k < 4u; k++)
        draw_row(k, page_knob(ui.page, k), ROW_W);
    lcd_fill(ROW_W, ROW_Y, 240u - ROW_W, FOOT_Y - ROW_Y, T_BG);   /* the small view's column */
    draw_mini();
}

static uint32_t sig_save(void)
{
    uint32_t h = hmix(2166136261u, ui.save_slot), i;
    for (i = 0; i < NUSER; i++)
        h = hmix(h, users.used[i]);
    return h;
}

static void draw_save(void)                      /* the user slots around the one picked, a strip each */
{
    int32_t i;
    draw_title("SAVE THE SOUND TO");
    for (i = -2; i <= 2; i++) {
        int32_t u = (int32_t)ui.save_slot + i;
        char b[32], *p;
        cv_begin(240, 27, T_BG);
        if (u >= 0 && u < (int32_t)NUSER) {
            if (!i)
                cv_rrect(2, 2, 236, 24, 4, T_SEL, T_BG);
            p = preset_name(b, PRE_USER + (uint32_t)u);
            cat(p, users.used[u] ? "   IN USE: REPLACED" : "   EMPTY");
            cv_text_fit(10, 6, &AF_M, b, i ? T_TEXT : T_INK, i ? T_BG : T_SEL, 222);
        }
        cv_blit(0, (uint32_t)(ROW_Y + 2 + (i + 2) * 27));
    }
}

static void ui_draw(void)                        /* every frame: what changed */
{
    uint32_t s, all = ui.drawn_page != ui.page;
    if (app_redraw) {
        app_redraw = 0;
        all = 1;
    }
    if (all) {
        ui.drawn_page = ui.page;
        memset(ui.sig, 0, sizeof ui.sig);
    }
    if ((s = sig_top()) != ui.sig[0] || all) {
        ui.sig[0] = s;
        draw_top();
    }
    if ((s = sig_status()) != ui.sig[1] || all) {
        ui.sig[1] = s;
        draw_status();
    }
    if (ui.page == PG_HOME) {
        if ((s = sig_view()) != ui.sig[2] || all) {
            ui.sig[2] = s;
            draw_view();
        }
    } else if (ui.page == PG_SAVE) {
        if ((s = sig_save()) != ui.sig[2] || all) {
            ui.sig[2] = s;
            draw_save();
        }
    } else if (ui.page == PG_WAVE) {
        if ((s = sig_wave()) != ui.sig[2] || all) {
            ui.sig[2] = s;
            draw_wave();
        }
    } else {
        if ((s = sig_page()) != ui.sig[2] || all) {
            ui.sig[2] = s;
            draw_page();
            ui.sig[4] = sig_view();
        } else if (ui.page != PG_EDIT2 && (s = sig_view()) != ui.sig[4]) {
            ui.sig[4] = s;
            draw_mini();
        }
    }
    if ((s = sig_foot()) != ui.sig[3] || all) {
        ui.sig[3] = s;
        draw_foot();
    }
}

/* ---------------------------------------------------------------- controls --- */
static void send_cc(uint32_t id)                 /* CC OUT: a setting as its CC */
{
    if (id < NPRM && PRM_CC[id])
        cc_send(PRM_CC[id], prm_to_cc(id));
}

static void say_value(uint32_t id)               /* the top bar: "RATE 126/S" */
{
    char b[40], l[4], *p;
    p = cat(b, knob_label(id, l));
    *p++ = ' ';
    knob_value(id, p);
    if (id < K_COEF && prm_soon(id))
        cat(b + str_len(b), " SOON");
    msg(b);
}

static void prm_turn(uint32_t id, int32_t steps)
{
    if (id == NONE || !steps)
        return;
    if (id >= K_COEF) {                          /* a coefficient: its step a detent (0.01 for most) */
        uint32_t i = id - K_COEF, a = prm[P_ALGO];
        coef_m[i] = coef_clamp(a, i, coef_m[i] + steps * alg(a)->c[i].step);
        cc_send(CC_COEF0 + i, coef_to_cc(a, i, coef_m[i]));
    } else {
        int32_t v = (int32_t)prm[id] + steps;
        if (id == P_SNAP) {
            msg("MIDI NOTES: ALWAYS SEMITONES");
            return;
        }
        prm[id] = (uint8_t)(v < PRM[id].min ? PRM[id].min : v > PRM[id].max ? PRM[id].max : v);
        send_cc(id);
    }
    say_value(id);
}

static void set_flag(uint32_t id, uint32_t v, int cc)   /* HOLD, RUN: and their CCs */
{
    prm[id] = (uint8_t)(v ? 1u : 0u);
    if (cc)
        cc_send(id == P_HOLD ? CC_HOLD : CC_FREEZE, id == P_RUN ? (v ? 0u : 127u) : v ? 127u : 0u);
}

static void search_start(void)
{
    srch.active = 1;
    srch.tries = 0;
    msg("SEARCHING");
}

static uint32_t coef_sig(void)                   /* the coefficients (SPROTT: and its code) as one number */
{
    uint32_t i, s = 0;
    for (i = 0; i < NCOEF; i++)
        s = hmix(s, (uint32_t)(uint16_t)coef_m[i]);
    if (prm[P_ALGO] == AL_SPROTT)
        for (i = 0; sp_code[i]; i++)
            s = hmix(s, (uint8_t)sp_code[i]);
    return s;
}

static void search_frame(void)                   /* one candidate a frame (SPROTT: a frame's budget of them) */
{
    int16_t c[NCOEF];
    uint32_t i;
    char b[32];
    if (!srch.active)
        return;
    for (i = 0; i < NCOEF; i++)
        c[i] = coef_m[i];
    if (attr_search_try(prm[P_ALGO], c, c)) {
        int32_t l = srch.lyap_m;
        if (prm[P_ALGO] == AL_SPROTT)
            sp_set_code(sp_found);
        for (i = 0; i < NCOEF; i++)
            coef_m[i] = c[i];
        srch.lyap_m = l;
        prm[P_PRESET] = PRE_NONE;
        snd.reset_req = 1;
        srch.active = 0;
        srch.result = 1;
        ui.coef_sig = srch.lyap_sig = coef_sig();   /* (measured: the candidate's L) */
        fix(cat(b, "FOUND L="), (uint32_t)srch.lyap_m, 1000u, 3u);
        msg(b);
    } else if (++srch.tries >= SEARCH_TRIES) {
        srch.active = 0;
        srch.result = -1;
        msg("NONE FOUND");
    }
}

/* SPROTT's EDIT (main loop, before SEARCH): TYPE turned (a knob, its CC): a code of that type, all 0, and SEARCH
 * finds one; AT moved: VALUE shows that coefficient; VALUE turned: the code's character */
static void sp_frame(void)
{
    uint32_t t, at, m, i;
    char b[CODE_N];
    if (prm[P_ALGO] != AL_SPROTT)
        return;
    t = (uint32_t)coef_m[0] < NSPT ? (uint32_t)coef_m[0] : 0u;
    if (t != sp_type_idx((uint8_t)sp_code[0])) {
        m = sp_type_m(t);
        b[0] = SP_TYPES[t];
        for (i = 1; i <= m; i++)
            b[i] = 'M';
        b[m + 1u] = 0;
        coef_m[1] = 1;
        sp_set_code(b);
        prm[P_PRESET] = PRE_NONE;
        snd.reset_req = 1;
        search_start();
        return;
    }
    at = coef_m[1] >= 1 && coef_m[1] <= sp_main.m ? (uint32_t)coef_m[1] : 1u;
    if (at != sp_at) {
        sp_at = (uint8_t)at;
        coef_m[2] = (int16_t)(uint8_t)sp_code[at];
        return;
    }
    if (coef_m[2] != (int16_t)(uint8_t)sp_code[at] && coef_m[2] >= 33 && coef_m[2] <= 126) {
        for (i = 0; i < CODE_N; i++)
            b[i] = sp_code[i];
        b[at] = (char)coef_m[2];
        sp_set_code(b);
    }
}

static void lyap_frame(void)                     /* EDIT 2's L: measured once the coefficients rest */
{
    uint32_t i, s = coef_sig();
    int16_t m[NCOEF];
    int ok;
    for (i = 0; i < NCOEF; i++)
        m[i] = coef_m[i];
    if (s != ui.coef_sig) {
        ui.coef_sig = s;
        ui.coef_t = fm1_ms;
    }
    if (ui.page == PG_EDIT2 && s != srch.lyap_sig && fm1_ms - ui.coef_t >= LYAP_IDLE_MS && !srch.active) {
        srch.lyap_m = attr_lyap_m(prm[P_ALGO], m, &ok);
        srch.lyap_sig = s;
    }
}

/* ALGORITHM (the knob, its CC): another algorithm with its own coefficients' defaults (its classic settings), the
 * sound's other settings kept, the trail and the bank restarted; the top bar says its name */
static void algo_set(uint32_t a, int cc)
{
    uint32_t i;
    if (a > ALGO_MAX || a == prm[P_ALGO])
        return;
    prm[P_ALGO] = (uint8_t)a;
    srch.active = 0;                             /* (a SEARCH running: for the algorithm it began in) */
    for (i = 0; i < NCOEF; i++)
        coef_m[i] = i < attr_ncoef(a) ? alg(a)->c[i].def : 0;
    if (a == AL_SPROTT)
        sp_default();
    prm[P_PRESET] = PRE_NONE;
    snd.reset_req = 1;
    snd.notes_off_req = 1;
    if (cc)
        send_cc(P_ALGO);
    msg(ALGO_N[a]);
}

static void load_preset(uint32_t code)
{
    char b[24];
    if (preset_apply(code)) {
        cat(preset_name(b, code), " LOADED");
        msg(b);
    }
}

static void midi_up_frame(void)                  /* what the ISR passed up: CCs, Program Change, the transport */
{
    uint32_t pkt, i;
    while (up_take(&pkt)) {
        uint32_t st = pkt & 0xFFu, d1 = (pkt >> 8) & 0x7Fu, d2 = (pkt >> 16) & 0x7Fu;
        if (st == 0xFAu || st == 0xFBu) {        /* Start / Continue: RUN, when a clock is followed */
            if (prm[P_CLKSRC])
                set_flag(P_RUN, 1, 0);
        } else if (st == 0xFCu) {
            if (prm[P_CLKSRC])
                set_flag(P_RUN, 0, 0);
        } else if (st == 0xC0u) {
            load_preset(d1 < NFACT ? d1 : d1 >= PC_USER && d1 < PC_USER + NUSER ? PRE_USER + d1 - PC_USER : 0xFFFFu);
        } else if (st == 0xB0u) {
            if (d1 == CC_HOLD)
                set_flag(P_HOLD, d2 >= 64u, 0);
            else if (d1 == CC_FREEZE)
                set_flag(P_RUN, d2 < 64u, 0);
            else if (d1 == CC_SEARCH) {
                if (d2 >= 64u)
                    search_start();
            } else if (d1 >= CC_COEF0 && d1 < CC_COEF0 + NCOEF)
                coef_m[d1 - CC_COEF0] = coef_from_cc(prm[P_ALGO], d1 - CC_COEF0, d2);
            else if (d1 == PRM_CC[P_ALGO])
                algo_set(prm_from_cc(P_ALGO, d2), 0);
            else
                for (i = 0; i < NPRM; i++)
                    if (PRM_CC[i] == d1) {
                        prm[i] = (uint8_t)prm_from_cc(i, d2);
                        break;
                    }
        }
    }
}

/* the MASTER pot (hal/fm1_adc.h: 0..1023), every 4th frame: smoothed (1/16), then an audio taper (squared: half
 * way is a quarter, -12 dB), with a little hysteresis so the ADC's noise does not move it; the ends exact */
static void ui_master(void)
{
    int32_t v, q;
    if (ui.master_n++ & 3u)
        return;
    v = fm1_adc_read(FM1_ADC_MASTER);
    if (v < 0)
        return;
    ui.master_avg = ui.master_n == 1u ? v << 4 : ui.master_avg + v - (ui.master_avg >> 4);
    q = ui.master_avg >= 1020 << 4 ? 65536 : (ui.master_avg * ui.master_avg) >> 12;   /* the taper (square), 0 ..
                                                  * 65536: 16 bits (was 8: a step a fifth of the level near the bottom,
                                                  * heard; the sound glides to it, sound.c) */
    snd.master_q16 = q < 512 ? 0 : q;            /* (the bottom: silence, as before) */
}

/* load shedding (docs/SPEC.md "Sound"): the audio ISR's load (audio_cpu_q8, averaged over ~93 ms) looked at every
 * 200 ms; above 80 % the bank's depth limit drops by an eighth (4 states at least stay), below 65 % it comes back one
 * state at a time until DEPTH is reached and the limit goes. Measured on the unit (2026-12-25): ~0.35 % a sine, 70 %
 * at DEPTH 64 alone; the reverb and USB audio to come need the room */
#define SHED_MS 200u
#define SHED_HI 80u
#define SHED_LO 65u
#define SHED_MIN 4u
static void ui_shed(void)
{
    uint32_t cpu = cpu_pct(), cur = snd.depth, lim = snd.shed_lim;
    if (fm1_ms - ui.shed_t < SHED_MS)
        return;
    ui.shed_t = fm1_ms;
    if (cpu > SHED_HI && cur > SHED_MIN) {
        uint32_t d = cur / 8u ? cur / 8u : 1u;
        snd.shed_lim = (uint8_t)(cur - d < SHED_MIN ? SHED_MIN : cur - d);
    } else if (lim && cpu < SHED_LO)
        snd.shed_lim = (uint8_t)(lim + 1u >= DEPTH_MAX ? 0u : lim + 1u);
}

static void page_to(uint32_t p)
{
    ui.page = (uint8_t)p;
}

static void leds(void)
{
    uint32_t i, notes = fm1_in.notes, pg = ui.page;
    fm1_led_key(panel.btn[B_ARP], pg == PG_WAVE);
    fm1_led_key(panel.btn[B_PLAY], prm[P_RUN]);
    fm1_led_key(panel.btn[B_SEQ], prm[P_HOLD]);
    fm1_led_key(panel.btn[B_REC], srch.active && (fm1_ms / 150u) & 1u);
    fm1_led_key(panel.btn[B_HOME], pg == PG_HOME);
    fm1_led_key(panel.btn[B_EDIT], pg == PG_EDIT || pg == PG_EDIT2);
    fm1_led_key(panel.btn[B_SCL], pg == PG_SCL);
    fm1_led_key(panel.btn[B_ENV], pg == PG_ENV);
    fm1_led_key(panel.btn[B_LFO], pg == PG_LFO);
    fm1_led_key(panel.btn[B_FX], pg >= PG_FX && pg <= PG_DLY2);
    fm1_led_key(panel.btn[B_GLO], pg >= PG_CLOCK && pg <= PG_DISP);
    fm1_led_key(panel.btn[B_SAVE], pg == PG_SAVE);
    fm1_led_key(panel.btn[B_OCTDN], prm[P_OCT] < 3u);
    fm1_led_key(panel.btn[B_OCTUP], prm[P_OCT] > 3u);
    for (i = 0; i < 27u; i++)                    /* the keys held, and the note sounding (HOLD, MIDI) */
        fm1_led_key(14u + i, (int)((notes >> i) & 1u) ||
                    (snd.note_now && snd.note_now + 36u == KEY0 + i + 12u * prm[P_OCT]));
}

static void save_screen_button(uint32_t pressed) /* the SAVE screen: SAVE stores, anything else cancels */
{
    if (pressed & panel_mask(B_SAVE)) {
        char b[24];
        int r = preset_store(ui.save_slot);
        cat(preset_name(b, PRE_USER + ui.save_slot), r ? " SAVE FAILED" : " SAVED");
        msg(b);
    } else
        msg("CANCELLED");
    page_to(ui.back_page);
}

static void ui_frame(void)
{
    uint32_t buttons = fm1_in.buttons, pressed = buttons & ~ui.last_buttons,
             released = ~buttons & ui.last_buttons, k;
    int32_t e;
    ui.last_buttons = buttons;
    ui_master();
    ui_shed();
#if FELUCCA_SCROUT
    so_set_on(prm[P_SCROUT]);                    /* SCREEN OUT: the screen on USB channels 3-4 */
#endif
#if FELUCCA_UAC
    /* the safe mode: HOME pressed within 3 s of power-on and held 0.5 s: the plain USB MIDI device until power-off, for a
     * computer that does not take the audio function (usb.c usb_uac_switch; as Wavegrains, Solinaesque) */
    if (ui.home_down && panel_held(B_HOME) && !ui.home_long && fm1_ms - ui.home_t0 >= HOME_HOLD_MS) {
        ui.home_long = 1;
        if (ui.home_t0 - ui.boot_ms < SAFE_WINDOW_MS && usb_uac_on) {
            usb_uac_switch(0);
            msg("USB: MIDI ONLY (AUDIO OFF)");
        }
    }
#endif
    if (!panel_held(B_HOME))
        ui.home_down = 0;
    midi_up_frame();
    /* SAVE: a tap opens the SAVE screen; held 1 s stores every setting */
    if (pressed & panel_mask(B_SAVE) && ui.page != PG_SAVE) {
        ui.save_down = 1;
        ui.save_long = 0;
        ui.save_t0 = fm1_ms;
        pressed &= ~panel_mask(B_SAVE);
    }
    if (ui.save_down && !ui.save_long && panel_held(B_SAVE) && fm1_ms - ui.save_t0 >= SAVE_HOLD_MS) {
        ui.save_long = 1;
        msg(data_save() ? "SAVE FAILED" : "SETTINGS SAVED");
    }
    if (ui.save_down && released & panel_mask(B_SAVE)) {
        ui.save_down = 0;
        if (!ui.save_long) {
            ui.back_page = ui.page;
            ui.save_slot = prm[P_PRESET] >= PRE_USER && prm[P_PRESET] < PRE_USER + NUSER ?
                           (uint8_t)(prm[P_PRESET] - PRE_USER) : 0u;
            page_to(PG_SAVE);
        }
    }
    if (ui.page == PG_SAVE) {
        if (pressed)
            save_screen_button(pressed);
        else if ((e = panel_enc(EN_PRESET)) != 0) {
            int32_t u = (int32_t)ui.save_slot + e;
            ui.save_slot = (uint8_t)(u < 0 ? 0 : u >= (int32_t)NUSER ? NUSER - 1u : (uint32_t)u);
        }
        for (k = EN_SELECT; k < NE; k++)         /* (the other encoders do nothing here) */
            if (k != EN_PRESET)
                (void)panel_enc(k);
    } else {
        if (pressed & panel_mask(B_HOME)) {
            ui.home_down = 1;
            ui.home_long = 0;
            ui.home_t0 = fm1_ms;
            if (ui.page == PG_HOME && view_flat())
                msg(attr_axes(prm[P_ALGO]) < 2u ? "1D: ONE FLAT VIEW" : "2D: ONE FLAT VIEW");
            else if (ui.page == PG_HOME) {
                prm[P_VIEW] = (uint8_t)((prm[P_VIEW] + 1u) & 3u);
                ui.scale = 0.0f;
                send_cc(P_VIEW);
            } else
                page_to(PG_HOME);
        }
        if (pressed & panel_mask(B_EDIT))
            page_to(ui.page == PG_EDIT ? PG_EDIT2 : PG_EDIT);
        if (pressed & panel_mask(B_SCL))
            page_to(PG_SCL);
        if (pressed & panel_mask(B_ENV))
            page_to(PG_ENV);
        if (pressed & panel_mask(B_LFO))
            page_to(PG_LFO);
        if (pressed & panel_mask(B_FX))          /* FX, again: DELAY, DELAY 2, FX */
            page_to(ui.page == PG_FX ? PG_DLY : ui.page == PG_DLY ? PG_DLY2 : PG_FX);
        if (pressed & panel_mask(B_GLO))
            page_to(ui.page >= PG_CLOCK && ui.page < PG_DISP ? ui.page + 1u : PG_CLOCK);
        if (pressed & panel_mask(B_ARP))         /* ARP: WAVE */
            page_to(PG_WAVE);
        if (pressed & panel_mask(B_PLAY)) {
            set_flag(P_RUN, !prm[P_RUN], 1);
            msg(prm[P_RUN] ? "RUN" : "FREEZE");
        }
        if (pressed & panel_mask(B_SEQ)) {       /* SEQ: HOLD (the note kept after the key is let go) */
            set_flag(P_HOLD, !prm[P_HOLD], 1);
            msg(prm[P_HOLD] ? "HOLD ON" : "HOLD OFF");
        }
        if (pressed & panel_mask(B_REC))
            search_start();
        if (pressed & panel_mask(B_OCTDN) && prm[P_OCT] > 0u) {
            prm[P_OCT]--;
            say_value(P_OCT);
            send_cc(P_OCT);
        }
        if (pressed & panel_mask(B_OCTUP) && prm[P_OCT] < 6u) {
            prm[P_OCT]++;
            say_value(P_OCT);
            send_cc(P_OCT);
        }
        if ((e = panel_enc(EN_SELECT)) != 0) {
            int32_t w = (int32_t)wave_win + e;
            if (ui.page == PG_WAVE && w >= 0 && w <= 3) {   /* WAVE: the window of four harmonics, then the pages */
                wave_win = (uint8_t)w;
                msg(wave_win == 0u ? "H1-H4" : wave_win == 1u ? "H5-H8" : wave_win == 2u ? "H9-H12" : "H13-H16");
            } else
                page_to((uint32_t)(((int32_t)ui.page + e % (int32_t)NPAGES + (int32_t)NPAGES) % (int32_t)NPAGES));
        }
        if ((e = panel_enc(EN_ALGO)) != 0) {
            int32_t a = (int32_t)prm[P_ALGO] + e;
            algo_set((uint32_t)(a < 0 ? 0 : a > (int32_t)ALGO_MAX ? ALGO_MAX : a), 1);
        }
        if ((e = panel_enc(EN_PRESET)) != 0) {
            int32_t n = (int32_t)preset_count(), p = (int32_t)preset_pos(prm[P_PRESET]) + e;
            if (prm[P_PRESET] == PRE_NONE)
                p = e > 0 ? 0 : n - 1;
            load_preset(preset_at((uint32_t)((p % n + n) % n)));
        }
        for (k = 0; k < 4u; k++)
            if ((e = panel_enc(EN_K1 + k)) != 0)
                prm_turn(page_knob(ui.page, k), e);
    }
    sp_frame();
    search_frame();
    lyap_frame();
    wave_frame();                                /* WAVE: a slice of a new table, if the harmonics changed */
    if (prm[P_ALGO] != ui.hue_algo)              /* (ALGORITHM, a preset, a CC, a loaded record) */
        theme_algo();
    leds();
    ui_draw();
}

static void ui_init(void)
{
    ui.boot_ms = fm1_ms;
    ui.master_n = 0;
    ui_master();                                 /* the level before the audio starts (app_init: no burst, no gap) */
    theme_algo();
    ui.page = PG_HOME;
    ui.drawn_page = DRAW_ALL;
    lcd_fill(0, 0, 240, 240, T_BG);
    ui_draw();
}
