/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* Presets (docs/SPEC.md "What is stored"): a sound is the algorithm, its coefficients and the sound's own settings
 * (prm[0 .. NSND), params.c). 60 factory presets in flash: F01..F16 STRANGE attractors found by
 * tools/find_strange.py (seed 1993), then F17.. two to four for each later algorithm (their classic settings and a few
 * measured for this: docs/SPEC.md), each with a few settings; 32 user slots in one store record (slot 1).
 * PRESETS browses F01..F60 then the user slots that hold something; SAVE's screen (ui.c) writes a user slot.
 * The code of where the sound came from is prm[P_PRESET]: factory f, user 64 + u, 255 none (SEARCH, an older record).
 * A sound includes WAVE's 16 harmonics (prm[P_H1 ..]): the factory presets are sines; a user slot keeps its own in
 * users.harm[] (a record from before them loads as sines). */
#define NFACT 60u
#define PC_USER 96u              /* Program Change 96..127: the user slots (0..95: the factory ones), fixed as the
                                 * factory list grows */
#define NUSER 32u
#define PRE_SLOT 1u              /* the store slot of the user presets (data.c: 0, the settings) */
#define PRE_NONE 255u
#define PRE_USER 64u
#define PRE_NPRM 32u             /* the sound settings a slot keeps: room for NSND to grow (append only) */
/* the delay's settings (prm[P_DMIX ..], appended after the instrument's: ids are stored) ride in a slot's bytes after
 * NSND, each as its value + 1: 0, a slot from before them, reads as the default (the delay off) */
#define PRE_DLY NSND
#define NDLY 6u
typedef char pre_dly_fits[PRE_DLY + NDLY <= PRE_NPRM && P_DSYNC == P_DMIX + NDLY - 1u ? 1 : -1];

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

typedef struct {                 /* a sound as get / apply / capture see it: the slot, its harmonics, its code */
    preset_t p;
    uint8_t harm[NHARM];
    char code[CODE_N];           /* SPROTT's (expanded; else empty) */
} psound_t;

static user_rec_t users;

/* SPROTT's codes, a record of their own (store slot 2: 64 bytes a code did not fit the others): the settings' sound
 * and each user slot's. Not a code (empty, another algorithm's slot, damaged): ALGORITHM's default code */
#define CODE_SLOT 2u
typedef struct {
    char cur[CODE_N];
    char user[NUSER][CODE_N];
} codes_t;
static codes_t codes;

static int codes_save(void)                      /* 0: saved */
{
    return store_save(CODE_SLOT, APP_ID, &codes, sizeof codes) ? -1 : 0;
}

typedef struct {
    int16_t c[5];                /* as stored: in 1/div of each coefficient (attr.c ALG); SPROTT: c[3] its DT */
    uint8_t rate, range, depth, fade, glide, quant, scale;
    uint8_t algo, ldepth, lrate, ltarget;        /* (left out: STRANGE, no drift) */
    const char *code;            /* SPROTT: the code, as the book prints it (its shorthand) */
} fact_t;

/* tools/find_strange.py 16 1993: L (bits a step) 0.12 .. 0.66, every axis spreading at least 1.4. The settings
 * vary the motion (RATE), the span (RANGE), the cloud's size (DEPTH, AGE FADE) and, for a few, a scale */
