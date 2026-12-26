/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The attractors (docs/SPEC.md "Sound"): the maps and flows themselves, their coefficients, the history the screen
 * draws, and SEARCH. The algorithms (AL_*: append only, the ids are stored in presets and settings):
 *   STRANGE   the author's strange.js (../sources/algocomp/strange.js), 3D map:
 *             X' = sin(A y) - z cos(B x)     Y' = z sin(C x) - cos(D y)     Z' = E sin(x)
 *   LOGISTIC  x' = R x (1 - x), 1D (Sprott ch. 1; May 1976): the period doublings to chaos as R rises
 *   HENON     x' = 1 - A x^2 + y, y' = B x, 2D (Henon 1976; Sprott ch. 2)
 *   LORENZ    dx = SIGMA (y - x), dy = x (RHO - z) - y, dz = x y - BETA z, a 3D flow (Lorenz 1963; Sprott ch. 4):
 *             one midpoint step of DT a step, so the pitches glide along a curve instead of jumping
 *   DE JONG   x' = sin(A y) - cos(B x), y' = sin(C x) - cos(D y), 2D (Peter de Jong)
 *   CLIFFORD  x' = sin(A y) + C cos(A x), y' = sin(B x) + D cos(B y), 2D (Clifford Pickover)
 *   ROSSLER   dx = -y - z, dy = x + A y, dz = B + z (x - C), a 3D flow (Rossler 1976; Sprott ch. 4): a spiral that
 *             now and then flings z up and folds back
 *   THOMAS    dx = sin y - B x, dy = sin z - B y, dz = sin x - B z, a 3D flow (Rene Thomas 1999): chaos from about
 *             B 0.21 down, a slow wander through a lattice of cells as B nears 0
 *   SPROTT    J. C. Sprott's codes (sprott.c): his polynomial maps and flows and his special cases, a code each
 * The flows (LORENZ, ROSSLER, THOMAS) take one midpoint step of their DT a step.
 * Each has its coefficients (names, ranges, a knob's step, SEARCH's range), its axes (the sines a state sounds: 1..3),
 * a start (LOGISTIC's 0 and LORENZ's origin are fixed points) and the window it is heard in: each axis scaled so that
 * window is -2..+2, the patch's [scale -2. 2. 40 100], before the pitch, the trail and VELOCITY FROM Y see it.
 * Floats on the FPU (FM1_FPU: every helper marked; platform.h). The ISR steps the attractor (sound.c, a few hundred
 * times a second at most, never per sample); the main loop runs SEARCH and the Lyapunov estimate on its own state,
 * one candidate a frame, so neither waits for the other. */
enum { AL_STRANGE, AL_LOGISTIC, AL_HENON, AL_LORENZ, AL_DEJONG, AL_CLIFFORD, AL_ROSSLER, AL_THOMAS, AL_SPROTT, NALGO };

/* ---- float helpers (FPU) ---- */
typedef union { float f; uint32_t u; } fbits_t;

static FM1_FPU float f_sin(float x)
{
    float k, r, r2;
    int32_t n;
    if (!(x > -1.0e5f && x < 1.0e5f))            /* (NaN, a runaway map: no wrap can be meant) */
        return 0.0f;
    k = x * 0.159154943f;                        /* x / 2 pi, rounded to the nearest turn */
    n = (int32_t)(k + (k >= 0.0f ? 0.5f : -0.5f));
    r = x - (float)n * 6.28318531f;              /* -pi .. pi */
    if (r > 1.57079633f)
        r = 3.14159265f - r;
    else if (r < -1.57079633f)
        r = -3.14159265f - r;
    r2 = r * r;                                  /* Taylor to r^11 on -pi/2 .. pi/2: |error| < 6e-8 */
    return r * (1.0f + r2 * (-0.166666667f + r2 * (8.33333333e-3f + r2 * (-1.98412698e-4f +
                r2 * (2.75573192e-6f - r2 * 2.50521084e-8f)))));
}

static FM1_FPU float f_cos(float x) { return f_sin(x + 1.57079633f); }

