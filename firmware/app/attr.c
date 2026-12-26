/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The attractors (docs/SPEC.md "Sound"): the maps themselves, their coefficients, the history the screen draws, and
 * SEARCH. v0.1 has one algorithm, STRANGE.JS, the author's strange.js (../sources/algocomp/strange.js):
 *     X' = sin(A y) - z cos(B x)     Y' = z sin(C x) - cos(D y)     Z' = E sin(x)
 * with A..E in -2..+2 and the state starting at (0, 0, 0); the book's systems (Sprott, Appendix E: maps A-P, flows
 * Q-X, the special cases) come as further AL_* ids (append only: stored in presets and settings).
 * Floats on the FPU (FM1_FPU: every helper marked; platform.h). The ISR steps the attractor (sound.c, a few hundred
 * times a second at most, never per sample); the main loop runs SEARCH and the Lyapunov estimate on its own state,
 * one candidate a frame, so neither waits for the other. */
enum { AL_STRANGE };

/* the coefficients, in thousandths: the main loop writes them (a knob, a preset, SEARCH), the ISR reads them once
 * a step (an aligned 16-bit store is never torn; a step that sees a half-updated set is one odd step of a chaotic
 * orbit, inaudible) */
static volatile int16_t coef_m[NCOEF];

static uint32_t attr_ncoef(uint32_t algo) { return algo == AL_STRANGE ? 5u : 0u; }
static uint32_t attr_axes(uint32_t algo) { return algo == AL_STRANGE ? 3u : 3u; }
static const char *const STRANGE_EQ[3] = {"X = SIN(A*Y) - Z*COS(B*X)", "Y = Z*SIN(C*X) - COS(D*Y)", "Z = E*SIN(X)"};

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

/* ---- the maps ---- */
/* one step of algorithm algo with coefficients c: s (x, y, z, w) in place */
static FM1_FPU void attr_map(uint32_t algo, const float *c, float *s)
{
    float x = s[0], y = s[1], z = s[2];
    (void)algo;                                  /* (AL_STRANGE: the only one in v0.1) */
    s[0] = f_sin(c[0] * y) - z * f_cos(c[1] * x);
    s[1] = z * f_sin(c[2] * x) - f_cos(c[3] * y);
    s[2] = c[4] * f_sin(x);
    s[3] = 0.0f;
}

/* the window an axis is heard in: -2 .. +2 for STRANGE.JS, as the patch's [scale -2. 2. 40 100] (values beyond
 * extrapolate, as scale does: x and y reach +-3). The pitch is (v / ATTR_SPAN) x RANGE / 2 semitones off the centre */
#define ATTR_SPAN 2.0f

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
#define LY_MIN_M 50              /* chaotic enough: L >= 0.05 bits a step (tools/find_strange.py) */
#define LY_SPREAD 1.0f           /* every axis wanders at least this far: more than one pitch */
#define SEARCH_TRIES 400u        /* candidates before NONE FOUND (one a frame) */
#define LY_NONE (-1000000)

/* the largest Lyapunov exponent of algo at c, in thousandths of a bit a step (Sprott's L), and whether every axis
 * spreads: LY_NONE when the orbit runs away or collapses (a fixed point: the shadow lands on it too) */
static FM1_FPU int32_t attr_lyap(uint32_t algo, const float *c, int *spread_ok)
{
    float s[4] = {0, 0, 0, 0}, e[4], lo[3], hi[3], sum = 0.0f;
    uint32_t i, k, nax = attr_axes(algo);
    for (i = 0; i < LY_SKIP; i++)
        attr_map(algo, c, s);
    e[0] = s[0] + LY_D0;
    e[1] = s[1];
    e[2] = s[2];
    e[3] = s[3];
    for (k = 0; k < 3u; k++)
        lo[k] = hi[k] = s[k];
    for (i = 0; i < LY_N; i++) {
        float d2 = 0.0f, d, r;
        attr_map(algo, c, s);
        attr_map(algo, c, e);
        for (k = 0; k < 3u; k++) {
            float dk = e[k] - s[k];
            if (!(s[k] > -1000.0f && s[k] < 1000.0f))
                return LY_NONE;
            d2 += dk * dk;
            lo[k] = s[k] < lo[k] ? s[k] : lo[k];
            hi[k] = s[k] > hi[k] ? s[k] : hi[k];
        }
        if (!(d2 > 0.0f))
            return LY_NONE;
        d = f_sqrt(d2);
        sum += f_log2(d / LY_D0);
        r = LY_D0 / d;                           /* the shadow back to LY_D0 away, in the direction it went */
        for (k = 0; k < 3u; k++)
            e[k] = s[k] + (e[k] - s[k]) * r;
    }
    *spread_ok = 1;
    for (k = 0; k < nax; k++)
        *spread_ok &= hi[k] - lo[k] >= LY_SPREAD;
    return (int32_t)(sum * (1000.0f / (float)LY_N));
}

static struct {
    uint8_t active;              /* SEARCH running: one candidate a frame */
    uint16_t tries;
    int8_t result;               /* 1 FOUND, -1 NONE FOUND, 0 nothing to show */
    int32_t lyap_m;              /* the current coefficients' L (EDIT 2), LY_NONE: not chaotic */
    uint32_t lyap_sig;           /* the coefficients it was measured for */
} srch;

static FM1_FPU int32_t attr_lyap_m(uint32_t algo, const int16_t *m, int *spread_ok)   /* coefficients in thousandths */
{
    float c[NCOEF];
    uint32_t i;
    for (i = 0; i < NCOEF; i++)
        c[i] = (float)m[i] * 0.001f;
    return attr_lyap(algo, c, spread_ok);
}

/* one SEARCH candidate (main loop): random coefficients as strange.js's reset() (-2..+2, here in thousandths); 1 when
 * it is chaotic and spreads, its coefficients in out[] */
static int attr_search_try(uint32_t algo, int16_t *out)
{
    int16_t m[NCOEF] = {0};
    uint32_t i;
    int ok = 0;
    int32_t l;
    for (i = 0; i < attr_ncoef(algo); i++)
        m[i] = (int16_t)((int32_t)(rng() % 4001u) - 2000);
    l = attr_lyap_m(algo, m, &ok);
    if (l < LY_MIN_M || !ok)
        return 0;
    for (i = 0; i < NCOEF; i++)
        out[i] = m[i];
    srch.lyap_m = l;
    return 1;
}
