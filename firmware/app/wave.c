/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* WAVE (docs/SPEC.md milestone 10): the bank's table as a sum of harmonics, after Music N's GEN10:
 *   table[i] = sum over h = 1..16 of a_h sin(2 pi h i / N),  a_h = prm[P_H1 + h - 1] (0..100 %)
 * computed in the main loop, in integers, from the sine table itself (entry (i h) mod N: no sin calls), then scaled so
 * its peak is full scale. The fundamental alone (the default) is the sine table itself: nothing to compute.
 *
 * Asynchronous, glitch-free: two tables (sound.c wtab); the one the bank is not reading is filled a slice a frame
 * (WV_SLICE entries; two passes: the peak, then the scaled values), and only then the ISR is asked to read it from
 * its next block (snd.wt_req). A change of the harmonics while a fill runs starts it again; a fill never begins while
 * a swap is still pending, so the table being written is never the one being read. All down: silence. */
#define WV_SLICE 2048u           /* entries a frame and pass: 16 harmonics x 2048 = 32 k multiply-adds */
#define WV_N (1u << SINE_BITS)

static struct {
    uint32_t sig_built;          /* the harmonics the bank's table holds (or is about to: a swap pending) */
    uint32_t sig_fill;           /* ... the fill in progress computes */
    uint32_t i, peak;
    uint8_t busy, pass, dst;     /* a fill running; pass 0 (the peak) or 1 (the values); into wtab[dst] */
    uint8_t a[NHARM];
    uint32_t fills;              /* tables completed (the tests, the screen) */
} wv = {.sig_built = 0};

static uint32_t wave_sig(void)
{
    uint32_t h = 2166136261u, k;
    for (k = 0; k < NHARM; k++)
        h = (h ^ prm[P_H1 + k]) * 16777619u;
    return h | 1u;                               /* (never 0: sig_built 0 is "not yet looked at") */
}

static int wave_is_sine(const uint8_t *a)        /* the fundamental alone, at any level: the sine table */
{
    uint32_t k;
    for (k = 1; k < NHARM; k++)
        if (a[k])
            return 0;
    return a[0] != 0;
}

static int32_t wave_sum(uint32_t i)              /* the harmonics' sum at entry i (up to 16 x 100 x 32767) */
{
    int32_t v = 0;
    uint32_t k;
    for (k = 0; k < NHARM; k++)
        if (wv.a[k])
            v += (int32_t)wv.a[k] * sintab[(i * (k + 1u)) & (WV_N - 1u)];
    return v;
}

static void wave_start(uint32_t sig)
{
    uint32_t k;
    for (k = 0; k < NHARM; k++)
        wv.a[k] = prm[P_H1 + k];
    wv.sig_fill = sig;
    if (wave_is_sine(wv.a)) {                    /* nothing to compute */
        wv.busy = 0;
        wv.sig_built = sig;
        if (snd.wt != 0u)
            snd.wt_req = 1;                      /* (table 0: sintab) */
        return;
    }
    wv.busy = 1;
    wv.pass = 0;
    wv.i = 0;
    wv.peak = 0;
    wv.dst = snd.wt == 1u ? 1u : 0u;             /* the table the bank is not reading */
}

static void wave_frame(void)                     /* the main loop, every frame */
{
    uint32_t sig = wave_sig(), end;
    if (snd.wt_req)                              /* the last table not taken yet: wait (never write a table in use) */
        return;
    if (!wv.busy) {
        if (sig != wv.sig_built)
            wave_start(sig);
        if (!wv.busy)
            return;
    } else if (sig != wv.sig_fill) {             /* changed while filling: again, with the new harmonics */
        wave_start(sig);
        if (!wv.busy)
            return;
    }
    end = wv.i + WV_SLICE > WV_N ? WV_N : wv.i + WV_SLICE;
    if (!wv.pass) {
        for (; wv.i < end; wv.i++) {
            int32_t v = wave_sum(wv.i);
            uint32_t m = (uint32_t)(v < 0 ? -v : v);
            wv.peak = m > wv.peak ? m : wv.peak;
        }
        if (wv.i == WV_N) {
            wv.pass = 1;
            wv.i = 0;
        }
        return;
    }
    {
        int16_t *t = wtab[wv.dst];
        int64_t scale = wv.peak ? ((int64_t)32767 << 24) / (int64_t)wv.peak : 0;   /* peak -> full scale */
        for (; wv.i < end; wv.i++)
            t[wv.i] = (int16_t)(((int64_t)wave_sum(wv.i) * scale) >> 24);
    }
    if (wv.i == WV_N) {
        wv.busy = 0;
        wv.sig_built = wv.sig_fill;
        wv.fills++;
        snd.wt_req = (uint8_t)(wv.dst + 2u);     /* (table 1 + dst: wtab[dst]) */
    }
}

static const int16_t *wave_table_now(void)       /* the table the bank reads (the screen draws it) */
{
    uint32_t w = snd.wt_req ? snd.wt_req - 1u : snd.wt;
    return w ? wtab[(w - 1u) & 1u] : sintab;
}
