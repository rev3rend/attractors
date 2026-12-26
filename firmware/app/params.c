/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* Every setting (docs/SPEC.md "Controls"): one byte each in prm[], its range, its default, the page and knob it sits
 * on, its CC and how the screen shows it. The main loop writes prm[] (the knobs, a CC the ISR passed up, a loaded
 * record); the audio ISR reads it (a byte is never torn) and maps it onto its units in float there (sound.c); the
 * screen shows the same values in integers (the main loop computes no floats outside attr.c's FPU functions).
 * The ids are stored (data.c, presets.c): append only. The sound's own settings come first (P_RATE .. P_RSYNC: what
 * a preset keeps), the instrument's after them.
 * The attractor's coefficients are not bytes: coef_m[] in thousandths (attr.c), on the EDIT pages as K_COEF + i. */
enum {
    P_RATE, P_RANGE, P_DEPTH, P_LEVEL,           /* HOME */
    P_QUANT, P_SCALE, P_ROOT, P_SNAP,            /* SCL (MIDI SNAP: fixed on, shown so the page says it) */
    P_ATK, P_REL, P_FADE, P_GLIDE,               /* ENV */
    P_LRATE, P_LDEPTH, P_LTARGET, P_LSHAPE,      /* LFO: the coefficients' drift */
    P_RVMIX, P_RVSIZE, P_SPREAD, P_RVDAMP,       /* FX */
    P_RMODE, P_RSYNC,                            /* RATE: FREE or SYNC, and the division in SYNC */
    P_ALGO,                                      /* ALGORITHM (attr.c AL_*) */
    NSND,                                        /* (the end of what a preset keeps) */
    P_CLKSRC = NSND, P_TEMPO, P_NDIV, P_CLKOUT,  /* GLO: CLOCK */
    P_MCHAN, P_OUTCH, P_OUTAXES, P_CCOUT,        /* GLO: MIDI; OUT AXES and CC OUT retired 2026-12-26 (every axis the
                                                  * algorithm has, every CC, always; the ids kept: ids are stored) */
    P_VEL, P_NLEN, P_TRSIN, P_SPIN,              /* GLO: NOTE (and the 3D view's spin) */
    P_OUTPUT, P_SCROUT, P_MAXV,                  /* GLO: OUTPUT */
    P_VIEW, P_OCT, P_HOLD, P_RUN, P_SEQ,         /* on no page: HOME again, OCT-/+, SEQ (HOLD), PLAY; P_SEQ retired
                                                  * 2026-12-26 (MIDI notes always on; the id kept: ids are stored) */
    P_PRESET,                                    /* the preset the sound came from: factory f, user 64 + u, 255 none */
    P_H1,                                        /* WAVE (ARP): harmonics 1..16, 0..100 % (wave.c); a preset keeps them
                                                  * too (presets.c harm[]); appended, so an older record reads a sine */
    P_H16 = P_H1 + 15,
    P_LINES,                                     /* GLO: DISPLAY, how the trail's points are joined (ui.c project) */
    P_MSEND,                                     /* GLO: MIDI, what the positions send: notes, NRPN, both */
    P_DMIX, P_DTIME, P_DFB, P_DTONE,             /* DELAY (FX again): a sound's, as REVERB (a preset keeps them too:
                                                  * presets.c, its slot's bytes NSND ..) */
    P_DMODE, P_DSYNC,                            /* DELAY 2 */
    NPRM
};
#define NHARM 16u
enum { F_INT, F_ENUM, F_RATE, F_SEMI, F_PCT, F_MS, F_GLIDE, F_LRATE, F_TARGET, F_BPM, F_MCH, F_CH, F_VEL, F_OCTN,
       F_NOTE, F_VIEW, F_RVT, F_DTIME };   /* how a value is shown */
enum { PG_HOME, PG_EDIT, PG_EDIT2, PG_SCL, PG_ENV, PG_LFO, PG_FX, PG_DLY, PG_DLY2, PG_CLOCK, PG_MIDI, PG_NOTE, PG_OUT, PG_DISP,
       PG_WAVE, NPAGES };

static volatile uint8_t prm[NPRM];

