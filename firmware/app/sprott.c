/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* SPROTT (docs/SPEC.md "Sound"): the systems of J. C. Sprott's "Strange Attractors: Creating Patterns in Chaos"
 * (1993), by his codes. The first character is the type, each one after it a coefficient: (character - 'M') / 10,
 * his Table 2-1 (A..Y: -1.2..+1.2, the range his searches draw from; any printable character: -4.4..+4.9). The types
 * (his Appendix E):
 *   A..D  1D polynomial maps, order 2..5          E..H  2D maps, order 2..5
 *   I, J  3D maps, order 2, 3                     M     a 4D map, order 2
 *   Q, R  3D polynomial flows, order 2, 3         U     a 4D flow, order 2 (x += DT x the polynomial: Euler, as the
 *         book, at its 0.1 or slower)
 *   Y  |x| and |y|    Z  AND and OR    [  powers    \  sines    ]  a web (a rotation)    ^  a forced oscillator (a flow)
 * The others (K, L, N..P, S, T, V..X: 105..504 coefficients) are not offered: a code is kept in 64 bytes.
 * A polynomial's terms are in his order (PROG08's loops): for each equation 1, then x_i, x_i x_j (j >= i), x_i x_j x_k
 * (k >= j), ... His shorthand: a digit after a character repeats it ("M3" is "MMM"), a digit right after that one is a
 * coefficient itself ("M30M" is "MMM0M"); codes are kept expanded.
 * Each code is heard in its own window, measured as his program resizes its screen (the extent of 1200 steps after
 * 300): main loop, sp_set_code. The ISR plays its own copy (sp_isr), handed over whole by a request (sp_req). EDIT's
 * four: TYPE, AT (a coefficient), VALUE (its character), DT (the flows'); VALUE and DT reach the ISR at once as the
 * coefficients c[2], c[3] (and drift), AT as c[1]: the coefficient at AT is c[2]'s. */
#define SP_M 60u                 /* coefficients at most (J, M, R, U) */
#define CODE_N 64u               /* a code as stored: the type, up to SP_M characters, a 0 */
#define SP_BUDGET 100000u        /* SEARCH: coefficient terms a frame (candidates until spent: most run away early) */
static const char SP_TYPES[] = "ABCDEFGHIJMQRUYZ[\\]^";
#define NSPT 20u
static const char *const SP_TYPE_N[NSPT] = {     /* EDIT's TYPE */
    "A 1D MAP", "B 1D MAP", "C 1D MAP", "D 1D MAP", "E 2D MAP", "F 2D MAP", "G 2D MAP", "H 2D MAP", "I 3D MAP",
    "J 3D MAP", "M 4D MAP", "Q 3D FLOW", "R 3D FLOW", "U 4D FLOW", "Y ABS", "Z AND OR", "[ POWERS", "\\ SINES",
    "] WEB", "^ FORCED"};
static const char *const SP_ORDER_N[6] = {"", "", "QUADRATIC", "CUBIC", "QUARTIC", "QUINTIC"};
#define SP_DEF "EMQPUKNVAGCBE"   /* ALGORITHM's SPROTT: his strongest 2D quadratic map of the book's selection */

typedef struct sprott {
    uint8_t t, d, o, flow, nax, m;   /* the type's character; dimensions, order (0: a special), a flow, axes heard,
                                      * coefficients */
    float a[SP_M];
    float mid[3], half[3];           /* the window heard (measured) */
} sprott_t;

static char sp_code[CODE_N];     /* the sound's code (main loop) */
static sprott_t sp_main;         /* ... parsed, its window measured (main loop: L, SEARCH's starting point) */
static sprott_t sp_isr;          /* the ISR's own copy */
static sprott_t sp_next;         /* the hand-over: written while sp_req is 0, then sp_req 1; the ISR copies it */
static volatile uint8_t sp_req;
static char sp_found[CODE_N];    /* SEARCH's find */
static uint8_t sp_at;            /* the AT EDIT showed last (sp_frame: a move shows that coefficient's VALUE) */

static uint32_t sp_type_idx(uint32_t t)          /* the type's place in SP_TYPES; NSPT: none offered */
{
    uint32_t i;
    for (i = 0; i < NSPT; i++)
        if ((uint32_t)(uint8_t)SP_TYPES[i] == t)
            return i;
    return NSPT;
}

static int sp_info(uint32_t t, sprott_t *p)      /* the type's shape (Appendix E); 0: not offered */
{
    uint32_t i = sp_type_idx(t), k, n;
    static const uint8_t SPM[6] = {10, 14, 14, 18, 6, 9};   /* Y Z [ \ ] ^ */
    if (i >= NSPT)
        return 0;
    p->t = (uint8_t)t;
    if (i >= 14u) {                              /* the specials: 2D (^: x, y and the forcing's phase z) */
        p->d = 2;
        p->o = 0;
        p->flow = (uint8_t)(t == '^');
        p->nax = 2;
        p->m = SPM[i - 14u];
        return 1;
    }
    k = t - 'A';                                 /* his PROG: D = 1 + k / 4, O = 2 + k % 4, D > 4: a flow, D - 2 */
    p->d = (uint8_t)(1u + k / 4u);
    p->o = (uint8_t)(2u + k % 4u);
    p->flow = 0;
    if (p->d > 4u) {
        p->flow = 1;
        p->d = (uint8_t)(p->d - 2u);
    }
    p->nax = p->d < 3u ? p->d : 3u;
    for (n = 1, k = 1; k <= p->d; k++)           /* M = D x C(O + D, D) */
        n = n * (p->o + k) / k;
    p->m = (uint8_t)(n * p->d);
    return 1;
}

static uint32_t sp_type_m(uint32_t idx)          /* a type's coefficients, by its place */
{
    sprott_t p;
    return idx < NSPT && sp_info((uint8_t)SP_TYPES[idx], &p) ? p.m : 1u;
}

static FM1_FPU int sp_parse(const char *code, sprott_t *p)   /* an expanded code: its shape and coefficients; 0: not one */
{
    uint32_t i;
    if (!sp_info((uint8_t)code[0], p))
        return 0;
    for (i = 0; i < p->m; i++) {
        uint32_t ch = (uint8_t)code[i + 1u];
        if (ch < 33u || ch > 126u)
            return 0;
        p->a[i] = (float)((int32_t)ch - 77) * 0.1f;
    }
    if (code[p->m + 1u])
        return 0;
    for (i = 0; i < 3u; i++) {
        p->mid[i] = 0.0f;
        p->half[i] = 2.0f;
    }
    return 1;
}

static int sp_expand(const char *src, char *dst)    /* the book's shorthand expanded: 1 when it makes a code */
{
    uint32_t n = 0, i;
    int counted = 0;
    sprott_t p;
    if (!src[0])
        return 0;
    dst[n++] = src[0];
    for (i = 1; src[i]; i++) {
        char ch = src[i];
        if (ch >= '0' && ch <= '9' && n > 1u && !counted) {
            uint32_t r = (uint32_t)(ch - '0');
            while (r-- > 1u && n < CODE_N - 1u)
                dst[n] = dst[n - 1u], n++;
            counted = 1;
        } else {
            if (n >= CODE_N - 1u)
                return 0;
            dst[n++] = ch;
            counted = 0;
        }
    }
    dst[n] = 0;
    return sp_parse(dst, &p);
}

/* one step of a code: c[1] AT (1..), c[2] its character (with drift: a float), c[3] DT; s (x, y, z, w) in place */
#define SPA(k) ((k) == at ? av : p->a[k])
static FM1_FPU void sprott_map(const sprott_t *p, const float *c, float *s)
{
    float x = s[0], y = s[1], z = s[2], av = (c[2] - 77.0f) * 0.1f, h = c[3] > 0.0005f ? c[3] : 0.0005f, n[4];
    uint32_t at = (uint32_t)(int32_t)(c[1] - 0.5f), i, i1, i2, i3, i4, i5, m = 0, d = p->d, o = p->o;
    switch (p->t) {
    case 'Y':
        s[0] = SPA(0) + SPA(1) * x + SPA(2) * y + SPA(3) * (x < 0 ? -x : x) + SPA(4) * (y < 0 ? -y : y);
        s[1] = SPA(5) + SPA(6) * x + SPA(7) * y + SPA(8) * (x < 0 ? -x : x) + SPA(9) * (y < 0 ? -y : y);
        break;
    case 'Z': {                                  /* BASIC's CINT, AND and OR: on 16-bit integers */
        int32_t q[8];
        float f[8] = {SPA(3) * x, SPA(4) * y, SPA(5) * x, SPA(6) * y, SPA(10) * x, SPA(11) * y, SPA(12) * x,
                      SPA(13) * y};
        for (i = 0; i < 8u; i++) {
            float v = f[i] > 32767.0f ? 32767.0f : f[i] < -32767.0f ? -32767.0f : f[i];
            q[i] = (int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f));
        }
        s[0] = SPA(0) + SPA(1) * x + SPA(2) * y + (float)(q[0] & q[1]) + (float)(q[2] | q[3]);
        s[1] = SPA(7) + SPA(8) * x + SPA(9) * y + (float)(q[4] & q[5]) + (float)(q[6] | q[7]);
        break;
    }
    case '[': {                                  /* |v|^e = 2^(e log2 |v|); 0 at 0 */
        float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
        float px = ax > 1e-30f ? f_exp2(SPA(4) * f_log2(ax)) : 0.0f, py = ay > 1e-30f ? f_exp2(SPA(6) * f_log2(ay)) : 0.0f;
        float qx = ax > 1e-30f ? f_exp2(SPA(11) * f_log2(ax)) : 0.0f, qy = ay > 1e-30f ? f_exp2(SPA(13) * f_log2(ay)) : 0.0f;
        s[0] = SPA(0) + SPA(1) * x + SPA(2) * y + SPA(3) * px + SPA(5) * py;
        s[1] = SPA(7) + SPA(8) * x + SPA(9) * y + SPA(10) * qx + SPA(12) * qy;
        break;
    }
    case '\\':
        s[0] = SPA(0) + SPA(1) * x + SPA(2) * y + SPA(3) * f_sin(SPA(4) * x + SPA(5)) + SPA(6) * f_sin(SPA(7) * y + SPA(8));
        s[1] = SPA(9) + SPA(10) * x + SPA(11) * y + SPA(12) * f_sin(SPA(13) * x + SPA(14)) +
               SPA(15) * f_sin(SPA(16) * y + SPA(17));
        break;
    case ']': {                                  /* a turn of 2 pi / (13 + 10 a6) after a kick */
        float den = 13.0f + 10.0f * SPA(5), al, sa, ca, dum;
        den = den > -0.001f && den < 0.001f ? 0.001f : den;
        al = 6.28318531f / den;
        sa = f_sin(al);
        ca = f_cos(al);
        dum = x + SPA(1) * f_sin(SPA(2) * y + SPA(3));
        s[0] = 10.0f * SPA(0) + dum * ca + y * sa;
        s[1] = 10.0f * SPA(4) - dum * sa + y * ca;
        break;
    }
    case '^':                                    /* x' = a1 y, y' = a polynomial + a8 sin z, z the forcing's phase */
        s[0] = x + h * SPA(0) * y;
        s[1] = y + h * (SPA(1) * x + SPA(2) * x * x * x + SPA(3) * x * x * y + SPA(4) * x * y * y + SPA(5) * y +
                        SPA(6) * y * y * y + SPA(7) * f_sin(z));
        z = z + h * (SPA(8) + 1.3f);
        s[2] = z > 6.28318531f ? z - 6.28318531f : z < 0.0f ? z + 6.28318531f : z;
        return;
    default:                                     /* the polynomials (his PROG08's loops) */
        for (i = 0; i < d; i++) {
            float v = SPA(m);
            m++;
            for (i1 = 0; i1 < d; i1++) {
                float t1 = s[i1];
                v += SPA(m) * t1;
                m++;
                for (i2 = i1; i2 < d; i2++) {
                    float t2 = t1 * s[i2];
                    v += SPA(m) * t2;
                    m++;
                    if (o < 3u)
                        continue;
                    for (i3 = i2; i3 < d; i3++) {
                        float t3 = t2 * s[i3];
                        v += SPA(m) * t3;
                        m++;
                        if (o < 4u)
                            continue;
                        for (i4 = i3; i4 < d; i4++) {
                            float t4 = t3 * s[i4];
                            v += SPA(m) * t4;
                            m++;
                            if (o < 5u)
                                continue;
                            for (i5 = i4; i5 < d; i5++) {
                                v += SPA(m) * t4 * s[i5];
                                m++;
                            }
                        }
                    }
                }
            }
            n[i] = p->flow ? s[i] + h * v : v;
        }
        for (i = 0; i < d; i++)
            s[i] = n[i];
        if (d == 1u)
            s[1] = x;                            /* (the view's y: the x before, as LOGISTIC) */
        for (i = d < 2u ? 2u : d; i < 4u; i++)
            s[i] = 0.0f;
        return;
    }
    s[2] = 0.0f;
    s[3] = 0.0f;
}
#undef SPA

/* the ISR's window widens to a state outside it (some codes wander out now and then, past what 1200 steps showed):
 * the pitch stays within RANGE, and the window comes to hold the whole attractor. Not past +-1000 (a runaway: the
 * step starts again) */
static FM1_FPU void sp_widen(sprott_t *p, const float *s, float *u)
{
    uint32_t k;
    for (k = 0; k < 3u; k++)
        if ((u[k] > 2.0f || u[k] < -2.0f) && s[k] > -1000.0f && s[k] < 1000.0f) {
            float lo = p->mid[k] - p->half[k], hi = p->mid[k] + p->half[k];
            lo = s[k] < lo ? s[k] : lo;
            hi = s[k] > hi ? s[k] : hi;
            p->mid[k] = 0.5f * (lo + hi);
            p->half[k] = 0.525f * (hi - lo);     /* (a twentieth to spare) */
            u[k] = (s[k] - p->mid[k]) * (2.0f / p->half[k]);
        }
}
