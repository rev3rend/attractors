/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 R. Luke DuBois */
/* Attractors (docs/SPEC.md): a generative oscillator-bank synthesizer after J. C. Sprott's "Strange Attractors:
 * Creating Patterns in Chaos". A strange attractor is iterated step by step; each state becomes one sine per axis in
 * a ring of oscillators (the author's Max patch: strange.js into phasor~-indexed oscbank~), so the recent history
 * keeps sounding as a cloud that fades with age, centred on the held key; the screen draws it as it unfolds. The
 * app contract's five hooks (app.h) and the parts, in dependency order:
 *   params.c  every setting: ranges, defaults, pages, CCs, how the screen shows it
 *   wave.c    WAVE: the bank's table as 16 harmonics (GEN10), refilled in the main loop
 *   attr.c    the attractors (v0.1: STRANGE), float on the FPU; the history ring; SEARCH (Lyapunov test)
 *   sound.c   the audio ISR: notes in, the clock, the steps, the oscillator bank, MIDI notes and CCs out
 *   presets.c factory presets (tools/find_strange.py) and the 32 user slots
 *   data.c    the settings record (SAVE held, power-on)
 *   ui.c      the panel: pages, controls, LEDs, the view, lazy drawing by rows
 *   sr.c      the screen reader's link (fm1-reader: SysEx over USB-MIDI)
 *   speak.c   what the screen reader says: what changed on the screen, in full words */
#ifndef APP_NAME
#define APP_NAME "ATTRACTORS"
#endif
#ifndef APP_VERSION
#define APP_VERSION "v0.1"       /* build.py --release X.Y */
#endif
#define APP_ID 0xC39AA03Bu       /* this app's records in the store (store.c): every app its own (setup/new_project.py
                                  * drew it), so another firmware's data in the same flash reads as empty */

#include "params.c"
#include "attr.c"
#include "fx.c"
#include "sound.c"
#include "wave.c"
#include "presets.c"
#include "data.c"
#include "ui.c"
#include "sr.c"
#include "speak.c"

static void app_init(void)
{
    snd_init();
    presets_load();
    data_load();
    ui_init();
}

static void app_frame(void)
{
    ui_frame();
    speak_frame();                               /* (speak.c: what changed, to a listening screen reader) */
}

static void app_sysex(void)                      /* the screen reader's frames; the rest stays for the update entry */
{
    const uint8_t *p;
    uint32_t n;
    if (ota_frame_get(&p, &n) && sr_frame(p, n, fm1_ms))
        ota_frame_done();
}

static void app_audio(int32_t *out, uint32_t n) { snd_block(out, n); }

static void app_audio_stop(void) { snd.stop_req = 1; }

static const char *app_fault_name(void) { return APP_NAME " CRASH"; }
