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
| ARP | HOLD on/off: the last key keeps sounding after release; off releases it. LED on while held. |
| PLAY | RUN / FREEZE: freeze stops the iteration (the bank holds its current pitches, the trail stops); again resumes. LED on while running. A MIDI Start / Continue / Stop does the same when following a clock. |
| REC | SEARCH: finds a new chaotic attractor for the current algorithm (random coefficients kept only if bounded and the Lyapunov exponent is positive, as Sprott's search); the trail restarts, the coefficients show on screen ("SEARCH: FOUND", or "NONE FOUND" after the try limit). The result can be saved as a preset. |
| SEQ | MIDI NOTES out on/off (LED). |
| HOME | The HOME page; pressed again on HOME, cycles the view 3D → XY → XZ → YZ → 3D. |
| EDIT | The coefficients page: KNOB 1..4 = A..D; SELECT on this page pages to E (and more for later algorithms). |
| SCL | The scale page: QUANTIZE (OFF / ON), SCALE (CHROMATIC, MAJOR, MINOR, DORIAN, PENTA MAJ, PENTA MIN, WHOLE TONE, HARM MINOR, OCTAVES, FIFTHS), ROOT (C..B; default: follows the key), MIDI SNAP (MIDI notes always on semitones: fixed on). |
| ENV | ATTACK (1 ms..5 s), RELEASE (1 ms..10 s), AGE FADE (how much older states drop in level: 0 % flat .. 100 % steep), GLIDE (0..2 s, per oscillator, and for the centre). |
| LFO | Coefficient drift: RATE (0.01..5 Hz), DEPTH (0..±0.5 of a coefficient), TARGET (A, B, C, D, E, ALL), SHAPE (SINE, TRIANGLE, RANDOM). The attractor morphs slowly. |
| FX | REVERB (0..100 % mix), SIZE (0..100 %), SPREAD (0..100 %: axis panning, x left, y centre, z right, w spread), DAMP (0..100 %). |
| GLO | Global pages (GLO again moves on): **CLOCK**: SOURCE (INTERNAL / EXTERNAL / AUTO), TEMPO (40..240 BPM), RATE MODE (FREE / SYNC), NOTE DIV (a note every 1..64 steps); **MIDI**: CHANNEL (OMNI, 1..16 in), OUT CH (1..16), OUT AXES (X / XY / XYZ on consecutive channels), CC OUT (on/off); **NOTE**: VELOCITY (1..127 or FROM Y), LENGTH (10..100 % of a step), TRS IN (on/off); **OUTPUT**: OUTPUT (INTERNAL / USB / BOTH), SCREEN OUT (off / on, USB only), MAX VOICES (the oscillator cap; see Sound). |
| SAVE | Tap: the preset SAVE screen (PRESETS picks the slot, SAVE again stores, any other button cancels); held 1 s: store the settings (SAVED / SAVE FAILED). |
| ALGORITHM | Picks the algorithm (v1: STRANGE.JS; later: the book's cases and classics). The trail restarts. |
| PRESETS | Picks a preset (factory, then user 1..32); recalled at once (EDITED shown after a change). |
| SELECT | Moves between the pages (and the sub-pages of EDIT and GLO). |
| KNOB 1..4 | The page's four values. HOME: RATE (0.5..500 steps/s free, or a division in SYNC), RANGE (1..72 semitones of span around the centre), DEPTH (the history length: states remembered, 1..the cap), LEVEL (0..100 %). |
| MASTER | Output volume (the platform's). |

MIDI in plays the same: notes as the keys, CCs as the knobs, Program Change as PRESETS, clock and Start / Stop as
described under Timing.

## Screens

All screens: dark background (black), one accent colour (a cyan-green) for the trail, text and values, dimmer shades
for older trail segments and inactive labels. Top status row: the algorithm, the preset (EDITED), the octave, HOLD,
FREEZE, CPU %. Bottom row: the page's four values with names and short bars. Everything readable as text by the screen
reader, and high-contrast for the 1-bit screen stream (a pixel is lit when it is a fifth of the way to white).

### HOME (the view)

The middle of the screen (240 × ~184) draws the attractor's last DEPTH states as a connected line (or points, for maps
that jump), newest brightest, fading with age, the newest state marked by a small dot. Views: **3D** (slowly
auto-rotating projection, like `jit.gl.handle @auto_rotate 1`), **XY**, **XZ**, **YZ** (flat projections, no
rotation). The view auto-scales to the attractor's running extent. The view name in a corner. The view area redraws
every frame it changes (at the SPI's pace, ~15–20 frames/s); the rows only when their values change.

### EDIT

The coefficients as large numbers (A..E for STRANGE.JS, −2.00..+2.00, two decimals), the equation written out
(`X = SIN(A*Y) - Z*COS(B*X)` and so on), the Lyapunov exponent of the current attractor, a small live XY view.

### SCL, ENV, LFO, FX, GLO

Each: its four values large with bars, a one-line explanation, and a small live view (the attractor keeps drawing).
SCL shows the scale's notes on a 12-step keyboard strip; ENV the envelope shape and the age-fade curve; LFO the drift
wave; GLO the incoming clock (BPM, or NO CLOCK).

### SAVE

The slot list (user 1..32: name or EMPTY), the selected slot highlighted; SAVE stores, anything else cancels.
Presets are named by their algorithm and a number (e.g. STRANGE 07) in v1.

### SEARCH feedback

A short overlay on the view: "SEARCHING…" then "FOUND L=0.12" or "NONE FOUND".

## Sound

- **The oscillator bank:** a ring of DEPTH slots; each slot holds one past state and one sine per axis (3 for 3D
  algorithms, 4 for 4D, 1 or 2 for 1D / 2D maps). Each step writes the new state into the next slot (the oldest is
  replaced), as the patch's `phasor~` index into `oscbank~`. Phase-continuous sines from a table (Q15 fixed point),
  per-slot frequency glide (GLIDE) and amplitude smoothing (as `oscbank~`'s smoothing arguments) so replacing a slot
  never clicks.
- **How many sines:** to be measured. Estimate: ~8–12 instructions a sine a sample; with USB audio, the screen stream
  and the UI, about **150–250 sines at 44.1 kHz** (the patch's 3 × 500 does not fit). The cap (`MAX VOICES`) is a
  compile-time maximum (start: 192 = 3 × 64) found by measurement on the unit (`audio_cpu_q8`) and in the emulator,
  with load shedding: above 80 % CPU the effective DEPTH shrinks (oldest slots first), shown as CPU % in the accent.
- **Pitch:** each axis value is mapped from the attractor's range (auto-tracked running extent; −2..+2 for
  STRANGE.JS as in the patch's `scale -2. 2. 40 100`) to ±RANGE/2 semitones around the centre (the held key, +OCT),
  continuously (as `mtof`), or quantized to SCALE when QUANTIZE is on. Range clamp: 20 Hz..16 kHz.
- **Level:** each sine's amplitude = LEVEL × the envelope × the age weight (AGE FADE) × 1/√(sines sounding), the sum
  soft-clipped. **Envelope:** one gate for the whole bank (ATTACK / RELEASE, asymptotic); no key and no HOLD: silent
  (the attractor still runs and draws).
- **Stereo:** SPREAD pans the axes (x left, y centre, z right; w and 1D/2D spread across); then the reverb (FX), a
  light Freeverb-like stereo reverb in the pool, measured against the bank before it is kept on by default.
- **The algorithm (v1): STRANGE.JS**, from `strange.js`: X' = sin(A·y) − z·cos(B·x), Y' = z·sin(C·x) − cos(D·y),
  Z' = E·sin(x); coefficients A..E in −2..+2; starts at (0, 0, 0). Iterated in fixed point or with the FPU
  (`FM1_FPU`), at control rate, never in the per-sample loop.
- **Later algorithms** (ALGORITHM, one milestone each, from Appendix E): Sprott's polynomial maps (cases A–P: 1D–4D,
  orders 2–5, coefficients from the code letters A..Y = −1.2..+1.2), the flows (Q–X, Euler steps of 0.1 as in the
  book), the special cases (Y abs, Z AND/OR, [ powers, \ sines, ] webs, ^ pendulum), and named classics (Hénon,
  Lorenz, Rössler, de Jong, Clifford). Each algorithm has its own coefficients and SEARCH test.

## Timing and sequencing

- **RATE** sets steps of the attractor: FREE 0.5..500 steps/s (the patch's `qmetro 2` is ~500), or SYNC to a
  division of the tempo (4 bars .. 1/64, dotted, triplets). Counted in samples in the audio ISR's block loop
  (sample-accurate), the heavy math outside the per-sample loop.
- **Clock:** INTERNAL (TEMPO), EXTERNAL (MIDI clock in, USB or TRS; waits for it), AUTO (default: follows a clock while
  it comes, internal 0.5 s after it stops), as Blue Vocoder.
- **MIDI notes out:** with SEQ on, every NOTE DIV steps, the x value as a note (always on semitones, the scale when
  QUANTIZE is on), y and z on the next channels if OUT AXES says so; velocity fixed or from y (Sprott 3.9 used y for
  duration); length LENGTH % of the note interval, as `makenote` (defaults velocity 60, length 50 %). A note-off for
  every note-on: on freeze, SEQ off, channel change, preset change and `app_audio_stop`.
- No step sequencer, patterns or songs.

## What is stored

- **Settings** (one record): every GLO value, the last page and view, HOLD, SEQ, the current sound (as a preset).
- **Presets** (one record: 32 user slots × ~96 bytes): algorithm, coefficients, RATE (mode, value), RANGE, DEPTH,
  LEVEL, SCL, ENV, LFO and FX values, view. A slot written by an older version keeps its new fields at their defaults;
  damaged values clamp to their ranges.
- **Factory presets** in flash: 16 STRANGE.JS attractors chosen with the search (a build-time tool), more from the
  book's Appendix F as algorithms arrive.
- Records under the app's `APP_ID`, through `store.c`.

## MIDI

- **In** (USB and TRS; TRS can be switched off in GLO): notes on CHANNEL (OMNI default) as the keys; CCs as the knobs
  (the same numbers as CC OUT); Program Change: preset; clock, Start, Stop, Continue.
- **Out** (USB): the attractor's notes (above); with CC OUT, every knob or setting change as its CC (the
  accessibility map); clock out when INTERNAL (on/off in GLO).
- **Accessibility**: the FM-1 Screen Reader (Charles Vestal's protocol, version 1: `sr.c` and `speak.c` as in Blue
  Vocoder: answers its HELLO over USB-MIDI SysEx, silent until then; says pages, values, SEARCH results, presets and
  the whole screen on WHERE), and a synthaccess MIDItoSpeech file (`docs/synthaccess/Attractors.json` generated from
  the firmware's tables, kept current by a test).

## USB audio

- The sound to the computer over USB audio (UAC1, 44.1 kHz, 16 bit), channels 1–2, OUTPUT INTERNAL / USB / BOTH.
- SCREEN OUT (GLO, off by default, kept by SAVE): the 1-bit screen stream on channels 3–4 (`scrout.c`,
  `docs/SCREEN_STREAM.md`, as Blue Vocoder 1.4) for `fm1.screen~`. Never to a speaker.

## Open questions

- The real sine count on the unit (sets MAX VOICES and DEPTH's top) and whether 22 kHz for the bank buys enough more.
- Whether the reverb fits next to a full bank, or becomes optional (OFF frees its CPU).
- Auto-ranging of the pitch map per algorithm (a running extent) versus fixed ranges from the book.
- The CC numbers (chosen with the synthaccess map, avoiding the siblings' collisions only where it matters).
- Preset names beyond "algorithm + number".

## Out of scope for v1

Audio input (the FM-1 has none; the USB audio input is not used), polyphony (several clouds at once), the patch's
1500 sines, typing Sprott codes letter by letter, a step sequencer, sample playback.

## Milestones

1. **Skeleton:** every control wired with a visible effect (later features say SOON), all pages drawn, STRANGE.JS
   iterating at RATE with the 3D / XY / XZ / YZ trail, a small bank (3 × 16) sounding with the gate, keys and MIDI
   notes in, note-off rules, the settings and preset records with defaults; tests and emulator screenshots.
2. **The full bank:** DEPTH, AGE FADE, GLIDE, amplitude smoothing; measure the sine cap in the emulator and then on the
   unit (first install), load shedding.
3. **Search and presets:** SEARCH with the Lyapunov test, the EDIT page live, factory presets, the SAVE screen, 32
   user slots, Program Change.
4. **Pitch:** scales and QUANTIZE, ENV, LFO coefficient drift.
5. **Time and MIDI out:** RATE SYNC, the clock (INTERNAL / EXTERNAL / AUTO), MIDI notes out, CCs in and out.
6. **Stereo:** SPREAD and the reverb, measured.
7. **USB audio:** the sound out, then SCREEN OUT.
8. **Accessibility:** the screen reader and the synthaccess file.
9. **More algorithms:** Sprott's maps (A–P), flows (Q–X), special cases (Y–^), classics, one at a time, each with
   its search and factory presets.