static const fact_t FACT[NFACT] = {
    {{-894, 1698, 631, -1969, 1045}, 46, 60, 16, 50, 10, 0, 0},     /* (the power-on sound: 12 steps/s) */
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
    /* LOGISTIC (R): a period of 4 played as a loop (DEPTH 1: one pitch at a time), the period-3 window (a chord of 3),
     * the route to chaos (the LFO sweeps R 3.55 .. 3.85: a loop of 8, chaos, the window of 3 and back), full chaos */
    {{3500}, 70, 48, 1, 0, 0, 1, 4, AL_LOGISTIC},                        /* pentatonic */
    {{3830}, 80, 36, 3, 0, 10, 1, 1, AL_LOGISTIC},                       /* major */
    {{3700}, 85, 48, 8, 60, 0, 0, 0, AL_LOGISTIC, 100, 20, 0},         /* (a sweep in ~30 s) */
    {{3990}, 90, 60, 16, 70, 0, 0, 0, AL_LOGISTIC},
    /* HENON (A, B): the classic 1.4 / 0.3, a thinner one at the edge of chaos, a wider one, a loop of 7 (1.3 / 0.3) */
    {{1400, 300}, 80, 48, 16, 50, 0, 0, 0, AL_HENON},
    {{1080, 300}, 70, 36, 24, 60, 10, 1, 2, AL_HENON},                   /* minor */
    {{1000, 400}, 90, 60, 32, 70, 0, 0, 0, AL_HENON},
    {{1300, 300}, 75, 48, 1, 0, 0, 1, 1, AL_HENON},                      /* the 7 as a melody, major */
    /* LORENZ (SIGMA, RHO, BETA, DT): the classic 10 / 28 / 8/3 gliding, a faster wilder one, the classic slow and wide */
    {{1000, 2800, 267, 10}, 80, 36, 16, 50, 0, 0, 0, AL_LORENZ},
    {{1600, 4592, 400, 5}, 90, 30, 24, 60, 0, 0, 0, AL_LORENZ},
    {{1000, 2800, 267, 4}, 100, 48, 64, 85, 20, 0, 0, AL_LORENZ},
    /* DE JONG (A..D), CLIFFORD (A..D): well-known sets */
    {{1400, -2300, 2400, -2100}, 80, 48, 16, 50, 0, 0, 0, AL_DEJONG},
    {{2010, -2530, 1610, -330}, 70, 36, 32, 60, 10, 1, 3, AL_DEJONG},    /* dorian */
    {{-2000, -2000, -1200, 2000}, 95, 60, 48, 80, 0, 0, 0, AL_DEJONG},
    {{-1400, 1600, 1000, 700}, 80, 48, 16, 50, 0, 0, 0, AL_CLIFFORD},
    {{1700, 1700, 600, 1200}, 60, 36, 24, 60, 30, 1, 6, AL_CLIFFORD},   /* whole tone, gliding */
    {{-1800, -2000, -500, -900}, 90, 60, 40, 75, 0, 0, 0, AL_CLIFFORD},
    /* ROSSLER (A, B, C, DT): the classic 0.2 / 0.2 / 5.7, a wilder C 9, the wide funnel 0.1 / 0.1 / 14 slower;
     * THOMAS (B, DT): near the edge of chaos (0.18), the slow wander between cells (0.07) */
    {{200, 200, 570, 50}, 80, 36, 16, 50, 0, 0, 0, AL_ROSSLER},
    {{200, 200, 900, 40}, 90, 48, 24, 60, 0, 0, 0, AL_ROSSLER},
    {{100, 100, 1400, 30}, 70, 60, 32, 70, 10, 1, 2, AL_ROSSLER},       /* minor */
    {{180, 200}, 80, 36, 16, 50, 0, 0, 0, AL_THOMAS},
    {{70, 300}, 95, 60, 32, 75, 0, 1, 4, AL_THOMAS},                     /* pentatonic */
    /* SPROTT: codes from his book (Appendix F: the selection, the special cases; the strongest of each type), in
     * his shorthand; c[3] a flow's DT (0: the book's 0.1) */
    {{0}, 80, 48, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0, SP_DEF},                     /* 2D quadratic, L 0.43 */
    {{0}, 70, 36, 24, 60, 10, 1, 2, AL_SPROTT, 0, 0, 0, "EVBUQHNYPGJDF"},           /* minor */
    {{0}, 85, 48, 32, 70, 0, 0, 0, AL_SPROTT, 0, 0, 0, "EMVWMGCMaMaRM"},           /* the Tinkerbell map */
    {{0}, 80, 60, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0, "FRDLDHYKHKPWENJTOWOXD"},   /* 2D cubic */
    {{0}, 75, 48, 24, 60, 20, 1, 4, AL_SPROTT, 0, 0, 0, "GMTBIQYTGHEOJFMLDRXEIFJHLUPBBUY"},   /* quartic, pentatonic */
    {{0}, 90, 60, 32, 70, 0, 0, 0, AL_SPROTT, 0, 0, 0, "HPYIESIXFDBTDVPNOUFHZZPNFOCNTRINYYVMVLHHZLE"},   /* quintic */
    {{0}, 80, 48, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0, "IIIQMSNRHWELIGAGIURCSRIWABJSESC"},   /* 3D quadratic */
    {{0}, 70, 36, 24, 60, 10, 1, 3, AL_SPROTT, 0, 0, 0,
     "JLDMKNSOMROLNJUIPQVIFKDIYJMYLSUIWGJFWHTIPRVUTBSGQKMHYPGIDKLPH"},             /* 3D cubic, dorian */
    {{0}, 85, 60, 16, 60, 0, 0, 0, AL_SPROTT, 0, 0, 0,
     "MINXSAGQQMMODEJKPNPITOHHGAQNNPJSUMWCQYQHHFPXIJMSFWPWLNWNQVLRH"},             /* 4D quadratic */
    {{0}, 80, 36, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0, "QMCM3WM5iM2L2M7NM4JM"},    /* the Lorenz attractor */
    {{0, 0, 0, 50}, 90, 48, 32, 70, 0, 0, 0, AL_SPROTT, 0, 0, 0, "QJFPNELMYBGVUOLEEMJJRICCDKLQMUK"},   /* 3D flow */
    {{0, 0, 0, 40}, 85, 48, 24, 60, 0, 1, 6, AL_SPROTT, 0, 0, 0,
     "RIAFAHLTKWQMGNCDYLEJNEDYULQPHJXKUAMSMDQWKZYDFMVBREESSEGMGOJHK"},             /* cubic flow, whole tone */
    {{0}, 80, 48, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0,
     "UKDGJLEXISFBNTDVQVMXQFXCGMQKOSUHDOFPYOOECJEEOPMNLSQCPEYJEYIGO"},             /* 4D flow */
    {{0}, 90, 48, 16, 60, 0, 0, 0, AL_SPROTT, 0, 0, 0, "YWMW<M2RM3"},              /* the Lozi map */
    {{0}, 75, 60, 24, 60, 0, 1, 1, AL_SPROTT, 0, 0, 0, "YCMC2M2WM3"},              /* the gingerbread man, major */
    {{0}, 85, 48, 32, 70, 0, 0, 0, AL_SPROTT, 0, 0, 0, "YEBYSXDGLVB"},
    {{0}, 80, 48, 24, 60, 0, 0, 0, AL_SPROTT, 0, 0, 0, "ZMEROSWMYGDQTKO"},         /* AND and OR */
    {{0}, 80, 48, 24, 60, 0, 0, 0, AL_SPROTT, 0, 0, 0, "[IAWNTNHKJOCOSY"},         /* powers */
    {{0}, 70, 60, 32, 70, 10, 0, 0, AL_SPROTT, 0, 0, 0, "\\MWM4dWqMW2M3dWq"},      /* the Chirikov (standard) map */
    {{0}, 75, 48, 48, 80, 0, 1, 4, AL_SPROTT, 0, 0, 0, "]OTYGNE"},                 /* a web, pentatonic */
    {{0}, 80, 36, 16, 50, 0, 0, 0, AL_SPROTT, 0, 0, 0, "^W2CM2KMRD"},              /* Duffing's two-well oscillator */
    {{0}, 85, 48, 24, 60, 0, 0, 0, AL_SPROTT, 0, 0, 0, "^BVKBDVHIK"},              /* Birkhoff's bagel */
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
    p->prm[P_ALGO] = F->algo;
    p->prm[P_LDEPTH] = F->ldepth;
    if (F->ldepth) {
        p->prm[P_LRATE] = F->lrate;
        p->prm[P_LTARGET] = F->ltarget;
    }
    for (i = 0; i < NDLY; i++)
        p->prm[PRE_DLY + i] = (uint8_t)(PRM[P_DMIX + i].def + 1u);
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
    for (i = 0; i < NDLY; i++) {                 /* (0: from before the delay; out of range: damage) */
        uint32_t v = p->prm[PRE_DLY + i];
        if (!v || v - 1u < PRM[P_DMIX + i].min || v - 1u > PRM[P_DMIX + i].max)
            p->prm[PRE_DLY + i] = (uint8_t)(PRM[P_DMIX + i].def + 1u);
    }
    coef_check(p->prm[P_ALGO], p->coef);         /* (after prm[]: the algorithm's own ranges) */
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
    if (store_load(CODE_SLOT, APP_ID, &codes, sizeof codes) != (int32_t)sizeof codes)
        memset(&codes, 0, sizeof codes);         /* (none yet, another app's: no codes; a slot's then the default) */
    for (i = 0; i < NUSER; i++)
        codes.user[i][CODE_N - 1u] = 0;
    codes.cur[CODE_N - 1u] = 0;
}