typedef struct {
    const char *name;
    uint8_t min, max, def, fmt;
    const char *const *names;    /* F_ENUM: the value's names */
} prm_t;

#define DEPTH_MAX 64u            /* states remembered at most (sound.c: 3 sines each); MAX VOICES caps it lower */
#define MAXV_MAX 192u            /* the sines at most: 3 x DEPTH_MAX (to be measured on the unit: docs/SPEC.md) */

static const char *const ONOFF_N[2] = {"OFF", "ON"};
static const char *const SCALE_N[10] = {"CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PENTA MAJ", "PENTA MIN",
                                        "WHOLE TONE", "HARM MINOR", "OCTAVES", "FIFTHS"};
static const char *const ROOT_N[13] = {"KEY", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const TARGET_N[6] = {"A", "B", "C", "D", "E", "ALL"};
static const char *const LSHAPE_N[3] = {"SINE", "TRIANGLE", "RANDOM"};
static const char *const RMODE_N[2] = {"FREE", "SYNC"};
static const char *const DMODE_N[2] = {"STEREO", "PING-PONG"};
/* DELAY 2's SYNC: FREE (TIME), or a division of the tempo (RSYNC_N's from 1/2: RSYNC_TICKS[v + 2]) */
static const char *const DSYNC_N[13] = {"FREE", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16.", "1/16",
                                        "1/16T", "1/32", "1/32T"};
/* RATE in SYNC: a step every so many MIDI clock ticks (24 a quarter), longest first */
static const char *const RSYNC_N[15] = {"4 BARS", "2 BARS", "1 BAR", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8",
                                        "1/8T", "1/16.", "1/16", "1/16T", "1/32", "1/32T"};
static const uint16_t RSYNC_TICKS[15] = {384, 192, 96, 48, 36, 24, 16, 18, 12, 8, 9, 6, 4, 3, 2};
static const char *const CLKSRC_N[3] = {"INTERNAL", "EXTERNAL", "AUTO"};
static const char *const SEND_N[3] = {"NOTES", "NRPN", "BOTH"};
enum { SEND_NOTES, SEND_NRPN, SEND_BOTH };   /* P_MSEND (sound.c: the positions out) */
static const char *const OUTPUT_N[3] = {"INTERNAL", "USB", "BOTH"};
enum { OUT_INTERNAL, OUT_USB, OUT_BOTH };   /* P_OUTPUT: the speaker, the USB audio input (a computer), both */
static const char *const VIEW_N[4] = {"3D", "XY", "XZ", "YZ"};
/* LINES: the trail's states joined by straight lines; a Catmull-Rom spline through them; a cubic or a quartic
 * B-spline near them (smoother, the corners rounded off; it passes through none of them) */
static const char *const LINES_N[4] = {"LINEAR", "SPLINE", "CUBIC", "QUARTIC"};
static const char *const ALGO_N[9] = {"STRANGE", "LOGISTIC", "HENON", "LORENZ", "DE JONG", "CLIFFORD", "ROSSLER",
                                      "THOMAS", "SPROTT"};
#define ALGO_MAX 8u              /* the last algorithm offered (attr.c AL_*: append only, the ids are stored) */
static uint32_t attr_ncoef(uint32_t algo);       /* (attr.c: the algorithm's coefficients and their names) */
static const char *attr_coef_name(uint32_t algo, uint32_t i);
static int attr_drifts(uint32_t algo, uint32_t i);
static uint32_t attr_axes(uint32_t algo);

/* the view: a 1D or 2D algorithm has one, flat (its x and y; no turn, no tilt); VIEW keeps its value for a 3D one */
static int view_flat(void) { return attr_axes(prm[P_ALGO]) < 3u; }
static const char *view_name(void)
{
    return view_flat() ? (attr_axes(prm[P_ALGO]) < 2u ? "1D" : "2D") : VIEW_N[prm[P_VIEW] & 3u];
}

static const prm_t PRM[NPRM] = {
    [P_RATE] = {"RATE", 0, 100, 46, F_RATE, 0},          /* 0.5 .. 500 steps/s; 46: 12/s (80, ~126/s, until
                                                          * 2026-12-26) */
    [P_RANGE] = {"RANGE", 1, 72, 60, F_SEMI, 0},         /* the patch's scale -2. 2. 40 100: 60 semitones */
    [P_DEPTH] = {"DEPTH", 1, DEPTH_MAX, 16, F_INT, 0},
    [P_LEVEL] = {"LEVEL", 0, 100, 70, F_PCT, 0},
    [P_QUANT] = {"QUANTIZE", 0, 1, 0, F_ENUM, ONOFF_N},
    [P_SCALE] = {"SCALE", 0, 9, 0, F_ENUM, SCALE_N},
    [P_ROOT] = {"ROOT", 0, 12, 0, F_ENUM, ROOT_N},
    [P_SNAP] = {"MIDI SNAP", 1, 1, 1, F_ENUM, ONOFF_N},
    [P_ATK] = {"ATTACK", 0, 100, 20, F_MS, 0},
    [P_REL] = {"RELEASE", 0, 100, 40, F_MS, 0},
    [P_FADE] = {"AGE FADE", 0, 100, 50, F_PCT, 0},
    [P_GLIDE] = {"GLIDE", 0, 100, 10, F_GLIDE, 0},
    [P_LRATE] = {"RATE", 0, 100, 30, F_LRATE, 0},
    [P_LDEPTH] = {"DEPTH", 0, 100, 0, F_PCT, 0},       /* 100 %: +- an eighth of the coefficient's range */
    [P_LTARGET] = {"TARGET", 0, 5, 0, F_TARGET, TARGET_N},   /* (shown by the algorithm's names: SIGMA, R) */
    [P_LSHAPE] = {"SHAPE", 0, 2, 0, F_ENUM, LSHAPE_N},
    [P_RVMIX] = {"REVERB", 0, 100, 0, F_PCT, 0},
    [P_RVSIZE] = {"SIZE", 0, 100, 50, F_RVT, 0},      /* the tail: 0.4 s x 150^(v/100), 0.4 .. 60 s (fx.c) */
    [P_SPREAD] = {"SPREAD", 0, 100, 70, F_PCT, 0},
    [P_RVDAMP] = {"DAMP", 0, 100, 50, F_PCT, 0},
    [P_RMODE] = {"RATE MODE", 0, 1, 0, F_ENUM, RMODE_N},
    [P_RSYNC] = {"RATE", 0, 14, 11, F_ENUM, RSYNC_N},     /* (1/16) */
    [P_ALGO] = {"ALGORITHM", 0, ALGO_MAX, 0, F_ENUM, ALGO_N},
    [P_CLKSRC] = {"SOURCE", 0, 2, 2, F_ENUM, CLKSRC_N},
    [P_TEMPO] = {"TEMPO", 40, 240, 120, F_BPM, 0},
    [P_NDIV] = {"NOTE DIV", 1, 64, 4, F_INT, 0},
    [P_CLKOUT] = {"CLOCK OUT", 0, 1, 0, F_ENUM, ONOFF_N},
    [P_MCHAN] = {"CHANNEL", 0, 16, 0, F_MCH, 0},
    [P_OUTCH] = {"OUT CH", 0, 15, 0, F_CH, 0},
    [P_OUTAXES] = {"(RETIRED)", 0, 2, 0, F_INT, 0},
    [P_CCOUT] = {"(RETIRED)", 0, 1, 1, F_INT, 0},
    [P_VEL] = {"VELOCITY", 0, 127, 60, F_VEL, 0},          /* 0: from y (the makenote's 60 by default) */
    [P_NLEN] = {"LENGTH", 10, 100, 50, F_PCT, 0},
    [P_TRSIN] = {"TRS IN", 0, 1, 1, F_ENUM, ONOFF_N},
    [P_SPIN] = {"3D SPIN", 0, 100, 30, F_PCT, 0},
    [P_OUTPUT] = {"OUTPUT", 0, 2, OUT_BOTH, F_ENUM, OUTPUT_N},
    [P_SCROUT] = {"SCREEN OUT", 0, 1, 0, F_ENUM, ONOFF_N},
    [P_MAXV] = {"MAX VOICES", 3, MAXV_MAX, MAXV_MAX, F_INT, 0},
    [P_VIEW] = {"VIEW", 0, 3, 0, F_VIEW, VIEW_N},
    [P_OCT] = {"OCTAVE", 0, 6, 3, F_OCTN, 0},
    [P_HOLD] = {"HOLD", 0, 1, 0, F_ENUM, ONOFF_N},
    [P_RUN] = {"RUN", 0, 1, 1, F_ENUM, ONOFF_N},
    [P_SEQ] = {"(RETIRED)", 0, 1, 0, F_ENUM, ONOFF_N},
    [P_PRESET] = {"PRESET", 0, 255, 0, F_INT, 0},
    [P_H1] = {"H1", 0, 100, 100, F_PCT, 0},      /* the fundamental: a sine by default */
    [P_H1 + 1] = {"H2", 0, 100, 0, F_PCT, 0},
    [P_H1 + 2] = {"H3", 0, 100, 0, F_PCT, 0},
    [P_H1 + 3] = {"H4", 0, 100, 0, F_PCT, 0},
    [P_H1 + 4] = {"H5", 0, 100, 0, F_PCT, 0},
    [P_H1 + 5] = {"H6", 0, 100, 0, F_PCT, 0},
    [P_H1 + 6] = {"H7", 0, 100, 0, F_PCT, 0},
    [P_H1 + 7] = {"H8", 0, 100, 0, F_PCT, 0},
    [P_H1 + 8] = {"H9", 0, 100, 0, F_PCT, 0},
    [P_H1 + 9] = {"H10", 0, 100, 0, F_PCT, 0},
    [P_H1 + 10] = {"H11", 0, 100, 0, F_PCT, 0},
    [P_H1 + 11] = {"H12", 0, 100, 0, F_PCT, 0},
    [P_H1 + 12] = {"H13", 0, 100, 0, F_PCT, 0},
    [P_H1 + 13] = {"H14", 0, 100, 0, F_PCT, 0},
    [P_H1 + 14] = {"H15", 0, 100, 0, F_PCT, 0},
    [P_H1 + 15] = {"H16", 0, 100, 0, F_PCT, 0},
    [P_LINES] = {"LINES", 0, 3, 1, F_ENUM, LINES_N},  /* (SPLINE) */
    [P_MSEND] = {"SEND", 0, 2, SEND_NOTES, F_ENUM, SEND_N},
    [P_DMIX] = {"MIX", 0, 100, 0, F_PCT, 0},
    [P_DTIME] = {"TIME", 0, 100, 70, F_DTIME, 0},        /* 10 ms x 100^(v/100): 10 ms .. 1 s; 70: 251 ms */
    [P_DFB] = {"FEEDBACK", 0, 95, 40, F_PCT, 0},
    [P_DTONE] = {"TONE", 0, 100, 60, F_PCT, 0},
    [P_DMODE] = {"DLY MODE", 0, 1, 0, F_ENUM, DMODE_N},
    [P_DSYNC] = {"DLY SYNC", 0, 12, 0, F_ENUM, DSYNC_N},
};

/* MIDI CC for each parameter (0: none), in and out (always), 0..127 onto the parameter's range. Common meanings
 * where they exist (volume 7, portamento time 5, release 72, attack 73, LFO rate / depth 76 / 77, reverb 91), the
 * rest in the undefined 14..31 and 85..90; tempo 106 and algorithm 81 as Blue Vocoder. The switches: HOLD on the
 * sustain pedal (64), FREEZE 80, SEARCH 83 (>= 64 searches). The coefficients A..H: 108..115 over -2..+2. WAVE's
 * harmonics H1..H16: 102..105, 116..119 (undefined), 87..90 (undefined), 92..95 (effect depths 2..5: unused here;
 * 120..127 are channel mode messages, never). LINES: 9 (undefined). The instrument's settings (channels, clock source, output) have none: a
 * CC must not cut off its own MIDI */
static const uint8_t PRM_CC[NPRM] = {
    [P_RATE] = 14, [P_RANGE] = 15, [P_DEPTH] = 16, [P_LEVEL] = 7,
    [P_QUANT] = 17, [P_SCALE] = 18, [P_ROOT] = 19,
    [P_ATK] = 73, [P_REL] = 72, [P_FADE] = 20, [P_GLIDE] = 5,
    [P_LRATE] = 76, [P_LDEPTH] = 77, [P_LTARGET] = 21, [P_LSHAPE] = 22,
    [P_RVMIX] = 91, [P_RVSIZE] = 23, [P_SPREAD] = 24, [P_RVDAMP] = 25,
    [P_RMODE] = 26, [P_RSYNC] = 27, [P_ALGO] = 81,
    [P_TEMPO] = 106, [P_NDIV] = 28, [P_VEL] = 29, [P_NLEN] = 30, [P_SPIN] = 31,
    [P_VIEW] = 85, [P_OCT] = 86,
    [P_H1] = 102, [P_H1 + 1] = 103, [P_H1 + 2] = 104, [P_H1 + 3] = 105,
    [P_H1 + 4] = 116, [P_H1 + 5] = 117, [P_H1 + 6] = 118, [P_H1 + 7] = 119,
    [P_H1 + 8] = 87, [P_H1 + 9] = 88, [P_H1 + 10] = 89, [P_H1 + 11] = 90,
    [P_H1 + 12] = 92, [P_H1 + 13] = 93, [P_H1 + 14] = 94, [P_H1 + 15] = 95,
    [P_LINES] = 9,                               /* (undefined) */
    [P_DMIX] = 12, [P_DTIME] = 13, [P_DFB] = 3, [P_DTONE] = 107,   /* (effect controls 1, 2; undefined) */
    [P_DMODE] = 70, [P_DSYNC] = 71,              /* (sound controllers 1, 2: free here) */
};
#define CC_HOLD 64
#define CC_FREEZE 80
#define CC_SEARCH 83
#define CC_COEF0 108             /* A; + i for the i-th coefficient */
#define NCOEF 8u                 /* coefficients an algorithm may have (STRANGE: 5) */
#define K_COEF 0x80u             /* a page's knob on coefficient i: K_COEF + i */
#define NONE 0xFFu

static uint32_t prm_from_cc(uint32_t id, uint32_t v)   /* 0..127 -> the parameter's range (rounded) */
{
    uint32_t span = (uint32_t)(PRM[id].max - PRM[id].min);
    return PRM[id].min + (v * span + 63u) / 127u;
}

static uint32_t prm_to_cc(uint32_t id)           /* the parameter -> 0..127 (rounded) */
{
    uint32_t span = (uint32_t)(PRM[id].max - PRM[id].min);
    return span ? ((uint32_t)(prm[id] - PRM[id].min) * 127u + span / 2u) / span : 0u;
}

static const char *const PAGE_NAME[NPAGES] = {"HOME", "EDIT", "EDIT 2", "SCALE", "ENVELOPE", "LFO DRIFT", "FX",
                                              "DELAY", "DELAY 2", "CLOCK", "MIDI", "NOTES OUT", "OUTPUT", "DISPLAY", "WAVE"};
static const uint8_t PAGE_KNOB[NPAGES][4] = {
    {P_RATE, P_RANGE, P_DEPTH, P_LEVEL},
    {K_COEF + 0, K_COEF + 1, K_COEF + 2, K_COEF + 3},
    {K_COEF + 4, NONE, NONE, NONE},
    {P_QUANT, P_SCALE, P_ROOT, P_SNAP},
    {P_ATK, P_REL, P_FADE, P_GLIDE},
    {P_LRATE, P_LDEPTH, P_LTARGET, P_LSHAPE},
    {P_RVMIX, P_RVSIZE, P_SPREAD, P_RVDAMP},
    {P_DMIX, P_DTIME, P_DFB, P_DTONE},
    {P_DMODE, P_DSYNC, NONE, NONE},
    {P_CLKSRC, P_TEMPO, P_RMODE, P_NDIV},
    {P_MCHAN, P_OUTCH, P_MSEND, NONE},
    {P_VEL, P_NLEN, P_TRSIN, P_CLKOUT},
    {P_OUTPUT, P_SCROUT, P_MAXV, NONE},
    {P_VIEW, P_SPIN, P_LINES, NONE},
    {P_H1, P_H1 + 1, P_H1 + 2, P_H1 + 3}};       /* (WAVE: the window of four, wave_win) */

static uint8_t wave_win;                         /* WAVE: the four harmonics the knobs set, 4 x wave_win + 1 .. + 4 */

/* a page's knob k; HOME's KNOB 1 is the division in SYNC; WAVE's the window SELECT moves */
static uint32_t page_knob(uint32_t p, uint32_t k)
{
    uint32_t id = PAGE_KNOB[p % NPAGES][k & 3u];
    if (id >= K_COEF && id != NONE && id - K_COEF >= attr_ncoef(prm[P_ALGO]))
        return NONE;                             /* (EDIT: the algorithm's own coefficients, LOGISTIC's one) */
    if (p == PG_WAVE)
        return P_H1 + 4u * (wave_win & 3u) + (k & 3u);
    if (id == P_DTIME && prm[P_DSYNC])           /* (DELAY's TIME in SYNC: the division, FREE below the first) */
        return P_DSYNC;
    return id == P_RATE && prm[P_RMODE] ? P_RSYNC : id;
}

/* what is not built yet (docs/SPEC.md milestones): the screen says SOON next to it rather than pretend */
static int prm_soon(uint32_t id)
{
    (void)id;                                    /* (nothing now: every setting is built) */
    return 0;
}

static void prm_defaults(void)
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        prm[i] = PRM[i].def;
}

