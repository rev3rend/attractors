/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The settings record (docs/SPEC.md "What is stored"), store slot 0: the coefficients first, then prm[] whole (SPROTT's
 * code: in the codes' record, presets.c, slot 2). Append
 * only: prm[] grows at its end, so an older (shorter) record leaves the newer settings at their defaults. Loaded at
 * power-on over the defaults (F01's sound), saved by SAVE held. Every value is checked: another firmware's record
 * reads as none (APP_ID), a damaged or older one is clamped. */
#define DATA_SLOT 0u

typedef struct {
    int16_t coef[NCOEF];
    uint8_t prm[NPRM];
} data_t;

static void data_load(void)
{
    data_t d;
    int32_t n;
    uint32_t i;
    prm_defaults();
    preset_apply(0);                             /* F01: the power-on sound when nothing is stored */
    memset(&d, 0, sizeof d);
    n = store_load(DATA_SLOT, APP_ID, &d, sizeof d);
    if (n < (int32_t)sizeof d.coef)
        return;
    n -= (int32_t)sizeof d.coef;
    for (i = 0; i < NPRM && (int32_t)i < n; i++)
        prm[i] = d.prm[i];
    prm_check(0, NPRM);
    coef_check(prm[P_ALGO], d.coef);             /* (the algorithm's own ranges: after prm[]) */
    for (i = 0; i < NCOEF; i++)
        coef_m[i] = d.coef[i];
    if (prm[P_ALGO] == AL_SPROTT && !sp_set_code(codes.cur))   /* (presets_load read the codes) */
        sp_default();
    snd.reset_req = 1;
}

static int data_save(void)                       /* 0: saved and read back */
{
    data_t d;
    uint32_t i;
    for (i = 0; i < NCOEF; i++)
        d.coef[i] = coef_m[i];
    for (i = 0; i < NPRM; i++)
        d.prm[i] = prm[i];
    if (store_save(DATA_SLOT, APP_ID, &d, sizeof d))
        return -1;
    if (prm[P_ALGO] == AL_SPROTT && memcmp(codes.cur, sp_code, CODE_N)) {   /* (SPROTT's code: its own record) */
        memcpy(codes.cur, sp_code, CODE_N);
        return codes_save();
    }
    return 0;
}