static FM1_FPU float f_exp2(float x)             /* 2^x, |relative error| < 2e-6 */
{
    fbits_t b;
    int32_t n;
    float f;
    if (x < -126.0f)
        return 0.0f;
    if (x > 127.0f)
        x = 127.0f;
    n = (int32_t)(x + 127.0f) - 127;             /* floor (x + 127 > 0) */
    f = x - (float)n;
    b.u = (uint32_t)(n + 127) << 23;
    return b.f * (1.0f + f * (0.693147181f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f +
                  f * (0.00133335581f + f * 0.000154035304f))))));
}

static FM1_FPU float f_log2(float x)             /* log2 x for x > 0 (else -126) */
{
    fbits_t b;
    float m, t, t2;
    int32_t e;
    if (!(x > 1.0e-37f))
        return -126.0f;
    b.f = x;
    e = (int32_t)((b.u >> 23) & 255u) - 127;
    b.u = (b.u & 0x7FFFFFu) | 0x3F800000u;       /* 1 .. 2 */
    m = b.f;
    t = (m - 1.0f) / (m + 1.0f);                 /* log2 m = 2/ln 2 (t + t^3/3 + t^5/5 + t^7/7 ...), t <= 1/3 */
    t2 = t * t;
    return (float)e + 2.88539008f * t * (1.0f + t2 * (0.333333333f + t2 * (0.2f + t2 * (0.142857143f +
                                                                                          t2 * 0.111111111f))));
}

static FM1_FPU float f_sqrt(float x)
{
    fbits_t b;
    float y;
    if (!(x > 0.0f))
        return 0.0f;
    b.f = x;
    b.u = (b.u >> 1) + 0x1FBD1DF5u;              /* a first guess from the exponent, then Newton three times */
    y = b.f;
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    return 0.5f * (y + x / y);
}

#include "sprott.c"


/* the coefficients, in 1/div of their unit (thousandths, LORENZ's in hundredths): the main loop writes them (a knob, a
 * preset, SEARCH), the ISR reads them once a step (an aligned 16-bit store is never torn; a step that sees a
 * half-updated set is one odd step of a chaotic orbit, inaudible) */
static volatile int16_t coef_m[NCOEF];

typedef struct {
    const char *name;            /* EDIT's label */
    int16_t min, max, def;       /* in 1/div */
    uint16_t div;                /* 1000: thousandths, shown with 3 decimals; 100: hundredths, 2 */
    int16_t step;                /* a knob's detent, in 1/div */
    int16_t slo, shi;            /* SEARCH's range (slo == shi: SEARCH keeps the value, a flow's DT) */
} coef_t;

typedef struct {
    uint8_t ncoef, nax, flow;    /* coefficients; axes (sines a state); a flow: 1 + the index of its DT */
    int16_t ly_min;              /* SEARCH: chaotic enough, thousandths of a bit a step (a flow: a step of ly_dt) */
    float s0[3];                 /* the start */
    float mid[3], half[3];       /* the window heard: (v - mid) / half x 2 */
    coef_t c[5];
    const char *eq[3];           /* EDIT 2 */
    float ly_dt;                 /* a flow: the DT its L is measured at, whatever the knob says (the same curve, so
                                  * the same chaos): LY_N steps of it cover several turns */
} algo_t;

