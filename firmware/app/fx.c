/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The effects (docs/SPEC.md "Sound"), after the envelope and before MASTER, in this order:
 *
 *   delay   a stereo echo of up to 1 s, after Solinaesque's: TIME (10 ms .. 1 s, or a note division of the tempo with
 *           SYNC: TEMPO, or the MIDI clock while it is followed; a division longer than the line halves until it fits;
 *           a change glides, like tape, no click), FEEDBACK (0 .. 95 %), a one-pole low-pass in the loop (TONE: 0 %
 *           dark .. 100 % open), MIX added to the dry sound; MODE STEREO (left into left, right into right) or
 *           PING-PONG (both in on the left, each repeat crossing to the other side). Its lines are int16 in the pool
 *           (2 x DLY_LEN, 176 KB) at a quarter of the level, the DC taken off what goes in; a store truncates towards 0,
 *           so every tail ends in exact silence. Off (MIX 0) it costs nothing; turned on, it reads only what it has
 *           written since (dly.fresh: no old sound from before, no clear of 176 KB in the ISR).
 *   reverb  the same author's four-line feedback delay network (Solinaesque, Blue Vocoder; Jot's form) behind two
 *           allpass diffusers, with lines for the sine cloud: mutually prime lengths of 45 .. 75 ms, mixed by a 4 x 4
 *           Hadamard matrix (lossless: the decay is the gain alone), each through a one-pole low-pass (DAMP), fed back
 *           with the input. SIZE is the tail: 0.4 s .. 60 s to -60 dB (0.4 x 150^(SIZE / 100); without DAMP), the
 *           lines' gain from it; past ~5 s what goes in is scaled down by sqrt((1 - g^2) / (1 - g5^2)), so a held
 *           drone does not pile up louder in a long tail than in a 5 s one. REVERB the wet added (0 .. 0.35), smoothed
 *           over ~30 ms. Lines 1 + 3 left, 2 + 4 right; int16 in the pool (RV_Q a unit: +-4 of the float's range,
 *           21 KB; the diffusers float). After REVERB goes to 0 it runs on until its tail is gone (2 x the tail + 2 s),
 *           then costs nothing.
 * Float on the FPU (FM1_FPU), Q15 in and out (the sum may exceed it before MASTER). */
#define RV_N 4u
#define RV_L0 1999u
#define RV_L1 2371u
#define RV_L2 2851u
#define RV_L3 3299u
#define RV_A0 347u
#define RV_A1 113u
#define RV_TOTAL (RV_L0 + RV_L1 + RV_L2 + RV_L3)
#define RV_LAVG ((float)RV_TOTAL / 4.0f)   /* (the gain for the tail: the mean line) */
#define RV_Q 8192.0f             /* a line's int16 unit: the float range +-4 */
#define RV_FLOOR 1e-6f
#define RV_T60(v) (0.4f * f_exp2((float)RVT_X100(v) * 0.01f))   /* SIZE 0..100: seconds to -60 dB (~0.4 x 150^(v/100);
                                                                   * params.c, as shown) */
static const uint16_t RV_LEN[RV_N] = {RV_L0, RV_L1, RV_L2, RV_L3};
static const uint16_t RV_BASE[RV_N] = {0, RV_L0, RV_L0 + RV_L1, RV_L0 + RV_L1 + RV_L2};
static int16_t rv_buf[RV_TOTAL] __attribute__((section(".pool")));   /* 21 KB, zero at boot */
static float rv_ap[RV_A0 + RV_A1] __attribute__((section(".pool")));

#define DLY_LEN 44112u           /* the delay lines: 1.0003 s (1 s and the interpolation's room) */
#define DLY_MAX (DLY_LEN - 8u)   /* the longest time, samples */
#define DLY_IN 0.25f             /* the lines hold a quarter of the level (headroom: the cloud may exceed Q15) */
#define DLY_OUT 4.0f
#define DLY_DC 0.00142f          /* the DC taken off what goes into a line: a slow mean (~10 Hz) */
static int16_t dly_buf[2][DLY_LEN] __attribute__((section(".pool")));   /* 176 KB, zero at boot */
/* DELAY 2's SYNC: FREE, then the divisions (params.c RSYNC_N from 1/2: index + 2), in MIDI clock ticks */

static struct {
    uint16_t pos[RV_N], appos[2];
    float lp[RV_N], mix;
    uint32_t tail;
    /* the delay */
    uint32_t w, fresh;           /* the write index; samples written since it came on (older: silence) */
    float cur, lp2[2], dc[2], dmix;   /* the time now (gliding), the tone filters, the DC, the mix now */
} rv;

