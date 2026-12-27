/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The audio ISR (docs/SPEC.md "Sound", "Timing", "MIDI"): everything that makes sound or keeps time, in snd_block,
 * which app_audio calls for each 32-frame block. Per block, in order:
 *   - requests from the main loop (stop, reset, notes off), MIDI in (notes and the clock here; CCs, Program Change,
 *     Start / Stop passed up to the main loop through up_ring), the note keys
 *   - the gate and the centre: mono, last-note priority over keys and MIDI; HOLD keeps the last; OCT-/+ at the press
 *   - the clock: RATE free (0.5..500 steps/s) or SYNC to a division of the internal tempo or of MIDI clock in
 *   - the steps: the attractor (attr.c) with the LFO's drift on its coefficients; each new state into the next slot
 *     of the oscillator bank (as the patch's phasor~ index into oscbank~) and into the screen's history; MIDI notes
 *     out every NOTE DIV steps (the patch's makenote: velocity 60, length LENGTH % of the note's interval)
 *   - the bank: DEPTH slots x one sine per axis, phase-continuous; a slot's pitch is a ratio (Q16) to the centre's,
 *     gliding (GLIDE), so a new key retunes the whole cloud at once; its level falls with its age (AGE FADE) and
 *     moves linearly across the block (oscbank~'s smoothing: no clicks when a slot is rewritten)
 *   - SPREAD (x left, y centre, z right), the envelope (ATTACK / RELEASE, asymptotic), the reverb (fx.c), the USB
 *     tap (a computer recording: the sound and the screen), OUTPUT, MASTER, saturation to Q15.
 * Floats only in the per-block control (FM1_FPU); the per-sample loop is integers: a 1024-point sine table. */
#define KEY0 53u                 /* note key 0 is F3 */
#define NSTACK 16u
#define SINE_BITS 14u            /* 16 384 entries (32 KB of pool, on-chip SRAM: no cost a read): the phase truncated
                                  * to 14 bits, its spurs ~84 dB under the sine (10 bits: ~60 dB, audible on a pure tone) */
#define NAX_MAX 3u               /* sines per slot at most (the 4D maps: milestone 9 makes it 4) */
#define STEPS_MAX 4u             /* steps per block at most (500/s is < 1 a block; a burst after a stall is dropped) */
#define ACC_BITS 4                /* the bank's sum kept 4 bits finer than a sample: each sine's rounding (192 of them:
                                  * a hiss ~60 dB under the sound) ~24 dB lower, rounded once after the envelope */
#define FADE_S 132.0f            /* samples (3 ms): a state's fade in and out at a step (bank_incs) */
#define RETIRE 4u                /* blocks (~3 ms): a state shed or DEPTH lowered, faded out (bank_resize) */
#define AUTO_MS 500u             /* AUTO: an incoming clock followed while it came within this long */
#define LEVEL_FULL (0.35f * 32767.0f)   /* the bank's RMS-ish target at LEVEL 100 (sound.c bank_weights) */
#define UP_N 32u                 /* MIDI CCs / Program Change / transport passed up to the main loop */
#define CCQ_N 32u                /* CCs to send, from the main loop */

static int16_t sintab[1u << SINE_BITS] __attribute__((section(".pool")));   /* (all zero until snd_init: silence) */
/* WAVE (wave.c): two tables the main loop fills in turn with the harmonics' sum; the bank reads one of the three:
 * snd.wt 0 the sine (all-zero start state), 1 / 2 wtab[0] / [1]; a swap only at a block's start (snd.wt_req) */
static int16_t wtab[2][1u << SINE_BITS] __attribute__((section(".pool")));
static uint32_t bk_ph[DEPTH_MAX * NAX_MAX] __attribute__((section(".pool")));
static uint32_t bk_ratio[DEPTH_MAX * NAX_MAX] __attribute__((section(".pool")));      /* Q16, the target */
static uint32_t bk_ratio_now[DEPTH_MAX * NAX_MAX] __attribute__((section(".pool")));  /* Q16, gliding to it */
static int32_t bk_amp[DEPTH_MAX] __attribute__((section(".pool")));                  /* Q15 x LEVEL, now */
static float bk_w[DEPTH_MAX] __attribute__((section(".pool")));                      /* age weight, newest 1 */

static struct {
    /* main loop -> ISR (taken at the start of a block) */
    volatile uint8_t stop_req;   /* app_audio_stop: every note forgotten, silence */
    volatile uint8_t reset_req;  /* a new attractor: the state from (0, 0, 0), the bank emptied */
    volatile uint8_t notes_off_req;   /* MIDI notes out: send their offs (a preset, the channel) */
    /* ISR -> main loop (for the screen) */
    volatile uint8_t note_now;   /* the centre's note while the gate is on, 0 off */
    volatile uint8_t sines;      /* sines sounding (slots filled x axes) */
    volatile uint8_t following;  /* a MIDI clock is being followed */
    volatile uint32_t steps;     /* steps taken (the screen's pulse) */
    volatile uint8_t wt;         /* the table the bank reads: 0 sintab, 1 / 2 wtab[0] / [1] (ISR; wave.c reads it) */
    volatile uint8_t wt_req;     /* main loop -> ISR: read table wt_req - 1 from the next block (0: none) */
    volatile int32_t master_q16; /* the MASTER pot, 0 .. 65536 (ui.c ui_master; 0 until its first reading: no burst) */
    int32_t master_now;          /* (ISR) the gain applied, gliding to master_q16 (~6 ms; a ramp across each block) */
    /* the notes: mono, last-note priority */
    uint8_t st_id[NSTACK], st_note[NSTACK], nst;   /* id: key k, or 32 + a MIDI note */
    uint32_t last_keys;
    uint8_t latched, latch_note, gate;
    float centre, env;
    /* the attractor */
    float s[4], drift_ph, drift_rnd, drift_prev;
    /* the clock */
    float step_acc;
    uint32_t ticks;              /* MIDI clock ticks since the last step (following) */
    uint32_t since_clock;        /* samples since the last F8 (AUTO) */
    uint32_t tick_q4;            /* the MIDI clock's tick, samples x 16, smoothed (DELAY's SYNC; 0: none yet) */
    float clk_acc;               /* CLOCK OUT: samples towards the next F8 */
    float st_el, st_per;         /* at this block's end: samples since the last step, samples a step (0: no steps) */
    /* the bank */
    uint32_t head, filled, depth, nax, wsig;
    uint8_t retire;              /* the oldest slot (0, the ring linear) fading out: blocks left + 1 (RETIRE .. 1), then removed */
    volatile uint8_t shed_lim;   /* main loop -> ISR: load shedding's depth limit (0: none; ui.c ui_shed) */
    volatile uint8_t shedding;   /* ISR -> main loop: the limit is below DEPTH now */
    float gain;                  /* LEVEL_FULL x LEVEL / sqrt(sum of the weights' squares x axes) */
    /* MIDI notes out */
    uint32_t div_count;
    uint8_t on_note[NAX_MAX], on_ch[NAX_MAX], n_on;
    int32_t off_in;              /* samples until their offs */
    uint8_t sent_ch;
} snd;

/* MIDI the ISR passes up (CC, Program Change, Start / Stop / Continue) and the CCs the main loop sends (CC OUT):
 * one writer and one reader each, so a volatile index per side is enough */
static uint32_t up_ring[UP_N];
static volatile uint32_t up_w, up_r;
static uint32_t ccq[CCQ_N];
static volatile uint32_t ccq_w, ccq_r;

static void up_push(uint32_t pkt)
{
    if (up_w - up_r < UP_N) {
        up_ring[up_w % UP_N] = pkt;
        up_w = up_w + 1u;
    }
}

static int up_take(uint32_t *pkt)                /* main loop */
{
    if (up_r == up_w)
        return 0;
    *pkt = up_ring[up_r % UP_N];
    up_r = up_r + 1u;
    return 1;
}

static void cc_send(uint32_t cc, uint32_t v)     /* main loop: a CC out, sent from the ISR (midi_out: one context) */
{
    if (ccq_w - ccq_r < CCQ_N) {
        ccq[ccq_w % CCQ_N] = cc | v << 8;
        ccq_w = ccq_w + 1u;
    }
}

static FM1_FPU void snd_init(void)               /* app_init: the sine table */
{
    uint32_t i;
    for (i = 0; i < (1u << SINE_BITS); i++)
        sintab[i] = (int16_t)(32767.0f * f_sin((float)i * (6.28318531f / (float)(1u << SINE_BITS))));
    snd.centre = 60.0f;
}

/* ---- notes in ---- */
static __attribute__((noinline)) void st_push(uint32_t id, uint32_t note)
{
    uint32_t i, j;
    for (i = 0; i < snd.nst; i++)                /* (again: to the top) */
        if (snd.st_id[i] == id) {
            for (j = i; j + 1u < snd.nst; j++) {
                snd.st_id[j] = snd.st_id[j + 1u];
                snd.st_note[j] = snd.st_note[j + 1u];
            }
            snd.nst--;
            break;
        }
    if (snd.nst == NSTACK) {                     /* full: the oldest goes */
        for (j = 0; j + 1u < NSTACK; j++) {
            snd.st_id[j] = snd.st_id[j + 1u];
            snd.st_note[j] = snd.st_note[j + 1u];
        }
        snd.nst--;
    }
    snd.st_id[snd.nst] = (uint8_t)id;
    snd.st_note[snd.nst] = (uint8_t)(note > 127u ? 127u : note);
    snd.nst++;
}

static __attribute__((noinline)) void st_pop(uint32_t id)
{
    uint32_t i, j;
    for (i = 0; i < snd.nst; i++)
        if (snd.st_id[i] == id) {
            for (j = i; j + 1u < snd.nst; j++) {
                snd.st_id[j] = snd.st_id[j + 1u];
                snd.st_note[j] = snd.st_note[j + 1u];
            }
            snd.nst--;
            return;
        }
}

static void st_clear_midi(void)                  /* MIDI_LOST, a stop: every MIDI note released */
{
    uint32_t i = 0;
    while (i < snd.nst)
        if (snd.st_id[i] >= 32u)
            st_pop(snd.st_id[i]);
        else
            i++;
}

static __attribute__((noinline)) void snd_midi(uint32_t pkt, uint32_t src)
{
    uint32_t st = (pkt >> 8) & 0xFFu, type = st & 0xF0u, ch = st & 0x0Fu, d1 = (pkt >> 16) & 0x7Fu,
             d2 = (pkt >> 24) & 0x7Fu;
    if (pkt == MIDI_LOST) {
        st_clear_midi();
        return;
    }
    if (src == 2u && !prm[P_TRSIN])
        return;
    if (st == 0xF8u) {                           /* the clock: counted here, where the steps are */
        if (snd.since_clock && snd.since_clock < FS / 2u) {   /* (its tick: an eighth of the way a tick) */
            int32_t q = (int32_t)(snd.since_clock << 4), t = (int32_t)snd.tick_q4;
            snd.tick_q4 = (uint32_t)(t ? t + (q - t) / 8 : q);
        }
        snd.since_clock = 0;
        snd.ticks++;
        return;
    }
    if (st == 0xFAu || st == 0xFBu || st == 0xFCu) {   /* Start / Continue / Stop: the main loop decides */
        if (st != 0xFCu)
            snd.ticks = 0;
        up_push(st);
        return;
    }
    if (type < 0x80u || type > 0xE0u || (prm[P_MCHAN] && ch != prm[P_MCHAN] - 1u))
        return;
    if (type == 0x90u && d2)
        st_push(32u + d1, d1);
    else if (type == 0x80u || type == 0x90u)
        st_pop(32u + d1);
    else if (type == 0xB0u || type == 0xC0u)
        up_push(type | d1 << 8 | d2 << 16);
}

/* ---- MIDI notes out ---- */
static __attribute__((noinline)) void notes_off(void)
{
    uint32_t i;
    for (i = 0; i < snd.n_on; i++)
        midi_out(0x80u | snd.on_ch[i], snd.on_note[i], 0);
    snd.n_on = 0;
}

/* ---- the control, once a block (FPU) ---- */
static FM1_FPU float semis_to_ratio_q16(float semis)
{
    semis = semis > 48.0f ? 48.0f : semis < -48.0f ? -48.0f : semis;
    return 65536.0f * f_exp2(semis * (1.0f / 12.0f));
}

/* nearest note of the scale (SCL) to a pitch in semitones (MIDI numbers); root: 0 follows the key (the centre) */
static const uint16_t SCALE_MASK[10] = {0xFFF, 0xAB5, 0x5AD, 0x6AD, 0x295, 0x4A9, 0x555, 0x9AD, 0x001, 0x081};
static FM1_FPU float quantize(float p, float centre)
{
    uint32_t mask = SCALE_MASK[prm[P_SCALE] < 10u ? prm[P_SCALE] : 0u], best = 0, d;
    int32_t root = prm[P_ROOT] ? (int32_t)prm[P_ROOT] - 1 : (int32_t)(centre + 0.5f), n = (int32_t)(p + 0.5f + 64.0f) - 64;
    for (d = 0; d < 12u; d++) {                  /* the nearest scale degree, below or above */
        int32_t up = n + (int32_t)d, dn = n - (int32_t)d;
        if ((mask >> (((up - root) % 12 + 12) % 12)) & 1u) {
            best = (uint32_t)(up + 128);
            break;
        }
        if ((mask >> (((dn - root) % 12 + 12) % 12)) & 1u) {
            best = (uint32_t)(dn + 128);
            break;
        }
    }
    return best ? (float)((int32_t)best - 128) : p;
}

static FM1_FPU float block_k(float ms)           /* one-pole coefficient for a time constant of ms, per block */
{
    if (ms < 0.05f)
        return 1.0f;
    return 1.0f - f_exp2(-1.44269504f * (float)CTL * 1000.0f / (ms * (float)FS));
}

static FM1_FPU float lfo_value(void)             /* the drift's wave, -1..+1, advanced one block */
{
    float hz = 0.01f * f_exp2((float)prm[P_LRATE] * 0.08966f), ph;
    snd.drift_ph += hz * (float)CTL / (float)FS;
    if (snd.drift_ph >= 1.0f) {
        snd.drift_ph -= 1.0f;
        snd.drift_prev = snd.drift_rnd;
        snd.drift_rnd = (float)((int32_t)(rng() & 0xFFFFu) - 32768) * (1.0f / 32768.0f);
    }
    ph = snd.drift_ph;
    switch (prm[P_LSHAPE]) {
    case 1:
        return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case 2:                                      /* random, smoothed: one new value a cycle, glided to */
        return snd.drift_prev + (snd.drift_rnd - snd.drift_prev) * ph;
    default:
        return f_sin(ph * 6.28318531f);
    }
}

static FM1_FPU void bank_weights(void)           /* the age weights and the gain, when DEPTH, AGE FADE or LEVEL change */
{
    uint32_t a, d = snd.depth ? snd.depth : 1u;
    float sum = 0.0f, per = -8.0f * (float)prm[P_FADE] / (100.0f * (float)d);   /* AGE FADE 100: the oldest -48 dB */
    for (a = 0; a < d; a++) {
        bk_w[a] = f_exp2(per * (float)a);
        sum += bk_w[a] * bk_w[a];
    }
    snd.gain = LEVEL_FULL * (float)prm[P_LEVEL] / (100.0f * f_sqrt(sum * (float)snd.nax));
}

static FM1_FPU float step_samples(void)          /* RATE: samples a step, internal (FREE, or SYNC to TEMPO) */
{
    if (!prm[P_RMODE])
        return (float)FS / (0.5f * f_exp2((float)prm[P_RATE] * 0.09966f));
    return (float)FS * 60.0f * (float)RSYNC_TICKS[prm[P_RSYNC] < 15u ? prm[P_RSYNC] : 11u] /
           ((float)prm[P_TEMPO] * 24.0f);
}

/* the bank one state smaller: slot 0 (the oldest of a full ring made linear, faded out) removed, the rest moving
 * down (bank_resize when its fade is done; snd_step when a step comes first) */
static __attribute__((noinline)) void bank_drop0(void)
{
    uint32_t i, k;
    for (i = 0; i + 1u < snd.filled; i++) {
        for (k = 0; k < NAX_MAX; k++) {
            bk_ph[i * NAX_MAX + k] = bk_ph[(i + 1u) * NAX_MAX + k];
            bk_ratio[i * NAX_MAX + k] = bk_ratio[(i + 1u) * NAX_MAX + k];
            bk_ratio_now[i * NAX_MAX + k] = bk_ratio_now[(i + 1u) * NAX_MAX + k];
        }
        bk_amp[i] = bk_amp[i + 1u];
    }
    snd.filled--;
    snd.depth--;
    snd.retire = 0;
    snd.head = snd.filled % snd.depth;
}

/* a step: the attractor once, its state into the next slot and the history; MIDI notes out */
static FM1_FPU void snd_step(float lfo, float centre_note)
{
    float c[NCOEF], semi_k = (float)prm[P_RANGE] * 0.5f / ATTR_SPAN, rel[NAX_MAX], u[3];
    uint32_t i, algo = prm[P_ALGO], slot = snd.head, nc = attr_ncoef(algo);
    float drift = lfo * (float)prm[P_LDEPTH] * 0.01f * 0.125f;   /* 100 %: +- an eighth of the coefficient's range
                                                                 * (STRANGE's -2..+2: +-0.5, as before) */
    int16_t m[NCOEF];
    if (sp_req) {                                /* a new SPROTT code (sprott.c sp_set_code) */
        sp_isr = sp_next;
        sp_req = 0;
    }
    for (i = 0; i < NCOEF; i++)
        m[i] = coef_m[i];
    attr_coefs(algo, m, c);
    for (i = 0; i < nc; i++)
        if ((prm[P_LTARGET] == 5u || prm[P_LTARGET] == i) && attr_drifts(algo, i))
            c[i] += drift * (float)(alg(algo)->c[i].max - alg(algo)->c[i].min) / (float)alg(algo)->c[i].div;
    attr_map(algo, c, &sp_isr, snd.s);
    attr_heard(algo, &sp_isr, snd.s, u);
    if (algo == AL_SPROTT)
        sp_widen(&sp_isr, snd.s, u);
    if (!(u[0] > -100.0f && u[0] < 100.0f && u[1] > -100.0f && u[1] < 100.0f && u[2] > -100.0f && u[2] < 100.0f)) {
        attr_start(algo, snd.s);                 /* (a runaway: start again rather than go silent) */
        attr_heard(algo, &sp_isr, snd.s, u);
    }
    hist_put(u);
    snd.steps = snd.steps + 1u;
    for (i = 0; i < snd.nax; i++) {
        float p = centre_note + u[i] * semi_k;
        if (prm[P_QUANT])
            p = quantize(p, centre_note);
        rel[i] = p - centre_note;
    }
    if (snd.retire)                              /* the bank shrinking (bank_resize): the oldest, slot 0, is silent at
                                                  * a step (bank_incs): it goes now, and this state is not added */
        bank_drop0();
    else {
        for (i = 0; i < snd.nax; i++) {
            bk_ratio[slot * NAX_MAX + i] = (uint32_t)semis_to_ratio_q16(rel[i]);
            if (snd.filled < snd.depth && !prm[P_GLIDE])
                bk_ratio_now[slot * NAX_MAX + i] = bk_ratio[slot * NAX_MAX + i];
        }
        if (snd.filled < snd.depth) {            /* a new slot starts silent and fades in (no click) */
            bk_amp[slot] = 0;
            if (!snd.filled || prm[P_GLIDE])     /* (gliding from where the slot's last pitch was: from the newest) */
                for (i = 0; i < snd.nax; i++)
                    bk_ratio_now[slot * NAX_MAX + i] = bk_ratio[slot * NAX_MAX + i];
            snd.filled++;
        } else if (snd.depth > 1u)
            bk_amp[slot] = 0;                    /* (the oldest's: faded out to 0 for this step, bank_incs) */
        snd.head = (snd.head + 1u) % snd.depth;
    }
    if (++snd.div_count >= prm[P_NDIV]) {        /* the positions out, every NOTE DIV steps, every axis the algorithm
                                                  * has (1D: x; 2D: x, y; 3D: x, y, z): the NRPNs whenever it runs,
                                                  * the notes while the sound's gate is open (a key held, HOLD) */
        uint32_t vel = prm[P_VEL], send = prm[P_MSEND];
        snd.div_count = 0;
        if (send != SEND_NOTES) {                /* NRPN 0, 1, 2 (x, y, z) on OUT CH: 14 bits over the window heard,
                                                  * -2 .. +2 onto 0 .. 16383 (0 the middle: 8192) */
            uint32_t st = 0xB0u | (prm[P_OUTCH] & 15u);
            midi_out(st, 99, 0);                 /* (the number's MSB: 0 for all three) */
            for (i = 0; i < snd.nax; i++) {
                float f = 8192.0f + u[i] * 4096.0f;
                uint32_t v = f < 0.0f ? 0u : f > 16383.0f ? 16383u : (uint32_t)(f + 0.5f);
                midi_out(st, 98, i);
                midi_out(st, 6, v >> 7);
                midi_out(st, 38, v & 0x7Fu);
            }
        }
        if (!snd.gate)                           /* (closed: its notes are off already) */
            return;
        notes_off();
        if (send == SEND_NRPN)
            return;
        if (!vel) {                              /* FROM Y: -2..+2 onto 1..127 */
            float v = 64.0f + u[1] * 31.5f;
            vel = v < 1.0f ? 1u : v > 127.0f ? 127u : (uint32_t)v;
        }
        for (i = 0; i < snd.nax; i++) {
            float p = centre_note + rel[i];
            uint32_t note = p < 0.0f ? 0u : p > 127.0f ? 127u : (uint32_t)(p + 0.5f);
            snd.on_note[i] = (uint8_t)note;
            snd.on_ch[i] = (uint8_t)((prm[P_OUTCH] + i) & 15u);
            midi_out(0x90u | snd.on_ch[i], note, vel);
        }
        snd.n_on = (uint8_t)i;
        snd.sent_ch = prm[P_OUTCH];
        snd.off_in = (int32_t)(step_samples() * (float)prm[P_NDIV] * (float)prm[P_NLEN] * 0.01f);
    }
}

/* ---- the bank's size: one state a block, the oldest first, faded out before it goes (bank_resize) ---- */
static void slot_swap(uint32_t a, uint32_t b)
{
    uint32_t k, t;
    int32_t ta;
    for (k = 0; k < NAX_MAX; k++) {
        t = bk_ph[a * NAX_MAX + k]; bk_ph[a * NAX_MAX + k] = bk_ph[b * NAX_MAX + k]; bk_ph[b * NAX_MAX + k] = t;
        t = bk_ratio[a * NAX_MAX + k]; bk_ratio[a * NAX_MAX + k] = bk_ratio[b * NAX_MAX + k]; bk_ratio[b * NAX_MAX + k] = t;
        t = bk_ratio_now[a * NAX_MAX + k];
        bk_ratio_now[a * NAX_MAX + k] = bk_ratio_now[b * NAX_MAX + k];
        bk_ratio_now[b * NAX_MAX + k] = t;
    }
    ta = bk_amp[a]; bk_amp[a] = bk_amp[b]; bk_amp[b] = ta;
}

static void slots_reverse(uint32_t lo, uint32_t hi)   /* slots lo..hi-1 in reverse order */
{
    while (lo + 1u < hi)
        slot_swap(lo++, --hi);
}

/* towards depth t by one state: the ring made linear first (the oldest at 0, the newest at filled - 1); growing adds
 * an empty slot after the newest; shrinking a full ring fades slot 0 out over RETIRE blocks (bank_incs) and removes
 * it (bank_drop0), or the next step does, if it comes first (at high RATEs it does). No click, the newest stay */
static __attribute__((noinline)) void bank_resize(uint32_t t)
{
    if (snd.filled == snd.depth && snd.head) {   /* full and wrapped: rotate so the oldest is slot 0 */
        slots_reverse(0, snd.head);
        slots_reverse(snd.head, snd.depth);
        slots_reverse(0, snd.depth);
        snd.head = 0;
    }
    if (t > snd.depth) {
        snd.depth++;
        snd.retire = 0;                          /* (DEPTH up again while one faded: it stays) */
    } else {
        if (snd.filled == snd.depth) {
            if (!snd.retire) {                   /* first fade it (RETIRE blocks, ~3 ms: no click), then remove it */
                snd.retire = RETIRE;
                return;
            }
            if (snd.retire > 1u) {
                snd.retire--;
                return;
            }
            bank_drop0();
            return;
        }
        snd.depth--;
    }
    snd.head = snd.filled % snd.depth;
}

static FM1_FPU void snd_control(uint32_t n, int32_t *g0, int32_t *g1, int32_t *pan)
{
    uint32_t i, depth, nax = attr_axes(prm[P_ALGO]), steps = 0, sig;
    float target, kk, glide_k, lfo, period;
    int follow;
    /* the depth: DEPTH, within MAX VOICES and the bank */
    depth = prm[P_DEPTH];
    if (depth * nax > prm[P_MAXV])
        depth = prm[P_MAXV] / nax;
    depth = depth < 1u ? 1u : depth > DEPTH_MAX ? DEPTH_MAX : depth;
    snd.shedding = (uint8_t)(snd.shed_lim && snd.shed_lim < depth);
    if (snd.shedding)
        depth = snd.shed_lim;                    /* load shedding (ui.c): fewer states while the ISR is too busy */
    if (nax != snd.nax || !snd.filled || !snd.depth) {   /* empty, or another shape: at once */
        if (nax != snd.nax)
            snd.filled = 0;
        snd.depth = depth;
        snd.nax = nax;
        snd.head = snd.filled % depth;
        snd.retire = 0;
    } else if (depth != snd.depth)
        bank_resize(depth);
    depth = snd.depth;
    sig = depth | (uint32_t)prm[P_FADE] << 8 | (uint32_t)prm[P_LEVEL] << 16 | nax << 24;
    if (sig != snd.wsig) {
        snd.wsig = sig;
        bank_weights();
    }
    /* the gate and the centre */
    if (snd.nst) {
        snd.latched = 1;
        snd.latch_note = snd.st_note[snd.nst - 1u];
    } else if (!prm[P_HOLD])
        snd.latched = 0;
    target = snd.latched ? 1.0f : 0.0f;
    if (snd.latched && (!snd.gate || snd.env < 0.001f) && snd.env < 0.001f)
        snd.centre = (float)snd.latch_note;      /* from silence: no glide in from the last note */
    snd.gate = snd.latched;
    glide_k = prm[P_GLIDE] ? block_k((float)glide_ms(prm[P_GLIDE]) * 0.5f) : 1.0f;
    if (snd.latched)
        snd.centre += ((float)snd.latch_note - snd.centre) * glide_k;
    snd.note_now = snd.gate ? snd.latch_note : 0u;
    kk = block_k((float)(target > snd.env ? env_ms(prm[P_ATK], 0) : env_ms(prm[P_REL], 1)) * 0.33f);
    *g0 = (int32_t)(snd.env * 32767.0f);
    snd.env += (target - snd.env) * kk;
    if (target == 0.0f && snd.env < 0.0002f)
        snd.env = 0.0f;
    *g1 = (int32_t)(snd.env * 32767.0f);
    /* the clock and the steps */
    lfo = lfo_value();
    snd.since_clock += n;
    follow = prm[P_CLKSRC] == 1u || (prm[P_CLKSRC] == 2u && snd.since_clock < AUTO_MS * (FS / 1000u));
    snd.following = (uint8_t)follow;
    if (prm[P_RUN]) {
        if (prm[P_RMODE] && follow) {            /* SYNC to MIDI clock: a step every division's ticks */
            uint32_t t = RSYNC_TICKS[prm[P_RSYNC] < 15u ? prm[P_RSYNC] : 11u];
            while (snd.ticks >= t && steps < STEPS_MAX) {
                snd.ticks -= t;
                snd_step(lfo, (float)snd.latch_note);
                steps++;
            }
            if (snd.ticks > 4u * t)
                snd.ticks = 0;
            {                                    /* (where it is in the step, for bank_incs' fades) */
                float spt = snd.tick_q4 ? (float)snd.tick_q4 * 0.0625f
                                        : (float)FS * 60.0f / ((float)prm[P_TEMPO] * 24.0f);
                float in = (float)snd.since_clock < spt ? (float)snd.since_clock : spt;
                snd.st_per = (float)t * spt;
                snd.st_el = (float)snd.ticks * spt + in;
            }
        } else if (!(prm[P_RMODE] && prm[P_CLKSRC] == 1u)) {   /* (EXTERNAL and no clock: wait for one) */
            period = step_samples();
            snd.step_acc += (float)n;
            while (snd.step_acc >= period && steps < STEPS_MAX) {
                snd.step_acc -= period;
                snd_step(lfo, snd.latched ? (float)snd.latch_note : snd.centre);
                steps++;
            }
            if (snd.step_acc > period)
                snd.step_acc = 0.0f;
            snd.ticks = 0;
            snd.st_per = period;
            snd.st_el = snd.step_acc;
        } else
            snd.st_per = 0.0f;
    } else {
        snd.ticks = 0;
        snd.st_per = 0.0f;                       /* (frozen: the cloud holds as it is) */
    }
    /* CLOCK OUT: the internal tempo, when no clock is being followed */
    if (prm[P_CLKOUT] && !follow) {
        float tick = (float)FS * 60.0f / ((float)prm[P_TEMPO] * 24.0f);
        snd.clk_acc += (float)n;
        if (snd.clk_acc >= tick) {
            snd.clk_acc -= tick;
            if (snd.clk_acc > tick)
                snd.clk_acc = 0.0f;
            midi_out_event(0x0Fu | 0xF8u << 8);
        }
    }
    /* the slots' pitches glide to their targets (GLIDE; at 0, glide_k is 1: at once) */
    for (i = 0; i < snd.filled * NAX_MAX; i++) {
        int32_t d = (int32_t)(bk_ratio[i] - bk_ratio_now[i]);
        bk_ratio_now[i] = (uint32_t)((int32_t)bk_ratio_now[i] + (int32_t)((float)d * glide_k));
    }
    /* SPREAD: x to the left, z to the right, y in the middle (2D: y to the right; 1D: x in the middle); equal power (the same loudness wherever an axis sits),
     * a half each in the middle as before (Q15 gains: L, R per axis) */
    {
        float th = 0.7853982f * (1.0f - 0.01f * (float)prm[P_SPREAD]);   /* x's angle: pi/4 middle .. 0 left */
        int32_t gs = (int32_t)(23170.5f * f_cos(th)), go = (int32_t)(23170.5f * f_sin(th));   /* (x 1/sqrt2) */
        pan[0] = gs;    pan[1] = go;
        pan[2] = 16384; pan[3] = 16384;
        pan[4] = go;    pan[5] = gs;
        if (snd.nax == 2u) {                     /* (a 2D map: x left, y right) */
            pan[2] = go;
            pan[3] = gs;
        } else if (snd.nax == 1u)                /* (a 1D map: the middle) */
            pan[0] = pan[1] = 16384;
    }
}

/* the increments for this block (FPU; the centre and the ratios as they are now) and the levels' targets (at the
 * block's end). No click when a state comes and goes, at any RATE: the newest fades in over its first FADE_S, the
 * oldest, when the bank is full, out over its last FADE_S, to 0 when the next step takes its slot (both shorter
 * when a step is shorter); AGE FADE follows the age within the step too (not a notch a step) */
static FM1_FPU void bank_incs(uint32_t *inc, int32_t *amp_t)
{
    float cinc = 4294967296.0f / (float)FS * 440.0f * f_exp2((snd.centre - 69.0f) * (1.0f / 12.0f)), lim =
        4294967296.0f * 16000.0f / (float)FS;
    float f_in = 1.0f, f_out = 1.0f, dec = 1.0f, P = snd.st_per, el = snd.st_el;
    uint32_t s, a, oldest = snd.filled == snd.depth ? snd.depth - 1u : DEPTH_MAX;
    if (P > 0.0f && snd.depth > 1u) {            /* (DEPTH 1: one sine that changes pitch, no level to step: as is) */
        float ramp = (P - (float)CTL) * 0.5f, fr = el / P;
        ramp = ramp > FADE_S ? FADE_S : ramp < (float)CTL ? (float)CTL : ramp;
        f_in = el / ramp;
        f_in = f_in > 1.0f ? 1.0f : f_in;
        f_out = (P - (float)CTL - el) / ramp;    /* (the step is taken at a block's start: by the next one's) */
        f_out = f_out > 1.0f ? 1.0f : f_out < 0.0f ? 0.0f : f_out;
        fr = fr > 1.0f ? 1.0f : fr < 0.0f ? 0.0f : fr;
        dec = f_exp2(-8.0f * (float)prm[P_FADE] * fr / (100.0f * (float)(snd.depth ? snd.depth : 1u)));
    }
    for (s = 0; s < snd.filled; s++) {
        int32_t age = (int32_t)snd.head - 1 - (int32_t)s;   /* 0: the newest (no divide: head < depth) */
        float w;
        if (age < 0)
            age += (int32_t)snd.depth;
        w = snd.gain * bk_w[age] * dec;
        if (!age)
            w *= f_in;
        if ((uint32_t)age == oldest)
            w *= f_out;
        amp_t[s] = (int32_t)w;
        if (!s && snd.retire)                    /* (bank_resize: the oldest fading out, to 0 in RETIRE blocks) */
            amp_t[0] = (int32_t)((float)amp_t[0] * (float)(snd.retire - 1u) * (1.0f / (float)RETIRE));
        for (a = 0; a < snd.nax; a++) {
            float v = cinc * (float)bk_ratio_now[s * NAX_MAX + a] * (1.0f / 65536.0f);
            inc[s * NAX_MAX + a] = v > lim ? 0u : (uint32_t)v;   /* (above 16 kHz: silent rather than aliased) */
        }
    }
}

#if FELUCCA_UAC
/* the USB audio stream (usb.c: Felucca's input, the FM-1 as a 16-bit source): the sound after the reverb, before the
 * MASTER pot, so the computer gets it whatever the pot does to the speaker (as Wavegrains, Solinaesque); OUTPUT
 * INTERNAL: silence. Channels 3-4 the screen (scrout.c), raw */
#define USB_C FELUCCA_UAC_CH
static int32_t snd_usb[USB_C * CTL];
static __attribute__((noinline)) void snd_usb_tap(const int32_t *q, uint32_t n)
{
    uint32_t i;
    int on = prm[P_OUTPUT] != OUT_INTERNAL;
    for (i = 0; i < n; i++) {
        int32_t l = q[2u * i], r = q[2u * i + 1u];
        snd_usb[USB_C * i] = on ? (l > 32767 ? 32767 : l < -32767 ? -32767 : l) : 0;
        snd_usb[USB_C * i + 1u] = on ? (r > 32767 ? 32767 : r < -32767 ? -32767 : r) : 0;
    }
#if USB_C == 4 && FELUCCA_SCROUT
    so_block(&snd_usb[2], USB_C, n);             /* channels 3-4: the screen, raw: not MASTER or OUTPUT; never to a
                                                  * speaker (full-scale data) */
#endif
    uac_tap(snd_usb, n);
}
#endif

static void snd_block(int32_t *out, uint32_t n)
{
    static uint32_t inc[DEPTH_MAX * NAX_MAX];
    static int32_t amp_t[DEPTH_MAX];
    int32_t acc[NAX_MAX][CTL], g0, g1, pan[6];
    uint32_t pkt, src, keys = fm1_in.notes, chg, i, s, a, nf;
    int32_t m0 = snd.master_now, m1, md;
    const int16_t *tab;
    if (n > CTL)
        n = CTL;
    while (midi_in_take(&pkt, &src))
        snd_midi(pkt, src);
    chg = keys ^ snd.last_keys;                  /* the note keys: presses and releases */
    snd.last_keys = keys;
    while (chg) {
        uint32_t k = (uint32_t)__builtin_ctz(chg);
        chg &= chg - 1u;
        if ((keys >> k) & 1u)
            st_push(k, KEY0 + k + 12u * prm[P_OCT] - 36u);
        else
            st_pop(k);
    }
    if (snd.stop_req) {                          /* app_audio_stop: after the queue, so what came before it is
                                                  * forgotten too; a key still held sounds again at its next press */
        snd.stop_req = 0;
        snd.nst = 0;
        snd.latched = 0;
        snd.env = 0.0f;
        notes_off();
        fx_reset();                              /* (the reverb's tail too) */
    }
    if (snd.reset_req) {
        snd.reset_req = 0;
        attr_start(prm[P_ALGO], snd.s);
        snd.filled = 0;
        snd.head = 0;
        snd.retire = 0;
        hist_from = hist_n;
    }
    if (snd.notes_off_req || (snd.n_on && (!snd.gate || !prm[P_RUN] || snd.sent_ch != prm[P_OUTCH]))) {
        snd.notes_off_req = 0;
        notes_off();
    }
    while (ccq_r != ccq_w) {                     /* CC OUT (the main loop's) */
        uint32_t c = ccq[ccq_r % CCQ_N];
        ccq_r = ccq_r + 1u;
        midi_out(0xB0u | prm[P_OUTCH], c & 0x7Fu, (c >> 8) & 0x7Fu);
    }
    snd_control(n, &g0, &g1, pan);
    if (snd.n_on) {                              /* the notes' length */
        snd.off_in -= (int32_t)n;
        if (snd.off_in <= 0)
            notes_off();
    }
    bank_incs(inc, amp_t);
    nf = snd.filled;
    snd.sines = (uint8_t)(nf * snd.nax);
    for (a = 0; a < NAX_MAX; a++)
        for (i = 0; i < n; i++)
            acc[a][i] = 0;
    if (snd.wt_req) {                            /* WAVE: the new table from this block on (wave.c filled it) */
        snd.wt = (uint8_t)(snd.wt_req - 1u);
        snd.wt_req = 0;
    }
    tab = snd.wt ? wtab[(snd.wt - 1u) & 1u] : sintab;
    for (s = 0; s < nf; s++) {                   /* the sines: the hot loop */
        int32_t a0 = bk_amp[s], d = (amp_t[s] - a0) >> 5;   /* across the block (CTL 32) */
        for (a = 0; a < snd.nax; a++) {
            uint32_t ph = bk_ph[s * NAX_MAX + a], dp = inc[s * NAX_MAX + a];
            int32_t lv = a0, *o = acc[a];
            for (i = 0; i < n; i++) {
                o[i] += (tab[ph >> (32u - SINE_BITS)] * lv) >> (15 - ACC_BITS);
                ph += dp;
                lv += d;
            }
            bk_ph[s * NAX_MAX + a] = ph;
        }
        bk_amp[s] = a0 + d * (int32_t)n;
    }
    for (i = 0; i < n; i++) {                    /* SPREAD, the envelope */
        int32_t g = g0 + (((g1 - g0) * (int32_t)i) >> 5), l = 0, r = 0;   /* (CTL 32) */
        for (a = 0; a < snd.nax; a++) {
            l += (int32_t)(((int64_t)acc[a][i] * pan[2u * a]) >> 15);
            r += (int32_t)(((int64_t)acc[a][i] * pan[2u * a + 1u]) >> 15);
        }
        out[2u * i] = (int32_t)(((int64_t)l * g + (1 << (14 + ACC_BITS))) >> (15 + ACC_BITS));   /* the envelope (Q15),
                                                  * rounded once here */
        out[2u * i + 1u] = (int32_t)(((int64_t)r * g + (1 << (14 + ACC_BITS))) >> (15 + ACC_BITS));
    }
    fx_block(out, n, snd.following ? snd.tick_q4 : 0u);   /* the delay, the reverb (fx.c; off and silent: nothing) */
#if FELUCCA_UAC
    if (uac.feed)                                /* a computer records (usb.c's ring): before MASTER */
        snd_usb_tap(out, n);
#endif
    md = (prm[P_OUTPUT] == OUT_USB ? 0 : snd.master_q16) - m0;   /* OUTPUT USB: the speaker silent */
    m1 = md > 7 || md < -7 ? m0 + (md >> 3) : m0 + md;   /* (a block's eighth of the way: ~6 ms; the last at once) */
    snd.master_now = m1;
    md = m1 - m0;
    for (i = 0; i < n; i++) {                    /* MASTER (Q16), ramped across the block (no step), saturation */
        int64_t m = m0 + ((int64_t)md * (int32_t)(i + 1u) >> 5);   /* (CTL 32) */
        int32_t l = (int32_t)((out[2u * i] * m) >> 16), r = (int32_t)((out[2u * i + 1u] * m) >> 16);
        out[2u * i] = l > 32767 ? 32767 : l < -32767 ? -32767 : l;
        out[2u * i + 1u] = r > 32767 ? 32767 : r < -32767 ? -32767 : r;
    }
}