static const algo_t ALG[NALGO] = {
    [AL_STRANGE] = {5, 3, 0, 50, {0, 0, 0}, {0, 0, 0}, {2.0f, 2.0f, 2.0f},
        {{"A", -2000, 2000, -894, 1000, 10, -2000, 2000}, {"B", -2000, 2000, 1698, 1000, 10, -2000, 2000},
         {"C", -2000, 2000, 631, 1000, 10, -2000, 2000}, {"D", -2000, 2000, -1969, 1000, 10, -2000, 2000},
         {"E", -2000, 2000, 1045, 1000, 10, -2000, 2000}},
        {"X = SIN(A*Y) - Z*COS(B*X)", "Y = Z*SIN(C*X) - COS(D*Y)", "Z = E*SIN(X)"}},
    [AL_LOGISTIC] = {1, 1, 0, 50, {0.2f, 0.2f, 0}, {0.5f, 0.5f, 0}, {0.5f, 0.5f, 1.0f},
        {{"R", 2800, 4000, 3700, 1000, 5, 3570, 4000}},
        {"X = R*X*(1 - X)", "(THE VIEW: Y IS THE X BEFORE)", 0}},
    [AL_HENON] = {2, 2, 0, 50, {0, 0, 0}, {0, 0, 0}, {1.4f, 0.42f, 1.0f},
        {{"A", 0, 1500, 1400, 1000, 5, 900, 1450}, {"B", -500, 500, 300, 1000, 5, -350, 400}},
        {"X = 1 - A*X*X + Y", "Y = B*X", 0}},
    [AL_LORENZ] = {4, 3, 4, 3, {-8.0f, 8.0f, 27.0f}, {0, 0, 25.0f}, {20.0f, 25.0f, 23.0f},   /* (a start on the wings) */
        {{"SIGMA", 100, 3000, 1000, 100, 10, 600, 1600}, {"RHO", 100, 10000, 2800, 100, 10, 2400, 6000},
         {"BETA", 10, 1000, 267, 100, 1, 150, 400}, {"DT", 1, 30, 10, 1000, 1, 0, 0}},
        {"DX/DT = SIGMA*(Y - X)", "DY/DT = X*(RHO - Z) - Y", "DZ/DT = X*Y - BETA*Z"}, 0.01f},
    [AL_DEJONG] = {4, 2, 0, 50, {0, 0, 0}, {0, 0, 0}, {2.0f, 2.0f, 1.0f},
        {{"A", -3000, 3000, 1400, 1000, 10, -3000, 3000}, {"B", -3000, 3000, -2300, 1000, 10, -3000, 3000},
         {"C", -3000, 3000, 2400, 1000, 10, -3000, 3000}, {"D", -3000, 3000, -2100, 1000, 10, -3000, 3000}},
        {"X = SIN(A*Y) - COS(B*X)", "Y = SIN(C*X) - COS(D*Y)", 0}},
    [AL_CLIFFORD] = {4, 2, 0, 50, {0, 0, 0}, {0, 0, 0}, {2.0f, 2.0f, 1.0f},
        {{"A", -3000, 3000, -1400, 1000, 10, -3000, 3000}, {"B", -3000, 3000, 1600, 1000, 10, -3000, 3000},
         {"C", -2000, 2000, 1000, 1000, 10, -1500, 1500}, {"D", -2000, 2000, 700, 1000, 10, -1500, 1500}},
        {"X = SIN(A*Y) + C*COS(A*X)", "Y = SIN(B*X) + D*COS(B*Y)", 0}},
    /* (z rests near 0 and spikes to ~20..60 now and then: its window is wide; a start on the attractor) */
    [AL_ROSSLER] = {4, 3, 4, 3, {10.26f, -5.23f, 0.77f}, {1.0f, -2.0f, 10.0f}, {12.0f, 12.0f, 20.0f},
        {{"A", 0, 500, 200, 1000, 5, 100, 380}, {"B", 0, 1000, 200, 1000, 5, 100, 400},
         {"C", 100, 2000, 570, 100, 10, 400, 1400}, {"DT", 5, 100, 50, 1000, 1, 0, 0}},
        {"DX/DT = -Y - Z", "DY/DT = X + A*Y", "DZ/DT = B + Z*(X - C)"}, 0.05f},
    [AL_THOMAS] = {2, 3, 2, 3, {2.45f, 0.11f, 3.73f}, {0, 0, 0}, {5.0f, 5.0f, 5.0f},
        {{"B", 0, 400, 180, 1000, 1, 80, 210}, {"DT", 20, 600, 200, 1000, 5, 0, 0}},
        {"DX/DT = SIN(Y) - B*X", "DY/DT = SIN(Z) - B*Y", "DZ/DT = SIN(X) - B*Z"}, 0.1f},
    /* (a code, sprott.c: EDIT's TYPE, AT, VALUE, DT; its window measured; flow 0: the flows among the codes are its
     * own, Euler at DT as the book) */
    [AL_SPROTT] = {4, 3, 0, 10, {0.05f, 0.05f, 0.05f}, {0, 0, 0}, {2.0f, 2.0f, 2.0f},
        {{"TYPE", 0, NSPT - 1, 4, 1, 1, 0, 0}, {"AT", 1, SP_M, 1, 1, 1, 0, 0}, {"VALUE", 33, 126, 77, 1, 1, 0, 0},
         {"DT", 5, 100, 100, 1000, 1, 0, 0}},
        {0, 0, 0}, 0.1f},
};