static FM1_FPU float rv_flush(float x) { return x > -RV_FLOOR && x < RV_FLOOR ? 0.0f : x; }

static FM1_FPU int16_t q16(float v)              /* a line's sample: saturated, truncated towards 0 */
{
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
}

/* DELAY's time in samples: TIME free (10 ms x 100^(v/100)) or the division of a quarter of spq samples */
static FM1_FPU float dly_target(float spq)
{
    float t;
    if (prm[P_DSYNC] && prm[P_DSYNC] <= 12u && spq > 0.0f) {
        t = spq * (float)RSYNC_TICKS[prm[P_DSYNC] + 2u] * (1.0f / 24.0f);
        while (t > (float)DLY_MAX)
            t *= 0.5f;
    } else
        t = (float)FS * 0.01f * f_exp2((float)DTIME_X100(prm[P_DTIME]) * 0.01f);   /* (as shown) */
    return t < 16.0f ? 16.0f : t > (float)DLY_MAX ? (float)DLY_MAX : t;
}

static FM1_FPU __attribute__((noinline)) void dly_block(int32_t *lr, uint32_t n, float spq)
{
    float target = 0.01f * (float)prm[P_DMIX] * DLY_OUT, mix = rv.dmix, dm, cur, lpl, lpr, dcl, dcr, tgt, c, fb, qin;
    uint32_t i, w = rv.w, fresh = rv.fresh;
    const int pp = prm[P_DMODE] == 1u;          /* PING-PONG */
    if (!prm[P_DMIX] && mix == 0.0f) {          /* off: nothing; what the lines hold is old from now on */
        rv.fresh = 0;
        return;
    }
    tgt = dly_target(spq);
    if (!fresh) {                                /* just on: at the time set, filters at rest */
        rv.cur = tgt;
        rv.lp2[0] = rv.lp2[1] = rv.dc[0] = rv.dc[1] = 0.0f;
    }
    dm = (target - mix) * 0.1f;                  /* (the new mix 1/10 of the way a block: ~30 ms) */
    rv.dmix = target == 0.0f && mix + dm < 0.002f ? 0.0f : mix + dm;
    dm *= 1.0f / (float)CTL;
    fb = 0.01f * (float)prm[P_DFB];
    c = 0.01f * (float)prm[P_DTONE];
    c = 0.05f + 0.95f * c * c;
    qin = pp ? 0.5f * DLY_IN : DLY_IN;
    cur = rv.cur;
    lpl = rv.lp2[0];
    lpr = rv.lp2[1];
    dcl = rv.dc[0];
    dcr = rv.dc[1];
    for (i = 0; i < n; i++) {
        float fr, yl = 0.0f, yr = 0.0f, v, xl = (float)lr[2u * i], xr = (float)lr[2u * i + 1u];
        int32_t di;
        cur += (tgt - cur) * 0.0002f;            /* the glide: ~110 ms */
        di = (int32_t)cur;
        fr = cur - (float)di;
        if ((uint32_t)di <= fresh) {             /* (only what was written since it came on: distances 1 .. fresh) */
            uint32_t a = w >= (uint32_t)di ? w - (uint32_t)di : w + DLY_LEN - (uint32_t)di,
                     b = a ? a - 1u : DLY_LEN - 1u;
            float k = (uint32_t)di + 1u <= fresh ? fr : 0.0f;   /* (the older of the two: written yet?) */
            yl = (float)dly_buf[0][a] * (1.0f - fr) + (float)dly_buf[0][b] * k;
            yr = (float)dly_buf[1][a] * (1.0f - fr) + (float)dly_buf[1][b] * k;
        }
        lpl += (yl - lpl) * c;
        lpr += (yr - lpr) * c;
        v = pp ? qin * (xl + xr) + fb * lpr : qin * xl + fb * lpl;   /* (into the lines without DC: the tone filter
                                                                       * passes 0 Hz, FEEDBACK would pile it up) */
        dcl += (v - dcl) * DLY_DC;
        dly_buf[0][w] = q16(v - dcl);
        v = pp ? fb * lpl : qin * xr + fb * lpr;
        dcr += (v - dcr) * DLY_DC;
        dly_buf[1][w] = q16(v - dcr);
        mix += dm;
        lr[2u * i] += (int32_t)(mix * lpl);
        lr[2u * i + 1u] += (int32_t)(mix * lpr);
        if (++w >= DLY_LEN)
            w = 0;
        if (fresh < DLY_LEN)
            fresh++;
    }
    rv.w = w;
    rv.fresh = fresh;
    rv.cur = cur;
    rv.lp2[0] = lpl > -0.125f && lpl < 0.125f ? 0.0f : lpl;   /* (far below an LSB: exact 0) */
    rv.lp2[1] = lpr > -0.125f && lpr < 0.125f ? 0.0f : lpr;
    rv.dc[0] = dcl > -0.125f && dcl < 0.125f ? 0.0f : dcl;
    rv.dc[1] = dcr > -0.125f && dcr < 0.125f ? 0.0f : dcr;
}

