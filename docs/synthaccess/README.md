# Attractors for MIDItoSpeech

`Attractors.json` is a device file for **MIDItoSpeech**, part of [synthaccess](https://github.com/IDMNYU/synthaccess)
(IDM NYU): software on a computer that speaks what a synthesizer sends over MIDI. With it, MIDItoSpeech says what
you change on the FM-1, in the same words as the FM-1's screen reader, e.g. "rate 125 steps per second", "envelope
release 1.25 seconds", "harmonic 7 40 percent", "hold on".

## Using it

1. Connect the FM-1 by USB. On the MIDI page (press GLO twice), keep **CC OUT** on (the default): that is what sends
   your changes.
2. Copy `Attractors.json` into MIDItoSpeech's `devices` folder.
   - Web version: also add the file name to `WebMIDI/devlist.txt` (or run `makedevlist.sh`), or load it with the
     page's file control.
   - Max version: open it from the patch.
3. Choose the FM-1's MIDI port as MIDItoSpeech's input (macOS may keep showing a name it saw before for the same USB
   device). Choose the FM-1's MIDI channel: OUT CH on the MIDI page, channel 1 by default.

## What it covers

Every control the FM-1 sends as a CC when you change it (the full table: [docs/SPEC.md](../SPEC.md), "MIDI"):

| Page | Controls (CC) |
| --- | --- |
| HOME | rate 14, range 15, depth 16, level 7; view 85 (HOME on HOME), octave 86 (OCT- / OCT+) |
| EDIT, EDIT 2 | coefficients 1..5 108..112 (said as their place in the range: "coefficient 2 50 percent") |
| SCALE | quantize 17, scale 18, root 19 |
| ENVELOPE | attack 73, release 72, age fade 20, glide 5 |
| LFO DRIFT | rate 76, depth 77, target 21, shape 22 |
| FX | reverb 91, size 23, spread 24, damp 25 |
| CLOCK | rate mode 26, tempo 106, note division 28; sync rate 27 (HOME's RATE in SYNC) |
| NOTES OUT | velocity 29, length 30 |
| OUTPUT | 3 D spin 31 |
| WAVE | harmonics 1..4: 102..105, 5..8: 116..119, 9..12: 87..90, 13..16: 92..95 |
| (buttons, ALGORITHM) | hold 64 (SEQ), freeze 80 (PLAY: on is frozen), algorithm 81 (STRANGE, LOGISTIC, HENON, LORENZ, DE JONG, CLIFFORD, ROSSLER, THOMAS, SPROTT) |

- Each value is spoken as the screen shows it: MIDItoSpeech reads the CC's value through the same table the FM-1
  uses (0..127 onto the control's range). The coefficients are the exception: each algorithm gives them its own names
  and ranges (STRANGE's A..E, LORENZ's sigma, rho, beta, time step), which a file cannot follow, so it says where in
  the range a coefficient is; the screen reader says its name and value.
- A CC that came in over MIDI is not sent back, so changes made from a DAW are not spoken twice.
- Not spoken: the notes the attractor plays, the MIDI clock, the settings with no CC (the clock's source, the MIDI
  channels, output, screen out, maximum voices). The FM-1's screen reader
  ([fm1-reader](https://charlesvestal.github.io/fm1-reader/)) says the rest: pages, the Lyapunov exponent, the
  equations, the SAVE screen, messages, the whole screen on request, in full words.