static const algo_t *alg(uint32_t algo) { return &ALG[algo < NALGO ? algo : 0]; }
static uint32_t attr_ncoef(uint32_t algo) { return alg(algo)->ncoef; }
static uint32_t attr_axes(uint32_t algo) { return algo == AL_SPROTT ? sp_main.nax : alg(algo)->nax; }
static int32_t attr_ly_min(uint32_t algo)        /* chaotic enough (SEARCH; a SPROTT flow: 0.003 a step of 0.1) */
{
    return algo == AL_SPROTT && sp_main.flow ? 3 : alg(algo)->ly_min;
}
static const char *attr_coef_name(uint32_t algo, uint32_t i)   /* (one it lacks: "-", never a null) */
{
    return i < attr_ncoef(algo) ? alg(algo)->c[i].name : "-";
}

static int attr_drifts(uint32_t algo, uint32_t i)   /* coefficient i drifts with the LFO (SPROTT's TYPE, AT: never) */
{
    return i < attr_ncoef(algo) && (algo != AL_SPROTT || i >= 2u);
}

static int16_t coef_clamp(uint32_t algo, uint32_t i, int32_t v)   /* within the coefficient's range; unused: 0 */
{
    const coef_t *c = &alg(algo)->c[i < 5u ? i : 0];
    int32_t hi = c->max;
    if (i >= attr_ncoef(algo))
        return 0;
    if (algo == AL_SPROTT && i == 1u)            /* (AT: within the code's coefficients) */
        hi = sp_main.m ? sp_main.m : 1;
    return (int16_t)(v < c->min ? c->min : v > hi ? hi : v);
}

static void coef_check(uint32_t algo, int16_t *m)    /* a loaded set: each within its range */
{
    uint32_t i;
    for (i = 0; i < NCOEF; i++)
        m[i] = coef_clamp(algo, i, m[i]);
}

static uint32_t coef_to_cc(uint32_t algo, uint32_t i, int32_t m)   /* the range onto 0..127 (rounded) */
{
    const coef_t *c = &alg(algo)->c[i < 5u ? i : 0];
    int32_t span = c->max - c->min;
    return span > 0 ? (uint32_t)(((m - c->min) * 127 + span / 2) / span) : 0u;
}

static int16_t coef_from_cc(uint32_t algo, uint32_t i, uint32_t v)   /* 0..127 onto the range (rounded) */
{
    const coef_t *c = &alg(algo)->c[i < 5u ? i : 0];
    int32_t span = c->max - c->min;
    return coef_clamp(algo, i, c->min + ((int32_t)v * span + 63) / 127);
}

static char *coef_show(char *b, uint32_t algo, uint32_t i, int32_t m)   /* "+1.234", "28.00" (a sign where it can be
                                                                        * negative) */
{
    const coef_t *c = &alg(algo)->c[i < 5u ? i : 0];
    if (algo == AL_SPROTT && i < 3u) {           /* "E 2D MAP", "12 OF 30", "W +1.0" */
        if (i == 0u)
            return cat(b, SP_TYPE_N[m >= 0 && m < (int32_t)NSPT ? m : 0]);
        if (i == 1u)
            return unum(cat(unum(b, (uint32_t)m), " OF "), sp_main.m);
        *b++ = (char)(m >= 33 && m <= 126 ? m : '?');
        *b++ = ' ';
        *b++ = m < 77 ? '-' : '+';
        return fix(b, (uint32_t)(m < 77 ? 77 - m : m - 77), 10u, 1u);
    }
    if (algo == AL_SPROTT && !sp_main.flow)      /* (a map: no DT) */
        return cat(b, "-");
    if (c->min < 0)
        *b++ = m < 0 ? '-' : '+';
    return fix(b, (uint32_t)(m < 0 ? -m : m), c->div, c->div == 100u ? 2u : 3u);
}

