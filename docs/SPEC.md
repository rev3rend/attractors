# Attractors: specification

## What it is

Attractors is a generative oscillator-bank synthesizer for the M-VAVE FM-1, after the algorithms of J. C. Sprott's
*Strange Attractors: Creating Patterns in Chaos* (1993). A strange attractor is iterated step by step; each new state
(x, y, z, and w in four dimensions) becomes a set of sine pitches, written into a ring of oscillators like the
`phasor~`-indexed `oscbank~` in the author's Max patch `07strange3_draw_oscillator.maxpat` (with `strange.js`), so
the attractor's recent history keeps sounding as a chaotic cloud that fades with age. A held key sets the pitch the
cloud is centred on and gates it; the screen draws the system as it unfolds (a rotating 3D trail, or flat
projections); a SEARCH button finds new chaotic attractors (Sprott's Lyapunov test); the attractor also plays MIDI
notes out. Version 1 starts with the patch's algorithm; the book's other systems (polynomial maps A–P, flows Q–X,
special cases Y–^, and named classics) come as further ALGORITHM choices once the core runs. Accessibility and USB
audio follow the author's other FM-1 firmwares (Blue Vocoder, Wavegrains, Percolator, Solinaesque, Looching 2026):
the FM-1 Screen Reader, a synthaccess MIDItoSpeech file, USB audio out and the 1-bit screen stream for
`fm1.screen~` ([fm1screen](https://github.com/rev3rend/fm1screen)).

Sources: `../sources/algocomp/strange.js`, `../sources/algocomp/07strange3_draw_oscillator.maxpat`,
`../sources/sabook.pdf` (Appendix E: the equations of every case; Appendix F: dictionaries of codes).

## Controls

Pages: HOME (the view), EDIT, SCL, ENV, LFO, FX, GLO, and the SAVE screen. On every page KNOB 1..4 set the page's four
values (shown in the bottom row); SELECT moves between the pages in that order.

| Control | What it does |
| --- | --- |
| 27 keys (F3..G5) | Mono, last-note priority. A key gates the bank (attack) and sets the pitch centre of the cloud; releasing the last key releases it (unless HOLD). A new key while one is held moves the centre (GLIDE). The attractor keeps iterating and drawing with no key held. |
| OCT− / OCT+ | Octave of the keys, −3..+3 (shown in the status row). Both held 5 s: recovery (taken by the platform). |
| ARP | WAVE: the bank's waveform as 16 harmonics (see Sound); LED on while the page is open. |
| PLAY | RUN / FREEZE: freeze stops the iteration (the bank holds its current pitches, the trail stops); again resumes. LED on while running. A MIDI Start / Continue / Stop does the same when following a clock. |
| REC | SEARCH: finds a new chaotic attractor for the current algorithm (random coefficients kept only if bounded and the Lyapunov exponent is positive, as Sprott's search); the trail restarts, the coefficients show on screen ("SEARCH: FOUND", or "NONE FOUND" after the try limit). The result can be saved as a preset. SPROTT: random codes of the type set (A..Y each, as his searches), as many a frame as a budget allows (most run away in a few steps). A preset or ALGORITHM stops a SEARCH that is running. |
| SEQ | HOLD on/off: the last key keeps sounding after release; off releases it. LED on while held (as the other firmwares' note hold). MIDI notes out are always on (until 2026-12-26 SEQ switched them). |
| HOME | The HOME page; pressed again on HOME, cycles the view 3D → XY → XZ → YZ → 3D. A 1D or 2D algorithm has one flat view (its x and y), so HOME again only says "2D: ONE FLAT VIEW". |
| EDIT | The coefficients page: KNOB 1..4 = the algorithm's first four (A..D; R; SIGMA, RHO, BETA, DT), each in its own range and step; SELECT on this page pages to EDIT 2 (STRANGE's E, L, the equations). SPROTT: TYPE (the code's first letter: a code of that type, all 0, and SEARCH starts), AT (which coefficient, 1..M), VALUE (that coefficient's character, ! .. ~: −4.4..+4.9), DT (the flows' step; a map: "-"); EDIT 2 shows the type in words and the whole code, AT's character selected. |
| SCL | The scale page: QUANTIZE (OFF / ON), SCALE (CHROMATIC, MAJOR, MINOR, DORIAN, PENTA MAJ, PENTA MIN, WHOLE TONE, HARM MINOR, OCTAVES, FIFTHS), ROOT (C..B; default: follows the key), MIDI SNAP (MIDI notes always on semitones: fixed on). |
| ENV | ATTACK (1 ms..5 s), RELEASE (1 ms..10 s), AGE FADE (how much older states drop in level: 0 % flat .. 100 % steep), GLIDE (0..2 s, per oscillator, and for the centre). |
| LFO | Coefficient drift: RATE (0.01..5 Hz), DEPTH (0..100 %: up to ± an eighth of the coefficient's range, STRANGE's ±0.5), TARGET (a coefficient by the algorithm's name, ALL; NONE for one it lacks), SHAPE (SINE, TRIANGLE, RANDOM). The attractor morphs slowly. |
| FX | REVERB (0..100 % mix), SIZE (the tail, 400 ms..60 s), SPREAD (0..100 %: axis panning, x left, y centre, z right, w spread), DAMP (0..100 %). FX again: **DELAY**: MIX (0..100 %), TIME (10 ms..1 s; in SYNC the division), FEEDBACK (0..95 %), TONE (0..100 %: dark..open); again: **DELAY 2**: DLY MODE (STEREO / PING-PONG), DLY SYNC (FREE, or 1/2..1/32T of TEMPO or the MIDI clock followed); again: FX. |
| GLO | Global pages (GLO again moves on): **CLOCK**: SOURCE (INTERNAL / EXTERNAL / AUTO), TEMPO (40..240 BPM), RATE MODE (FREE / SYNC), NOTE DIV (a note every 1..64 steps); **MIDI**: CHANNEL (OMNI, 1..16 in), OUT CH (1..16), SEND (NOTES / NRPN / BOTH: what the positions send; see MIDI) (OUT AXES and CC OUT retired 2026-12-26: every axis and every CC always); **NOTES OUT**: VELOCITY (1..127 or FROM Y), LENGTH (10..100 % of the note's interval), TRS IN (on/off), CLOCK OUT (on/off); **OUTPUT**: OUTPUT (INTERNAL / USB / BOTH), SCREEN OUT (off / on, USB only), MAX VOICES (the oscillator cap; see Sound); **DISPLAY**: VIEW (3D / XY / XZ / YZ; 1D or 2D on a flat algorithm), 3D SPIN (the 3D view's rotation; moved here from OUTPUT 2026-12-26), LINES (LINEAR / SPLINE / CUBIC / QUARTIC: how the trail's states are joined; SPLINE by default). |
| SAVE | Tap: the preset SAVE screen (PRESETS picks the slot, SAVE again stores, any other button cancels); held 1 s: store the settings (SAVED / SAVE FAILED). |
| ALGORITHM | Picks the algorithm: STRANGE, LOGISTIC, HENON, LORENZ, DE JONG, CLIFFORD, ROSSLER, THOMAS, SPROTT (his codes). Its own coefficients at their classic values, the sound's other settings kept, no preset; the trail restarts; CC 81. |
| PRESETS | Picks a preset (factory, then user 1..32); recalled at once (EDITED shown after a change). |
| SELECT | Moves between the pages (and the sub-pages of EDIT and GLO); on WAVE it first moves the window of four harmonics (H1-H4 .. H13-H16), past its ends the page. |
| KNOB 1..4 | The page's four values. HOME: RATE (0.5..500 steps/s free, default 12; or a division in SYNC), RANGE (1..72 semitones of span around the centre), DEPTH (the history length: states remembered, 1..the cap), LEVEL (0..100 %). |
| MASTER | Output volume (the platform's): a square taper read to 16 bits, the level gliding to it (~6 ms, a ramp across each block: no zipper as it turns, no click when its reading drifts; 8 bits and stepped until 2026-12-26). |

MIDI in plays the same: notes as the keys, CCs as the knobs, Program Change as PRESETS, clock and Start / Stop as
described under Timing.

## Screens

All screens: dark background (black), one theme colour for the trail, values, bars and the algorithm's name, dimmer
shades for older trail segments and inactive labels. The theme colour is the algorithm's own hue, so which one plays
shows at a glance: STRANGE aqua (the CHAOS palette's cyan-green), LOGISTIC yellow, HENON orange, LORENZ blue, DE JONG
red, CLIFFORD pink, ROSSLER violet, THOMAS lime, SPROTT sky blue. It changes with ALGORITHM, a preset, CC 81 or a
loaded record, and so does SCREEN OUT's foreground colour (the 1-bit stream's word 9: the theme colour), each hue
light enough to count as lit there. Top status row: the algorithm, the preset (EDITED), the octave, HOLD,
FREEZE, CLK, the sines sounding, CPU %; a message (2 s) takes the whole top bar. Bottom row: the page's four values with names and short bars. Everything readable as text by the screen
reader, and high-contrast for the 1-bit screen stream (a pixel is lit when it is a fifth of the way to white).

### HOME (the view)

The middle of the screen (240 × 160) draws the attractor's last 128 states as a connected line (as the patch's
`lineto`), the DEPTH states still sounding in the theme colour and brighter, the older ones dimmer, fading with age,
the newest state a small white square. Views: **3D** (slowly
auto-rotating projection, like `jit.gl.handle @auto_rotate 1`), **XY**, **XZ**, **YZ** (flat projections, no
rotation). A 1D or 2D algorithm (LOGISTIC, HENON, DE JONG, CLIFFORD; SPROTT's types A..H and the special cases
Y..^) is drawn flat whatever VIEW and 3D SPIN say: x across, y up, no turn and no tilt, and the corner says 1D or 2D
(a 1D map's y is the x before it). LINES (GLO: DISPLAY) joins the states: **LINEAR** straight lines (as the patch);
**SPLINE** a Catmull-Rom spline through every state; **CUBIC** a uniform cubic B-spline and **QUARTIC** a uniform
quartic B-spline near them (each smoother, the corners rounded off, passing through no state). A curve has up to 6
pieces between two states (one every 3 px; ~770 points at most), each coloured as the state it is nearest; computed
once a frame with the projection. The view auto-scales to the attractor's running extent. The view name in a corner. The view area redraws
every frame it changes (at the SPI's pace, ~15–20 frames/s); the rows only when their values change.

### EDIT, EDIT 2

EDIT: A..D (STRANGE, −2.000..+2.000, 0.01 a detent) with bars from the middle, the small view. EDIT 2 (EDIT
again): E, the Lyapunov exponent L of the current coefficients (measured once they rest 0.3 s: "0.308 CHAOTIC",
"NOT CHAOTIC", "NOT BOUNDED"), the equations written out.

### SCL, ENV, LFO, FX, GLO

Each: its four values with names and bars (SOON beside what is not built yet), a two-line explanation in the footer,
and a small live view (88 × 88, the current view) on the right: the attractor keeps drawing. (Later, if wanted: SCL's
notes on a keyboard strip, ENV's curve, LFO's wave, GLO's incoming tempo.)

### SAVE

The slot list (user 1..32: name or EMPTY), the selected slot highlighted; SAVE stores, anything else cancels.
Presets are named by their algorithm and a number (e.g. STRANGE 07) in v1.

### SEARCH feedback

"SEARCHING..." on the view and in the top bar, then "FOUND L=0.304" or "NONE FOUND" (after 400 candidates, one a
frame) in the top bar. A found attractor has no preset ("-") until it is saved.

## Sound

- **The oscillator bank:** a ring of DEPTH slots; each slot holds one past state and one sine per axis (3 for 3D
  algorithms, 4 for 4D, 1 or 2 for 1D / 2D maps). Each step writes the new state into the next slot (the oldest is
  replaced), as the patch's `phasor~` index into `oscbank~`. Phase-continuous sines from a table (Q15 fixed point),
  per-slot frequency glide (GLIDE) and amplitude smoothing (as `oscbank~`'s smoothing arguments) so replacing a slot
  never clicks: the newest state fades in over its first 3 ms and, the ring full, the oldest out over its last 3 ms,
  silent when the next step takes its slot (both shorter when a step is shorter than ~6 ms; DEPTH 1, a single sine
  that only changes pitch, unfaded); AGE FADE follows a state's age within the step as well, not a notch a step.
  Until 2026-12-26 the reused slot jumped to its new pitch and to full level within a block (0.7 ms): at high RATEs
  a rippling buzz with louder clicks among it (LORENZ, 126/s, DEPTH 64: over 3 kHz -57 dB, now -70 dB). The sum is
  kept 4 bits finer than a sample and rounded once after the envelope (192 sines rounded each: a hiss ~60 dB under
  the sound; now ~76 dB).
- **How many sines:** to be measured. Estimate: ~8–12 instructions a sine a sample; with USB audio, the screen stream
  and the UI, about **150–250 sines at 44.1 kHz** (the patch's 3 × 500 does not fit). The cap (`MAX VOICES`) is a
  compile-time maximum (start: 192 = 3 × 64) found by measurement on the unit (`audio_cpu_q8`) and in the emulator,
  with load shedding: the CPU looked at every 200 ms; above 80 % the effective depth drops by an eighth (4 states
  stay), below 65 % it comes back one state at a time until DEPTH; meanwhile the OSCS count (the oscillators sounding) is in the accent. Any
  change of the depth (DEPTH, MAX VOICES, shedding) goes one state at a time, the oldest faded out over 4 blocks
  (~3 ms) first; a step that comes first takes it instead (that step's state is not added: at high RATEs a step
  falls within every fade).
- **The wavetable:** every sine is read from one table of 16 384 entries (Q15, 32 KB of pool, on-chip SRAM), the
  phase's top 14 bits, no interpolation: the truncation's spurs lie ~84 dB under each sine (1 024 entries until
  2026-12-25: ~60 dB). Filled with a sine at power-on; milestone 10 lets it hold any harmonic mix.
- **Pitch:** each axis value is mapped from the attractor's range (auto-tracked running extent; −2..+2 for
  STRANGE as in the patch's `scale -2. 2. 40 100`) to ±RANGE/2 semitones around the centre (the held key, +OCT),
  continuously (as `mtof`), or quantized to SCALE when QUANTIZE is on. Range clamp: 20 Hz..16 kHz.
- **Level:** each sine's amplitude = LEVEL × the envelope × the age weight (AGE FADE) × 1/√(sines sounding), the sum
  soft-clipped. **Envelope:** one gate for the whole bank (ATTACK / RELEASE, asymptotic); no key and no HOLD: silent
  (the attractor still runs and draws).
- **Stereo:** SPREAD pans the axes (x left, y centre, z right; w and 1D/2D spread across), equal power (an axis is
  as loud at the side as in the middle; the middle a half each). Then the effects (`fx.c`), after the envelope and
  before MASTER (built 2026-12-26, milestone 13), the delay first:
  - **Delay** (FX again), after Solinaesque's: a stereo echo of up to 1 s, int16 lines at a quarter of the level
    (2 × 44 112 samples, 176 KB of pool), the DC kept out of them; TIME 10 ms × 100^(v/100) (gliding ~110 ms, no
    click), or with DLY SYNC a division of a quarter (TEMPO, or the MIDI clock's measured tick while it is followed;
    a division longer than the line halves until it fits); FEEDBACK 0..95 %, a one-pole low-pass in the loop (TONE),
    MIX added to the dry (smoothed ~30 ms). PING-PONG: both sides in on the left, each repeat crossing. MIX 0: off,
    costing nothing; turned on, it reads only what it has written since (no old sound, no clear). Tails end in exact
    silence (int16 truncation). Off by default. A preset keeps the six settings (each as its value + 1 in the slot's
    bytes after the sound settings: a slot from before reads the delay off).
  - **Reverb** (FX): the author's four-line FDN (Solinaesque, Blue Vocoder) behind two allpasses, lines of 45..75 ms
    (int16 since 2026-12-26: 21 KB of pool); SIZE is the tail to -60 dB, 0.4 s × 2^(7.23 v/100): 400 ms .. 60 s,
    shown in seconds (until 2026-12-26 0.5 .. 10 s); past 5 s the input is scaled by sqrt((1 − g²)/(1 − g5²)), so a
    held drone does not pile up (+4 dB in a 60 s tail against a 3 s one, +15 unscaled). DAMP darkens the tail, REVERB
    adds 0..0.35 of the wet to the dry, smoothed (~30 ms, no click). Off by default (REVERB 0 %); after it is turned
    off it runs on until its lines are silent (2 × the tail + 2 s, up to ~2 min), then costs nothing.
  `app_audio_stop` cuts both.
- **The algorithm (v1): STRANGE**, from `strange.js`: X' = sin(A·y) − z·cos(B·x), Y' = z·sin(C·x) − cos(D·y),
  Z' = E·sin(x); coefficients A..E in −2..+2; starts at (0, 0, 0). Iterated in fixed point or with the FPU
  (`FM1_FPU`), at control rate, never in the per-sample loop.
- **The classics** (built 2026-12-26, `attr.c` ALG[]; ids appended, stored):

  | Algorithm | Equations | Coefficients (range; default) | Axes, window |
  | --- | --- | --- | --- |
  | LOGISTIC | x' = R x (1 − x) | R 2.8..4.0; 3.7 | 1 sine (centred); x 0..1; the view's y is the x before (its parabola) |
  | HENON | x' = 1 − A x² + y, y' = B x | A 0..1.5; 1.4, B −0.5..0.5; 0.3 | 2 (x left, y right); x ±1.4, y ±0.42 |
  | LORENZ (a flow) | dx = σ(y − x), dy = x(ρ − z) − y, dz = xy − βz | SIGMA 1..30; 10, RHO 1..100; 28, BETA 0.1..10; 2.67, DT 0.001..0.030; 0.010 | 3; x ±20, y ±25, z 2..48 |
  | DE JONG | x' = sin(Ay) − cos(Bx), y' = sin(Cx) − cos(Dy) | A..D −3..+3; 1.4, −2.3, 2.4, −2.1 | 2; ±2 |
  | CLIFFORD | x' = sin(Ay) + C cos(Ax), y' = sin(Bx) + D cos(By) | A, B −3..+3; C, D −2..+2; −1.4, 1.6, 1.0, 0.7 | 2; ±2 |
  | ROSSLER (a flow) | dx = −y − z, dy = x + Ay, dz = B + z(x − C) | A 0..0.5; 0.2, B 0..1; 0.2, C 1..20; 5.7, DT 0.005..0.100; 0.050 | 3; x −11..13, y −14..10, z −10..30 (z rests near 0 and spikes) |
  | THOMAS (a flow) | dx = sin y − Bx, dy = sin z − By, dz = sin x − Bz | B 0..0.4; 0.18, DT 0.02..0.60; 0.20 | 3; ±5 |

  - Each axis is scaled into a window of −2..+2 (STRANGE's, the patch's) before the pitch, the trail and VELOCITY
    FROM Y see it; values beyond extrapolate (LORENZ at RHO 46 reaches 4). Fixed per algorithm (the open question on
    auto-ranging: decided fixed, from each system's classic extent).
  - A flow (LORENZ, ROSSLER, THOMAS) takes one midpoint (RK2) step of DT a step: its pitches glide along the curve
    (a step moves 0.6..1.5 % of the window, a map's up to 90 %); DT is how fast. Each starts where it is heard at
    once: LOGISTIC at 0.2 (0 is a fixed point), LORENZ on its wings (−8, 8, 27), ROSSLER and THOMAS on their
    attractors.
  - SEARCH draws each coefficient in its own search range (a flow keeps its DT; ROSSLER A 0.1..0.38, B 0.1..0.4,
    C 4..14: ~80 % chaotic; THOMAS B 0.08..0.21: ~65 %); chaotic enough: L >= 0.05 bits a step for the maps, 0.003
    for the flows, each measured at its own fixed DT (LORENZ 0.01, ROSSLER 0.05, THOMAS 0.1: 1200 steps cover
    several turns) with its shadow 100 x farther (float rounding at values of 20).
- **SPROTT** (built 2026-12-26, `sprott.c`): the systems of Sprott's book by their codes. The first character is the
  type, each one after it a coefficient, (character − 'M') / 10 (his Table 2-1: A..Y −1.2..+1.2; any printable
  character −4.4..+4.9). The types offered (his Appendix E; a code is at most 61 characters, 64 bytes stored):

  | Type | What | Coefficients |
  | --- | --- | --- |
  | A..D | 1D polynomial maps, order 2..5 (the view's y: the x before) | 3..6 |
  | E..H | 2D maps, order 2..5 | 12, 20, 30, 42 |
  | I, J | 3D maps, order 2, 3 | 30, 60 |
  | M | a 4D map, order 2 (x, y, z heard) | 60 |
  | Q, R | 3D polynomial flows, order 2, 3: x += DT × the polynomial (Euler, as the book; DT 0.1 his) | 30, 60 |
  | U | a 4D flow, order 2 | 60 |
  | Y | x' = a1 + a2 x + a3 y + a4 \|x\| + a5 \|y\|, y' alike | 10 |
  | Z | BASIC's AND and OR of rounded products | 14 |
  | [ | powers: a4 \|x\|^a5 ... | 14 |
  | \ | sines: a4 sin(a5 x + a6) ... | 18 |
  | ] | a web: a kick, then a turn of 2π / (13 + 10 a6) | 6 |
  | ^ | a forced oscillator (a flow; z the forcing's phase) | 9 |

  Not offered: K, L, N..P, S, T, V..X (105..504 coefficients). The polynomial terms are in his order (PROG08's
  loops). His shorthand (a digit after a character repeats it; a digit right after that one is a coefficient) is
  read for the factory presets; codes are kept expanded. Each code is heard in its own window: the extent of 1200
  steps after 300, measured when the code changes (as his program resizes its screen), and the ISR's copy widens
  when the orbit steps outside it (some codes wander out now and then), so a pitch never leaves RANGE. L: maps
  chaotic enough at 0.01 bits a step, flows 0.003 a step of 0.1. Checked against a Python model of Appendix E: 228
  of the book's codes give his L; the firmware's L for Tinkerbell, Lozi, the gingerbread man, Chirikov, Lorenz,
  Duffing and Henon within 25 % of the model's (1200 steps in float). SEARCH (random A..Y codes of the type, a
  budget of 100 000 terms a frame): found for every type within its 400 frames in the tests (I in ~14, U ~33).

## Timing and sequencing

- **RATE** sets steps of the attractor: FREE 0.5..500 steps/s (the patch's `qmetro 2` is ~500), or SYNC to a
  division of the tempo (4 bars .. 1/64, dotted, triplets). Counted in samples in the audio ISR's block loop
  (sample-accurate), the heavy math outside the per-sample loop.
- **Clock:** INTERNAL (TEMPO), EXTERNAL (MIDI clock in, USB or TRS; waits for it), AUTO (default: follows a clock while
  it comes, internal 0.5 s after it stops), as Blue Vocoder.
- **The positions out, always** (2026-12-26; before, SEQ switched them): every NOTE DIV steps, the NRPNs whenever
  the attractor runs (not when frozen), the notes only while the sound's gate is open (a key held, or HOLD); every
  axis the algorithm has (1D: x; 2D: x, y; 3D, and SPROTT's 4D: x, y, z), as
  SEND says: **NOTES** (default) x as a note on OUT CH, y and z on the next channels (always on semitones, the scale
  when QUANTIZE is on); **NRPN** each axis as a 14-bit NRPN on OUT CH, the raw position at full resolution: CC 99 0
  once, then per axis CC 98 (0 x, 1 y, 2 z), CC 6 (MSB), CC 38 (LSB), the window heard (−2..+2) onto 0..16383, 8192
  its middle; **BOTH** the NRPNs, then the notes. For the notes: velocity fixed or from y (Sprott 3.9 used y for duration); length LENGTH % of
  the note interval, as `makenote` (defaults velocity 60, length 50 %). Nothing held: no notes (the attractor still
  runs and draws). A note-off for every note-on: on release, freeze, channel change, preset change and
  `app_audio_stop`.
- No step sequencer, patterns or songs.

## What is stored

- **Settings** (one record): every GLO value, the last page and view, HOLD, the current sound (as a preset) with its
  harmonics.
- **Presets** (one record: 32 user slots × ~96 bytes): algorithm, coefficients, RATE (mode, value), RANGE, DEPTH,
  LEVEL, SCL, ENV, LFO and FX values, view. A slot written by an older version keeps its new fields at their defaults;
  damaged values clamp to their ranges.
- **Factory presets** in flash (33): F01..F16 STRANGE attractors chosen with the search (a build-time tool);
  F17..F20 LOGISTIC (R 3.5: a loop of 4 at DEPTH 1; 3.83: the window of 3; 3.7 with the LFO sweeping R 3.55..3.85
  in ~30 s, a loop of 8 to chaos to the 3 and back; 3.99), F21..F24 HENON (1.4/0.3; 1.08/0.3; 1.0/0.4; 1.3/0.3: a
  loop of 7 at DEPTH 1), F25..F27 LORENZ (the classic; 16/45.92/4 faster; the classic slow and wide, DT 0.004),
  F28..F30 DE JONG, F31..F33 CLIFFORD (well-known sets), F34..F36 ROSSLER (the classic 0.2/0.2/5.7; C 9; the wide
  0.1/0.1/14), F37..F38 THOMAS (B 0.18; 0.07, the slow wander between cells), F39..F60 SPROTT (from his book: the
  strongest of each type in his selection, E F G H I J M Q R U Y Z [ ], and his special cases Tinkerbell, Lorenz,
  Lozi, the gingerbread man, Chirikov, Duffing's two-well oscillator, Birkhoff's bagel). Program Change: 0..95 the
  factory ones (60 now), 96..127 the user slots U01..U32, fixed as the factory list grows (they followed the factory
  ones before).
- **SPROTT's codes** (one record, slot 2: the settings' code and each user slot's, 64 bytes each; written only when
  one changes). Not a code (none yet, another app's, damaged): ALGORITHM's default (F39's).
- Records under the app's `APP_ID`, through `store.c`.

## MIDI

- **In** (USB and TRS; TRS can be switched off in GLO): notes on CHANNEL (OMNI default) as the keys; CCs as the knobs
  (the same numbers as out); Program Change: preset; clock, Start, Stop, Continue.
- **Out** (USB): the attractor's positions as notes, NRPNs or both (above); every knob or setting change as its CC,
  always (the accessibility map; CC OUT, a switch until 2026-12-26); clock out when INTERNAL (on/off in GLO). The out
  ring holds 64 events: BOTH on a 3D algorithm is 16 a step sent (NRPN 10, 3 notes, 3 offs), so RATE 500 at NOTE DIV
  1 is ~8 000 events a second (to see on the unit whether USB keeps up; a full ring drops events).
- **Accessibility** (built 2026-12-26, milestone 8): the FM-1 Screen Reader (Charles Vestal's protocol, version 1;
  `sr.c` as Percolator's and Wavegrains', `speak.c` written for these screens): answers its HELLO over USB-MIDI
  SysEx, silent until then (a DAW on the port sees no bytes), gone after 5 s without one. It says, in full words (no
  abbreviations or symbols: "126/S" is "126 steps per second", "H5-H8" "harmonics 5 to 8", "A#4" "A sharp 4"):
  - on HELLO and on WHERE, the whole screen: the page and its values, then the algorithm, the preset (edited), the
    octave, hold, run or frozen, a followed clock, the oscillators sounding, the note playing, the C P U;
  - a page when it opens (after 200 ms on it): its name and four values; HOME with its view; EDIT 2 with E, the
    Lyapunov exponent and the equations in words, at once, in parts; WAVE with its window and the other harmonics
    that sound ("also harmonic 1 100 percent");
  - every message of the top bar once it settles (a knob's value, HOLD, RUN / FREEZE, SEARCH's result, a preset
    loaded, saved, cancelled); a failure ("save failed") at once and heard whole (KEEP); a message that comes with a
    page change (leaving SAVE) before the page;
  - HOME on HOME: the view; EDIT 2: the Lyapunov exponent once measured; SAVE: the screen, its controls, the slot as
    PRESETS moves it.
  And a synthaccess MIDItoSpeech file (`docs/synthaccess/Attractors.json`, its README beside it), generated by
  `tools/gen_synthaccess.c` from the firmware's tables (every CC value through the same mapping as a CC in, in the
  screen reader's words) and kept current by `tests/synthaccess_check.py` in the test run.

## USB audio

Built 2026-12-25 from Wavegrains' platform (`usb.c`, `audio.c`, `lcd.c`, `scrout.c`, the nested isochronous
service in `main.c`; FELUCCA_UAC 1, FELUCCA_UAC_CH 4, FELUCCA_SCROUT_BITS 1):
- The FM-1 as a class-compliant 4-channel USB audio source (UAC1, 44.1 kHz, 16 bit; the MIDI port as before), USB
  product name "Attractors FM-1" (the installers find "FM-1" in it). Channels 1–2: the sound after the reverb and
  before MASTER (the computer gets it whatever the pot does). OUTPUT (GLO, OUTPUT page): INTERNAL (the computer gets
  silence), USB (the speaker silent), BOTH (default).
- SCREEN OUT (off by default, kept by SAVE held): the 1-bit screen stream on channels 3–4 (`scrout.c`,
  `docs/SCREEN_STREAM.md`; ~24 frames a second, tear-free) for `fm1.screen~` (../fm1screen). A pixel is lit when it
  is brighter than the background by a fifth of the way to white: the text, the bars and the sounding part of the
  trail; the dim old trail does not stream. Never send channels 3–4 to a speaker.
- The OUTPUT page's footer says USB: RECORDING (!n: glitches), NOT RECORDING, or MIDI ONLY.
- The safe mode: HOME pressed within 3 s of power-on and held 0.5 s: the plain USB MIDI device (no audio function)
  until power-off, for a computer that refuses the audio device; MIDI and the update path stay.
- Messages (2 s) take the whole top bar, so none is cut.

## MIDI CCs (in, and out)

| CC | Setting | CC | Setting |
| --- | --- | --- | --- |
| 7 | LEVEL | 14 | RATE (free) |
| 5 | GLIDE | 15 | RANGE |
| 72 | RELEASE | 16 | DEPTH |
| 73 | ATTACK | 17, 18, 19 | QUANTIZE, SCALE, ROOT |
| 76, 77 | LFO RATE, DEPTH | 20 | AGE FADE |
| 21, 22 | LFO TARGET, SHAPE | 23, 24, 25 | SIZE, SPREAD, DAMP |
| 91 | REVERB | 26, 27, 28 | RATE MODE, RATE (sync), NOTE DIV |
| 12, 13 | DELAY MIX, TIME | 3, 107 | DELAY FEEDBACK, TONE |
| 70, 71 | DLY MODE, DLY SYNC | | |
| 81 | ALGORITHM | 29, 30, 31 | VELOCITY, LENGTH, 3D SPIN |
| 9 | LINES (undefined CC) | 6, 38, 98, 99 | out only: the positions' NRPNs (SEND) |
| 106 | TEMPO | 85, 86 | VIEW, OCTAVE |
| 64 | HOLD (>= 64 on) | 80 | FREEZE (>= 64 frozen) |
| 102..105 | WAVE H1..H4 | 83 | SEARCH (>= 64) |
| 116..119 | WAVE H5..H8 | 87..90 | WAVE H9..H12 |
| 92..95 | WAVE H13..H16 (effect depths 2..5, unused here) | | |
| 108..112 | coefficients 1..5, 0..127 over the algorithm's range (STRANGE's A..E: −2..+2; LORENZ's RHO 1..100; SPROTT's TYPE, AT, VALUE, DT) | | |

The instrument's settings (channels, clock source, output, TRS IN, MAX VOICES) have none. CCs in are not echoed.
Every change made on the FM-1 sends its CC, the view (HOME on HOME) and the ALGORITHM knob included
(both since 2026-12-26).

## Built: the skeleton (v0.1, 2026-12-25)

What runs (host tests, the emulator): the whole control surface; STRANGE at RATE (free or SYNC to the internal
tempo or MIDI clock, INTERNAL / EXTERNAL / AUTO), the 3D / XY / XZ / YZ trail; the oscillator bank up to 64 states x
3 sines with AGE FADE, GLIDE, SPREAD, the envelope; keys and MIDI notes (last-note priority, HOLD, OCT, CHANNEL, TRS
IN), the note-off rules; SEARCH with the Lyapunov test (the firmware's and `tools/find_strange.py`'s agree on the
test); the EDIT pages and L; SCL's scales; the LFO drift; 16 factory presets, 32 user slots, the SAVE screen, Program
Change; the settings record; MIDI notes out (then on SEQ; always on since 2026-12-26), CCs in and out, CLOCK OUT.
Since: the MASTER pot, load shedding, the reverb and equal-power SPREAD, USB audio and SCREEN OUT (milestones 2, 6,
7); the algorithm's name is STRANGE; WAVE (milestone 10); the screen reader and the synthaccess file (milestone 8);
the classics LOGISTIC, HENON, LORENZ, DE JONG, CLIFFORD, then ROSSLER and THOMAS, then SPROTT (milestone 9); the DISPLAY page (1D and 2D drawn flat, LINES), each algorithm its hue (milestone 11).

Measured on the build (not yet on a unit): image 73 KB; RAM (.data + .bss) 11 KB of 50 KB; pool 73 KB of 382 KB. The
bank's inner loop is 10 instructions a sine a sample (`fm1_alnk0_irq`: load, multiply, shift, accumulate, two adds):
Measured on the unit (2026-12-25, first install): CPU 19 % at DEPTH 16 (48 sines), 36 % at 32 (96), 70 % at 64
(192): ~0.35 % a sine on ~2 % of base, so 192 stays the top, with load shedding for the reverb and USB audio to
come. Every float on the FPU (no soft-float calls in the
disassembly). The emulator renders the default sound at ~270x real time (not a measure of the chip).
Learned: a page's rows each get their own canvas strip (text crossing a strip's edge counts as cut); the age weights
rotate at every step, so several slots of one pitch beat at the step rate (AGE FADE 0 and DEPTH 1 for a pure tone).

## Open questions

- Whether the reverb and USB audio leave DEPTH 64 room (shedding catches it; the bank at 22 kHz would buy more).
- The reverb's CPU on the unit (REVERB on vs off at DEPTH 64): shedding takes the difference out of the bank.
- Preset names beyond "algorithm + number".

- WAVE: whether a big change (a preset with other harmonics, all drawbars at once) clicks at the swap on the unit; a
  crossfade if it does (a 10 % move measured on the host: no click). Aliasing above ~1.4 kHz with many harmonics:
  the band-limited copies, if heard. Starting shapes (organ, square, saw) on PRESETS while WAVE is open, if wanted.

## Out of scope for v1

Audio input (the FM-1 has none; the USB audio input is not used), polyphony (several clouds at once), the patch's
1500 sines, typing Sprott codes letter by letter, a step sequencer, sample playback.

## Milestones

1. **Skeleton** (done, 2026-12-25; it came with most of 3–5, see "Built"): every control wired, all pages drawn,
   STRANGE with the trail, the bank sounding, notes in and out, the records; tests and emulator screenshots.
2. **The full bank, measured** (done, 2026-12-25): installed, measured (70 % at 192 sines), load shedding and the
   click-free resize; the MASTER pot.
3. **Search and presets** (built in the skeleton; to try on the unit): SEARCH's time per candidate on the chip.
4. **Pitch** (built: scales, QUANTIZE, ENV, the LFO drift; to tune by ear).
5. **Time and MIDI out** (built: SYNC, the clock, notes out, CCs, CLOCK OUT; to try with a DAW).
6. **Stereo:** SPREAD (equal power) and the reverb (built 2026-12-25; to measure on the unit).
7. **USB audio:** the sound out, then SCREEN OUT (built 2026-12-25; to try with a computer and `fm1.screen~`).
8. **Accessibility:** the screen reader and the synthaccess file (built 2026-12-26; to try with fm1-reader and
   MIDItoSpeech on the unit).
9. **More algorithms:** the classics LOGISTIC, HENON, LORENZ, DE JONG, CLIFFORD (built 2026-12-26, each with its
   search, factory presets, equations spoken; heard on the unit, installed 2026-12-26), ROSSLER and THOMAS (built
   2026-12-26), SPROTT: his codes, maps A..J and M, flows Q, R, U, the special cases Y..^ (built 2026-12-26). To hear
   on the unit: ROSSLER, THOMAS, SPROTT, and the CPU on the 60-coefficient codes.
10. **Waveforms (WAVE, after Music N's GEN10)** (built 2026-12-26, decided: ARP opens it; 0..100 % each; a CC
    each; `wave.c`; to try on the unit): the bank's table becomes any sum of harmonics, so every sine of the
    cloud is the same richer partial-set.
    - **The page (ARP):** the bank's table as one cycle, then 16 drawbars, harmonics 1..16, 0..100 % each (H1 100,
      the rest 0: a sine, the default); SELECT moves a window of four (underlined, numbered), KNOB 1..4 set those
      four; the footer shows them ("H5-H8:  0  0  40  0 %"); FILLING at the top right while a new table is computed.
      Each harmonic has its CC (see MIDI CCs), in and out. Built: two passes of 2 048 entries a frame (the peak, then
      the values): a table in 16 frames (~0.27 s at 60 frames a second; on the unit, with the bank's load, to see).
    - **GEN10:** table[i] = sum over h of a_h sin(2 pi h i / N), computed in integers from the sine table itself
      (entry (i h) mod N: no sin calls), then scaled so its peak is full scale (no clipping; the level a little under a
      sine's for many harmonics, the bank's gain left as is).
    - **Asynchronous refill, no glitch:** two tables (double buffer, 64 KB): the main loop fills the back one a slice
      a frame (16 384 x up to 16 harmonics ~ 262 k multiply-adds, a few frames), the drawbars' changes coalesced (a
      turn while it fills restarts it); when done it asks the ISR (volatile) to swap the pointer at a block boundary.
      The ISR's inner loop is unchanged (10 instructions a sine a sample). A swap changes every sine's shape at once:
      measured for clicks; if they are heard, a crossfade over one or two blocks (both tables read, ~2x the bank's
      cost for ~1.5 ms; shedding covers it).
    - **Aliasing:** harmonic h of a sine at f folds back above 22.05 kHz (h f > Nyquist): with 16 harmonics, any pitch
      above ~1.4 kHz. Band-limited copies (mip-maps: the table again with only the harmonics that fit, per octave above
      ~700 Hz, 3..4 levels at 4 096 entries each) chosen per sine per block from its increment: no cost in the inner
      loop, ~32..64 KB more pool. Measured first: the cloud's pitches mostly sit below 1 kHz.
    - **Stored:** the 16 drawbars are part of the sound: in the presets and the settings record (a new record
      version; older records load as a plain sine); the factory presets stay sines unless chosen otherwise.
    - **Tests:** the table against a direct GEN10 sum; no click at the swap; the refill never stalls a frame; the
      band-limited copies' spectra; old records load as a sine.
11. **Display** (built 2026-12-26; to see on the unit): 1D and 2D algorithms drawn flat (no turn, no tilt); LINES
    (LINEAR, SPLINE, CUBIC, QUARTIC) on a new GLO page, DISPLAY, with VIEW and 3D SPIN; each ALGORITHM its own hue,
    in SCREEN OUT's stream too. To check on the unit: the curves' cost a frame at DEPTH 64 (the view's frame rate).
12. **MIDI out and defaults** (built 2026-12-26): every axis and every CC always (OUT AXES and CC OUT retired); SEND:
    the positions as NOTES, 14-bit NRPNs or BOTH; RATE 12 steps/s by default (F01 too: the power-on sound); LINES
    SPLINE by default.
13. **Delay and a longer reverb** (built 2026-12-26): Solinaesque's stereo / ping-pong delay up to 1 s with SYNC, on
    DELAY and DELAY 2 (FX again), kept by presets; the reverb's lines int16 (room for the delay: the pool 383 of
    391 KB) and SIZE up to a 60 s tail. Measured on the unit (2026-12-26, CLIFFORD at DEPTH 64, 128 oscillators,
    the readings steady over 20 s): dry 49 %, REVERB on 57 %, DELAY on 60 %, both 60 %; no shedding. At 192
    oscillators (~70 % dry) both effects would pass the 80 % mark: shedding takes a few of the oldest states.