static int preset_get(uint32_t code, psound_t *p)   /* a preset by its code: 0 when there is none */
{
    memset(p->code, 0, CODE_N);
    if (code < NFACT) {
        preset_from_fact(&p->p, code);
        harm_sine(p->harm);
        if (FACT[code].code && sp_expand(FACT[code].code, p->code)) {   /* (EDIT's TYPE, AT 1, VALUE from it) */
            p->p.coef[0] = (int16_t)sp_type_idx((uint8_t)p->code[0]);
            p->p.coef[1] = 1;
            p->p.coef[2] = (int16_t)(uint8_t)p->code[1];
            p->p.coef[3] = FACT[code].c[3] ? FACT[code].c[3] : alg(AL_SPROTT)->c[3].def;
        }
        return 1;
    }
    if (code >= PRE_USER && code < PRE_USER + NUSER && users.used[code - PRE_USER]) {
        p->p = users.p[code - PRE_USER];
        memcpy(p->harm, users.harm[code - PRE_USER], NHARM);
        memcpy(p->code, codes.user[code - PRE_USER], CODE_N);
        p->code[CODE_N - 1u] = 0;
        return 1;
    }
    return 0;
}

static void preset_capture(psound_t *p)          /* the sound now */
{
    uint32_t i;
    for (i = 0; i < PRE_NPRM; i++)
        p->p.prm[i] = i < NSND ? prm[i] : 0u;
    for (i = 0; i < NDLY; i++)
        p->p.prm[PRE_DLY + i] = (uint8_t)(prm[P_DMIX + i] + 1u);
    for (i = 0; i < NCOEF; i++)
        p->p.coef[i] = coef_m[i];
    for (i = 0; i < NHARM; i++)
        p->harm[i] = prm[P_H1 + i];
    for (i = 0; i < CODE_N; i++)
        p->code[i] = prm[P_ALGO] == AL_SPROTT ? sp_code[i] : 0;
}