/* ---- the maps ---- */
static FM1_FPU void attr_coefs(uint32_t algo, const int16_t *m, float *c)   /* stored -> the map's units */
{
    uint32_t i;
    for (i = 0; i < NCOEF; i++)
        c[i] = i < attr_ncoef(algo) ? (float)m[i] / (float)alg(algo)->c[i].div : 0.0f;
}

static void attr_start(uint32_t algo, float *s)  /* the state a restart begins at */
{
    s[0] = alg(algo)->s0[0];
    s[1] = alg(algo)->s0[1];
    s[2] = alg(algo)->s0[2];
    s[3] = 0.0f;
}

static FM1_FPU void flow_d(uint32_t algo, const float *c, float x, float y, float z, float *d)   /* a flow's rates */
{
    switch (algo) {
    case AL_ROSSLER:
        d[0] = -y - z;
        d[1] = x + c[0] * y;
        d[2] = c[1] + z * (x - c[2]);
        break;
    case AL_THOMAS:
        d[0] = f_sin(y) - c[0] * x;
        d[1] = f_sin(z) - c[0] * y;
        d[2] = f_sin(x) - c[0] * z;
        break;
    default:                                     /* AL_LORENZ */
        d[0] = c[0] * (y - x);
        d[1] = x * (c[1] - z) - y;
        d[2] = x * y - c[2] * z;
    }
}

/* one step of algorithm algo with coefficients c (the map's units): s (x, y, z, w) in place; sp: SPROTT's code */
static FM1_FPU void attr_map(uint32_t algo, const float *c, const sprott_t *sp, float *s)
{
    float x = s[0], y = s[1], z = s[2];
    if (algo == AL_SPROTT) {
        sprott_map(sp, c, s);
        return;
    }
    if (alg(algo)->flow) {                       /* a midpoint (RK2) step of DT */
        float d[3], h = c[alg(algo)->flow - 1u];
        h = h > 0.0005f ? h : 0.0005f;
        flow_d(algo, c, x, y, z, d);
        flow_d(algo, c, x + 0.5f * h * d[0], y + 0.5f * h * d[1], z + 0.5f * h * d[2], d);
        s[0] = x + h * d[0];
        s[1] = y + h * d[1];
        s[2] = z + h * d[2];
        s[3] = 0.0f;
        return;
    }
    switch (algo) {
    case AL_LOGISTIC: {
        float r = c[0] < 4.0f ? c[0] : 4.0f;     /* (above 4 it leaves 0..1 and runs away) */
        s[0] = r * x * (1.0f - x);
        s[1] = x;                                /* (the view's y: the x before, the map's own picture) */
        s[2] = 0.0f;
        break;
    }
    case AL_HENON:
        s[0] = 1.0f - c[0] * x * x + y;
        s[1] = c[1] * x;
        s[2] = 0.0f;
        break;
    case AL_DEJONG:
        s[0] = f_sin(c[0] * y) - f_cos(c[1] * x);
        s[1] = f_sin(c[2] * x) - f_cos(c[3] * y);
        s[2] = 0.0f;
        break;
    case AL_CLIFFORD:
        s[0] = f_sin(c[0] * y) + c[2] * f_cos(c[0] * x);
        s[1] = f_sin(c[1] * x) + c[3] * f_cos(c[1] * y);
        s[2] = 0.0f;
        break;
    default:                                     /* AL_STRANGE */
        s[0] = f_sin(c[0] * y) - z * f_cos(c[1] * x);
        s[1] = z * f_sin(c[2] * x) - f_cos(c[3] * y);
        s[2] = c[4] * f_sin(x);
    }
    s[3] = 0.0f;
}