static void prm_check(uint32_t from, uint32_t to)   /* every value within its range (a loaded record, a bug) */
{
    uint32_t i;
    for (i = from; i < to && i < NPRM; i++)
        if (prm[i] < PRM[i].min || prm[i] > PRM[i].max)
            prm[i] = PRM[i].def;
}

/* ---- the values as the screen shows them (main loop, integers only) ---- */
static const uint16_t EXP2_100[100] = {     /* 2^(k / 100) x 32768 (rounded) */
    32768, 32996, 33225, 33457, 33689, 33924, 34160, 34397, 34636, 34877, 35120, 35364, 35610, 35858, 36107, 36358,
    36611, 36866, 37122, 37381, 37641, 37902, 38166, 38431, 38699, 38968, 39239, 39512, 39787, 40063, 40342, 40623,
    40905, 41190, 41476, 41765, 42055, 42348, 42642, 42939, 43238, 43538, 43841, 44146, 44453, 44762, 45074, 45387,
    45703, 46021, 46341, 46663, 46988, 47315, 47644, 47975, 48309, 48645, 48983, 49324, 49667, 50012, 50360, 50711,
    51063, 51419, 51776, 52136, 52499, 52864, 53232, 53602, 53975, 54350, 54728, 55109, 55492, 55878, 56267, 56658,
    57052, 57449, 57849, 58251, 58656, 59064, 59475, 59889, 60305, 60725, 61147, 61573, 62001, 62432, 62866, 63304,
    63744, 64187, 64634, 65083};

