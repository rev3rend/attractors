/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* What the screen reader says (main loop, after ui_frame, only while a reader listens: sr.c, the FM-1 Screen Reader
 * https://charlesvestal.github.io/fm1-reader/). Each frame compares what the screen shows with the last frame and
 * says what changed, in full words (fm1-reader's rules: no abbreviations or symbols, the important thing first, short):
 *   a page        its name and its values ("home page, view 3 D. rate 126 steps per second, range 60 semitones, depth
 *                 16, level 70 percent"); EDIT 2 with the Lyapunov exponent and the equations; WAVE with its window of
 *                 four harmonics and the others that sound
 *   a message     the top bar's message when it comes, said after it settles (a knob: "release 1.25 seconds"; a
 *                 button: "hold on"; a preset: "factory 3 loaded"); a failure as a warning (KEEP)
 *   the view      HOME on HOME: the view's name ("view X Y")
 *   EDIT 2        the Lyapunov exponent once it is measured (the coefficients rest)
 *   SAVE          the screen when it opens (the slot, empty or in use, the controls), then the slot as it changes
 *   WHERE         the whole screen: the page, then the algorithm, the preset, the octave, hold, run or freeze, the
 *                 clock, the oscillators sounding, the note, the load
 * The words come from the screen's own texts through spk(), which spells out what the small screen abbreviates.
 * Modelled on Wavegrains' speak.c (the same author's FM-1 firmwares). */

static const char *const SPK_TOK[][2] = {        /* the screen's tokens and how they are said */
    {"HZ", "hertz"},               {"MS", "milliseconds"},        {"S", "seconds"},
    {"ST", "semitones"},           {"%", "percent"},              {"BPM", "beats per minute"},
    {"LFO", "L F O"},              {"FX", "effects"},             {"CC", "C C"},
    {"TRS", "T R S"},              {"USB", "U S B"},              {"CPU", "C P U"},
    {"MIDI", "MIDI"},              {"OMNI", "omni"},              {"CH", "channel"},
    {"DIV", "division"},           {"MAX", "maximum"},            {"PENTA", "pentatonic"},
    {"MAJ", "major"},              {"MIN", "minor"},              {"HARM", "harmonic"},
    {"3D", "3 D"},                 {"XY", "X Y"},                 {"XZ", "X Z"},
    {"YZ", "Y Z"},                 {"XYZ", "X Y Z"},              {"OSCS", "oscillators"},
    {"1/2", "half notes"},         {"1/4", "quarter notes"},      {"1/8", "eighth notes"},
    {"1/16", "sixteenth notes"},   {"1/32", "thirty second notes"}, {"1/4.", "dotted quarter notes"},
    {"1/8.", "dotted eighth notes"}, {"1/16.", "dotted sixteenth notes"}, {"1/4T", "quarter note triplets"},
    {"1/8T", "eighth note triplets"}, {"1/16T", "sixteenth note triplets"}, {"1/32T", "thirty second note triplets"},
    {"...", "measuring"},          {"DT", "time step"},           {"HENON", "Henon"},
    {"DE", "de"},                  {"ROSSLER", "Rossler"},        {"THOMAS", "Thomas"},
    {"SPROTT", "Sprott"},          {"1D", "1 D"},                 {"2D", "2 D"},
    {"4D", "4 D"},                 {"ABS", "absolute values"},    {"NRPN", "N R P N"},
    {"DLY", "delay"},              {"PING-PONG", "ping pong"},
};
#define NSPK (sizeof SPK_TOK / sizeof SPK_TOK[0])
#define SPK_D (SR_MAX * 4u)      /* a readout: four SAYs at most (sr_say_long: the first and three more) */

static void sp_cat(char *d, unsigned max, const char *s)   /* append within max (with its 0) */
{
    unsigned n = str_len(d);
    while (*s && n + 1u < max)
        d[n++] = *s++;
    d[n] = 0;
}

static void sp_word(char *d, unsigned max, const char *s)  /* append after one space (none at the start) */
{
    if (str_len(d) && d[str_len(d) - 1u] != ' ')
        sp_cat(d, max, " ");
    sp_cat(d, max, s);
}

static void sp_lower(char *d, unsigned max, const char *s)   /* append in small letters; a single letter stays (A, X) */
{
    char w[32];
    unsigned i;
    for (i = 0; s[i] && i + 1u < sizeof w; i++)
        w[i] = s[i] >= 'A' && s[i] <= 'Z' && (i || s[1]) ? (char)(s[i] - 'A' + 'a') : s[i];
    w[i] = 0;
    sp_cat(d, max, w);
}

static int sp_digit(char c) { return c >= '0' && c <= '9'; }

static const char *sp_char_name(char c)          /* a code's character that is no letter or digit (SPROTT) */
{
    static const char SYM[] = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    static const char *const NAME[] = {"exclamation mark", "quote", "hash", "dollar", "percent", "ampersand",
        "apostrophe", "open parenthesis", "close parenthesis", "star", "plus", "comma", "minus", "dot", "slash",
        "colon", "semicolon", "less than", "equals", "greater than", "question mark", "at sign", "open bracket",
        "backslash", "close bracket", "caret", "underscore", "backquote", "open brace", "bar", "close brace", "tilde"};
    unsigned i;
    for (i = 0; SYM[i]; i++)
        if (SYM[i] == c)
            return NAME[i];
    return "";
}

static void spk_char(char *d, unsigned max, char c)   /* one character of a code: "W", "small b", "question mark" */
{
    char w[2] = {c, 0};
    if (c >= 'a' && c <= 'z')
        sp_word(d, max, "small");
    sp_word(d, max, (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || sp_digit(c) ? w : sp_char_name(c));
}

static void spk_tok(char *d, unsigned max, const char *t0)   /* one token of screen text, spoken */
{
    char t[32], w[40];
    unsigned i, n, k = 0;
    for (i = 0; t0[i] && k + 1u < sizeof t; i++)  /* (brackets dropped) */
        if (t0[i] != '(' && t0[i] != ')')
            t[k++] = t0[i];
    t[k] = 0;
    n = k;
    if (!n)
        return;
    if (n == 1u && t[0] == '-') {                /* a value that is none ("-": a map's DT) */
        sp_word(d, max, "none");
        return;
    }
    if (n == 1u && !sp_digit(t[0]) && !(t[0] >= 'A' && t[0] <= 'Z')) {   /* SPROTT's characters: "? -1.4" */
        spk_char(d, max, t[0]);
        return;
    }
    for (i = 0; i < NSPK; i++)
        if (str_eq(t, SPK_TOK[i][0])) {
            sp_word(d, max, SPK_TOK[i][1]);
            return;
        }
    if (t[n - 1u] == ':' && n > 1u) {            /* "SCREEN:" -> "screen," */
        t[n - 1u] = 0;
        spk_tok(d, max, t);
        sp_cat(d, max, ",");
        return;
    }
    if (t[n - 1u] == '%' && n > 1u) {            /* "70%" -> "70 percent" */
        t[n - 1u] = 0;
        spk_tok(d, max, t);
        sp_word(d, max, "percent");
        return;
    }
    if (n > 2u && t[n - 2u] == '/' && t[n - 1u] == 'S') {   /* "126/S" -> "126 steps per second" */
        t[n - 2u] = 0;
        spk_tok(d, max, t);
        sp_word(d, max, "steps per second");
        return;
    }
    if (t[0] == '+' && t[1] == '-') {            /* "+-0.250" -> "plus or minus 0.250" */
        sp_word(d, max, "plus or minus");
        sp_word(d, max, t + 2);
        return;
    }
    if ((t[0] == '+' || t[0] == '-') && n > 1u && sp_digit(t[1])) {   /* "+1.234" "-3": plus, minus */
        sp_word(d, max, t[0] == '+' ? "plus" : "minus");
        sp_word(d, max, t + 1);
        return;
    }
    if (t[0] == 'L' && t[1] == '=') {            /* SEARCH's "FOUND L=0.123" */
        sp_word(d, max, "Lyapunov exponent");
        spk_tok(d, max, t + 2);
        return;
    }
    if (t[0] == 'H' && sp_digit(t[1])) {         /* WAVE: "H5" -> "harmonic 5", "H5-H8" -> "harmonics 5 to 8" */
        for (i = 1; sp_digit(t[i]); i++)
            ;
        if (!t[i]) {
            sp_word(d, max, "harmonic");
            sp_word(d, max, t + 1);
            return;
        }
        if (t[i] == '-' && t[i + 1u] == 'H') {
            t[i] = 0;
            sp_word(d, max, "harmonics");
            sp_word(d, max, t + 1);
            sp_word(d, max, "to");
            sp_word(d, max, t + i + 2u);
            return;
        }
    }
    if ((t[0] == 'F' || t[0] == 'U') && n == 3u && sp_digit(t[1]) && sp_digit(t[2])) {   /* presets: "F03", "U12"
                                                                                        * (a note: "F4", one digit) */
        unsigned v = 0;
        for (i = 1; sp_digit(t[i]); i++)
            v = v * 10u + (unsigned)(t[i] - '0');
        if (!t[i]) {
            sp_word(d, max, t[0] == 'F' ? "factory" : "user");
            unum(w, v);
            sp_word(d, max, w);
            return;
        }
    }
    if (t[0] >= 'A' && t[0] <= 'G' && (t[1] == '#' || (t[1] && sp_digit(t[1])) || (t[1] == '-' && sp_digit(t[2])))) {
        w[0] = t[0];                             /* a note: "A#4" -> "A sharp 4", "C-1" -> "C minus 1"; ROOT "C#" */
        w[1] = 0;
        sp_word(d, max, w);
        i = 1;
        if (t[1] == '#') {
            sp_word(d, max, "sharp");
            i = 2;
        }
        if (t[i] == '-') {
            sp_word(d, max, "minus");
            i++;
        }
        if (t[i])
            sp_word(d, max, t + i);
        return;
    }
    if (str_len(d) && d[str_len(d) - 1u] != ' ')
        sp_cat(d, max, " ");
    sp_lower(d, max, t);                         /* the rest as written, in small letters */
}

static void spk(char *d, unsigned max, const char *s)   /* screen text, spoken: by tokens */
{
    char t[32];
    unsigned k = 0;
    for (;; s++) {
        if (*s && *s != ' ' && k + 1u < sizeof t) {
            t[k++] = *s;
            continue;
        }
        t[k] = 0;
        spk_tok(d, max, t);
        k = 0;
        if (!*s)
            break;
    }
}

static void spk_label(char *d, unsigned max, uint32_t id)   /* a knob's name: "release", "coefficient A" (SPROTT's:
                                                             * "type", "at", "value", "time step") */
{
    char l[4];
    if (id >= K_COEF && prm[P_ALGO] != AL_SPROTT)
        sp_word(d, max, "coefficient");
    spk(d, max, knob_label(id, l));
}

static void spk_value(char *d, unsigned max, uint32_t id)   /* a knob's value as shown, spoken */
{
    char v[32];
    v[0] = 0;
    knob_value(id, v);
    spk(d, max, v);
}

static void spk_knobs(char *d, unsigned max, uint32_t page)   /* "rate 126 steps per second, range 60 semitones, ..." */
{
    uint32_t k, first = 1;
    for (k = 0; k < 4u; k++) {
        uint32_t id = page_knob(page, k);
        if (id == NONE)
            continue;
        sp_cat(d, max, first ? " " : ", ");
        first = 0;
        spk_label(d, max, id);
        spk_value(d, max, id);
    }
}

static void spk_lyap(char *d, unsigned max)      /* EDIT 2's L, as the screen shows it */
{
    char b[16];
    sp_word(d, max, "Lyapunov exponent");
    if (ui.coef_sig != srch.lyap_sig)
        sp_word(d, max, "measuring");
    else if (srch.lyap_m == LY_NONE)
        sp_word(d, max, "not bounded");
    else {
        if (srch.lyap_m < 0)
            sp_word(d, max, "minus");
        fix(b, (uint32_t)(srch.lyap_m < 0 ? -srch.lyap_m : srch.lyap_m), 1000u, 3u);
        sp_word(d, max, b);
        sp_cat(d, max, srch.lyap_m > 0 ? ", chaotic" : ", not chaotic");
    }
}

static const char *const SPK_EQ[NALGO] = {      /* the equations EDIT 2 shows (attr.c ALG[].eq), spoken */
    [AL_STRANGE] = "X equals sine of A times Y, minus Z times cosine of B times X. Y equals Z times sine of C times X, "
                   "minus cosine of D times Y. Z equals E times sine of X.",
    [AL_LOGISTIC] = "X equals R times X times 1 minus X. The view's Y is the X before.",
    [AL_HENON] = "X equals 1 minus A times X squared, plus Y. Y equals B times X.",
    [AL_LORENZ] = "a flow. X changes by sigma times Y minus X. Y changes by X times rho minus Z, minus Y. Z changes by "
                  "X times Y, minus beta times Z. Each step moves it by the time step.",
    [AL_DEJONG] = "X equals sine of A times Y, minus cosine of B times X. Y equals sine of C times X, minus cosine of "
                  "D times Y.",
    [AL_CLIFFORD] = "X equals sine of A times Y, plus C times cosine of A times X. Y equals sine of B times X, plus D "
                    "times cosine of B times Y.",
    [AL_ROSSLER] = "a flow. X changes by minus Y minus Z. Y changes by X plus A times Y. Z changes by B plus Z times X "
                   "minus C. Each step moves it by the time step.",
    [AL_THOMAS] = "a flow. X changes by sine of Y, minus B times X. Y changes by sine of Z, minus B times Y. Z changes by "
                  "sine of X, minus B times Z. Each step moves it by the time step.",
};

static void spk_page(char *d, unsigned max)      /* "envelope page. attack 25 milliseconds, ..." */
{
    char b[16];
    uint32_t k, others = 0;
    spk(d, max, PAGE_NAME[ui.page]);
    sp_cat(d, max, " page");
    switch (ui.page) {
    case PG_HOME:
        sp_cat(d, max, ", view");
        spk(d, max, view_name());
        break;
    case PG_EDIT:
        sp_cat(d, max, ", the coefficients");
        break;
    case PG_WAVE:
        wave_range(b);
        sp_cat(d, max, ",");
        spk(d, max, b);
        break;
    }
    sp_cat(d, max, ".");
    spk_knobs(d, max, ui.page);
    if (ui.page == PG_EDIT2) {
        sp_cat(d, max, ", ");
        spk_lyap(d, max);
        sp_cat(d, max, ". ");
        if (prm[P_ALGO] == AL_SPROTT) {          /* the type, then the code character by character */
            char b[40];
            uint32_t i;
            sp_type_text(b);
            spk(d, max, b);
            sp_cat(d, max, ". code");
            for (i = 0; sp_code[i]; i++) {
                spk_char(d, max, sp_code[i]);
                if (sp_code[i + 1u])
                    sp_cat(d, max, ",");
            }
            sp_cat(d, max, ".");
        } else
            sp_cat(d, max, SPK_EQ[prm[P_ALGO] < NALGO ? prm[P_ALGO] : 0]);
        return;
    }
    if (ui.page == PG_WAVE) {                    /* the harmonics outside the window that sound */
        for (k = 0; k < NHARM; k++)
            if (k / 4u != wave_win && prm[P_H1 + k]) {
                sp_cat(d, max, others++ ? ", " : ". also");
                spk_label(d, max, P_H1 + k);
                spk_value(d, max, P_H1 + k);
            }
        if (!others)
            sp_cat(d, max, ". the others off");
        if (wv.busy)
            sp_cat(d, max, ", filling");
    }
}

static void spk_status(char *d, unsigned max)    /* the top bar and the status row */
{
    char b[24];
    spk(d, max, ALGO_N[prm[P_ALGO] <= ALGO_MAX ? prm[P_ALGO] : 0]);
    if (prm[P_PRESET] == PRE_NONE)
        sp_cat(d, max, ", no preset");
    else {
        sp_cat(d, max, ",");
        preset_name(b, prm[P_PRESET]);
        spk(d, max, b);
        if (edited())
            sp_cat(d, max, ", edited");
    }
    sp_cat(d, max, ". octave");
    snum(b, (int32_t)prm[P_OCT] - 3);
    spk_tok(d, max, b);
    sp_cat(d, max, prm[P_HOLD] ? ", hold on" : ", hold off");
    sp_cat(d, max, prm[P_RUN] ? ", running" : ", frozen");
    if (srch.active)
        sp_cat(d, max, ", searching");
    sp_cat(d, max, snd.following ? ", following MIDI clock" : "");
    sp_cat(d, max, ", ");
    unum(b, snd.sines);
    sp_cat(d, max, b);
    sp_cat(d, max, snd.sines == 1u ? " oscillator" : " oscillators");
    if (snd.shedding)
        sp_cat(d, max, ", fewer for the load");
    if (snd.note_now) {
        note_name(b, snd.note_now);
        sp_cat(d, max, ", playing");
        spk_tok(d, max, b);
    }
    sp_cat(d, max, ", C P U ");
    unum(b, cpu_pct());
    sp_cat(d, max, b);
    sp_cat(d, max, " percent");
}

static void spk_save(char *d, unsigned max)      /* the SAVE screen's slot ("user 3, empty") */
{
    char b[8];
    preset_name(b, PRE_USER + ui.save_slot);
    spk(d, max, b);
    sp_cat(d, max, users.used[ui.save_slot] ? ", in use, replaced" : ", empty");
}

static struct {
    uint8_t page, on, view;
    uint32_t msg_until, save_slot, lyap;
} sk = {.page = 0xFF};

static uint32_t lyap_sig(void)                   /* EDIT 2's L as shown: measuring, or its value */
{
    return ui.coef_sig != srch.lyap_sig ? 0x80000000u : (uint32_t)srch.lyap_m;
}

static void sk_take(void)                        /* what is on the screen now: said */
{
    sk.page = ui.page;
    sk.view = prm[P_VIEW];
    sk.save_slot = ui.save_slot;
    sk.lyap = lyap_sig();
    sk.msg_until = msg_on() ? ui.msg_until : 0u;
}

static int spk_warn(const char *s)               /* a failure: heard whole */
{
    unsigned i;
    for (i = 0; s[i]; i++)
        if (s[i] == 'F' && s[i + 1u] == 'A' && s[i + 2u] == 'I' && s[i + 3u] == 'L')
            return 1;
    return 0;
}

static void speak_frame(void)
{
    char d[SPK_D];
    sr_tick(fm1_ms);
    if (!sr_on()) {
        sk.on = 0;
        return;
    }
    d[0] = 0;
    if (sr_where() || !sk.on) {                  /* the whole screen: the first HELLO, or the reader asked */
        sk.on = 1;
        if (ui.page == PG_SAVE) {
            sp_cat(d, sizeof d, "save the sound to");
            spk_save(d, sizeof d);
        } else
            spk_page(d, sizeof d);
        sp_cat(d, sizeof d, ". ");
        spk_status(d, sizeof d);
        sr_say_long(d, SR_NOW);
        sk_take();
        return;
    }
    if (ui.page != sk.page) {                    /* a page (or the SAVE screen): said after 200 ms on it */
        if (msg_on() && ui.msg_until != sk.msg_until) {   /* a message with it (SAVE's "U01 SAVED", "CANCELLED"):
                                                           * first; a failure on its own, heard whole */
            spk(d, sizeof d, ui.msg);
            if (spk_warn(ui.msg)) {
                sr_say(d, SR_KEEP);
                d[0] = 0;
            } else
                sp_cat(d, sizeof d, ". ");
        }
        if (ui.page == PG_SAVE) {
            sp_cat(d, sizeof d, "save the sound to");
            spk_save(d, sizeof d);
            sp_cat(d, sizeof d, ". presets knob: the slot, save: store, any other button: cancel");
            sr_say_long(d, SR_NOW);
        } else {
            spk_page(d, sizeof d);
            if (str_len(d) > SR_MAX)
                sr_say_long(d, SR_NOW);          /* (EDIT 2 with its equations: in parts, at once) */
            else
                sr_later(d, SR_NOW, 200u, fm1_ms);
        }
        sk_take();                               /* (the page's own message, if any: said with it) */
        return;
    }
    if (ui.page == PG_SAVE && ui.save_slot != sk.save_slot) {   /* the slot, once it settles */
        sk.save_slot = ui.save_slot;
        spk_save(d, sizeof d);
        sr_later(d, SR_NOW, 200u, fm1_ms);
        return;
    }
    if (msg_on() && ui.msg_until != sk.msg_until) {   /* a message: a knob, a button, a preset; said once it settles */
        sk.msg_until = ui.msg_until;
        if (ui.msg[0] >= 'A' && ui.msg[0] <= 'E' && ui.msg[1] == ' ' && (ui.msg[2] == '+' || ui.msg[2] == '-'))
            sp_cat(d, sizeof d, "coefficient");  /* (a coefficient's knob: "A +1.234") */
        spk(d, sizeof d, ui.msg);
        if (spk_warn(ui.msg))
            sr_say(d, SR_KEEP);
        else
            sr_later(d, SR_NOW, 120u, fm1_ms);
        return;
    }
    if (prm[P_VIEW] != sk.view) {                /* HOME on HOME: the next view */
        sk.view = prm[P_VIEW];
        sp_cat(d, sizeof d, "view");
        spk(d, sizeof d, view_name());
        sr_later(d, SR_NOW, 120u, fm1_ms);
        return;
    }
    if (ui.page == PG_EDIT2 && lyap_sig() != sk.lyap) {   /* EDIT 2: L measured once the coefficients rest */
        sk.lyap = lyap_sig();
        if (sk.lyap != 0x80000000u) {
            spk_lyap(d, sizeof d);
            sr_later(d, 0, 200u, fm1_ms);
        }
    }
}