/* the state as heard: each axis in its window, -2..+2 (values beyond extrapolate, as the patch's scale does). The
 * pitch is (u / ATTR_SPAN) x RANGE / 2 semitones off the centre */
#define ATTR_SPAN 2.0f
static FM1_FPU void attr_heard(uint32_t algo, const sprott_t *sp, const float *s, float *u)
{
    const float *mid = algo == AL_SPROTT ? sp->mid : alg(algo)->mid, *half = algo == AL_SPROTT ? sp->half :
                                                                                                 alg(algo)->half;
    uint32_t k;
    for (k = 0; k < 3u; k++)
        u[k] = (s[k] - mid[k]) * (2.0f / half[k]);
}

/* ---- the history: what the screen draws (the ISR writes, the main loop reads) ---- */
#define HN 256u                  /* states kept for the trail (a power of two) */
#define HQ 4096.0f               /* stored in Q12: +-8.0 */
static int16_t hist[HN][3];
static volatile uint32_t hist_n;                 /* states written so far (the newest: hist[(hist_n - 1) % HN]) */
static volatile uint32_t hist_from;              /* the trail starts here (a reset: the old trail is not this one) */

static FM1_FPU void hist_put(const float *s)
{
    uint32_t i, h = hist_n % HN;
    for (i = 0; i < 3u; i++) {
        float v = s[i] * HQ;
        hist[h][i] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
    }
    hist_n = hist_n + 1u;
}

/* ---- SEARCH and the Lyapunov exponent (main loop) ---- */
#define LY_SKIP 300u             /* steps to forget the start */
#define LY_N 1200u               /* steps measured */
#define LY_D0 1.0e-4f            /* the shadow orbit's distance (float: 1e-7 is the rounding itself) */
                                 /* (chaotic enough: algo_t.ly_min; STRANGE 0.05 bits a step, tools/find_strange.py) */
#define LY_SPREAD 1.0f           /* every axis heard wanders at least this far (in its window): more than one pitch */
#define SEARCH_TRIES 400u        /* candidates before NONE FOUND (one a frame) */
#define LY_NONE (-1000000)
static uint32_t ly_cost;         /* coefficient terms evaluated by attr_lyap (SPROTT's SEARCH budget) */

/* the largest Lyapunov exponent of algo at c, in thousandths of a bit a step (Sprott's L), and whether every axis
 * spreads: LY_NONE when the orbit runs away or collapses (a fixed point: the shadow lands on it too). SPROTT: sp's
 * code, and its window measured into sp (the extent of the steps measured; whatever L comes to, unless it runs away) */
