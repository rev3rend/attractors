/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The MIDItoSpeech sidecar (IDMNYU/synthaccess, MIDItoSpeech/devices, a JSON file) for what Attractors SENDS over
 * USB-MIDI with CC OUT on (GLO, the MIDI page), generated from the firmware's tables so it never drifts from them:
 *   a CC per parameter (params.c PRM_CC), "enumsplit": every CC value 0..127 mapped onto the parameter as a CC in
 *     sets it (prm_from_cc) and shown as the screen shows it (ui.c knob_value), in the screen reader's words (speak.c
 *     spk()); a new entry where the words change. Its label: the parameter, spoken, after its page's name where the
 *     page says what it belongs to ("envelope attack", "L F O drift rate"; HOME's, WAVE's and OUTPUT's alone: "rate",
 *     "harmonic 5", "3 D spin"); a parameter on no page by its name, or what it is (the RATE of SYNC: "sync rate")
 *   the coefficients 1..5 (CC 108..112): their place in the range, in percent (each algorithm has its own: STRANGE's
 *     A..E -2..+2, LORENZ's SIGMA, RHO, BETA, DT; a file cannot know which one plays: the screen reader says the
 *     value)
 *   FREEZE, HOLD (CC 80, 64): "offon" (FREEZE 127: frozen)
 * Notes and the clock are left out: MIDItoSpeech reads controls.
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/gen_synthaccess tools/gen_synthaccess.c -lm
 *   build/host/gen_synthaccess > docs/synthaccess/Attractors.json   (tests/synthaccess_check.py checks it) */
#include "host_platform.h"

#define NCOEF_ON 5u              /* the coefficients on the EDIT pages (STRANGE: A..E) */

static void put_str(const char *s)               /* a JSON string (the words are ASCII, no quotes or backslashes) */
{
    putchar('"');
    for (; *s; s++)
        putchar(*s == '"' || *s == '\\' ? '\'' : *s);
    putchar('"');
}

static uint32_t prm_page(uint32_t id)            /* the page a parameter sits on (NPAGES: none) */
{
    uint32_t p, k;
    for (p = 0; p < NPAGES; p++)
        for (k = 0; k < 4u; k++)
            if (PAGE_KNOB[p][k] == id)
                return p;
    if (id >= P_H1 && id <= P_H16)
        return PG_WAVE;
    return NPAGES;
}

static void label(char *d, unsigned max, uint32_t id)   /* "envelope attack", "rate", "harmonic 5", "sync rate" */
{
    uint32_t p = prm_page(id);
    d[0] = 0;
    if (id == P_RSYNC) {
        sp_cat(d, max, "sync rate");
        return;
    }
    if (p != NPAGES && p != PG_HOME && p != PG_WAVE && p != PG_OUT && p != PG_DISP && !str_eq(PAGE_NAME[p], PRM[id].name)) {
        spk(d, max, PAGE_NAME[p]);
        sp_cat(d, max, " ");
    }
    spk_label(d, max, id);
}

static void put_split(uint32_t id)               /* the CC values where the words change, then the words */
{
    static char words[128][48];
    uint32_t at[128], n = 0, i, v;
    char d[64], prev[64];
    prev[0] = 0;
    for (v = 0; v < 128u; v++) {
        if (id >= K_COEF) {                      /* (the place in the range: 0 .. 100 percent) */
            char n[8];
            unum(n, (v * 100u + 63u) / 127u);
            d[0] = 0;
            sp_cat(d, sizeof d, n);
            sp_cat(d, sizeof d, " percent");
        } else if (id == P_LTARGET) {            /* (by number too: the names are the algorithm's) */
            uint32_t t = prm_from_cc(id, v);
            char n[4];
            d[0] = 0;
            if (t >= 5u)
                sp_cat(d, sizeof d, "all");
            else {
                unum(n, t + 1u);
                sp_cat(d, sizeof d, "coefficient ");
                sp_cat(d, sizeof d, n);
            }
        } else {
            uint8_t keep = prm[id];
            prm[id] = (uint8_t)prm_from_cc(id, v);
            d[0] = 0;
            spk_value(d, sizeof d, id);
            prm[id] = keep;
        }
        if (!v || !str_eq(d, prev)) {
            at[n] = v;
            str_cpy(words[n], d, sizeof words[n]);
            n++;
            str_cpy(prev, d, sizeof prev);
        }
    }
    printf(",\n        \"data\": \"enumsplit\",\n        \"split\": [");
    for (i = 0; i < n; i++)
        printf("%s%u", i ? ", " : "", at[i]);
    printf("],\n        \"enum\": [");
    for (i = 0; i < n; i++) {
        printf("%s", i ? ", " : "");
        put_str(words[i]);
    }
    printf("]\n      }");
}

int main(void)
{
    static const struct { uint8_t cc; const char *name; } SW[2] = {{CC_HOLD, "hold"}, {CC_FREEZE, "freeze"}};
    char d[64], key[8];
    uint32_t cc, id, first = 1, k;
    host_boot();
    printf("{\n  \"device\": {\n");
    printf("    \"name\": \"Attractors\",\n    \"manufacturer\": \"R. Luke DuBois (custom firmware for the M-VAVE FM-1)\",\n");
    printf("    \"language\": \"en-US\",\n    \"version\": 1,\n    \"CC\": {\n");
    for (cc = 1; cc < 128u; cc++) {              /* by CC number */
        for (id = 0; id < NPRM && PRM_CC[id] != cc; id++)
            ;
        for (k = 0; k < 2u && SW[k].cc != cc; k++)
            ;
        if (cc >= CC_COEF0 && cc < CC_COEF0 + NCOEF_ON)
            id = K_COEF + cc - CC_COEF0;
        if (id == NPRM && k == 2u)
            continue;
        unum(key, cc);
        printf("%s      ", first ? "" : ",\n");
        first = 0;
        put_str(key);
        printf(": {\n        \"label\": ");
        if (k < 2u) {
            put_str(SW[k].name);
            printf(",\n        \"data\": \"offon\"\n      }");
            continue;
        }
        if (id >= K_COEF) {
            char n[4];
            unum(n, id - K_COEF + 1u);
            d[0] = 0;
            sp_cat(d, sizeof d, "coefficient ");
            sp_cat(d, sizeof d, n);
        } else
            label(d, sizeof d, id);
        put_str(d);
        put_split(id);
    }
    printf("\n    }\n  }\n}\n");
    return 0;
}