static uint32_t exp2_q(uint32_t x100, uint32_t base)   /* base x 2^(x100 / 100) (integers) */
{
    uint32_t oct = x100 / 100u, v = base;
    v = (uint32_t)(((uint64_t)v * EXP2_100[x100 % 100u]) >> 15);
    while (oct--)
        v <<= 1;
    return v;
}

/* the exponential ranges, shown and used alike (sound.c computes the same curves in float):
 * RATE 0.5 x 1000^(v/100) steps/s (log2 1000 = 9.966); ATTACK 1 ms x 5000^(v/100) (12.288); RELEASE 1 ms x
 * 10000^(v/100) (13.288); LFO RATE 0.01 Hz x 500^(v/100) (8.966); GLIDE 2 s x (v/100)^2 */
static uint32_t rate_mhz(uint32_t v) { return exp2_q(v * 9966u / 1000u, 500u); }      /* milli-steps a second */
static uint32_t env_ms(uint32_t v, int rel) { return exp2_q(v * (rel ? 13288u : 12288u) / 1000u, 1000u) / 1000u; }
static uint32_t lrate_mhz(uint32_t v) { return exp2_q(v * 8966u / 1000u, 10u); }
static uint32_t glide_ms(uint32_t v) { return v * v / 5u; }
/* the reverb's tail and the delay's time: their octaves above the base in hundredths, shown and used alike (fx.c):
 * SIZE 0.4 s x 2^(7.23 v / 100) (0.4 .. 60 s), TIME 10 ms x 2^(6.65 v / 100) (10 ms .. 1 s, the top clamped) */
