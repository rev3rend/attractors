/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* Presets (docs/SPEC.md "What is stored"): a sound is the algorithm, its coefficients and the sound's own settings
 * (prm[0 .. NSND), params.c). 16 factory presets in flash (F01..F16: STRANGE attractors found by
 * tools/find_strange.py, seed 1993, with a few settings each), 32 user slots in one store record (slot 1).
 * PRESETS browses F01..F16 then the user slots that hold something; SAVE's screen (ui.c) writes a user slot.
 * The code of where the sound came from is prm[P_PRESET]: factory f, user 64 + u, 255 none (SEARCH, an older record).
 * A sound includes WAVE's 16 harmonics (prm[P_H1 ..]): the factory presets are sines; a user slot keeps its own in
 * users.harm[] (a record from before them loads as sines). */
#define NFACT 16u
#define NUSER 32u
#define PRE_SLOT 1u              /* the store slot of the user presets (data.c: 0, the settings) */
#define PRE_NONE 255u
#define PRE_USER 64u
#define PRE_NPRM 32u             /* the sound settings a slot keeps: room for NSND to grow (append only) */

typedef struct {
    int16_t coef[NCOEF];
    uint8_t prm[PRE_NPRM];
} preset_t;

typedef struct {
    uint8_t used[NUSER];
    preset_t p[NUSER];
    uint8_t harm[NUSER][NHARM];  /* WAVE's harmonics (2026-12-26): appended, so a record from before is this one's
                                  * prefix and its slots load as sines */
} user_rec_t;
#define USERS_V1 (sizeof(uint8_t[NUSER]) + sizeof(preset_t[NUSER]))   /* the record before harm[] */

typedef struct {                 /* a sound as get / apply / capture see it: the slot and its harmonics */
    preset_t p;
    uint8_t harm[NHARM];
} psound_t;

static user_rec_t users;

typedef struct {
    int16_t c[5];
    uint8_t rate, range, depth, fade, glide, quant, scale;
} fact_t;

/* tools/find_strange.py 16 1993: L (bits a step) 0.12 .. 0.66, every axis spreading at least 1.4. The settings
 * vary the motion (RATE), the span (RANGE), the cloud's size (DEPTH, AGE FADE) and, for a few, a scale */
static const fact_t FACT[NFACT] = {
    {{-894, 1698, 631, -1969, 1045}, 80, 60, 16, 50, 10, 0, 0},
    {{-902, 1934, 523, -1115, 1553}, 60, 48, 24, 40, 20, 1, 4},     /* pentatonic */
    {{1747, -1194, 1248, 985, 1961}, 90, 36, 32, 60, 0, 0, 0},
    {{116, 1500, 724, -1927, 1972}, 45, 24, 8, 30, 30, 1, 1},       /* major, slow */
    {{598, -1178, -499, -1907, 1272}, 70, 72, 16, 70, 5, 0, 0},
    {{923, -813, 1868, 900, 1290}, 85, 60, 48, 80, 0, 0, 0},
    {{1377, -1343, 1765, -1722, 1355}, 75, 30, 12, 50, 40, 1, 6},   /* whole tone */
    {{1807, -1972, 69, 1392, -1973}, 95, 60, 64, 90, 0, 0, 0},
    {{1579, -1996, -296, -1932, -1782}, 55, 48, 20, 50, 15, 1, 2},  /* minor */
    {{1561, -1168, -412, 1955, 1386}, 80, 12, 16, 40, 10, 0, 0},    /* narrow: a beating cluster */
    {{1947, -678, -642, -1533, 1227}, 65, 60, 32, 60, 25, 1, 8},    /* octaves */
    {{-1186, 1209, -1120, -1802, -1828}, 100, 72, 64, 85, 0, 0, 0}, /* the patch's ~500 steps/s */
    {{1263, -794, -1982, -1549, -1275}, 40, 36, 8, 20, 50, 1, 5},
    {{-982, -775, -1554, 1742, 1725}, 85, 48, 40, 70, 5, 1, 9},     /* fifths */
    {{-1236, 1234, -527, 1627, 1353}, 30, 24, 4, 0, 60, 1, 3},      /* dorian, a slow walk */
    {{-1091, -761, 373, 1531, 1921}, 90, 60, 48, 75, 0, 0, 0},
};

static void harm_sine(uint8_t *h)                /* WAVE's default: the fundamental alone */
{
    uint32_t i;
    for (i = 0; i < NHARM; i++)
        h[i] = PRM[P_H1 + i].def;
}

static void preset_from_fact(preset_t *p, uint32_t f)   /* a factory preset in the stored form (a sine: harm_sine) */
{
    const fact_t *F = &FACT[f % NFACT];
    uint32_t i;
    for (i = 0; i < PRE_NPRM; i++)
        p->prm[i] = i < NSND ? PRM[i].def : 0u;
    for (i = 0; i < NCOEF; i++)
        p->coef[i] = i < 5u ? F->c[i] : 0;
    p->prm[P_ALGO] = AL_STRANGE;
    p->prm[P_RATE] = F->rate;
    p->prm[P_RANGE] = F->range;
    p->prm[P_DEPTH] = F->depth;
    p->prm[P_FADE] = F->fade;
    p->prm[P_GLIDE] = F->glide;
    p->prm[P_QUANT] = F->quant;
    p->prm[P_SCALE] = F->scale;
}

