# Attractors

![Overview Page](./docs/images/overview.png)

A generative oscillator-bank synthesizer for the M-VAVE FM-1 after Sprott's Strange Attractors: each state of a chaotic attractor becomes sine pitches that keep sounding as a fading cloud, drawn live on screen and sent as MIDI notes.

Custom firmware for the **M-VAVE FM-1** pocket synthesizer, version 1.1
([release](https://github.com/rev3rend/attractors/releases/latest)). Built, tested on the host and in the browser
emulator, and running on a real FM-1. The full description: [docs/SPEC.md](docs/SPEC.md).

**Try it in your browser:** [the Attractors emulator](https://rev3rend.github.io/attractors/webapp/emu/): press
*Switch on*, then play the keys (or your computer keyboard: <kbd>Z</kbd>–<kbd>/</kbd> and <kbd>Q</kbd>–<kbd>P</kbd>).

**Install it on your FM-1:** [the web installer](https://rev3rend.github.io/attractors/webapp/installer/) (Chrome or
Edge, the FM-1 on a USB data cable) puts the latest release on it, and can return it to M-VAVE's official firmware.

## What it does

- **Strange attractors as sound:** each step of a chaotic system becomes one sine per axis (x, y, z); the last DEPTH
  states keep sounding as a cloud that fades with age, centred on the key you hold. The attractor is drawn live,
  as a turning 3D view or flat (1D and 2D systems), its points joined by straight lines or splines (LINES).
- **Nine algorithms** after J. C. Sprott's *Strange Attractors: Creating Patterns in Chaos* (1993): STRANGE (the
  author's `strange.js`), LOGISTIC, HENON, LORENZ, DE JONG, CLIFFORD, ROSSLER, THOMAS, and SPROTT, the book's
  letter codes (1D to 4D maps and flows, and its special cases), each with its own colour. REC searches for new
  chaotic coefficients (or codes) by their Lyapunov exponent; EDIT and EDIT 2 show the coefficients and the
  equations.
- **Pitch and time:** RANGE, scales with QUANTIZE, ATTACK / RELEASE / AGE FADE / GLIDE, an LFO that drifts the
  coefficients; RATE free (default 12 steps a second) or synced to the tempo or MIDI clock; FREEZE.
- **Sound:** up to 192 sines (DEPTH 64 x 3 axes), each the same waveform of 16 harmonics (WAVE, after Music N's
  GEN10); SPREAD pans the axes; a stereo / ping-pong delay up to 1 s (synced or free) and a reverb with a tail up
  to 60 s.
- **Sounds:** 60 factory presets, 32 user slots; settings kept over power-off.
- **MIDI:** notes, a CC for every control, Program Change and clock in over USB and TRS; out over USB, the
  attractor's position on every axis as notes, as 14-bit NRPNs (0 x, 1 y, 2 z), or both, every knob as its CC, and
  clock.
- **USB audio:** the FM-1 is also a 4-channel USB audio input: channels 1–2 the sound; with SCREEN OUT, channels
  3–4 carry the screen ([docs/SCREEN_STREAM.md](docs/SCREEN_STREAM.md)), which
  [fm1screen](https://github.com/rev3rend/fm1screen)'s `fm1.screen~` shows in Max.
- **Accessibility:** the FM-1 Screen Reader protocol (every screen spoken in full words) and a MIDItoSpeech file
  ([docs/synthaccess/](docs/synthaccess/)).

Built on the **FM-1 Firmware Kit**: the platform of [Felucca](https://github.com/hugelton/Felucca) (Leo Kuroshita,
Hügelton Instruments) as [M-Vave-OP1](https://github.com/janschulten/m-vave-op1) runs it.

```
firmware/
  hal/        header-only HAL: every register access lives here          (platform, from Felucca)
  loader/     the update loader that writes a new app                     (platform, from Felucca; do not touch)
  src/        boot, main loop, audio ISR, USB-MIDI, update entry, flash,  (platform)
              display and drawing, panel map, MIDI helpers, record store
  app/        app.h: the contract; app.c and its files: this firmware
docs/         SPEC.md (what the firmware does), PROJECT.json (how the repository was set up)
tests/        host tests: the platform's update path, input, USB, store; the app on a simulated FM-1
web/          the web installer (with "Return to official V15") and the browser emulator
tools/        build, package, install, font generators
.claude/      Claude Code skills: fm1-platform (rules, budgets, tests, safety), graphify (code graph)
```

## Screens

Simulated screenshots, drawn by the host tests from the firmware's own drawing code (`tests/run_tests.sh`, at 2x the display's 240 x 240).

![Lorenz, Clifford, Logistic, EDIT: the coefficients, EDIT 2: the equations, WAVE](docs/images/overview.png)

<p>
<img src="docs/images/strange.png" width="240" alt="Strange" title="Strange">
<img src="docs/images/henon.png" width="240" alt="Henon" title="Henon">
<img src="docs/images/dejong.png" width="240" alt="De Jong" title="De Jong">
<img src="docs/images/rossler.png" width="240" alt="Rossler" title="Rossler">
<img src="docs/images/thomas.png" width="240" alt="Thomas" title="Thomas">
<img src="docs/images/sprott.png" width="240" alt="Sprott" title="Sprott">
<img src="docs/images/xy.png" width="240" alt="The XY view" title="The XY view">
<img src="docs/images/lines_linear.png" width="240" alt="LINES: LINEAR" title="LINES: LINEAR">
<img src="docs/images/lines_quartic.png" width="240" alt="LINES: QUARTIC" title="LINES: QUARTIC">
<img src="docs/images/scale.png" width="240" alt="SCALE" title="SCALE">
<img src="docs/images/envelope.png" width="240" alt="ENVELOPE" title="ENVELOPE">
<img src="docs/images/lfo_drift.png" width="240" alt="LFO DRIFT" title="LFO DRIFT">
<img src="docs/images/fx.png" width="240" alt="FX" title="FX">
<img src="docs/images/delay.png" width="240" alt="DELAY" title="DELAY">
<img src="docs/images/clock.png" width="240" alt="CLOCK" title="CLOCK">
<img src="docs/images/midi.png" width="240" alt="MIDI" title="MIDI">
<img src="docs/images/notes_out.png" width="240" alt="NOTES OUT" title="NOTES OUT">
<img src="docs/images/output.png" width="240" alt="OUTPUT" title="OUTPUT">
<img src="docs/images/display.png" width="240" alt="DISPLAY" title="DISPLAY">
<img src="docs/images/save.png" width="240" alt="SAVE" title="SAVE">
</p>

## Build, test, try

```sh
sh .claude/skills/fm1-platform/scripts/setup_env.sh --emsdk   # once: toolchain, SDK files, Emscripten
./build.sh                                                     # build/firmware.fwsc
tests/run_tests.sh                                             # host tests, screenshots in build/shots/
sh web/emu/build.sh && python3 -m http.server -d build/emu 8000   # the emulator: http://localhost:8000/
```

Details: [BUILDING.md](BUILDING.md). With Claude Code, the `fm1-platform` skill holds the rules for every change.

## Safety

The FM-1 has **one firmware bank and no recovery button**. A firmware that does not start needs extra hardware to
recover. So the working order is always **host tests → browser emulator → careful install**, never the reverse.

- The platform keeps the ways back: the boot guard sends the unit to the chip's boot mode (`WL80UBOOT`) after two
  failed boots; OCT− and OCT+ held 5 s does the same on purpose; the update entry accepts a new package over USB
  while the firmware runs. Do not remove or bypass them, and do not change `firmware/loader/`, the boot guard, the
  package identity (`FM-1_900`) or the update path.
- Until this firmware has run on a real FM-1, have the recovery hardware at hand for an install:
  [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) (a Seeed XIAO RP2040 on the FM-1's USB lines,
  which reads and writes the flash from the boot mode). Back up the flash first.
- Way back while a firmware still starts: `python3 tools/fm1_install.py --stock`, the web installer's "Return to
  official V15", or M-VAVE's own updater.

## Licence

GPL-3.0-only, as Felucca. Copyright (C) 2026 R. Luke DuBois; the platform: Leo Kuroshita (Hügelton Instruments) and
the M-Vave-OP1 contributors. Keep the licence headers, credit Felucca (and M-Vave-OP1) wherever you publish, and give
your users the source. Details and third-party parts: [LICENSING.md](LICENSING.md).

M-VAVE and FM-1 are trademarks of their respective owners. This firmware is not affiliated with or endorsed by them,
nor by Hügelton Instruments.