#define RVT_X100(v) (((uint32_t)(v) * 7229u + 500u) / 1000u)
#define DTIME_X100(v) (((uint32_t)(v) * 6650u + 500u) / 1000u)

/* ---- small text helpers ---- */
static char *cat(char *b, const char *s)
{
    while (*s)
        *b++ = *s++;
    *b = 0;
    return b;
}

static char *unum(char *b, uint32_t u)
{
    char t[12];
    uint32_t n = 0;
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < sizeof t);
    while (n)
        *b++ = t[--n];
    *b = 0;
    return b;
}

static char *snum(char *b, int32_t v)
{
    if (v < 0)
        *b++ = '-';
    return unum(b, v < 0 ? (uint32_t)-v : (uint32_t)v);
}

static char *fix(char *b, uint32_t v, uint32_t div, uint32_t dec)   /* v / div with dec decimals (1..3) */
{
    uint32_t p = dec == 1u ? 10u : dec == 2u ? 100u : 1000u, f = (uint32_t)(((uint64_t)v * p + div / 2u) / div);
    b = unum(b, f / p);
    *b++ = '.';
    f %= p;
    if (p >= 1000u && f < 100u)                  /* the leading zeros of the decimals: 0.045, 0.005 */
        *b++ = '0';
    if (p >= 100u && f < 10u)
        *b++ = '0';
    return unum(b, f);
}