/* lr: n interleaved frames (Q15 scale, may exceed it before MASTER): the delay, then the reverb, added. tick_q4: the
 * MIDI clock's tick followed (samples x 16; 0: TEMPO), the tempo DELAY's SYNC follows */
static FM1_FPU __attribute__((noinline)) void fx_block(int32_t *lr, uint32_t n, uint32_t tick_q4)
{
    float t60, gl, g, c, target, in_g, mix, dm;
    uint32_t i, k;
    dly_block(lr, n, tick_q4 ? (float)tick_q4 * (24.0f / 16.0f) : (float)FS * 60.0f / (float)prm[P_TEMPO]);
    t60 = RV_T60(prm[P_RVSIZE]);
    if (prm[P_RVMIX])
        rv.tail = (uint32_t)((2.0f * t60 + 2.0f) * (float)FS);
    if (!rv.tail)
        return;
    rv.tail = rv.tail > n ? rv.tail - n : 0u;
    gl = f_exp2(-9.965784f * RV_LAVG / (t60 * (float)FS));   /* a pass through a line: -60 dB in t60 */
    g = 0.5f * gl;                               /* (the Hadamard's 1/2) */
    c = 0.9f - 0.75f * 0.01f * (float)prm[P_RVDAMP];
    target = 0.0035f * (float)prm[P_RVMIX];
    in_g = prm[P_RVMIX] ? 0.25f / 32768.0f : 0.0f;
    if (gl > 0.9214f)                            /* (past 5 s: a drone held no louder than in a 5 s tail) */
        in_g *= f_sqrt((1.0f - gl * gl) * (1.0f / (1.0f - 0.9214f * 0.9214f)));
    mix = rv.mix;
    dm = (target - mix) * 0.1f;                  /* (the new mix 1/10 of the way: ~30 ms to settle) */
    rv.mix = rv_flush(mix + dm);
    dm *= 1.0f / (float)CTL;
    for (i = 0; i < n; i++) {
        float x = in_g * (float)(lr[2u * i] + lr[2u * i + 1u]), d[RV_N], h[RV_N], v;
        uint32_t a = rv.appos[0];
        v = rv_ap[a] - 0.7f * x;                 /* two allpasses: y = buf - g x; buf = x + g y */
        rv_ap[a] = rv_flush(x + 0.7f * v);
        rv.appos[0] = (uint16_t)(a + 1u >= RV_A0 ? 0u : a + 1u);
        x = v;
        a = rv.appos[1];
        v = rv_ap[RV_A0 + a] - 0.7f * x;
        rv_ap[RV_A0 + a] = rv_flush(x + 0.7f * v);
        rv.appos[1] = (uint16_t)(a + 1u >= RV_A1 ? 0u : a + 1u);
        x = v;
        for (k = 0; k < RV_N; k++)
            d[k] = (float)rv_buf[RV_BASE[k] + rv.pos[k]] * (1.0f / RV_Q);
        h[0] = d[0] + d[1] + d[2] + d[3];
        h[1] = d[0] - d[1] + d[2] - d[3];
        h[2] = d[0] + d[1] - d[2] - d[3];
        h[3] = d[0] - d[1] - d[2] + d[3];
        for (k = 0; k < RV_N; k++) {
            float lp = rv.lp[k] + (h[k] * g - rv.lp[k]) * c, w = (k & 1u ? -x : x) + lp;
            rv.lp[k] = rv_flush(lp);
            rv_buf[RV_BASE[k] + rv.pos[k]] = q16(w * RV_Q);   /* (truncated towards 0: tails end in exact 0) */
            rv.pos[k] = (uint16_t)(rv.pos[k] + 1u >= RV_LEN[k] ? 0u : rv.pos[k] + 1u);
        }
        mix += dm;
        lr[2u * i] += (int32_t)(32768.0f * mix * (d[0] + d[2]));
        lr[2u * i + 1u] += (int32_t)(32768.0f * mix * (d[1] + d[3]));
    }
}

static __attribute__((noinline)) void fx_reset(void)   /* app_audio_stop: every tail silenced at once */
{
    memset(rv_buf, 0, sizeof rv_buf);
    memset(rv_ap, 0, sizeof rv_ap);
    memset(&rv, 0, sizeof rv);                   /* (the delay: fresh 0, its lines old, never read again) */
}
