/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The reverb (docs/SPEC.md "Sound"), after the envelope and before MASTER: the same author's four-line feedback delay
 * network (Solinaesque, Blue Vocoder; Jot's form) behind two allpass diffusers, with longer lines for the sine cloud:
 * mutually prime lengths of 45 .. 75 ms, mixed by a 4 x 4 Hadamard matrix (lossless: the decay is the gain alone),
 * each through a one-pole low-pass (DAMP), fed back with the input. SIZE sets the gain (0.40 .. 0.96 of the matrix:
 * ~0.5 s .. ~10 s to -60 dB without DAMP); REVERB the wet added to the dry (0 .. 0.35), smoothed over ~30 ms so the
 * knob does not click. Lines 1 + 3 left, 2 + 4 right. Float on the FPU, in -1 .. 1 (Q15 / 32768); tails end in exact
 * silence (below 1e-6, a thirtieth of an LSB, a state is 0); after REVERB goes to 0 it runs on until its lines are
 * silent (RV_TAIL), then costs nothing. */
#define RV_N 4u
#define RV_L0 1999u
#define RV_L1 2371u
#define RV_L2 2851u
#define RV_L3 3299u
#define RV_A0 347u
#define RV_A1 113u
#define RV_TOTAL (RV_L0 + RV_L1 + RV_L2 + RV_L3)
#define RV_TAIL (24u * FS)       /* samples it runs on after REVERB went to 0 (10 s to -60 dB, the floor at -120) */
#define RV_FLOOR 1e-6f
static const uint16_t RV_LEN[RV_N] = {RV_L0, RV_L1, RV_L2, RV_L3};
static const uint16_t RV_BASE[RV_N] = {0, RV_L0, RV_L0 + RV_L1, RV_L0 + RV_L1 + RV_L2};
static float rv_buf[RV_TOTAL] __attribute__((section(".pool")));   /* 42 KB, zero at boot */
static float rv_ap[RV_A0 + RV_A1] __attribute__((section(".pool")));

static struct {
    uint16_t pos[RV_N], appos[2];
    float lp[RV_N], mix;
    uint32_t tail;
} rv;

static FM1_FPU float rv_flush(float x) { return x > -RV_FLOOR && x < RV_FLOOR ? 0.0f : x; }

/* lr: n interleaved frames (Q15 scale, may exceed it before MASTER): the reverb added */
static FM1_FPU __attribute__((noinline)) void fx_block(int32_t *lr, uint32_t n)
{
    float s = 0.01f * (float)prm[P_RVSIZE], g = 0.5f * (0.40f + 0.56f * s);   /* (the Hadamard's 1/2 in g) */
    float c = 0.9f - 0.75f * 0.01f * (float)prm[P_RVDAMP], target = 0.0035f * (float)prm[P_RVMIX];
    float in_g = prm[P_RVMIX] ? 0.25f / 32768.0f : 0.0f, mix, dm;
    uint32_t i, k;
    if (prm[P_RVMIX])
        rv.tail = RV_TAIL;
    if (!rv.tail)
        return;
    rv.tail = rv.tail > n ? rv.tail - n : 0u;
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
            d[k] = rv_buf[RV_BASE[k] + rv.pos[k]];
        h[0] = d[0] + d[1] + d[2] + d[3];
        h[1] = d[0] - d[1] + d[2] - d[3];
        h[2] = d[0] + d[1] - d[2] - d[3];
        h[3] = d[0] - d[1] - d[2] + d[3];
        for (k = 0; k < RV_N; k++) {
            float lp = rv.lp[k] + (h[k] * g - rv.lp[k]) * c, w = (k & 1u ? -x : x) + lp;
            rv.lp[k] = rv_flush(lp);
            rv_buf[RV_BASE[k] + rv.pos[k]] = rv_flush(w);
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
    memset(&rv, 0, sizeof rv);
}