static char *ms_text(char *b, uint32_t ms)       /* "12 ms", "1.25 s" */
{
    if (ms < 1000u)
        return cat(unum(b, ms), " MS");
    return cat(fix(b, ms, 1000u, ms < 10000u ? 2u : 1u), " S");
}

static void prm_text(char *b, uint32_t id)       /* the value as the screen shows it */
{
    uint32_t v = prm[id];
    const prm_t *p = &PRM[id];
    switch (p->fmt) {
    case F_ENUM:
        cat(b, p->names[v <= p->max ? v : 0]);
        break;
    case F_RATE: {
        uint32_t m = rate_mhz(v);
        cat(m < 10000u ? fix(b, m, 1000u, 2u) : m < 100000u ? fix(b, m, 1000u, 1u) : unum(b, (m + 500u) / 1000u), "/S");
        break;
    }
    case F_SEMI:
        cat(unum(b, v), " ST");
        break;
    case F_PCT:
        cat(unum(b, v), "%");
        break;
    case F_MS:
        ms_text(b, env_ms(v, id == P_REL));
        break;
    case F_GLIDE:
        if (!v)
            cat(b, "OFF");
        else
            ms_text(b, glide_ms(v));
        break;
    case F_LRATE: {
        uint32_t m = lrate_mhz(v);
        cat(m < 1000u ? fix(b, m, 1000u, 3u) : fix(b, m, 1000u, 2u), " HZ");
        break;
    }
    case F_TARGET:                               /* the coefficient's own name; one the algorithm lacks: NONE */
        cat(b, v >= 5u ? "ALL" : attr_drifts(prm[P_ALGO], v) ? attr_coef_name(prm[P_ALGO], v) : "NONE");
        break;
    case F_BPM:
        cat(unum(b, v), " BPM");
        break;
    case F_MCH:
        if (!v)
            cat(b, "OMNI");
        else
            unum(b, v);
        break;
    case F_CH:
        unum(b, v + 1u);
        break;
    case F_VEL:
        if (!v)
            cat(b, "FROM Y");
        else
            unum(b, v);
        break;
    case F_VIEW:                                 /* (a flat algorithm: 1D, 2D, whatever VIEW holds) */
        cat(b, view_name());
        break;
    case F_RVT:                                  /* the reverb's tail, to -60 dB: 0.4 s x 150^(v/100) */
        ms_text(b, exp2_q(RVT_X100(v), 400u));
        break;
    case F_DTIME:                                /* the delay: 10 ms x 100^(v/100) */
        ms_text(b, exp2_q(DTIME_X100(v), 1000u) / 100u);   /* (in 1/100 ms: the base's rounding small) */
        break;
    case F_OCTN:
        snum(b, (int32_t)v - 3);
        break;
    default:
        unum(b, v);
    }
}