static void preset_check(preset_t *p, uint8_t *h)   /* a stored slot within range (an older version, damage) */
{
    uint32_t i;
    for (i = 0; i < NHARM; i++)
        if (h[i] > 100u)
            h[i] = PRM[P_H1 + i].def;
    for (i = 0; i < NSND; i++)
        if (p->prm[i] < PRM[i].min || p->prm[i] > PRM[i].max)
            p->prm[i] = PRM[i].def;
    for (i = 0; i < NCOEF; i++)
        p->coef[i] = p->coef[i] < -2000 ? -2000 : p->coef[i] > 2000 ? 2000 : p->coef[i];
}

static void presets_load(void)                   /* power-on: the user slots (none, another app's: all empty) */
{
    uint32_t i;
    int32_t n;
    memset(&users, 0, sizeof users);
    n = store_load(PRE_SLOT, APP_ID, &users, sizeof users);
    if (n == (int32_t)USERS_V1)                  /* from before WAVE: every slot a sine */
        for (i = 0; i < NUSER; i++)
            harm_sine(users.harm[i]);
    else if (n != (int32_t)sizeof users)
        memset(&users, 0, sizeof users);
    for (i = 0; i < NUSER; i++) {
        users.used[i] = users.used[i] == 1u;
        if (users.used[i])
            preset_check(&users.p[i], users.harm[i]);
    }
}

static int preset_get(uint32_t code, psound_t *p)   /* a preset by its code: 0 when there is none */
{
    if (code < NFACT) {
        preset_from_fact(&p->p, code);
        harm_sine(p->harm);
        return 1;
    }
    if (code >= PRE_USER && code < PRE_USER + NUSER && users.used[code - PRE_USER]) {
        p->p = users.p[code - PRE_USER];
        memcpy(p->harm, users.harm[code - PRE_USER], NHARM);
        return 1;
    }
    return 0;
}

static void preset_capture(psound_t *p)          /* the sound now */
{
    uint32_t i;
    for (i = 0; i < PRE_NPRM; i++)
        p->p.prm[i] = i < NSND ? prm[i] : 0u;
    for (i = 0; i < NCOEF; i++)
        p->p.coef[i] = coef_m[i];
    for (i = 0; i < NHARM; i++)
        p->harm[i] = prm[P_H1 + i];
}

static int preset_differs(uint32_t code)          /* the sound changed since the preset was loaded (EDITED) */
{
    psound_t a, b;
    uint32_t i;
    if (!preset_get(code, &a))
        return 1;
    preset_capture(&b);
    for (i = 0; i < NSND; i++)
        if (a.p.prm[i] != b.p.prm[i])
            return 1;
    for (i = 0; i < NCOEF; i++)
        if (a.p.coef[i] != b.p.coef[i])
            return 1;
    return memcmp(a.harm, b.harm, NHARM) != 0;
}

static int preset_apply(uint32_t code)            /* PRESETS, Program Change: the sound, a new attractor */
{
    psound_t p;
    uint32_t i;
    if (!preset_get(code, &p))
        return 0;
    for (i = 0; i < NSND; i++)
        prm[i] = p.p.prm[i];
    for (i = 0; i < NCOEF; i++)
        coef_m[i] = p.p.coef[i];
    for (i = 0; i < NHARM; i++)
        prm[P_H1 + i] = p.harm[i];
    prm[P_PRESET] = (uint8_t)code;
    snd.reset_req = 1;
    snd.notes_off_req = 1;
    return 1;
}

static int preset_store(uint32_t u)               /* SAVE's screen: the sound into user slot u (0: saved) */
{
    psound_t p;
    if (u >= NUSER)
        return -1;
    preset_capture(&p);
    users.p[u] = p.p;
    memcpy(users.harm[u], p.harm, NHARM);
    users.used[u] = 1;
    if (store_save(PRE_SLOT, APP_ID, &users, sizeof users))
        return -1;
    prm[P_PRESET] = (uint8_t)(PRE_USER + u);
    return 0;
}

/* PRESETS's list: F01..F16, then the user slots in use; the position of code in it, and the code at a position */
static uint32_t preset_count(void)
{
    uint32_t i, n = NFACT;
    for (i = 0; i < NUSER; i++)
        n += users.used[i];
    return n;
}

static uint32_t preset_at(uint32_t pos)
{
    uint32_t i;
    if (pos < NFACT)
        return pos;
    pos -= NFACT;
    for (i = 0; i < NUSER; i++)
        if (users.used[i] && !pos--)
            return PRE_USER + i;
    return 0;
}

static uint32_t preset_pos(uint32_t code)
{
    uint32_t i, n = NFACT;
    if (code < NFACT)
        return code;
    for (i = 0; i < NUSER; i++)
        if (users.used[i]) {
            if (PRE_USER + i == code)
                return n;
            n++;
        }
    return 0;
}

static char *preset_name(char *b, uint32_t code)   /* "F03", "U12", "-" */
{
    if (code < NFACT)
        return unum(cat(b, code < 9u ? "F0" : "F"), code + 1u);
    if (code >= PRE_USER && code < PRE_USER + NUSER)
        return unum(cat(b, code - PRE_USER < 9u ? "U0" : "U"), code - PRE_USER + 1u);
    return cat(b, "-");
}