static FM1_FPU int32_t attr_lyap(uint32_t algo, const float *c0, sprott_t *sp, int *spread_ok)
{
    int spr = algo == AL_SPROTT, flow = spr ? sp->flow : alg(algo)->flow != 0;
    float s[4], e[4], lo[4], hi[4], c[NCOEF], sum = 0.0f,
          d0 = flow ? (spr ? LY_D0 * 10.0f : LY_D0 * 100.0f) : LY_D0;   /* (a flow: values of ~20 and a tiny divergence
                                                                         * a step; at 1e-4 its float rounding, 2e-6, is
                                                                         * as large as the signal; SPROTT's: ~1) */
    uint32_t i, k, nax = spr ? sp->nax : attr_axes(algo), nd = spr ? sp->d : nax,
             cost = spr ? sp->m : 8u;            /* (the terms a step: SEARCH's budget) */
    *spread_ok = 0;
    for (i = 0; i < NCOEF; i++)
        c[i] = c0[i];
    if (spr && flow)
        c[3] = 0.1f;                             /* (SPROTT's flows: L in bits a step of the book's 0.1) */
    else if (flow)
        c[alg(algo)->flow - 1u] = alg(algo)->ly_dt;   /* (L in bits a step of ly_dt) */
    attr_start(algo, s);
    for (i = 0; i < LY_SKIP; i++) {
        attr_map(algo, c, sp, s);
        if (!(s[0] > -1.0e4f && s[0] < 1.0e4f && s[1] > -1.0e4f && s[1] < 1.0e4f)) {   /* (most of SEARCH's
                                                                                       * candidates: early) */
            ly_cost += (i + 1u) * cost;
            return LY_NONE;
        }
    }
    ly_cost += (LY_SKIP + 2u * LY_N) * cost;
    for (k = 0; k < 4u; k++) {
        e[k] = s[k];
        lo[k] = hi[k] = s[k];
    }
    e[0] += d0;
    for (i = 0; i < LY_N; i++) {
        float d2 = 0.0f, d, r;
        attr_map(algo, c, sp, s);
        attr_map(algo, c, sp, e);
        for (k = 0; k < 4u; k++) {
            float dk = e[k] - s[k];
            if (!(s[k] > -1000.0f && s[k] < 1000.0f))
                return LY_NONE;
            if (k < nd)                          /* (the map's own dimensions: LOGISTIC's y is only a copy) */
                d2 += dk * dk;
            lo[k] = s[k] < lo[k] ? s[k] : lo[k];
            hi[k] = s[k] > hi[k] ? s[k] : hi[k];
        }
        if (!(d2 > 0.0f))
            return LY_NONE;
        d = f_sqrt(d2);
        sum += f_log2(d / d0);
        r = d0 / d;                              /* the shadow back to d0 away, in the direction it went */
        for (k = 0; k < 4u; k++)
            e[k] = s[k] + (e[k] - s[k]) * r;
    }
    *spread_ok = 1;
    if (spr) {                                   /* the window: the extent, a tenth to spare; a 1D map's y is its x */
        for (k = 0; k < 3u; k++) {
            uint32_t j = sp->d == 1u ? 0u : k;
            float h = (hi[j] - lo[j]) * 0.55f;
            sp->mid[k] = (hi[j] + lo[j]) * 0.5f;
            sp->half[k] = h > 1.0e-6f ? h : 1.0e-6f;
            if (k < nax)
                *spread_ok &= hi[j] - lo[j] > 1.0e-3f;
        }
    } else
        for (k = 0; k < nax; k++) {
            float ul[3], uh[3];
            attr_heard(algo, sp, lo, ul);
            attr_heard(algo, sp, hi, uh);
            *spread_ok &= uh[k] - ul[k] >= LY_SPREAD;
        }
    return (int32_t)(sum * (1000.0f / (float)LY_N));
}

static struct {
    uint8_t active;              /* SEARCH running: one candidate a frame */
    uint16_t tries;
    int8_t result;               /* 1 FOUND, -1 NONE FOUND, 0 nothing to show */
    int32_t lyap_m;              /* the current coefficients' L (EDIT 2), LY_NONE: not chaotic */
    uint32_t lyap_sig;           /* the coefficients it was measured for */
} srch;

static FM1_FPU int32_t attr_lyap_m(uint32_t algo, const int16_t *m, int *spread_ok)   /* coefficients as stored (SPROTT:
                                                                                     * the sound's code) */
{
    float c[NCOEF];
    sprott_t t = sp_main;
    attr_coefs(algo, m, c);
    return attr_lyap(algo, c, &t, spread_ok);
}

/* one SEARCH candidate (main loop): random coefficients in SEARCH's ranges, as strange.js's reset() (-2..+2 for
 * STRANGE); a range of one value keeps what is set (now[]); 1 when it is chaotic enough and spreads, in out[] */
static FM1_FPU int sp_search_try(const int16_t *now, int16_t *out);
static int attr_search_try(uint32_t algo, const int16_t *now, int16_t *out)
{
    int16_t m[NCOEF] = {0};
    uint32_t i;
    int ok = 0;
    int32_t l;
    if (algo == AL_SPROTT)
        return sp_search_try(now, out);
    for (i = 0; i < attr_ncoef(algo); i++) {
        const coef_t *c = &alg(algo)->c[i];
        m[i] = c->shi > c->slo ? (int16_t)(c->slo + (int32_t)(rng() % (uint32_t)(c->shi - c->slo + 1))) :
                                 coef_clamp(algo, i, now[i]);
    }
    l = attr_lyap_m(algo, m, &ok);
    if (l < attr_ly_min(algo) || !ok)
        return 0;
    for (i = 0; i < NCOEF; i++)
        out[i] = m[i];
    srch.lyap_m = l;
    return 1;
}