static int preset_differs(uint32_t code)          /* the sound changed since the preset was loaded (EDITED) */
{
    psound_t a, b;
    uint32_t i;
    if (!preset_get(code, &a))
        return 1;
    preset_capture(&b);
    for (i = 0; i < PRE_DLY + NDLY; i++)
        if (a.p.prm[i] != b.p.prm[i])
            return 1;
    for (i = 0; i < NCOEF; i++)
        if (a.p.coef[i] != b.p.coef[i])
            return 1;
    if (prm[P_ALGO] == AL_SPROTT && memcmp(a.code, b.code, CODE_N))   /* (both zero to the end) */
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
    for (i = 0; i < NDLY; i++)
        prm[P_DMIX + i] = (uint8_t)(p.p.prm[PRE_DLY + i] - 1u);
    for (i = 0; i < NCOEF; i++)
        coef_m[i] = p.p.coef[i];
    for (i = 0; i < NHARM; i++)
        prm[P_H1 + i] = p.harm[i];
    if (prm[P_ALGO] == AL_SPROTT && !sp_set_code(p.code))
        sp_default();
    prm[P_PRESET] = (uint8_t)code;
    srch.active = 0;                             /* (a SEARCH running: this sound now, not its find) */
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
    if (memcmp(codes.user[u], p.code, CODE_N)) {   /* (the codes' record only when it changes: a flash erase) */
        memcpy(codes.user[u], p.code, CODE_N);
        if (codes_save())
            return -1;
    }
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