/* SPROTT's SEARCH: random codes of the type set (each coefficient A..Y, as his searches), candidates until SP_BUDGET
 * terms are spent (most run away in a few steps); AT and DT kept. The find in sp_found, out[] its EDIT values */
static FM1_FPU int sp_search_try(const int16_t *now, int16_t *out)
{
    uint32_t t = (uint32_t)now[0] < NSPT ? (uint32_t)now[0] : 4u, m = sp_type_m(t), i, at,
             start = ly_cost;
    char cand[CODE_N];
    sprott_t p;
    float c[NCOEF] = {0};
    int ok;
    int32_t l;
    at = now[1] >= 1 && (uint32_t)now[1] <= m ? (uint32_t)now[1] : 1u;
    do {
        cand[0] = SP_TYPES[t];
        for (i = 1; i <= m; i++)
            cand[i] = (char)('A' + rng() % 25u);
        cand[m + 1u] = 0;
        if (!sp_parse(cand, &p))
            return 0;
        c[0] = (float)t;
        c[1] = (float)at;
        c[2] = (float)(uint8_t)cand[at];
        c[3] = (float)now[3] / 1000.0f;
        l = attr_lyap(AL_SPROTT, c, &p, &ok);
        if (l != LY_NONE && ok && l >= (p.flow ? 3 : alg(AL_SPROTT)->ly_min)) {
            for (i = 0; i < CODE_N; i++)
                sp_found[i] = cand[i];
            out[0] = (int16_t)t;
            out[1] = (int16_t)at;
            out[2] = (int16_t)(uint8_t)cand[at];
            out[3] = now[3];
            for (i = 4; i < NCOEF; i++)
                out[i] = 0;
            srch.lyap_m = l;
            return 1;
        }
    } while (ly_cost - start < SP_BUDGET);
    return 0;
}

/* the sound's code (main loop): parsed, its window measured, handed to the ISR; EDIT's TYPE, AT and VALUE follow it.
 * 0 (nothing changed) when it is not a code */
static FM1_FPU int sp_set_code(const char *code)
{
    sprott_t p;
    float c[NCOEF];
    uint32_t i, at;
    int ok;
    if (!sp_parse(code, &p))
        return 0;
    for (i = 0; i < CODE_N; i++)
        sp_code[i] = i <= p.m ? code[i] : 0;
    at = coef_m[1] >= 1 && coef_m[1] <= p.m ? (uint32_t)coef_m[1] : 1u;
    coef_m[0] = (int16_t)sp_type_idx(p.t);
    coef_m[1] = (int16_t)at;
    coef_m[2] = (int16_t)(uint8_t)sp_code[at];
    if (coef_m[3] < alg(AL_SPROTT)->c[3].min || coef_m[3] > alg(AL_SPROTT)->c[3].max)
        coef_m[3] = alg(AL_SPROTT)->c[3].def;
    sp_at = (uint8_t)at;
    attr_coefs(AL_SPROTT, (const int16_t *)coef_m, c);
    if (attr_lyap(AL_SPROTT, c, &p, &ok) == LY_NONE && p.t == sp_main.t)
        for (i = 0; i < 3u; i++) {               /* (runs away: the window it had) */
            p.mid[i] = sp_main.mid[i];
            p.half[i] = sp_main.half[i];
        }
    sp_main = p;
    sp_req = 0;                                  /* (the ISR leaves sp_next alone while it is written) */
    sp_next = p;
    sp_req = 1;
    return 1;
}

static void sp_default(void)                     /* ALGORITHM's SPROTT, a code that is not one */
{
    char b[CODE_N];
    sp_expand(SP_DEF, b);
    sp_set_code(b);
}
