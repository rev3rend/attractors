#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
"""docs/synthaccess/Attractors.json (the MIDItoSpeech sidecar) against the firmware: the file is the one
tools/gen_synthaccess.c makes now; every CC the firmware sends (params.c PRM_CC, the coefficients, HOLD and FREEZE)
is there, with its words; a few spot checks of what is said; words only (no symbols the reader's rules bar).
  tests/synthaccess_check.py build/host/gen_synthaccess docs/synthaccess/Attractors.json firmware/app/params.c"""
import json
import re
import subprocess
import sys

gen, path, params = sys.argv[1], sys.argv[2], sys.argv[3]
fresh = subprocess.run([gen], capture_output=True, text=True, check=True).stdout
committed = open(path).read()
failed = 0


def check(what, ok):
    global failed
    print(f"{what:<66} {'ok' if ok else 'FAIL'}")
    failed += not ok


check("the sidecar is current (as gen_synthaccess makes it now)", fresh == committed)
dev = json.loads(committed)["device"]
src = open(params).read()
table = re.search(r"PRM_CC\[NPRM\] = \{(.*?)\};", src, re.S).group(1)
ccs = sorted(int(n) for n in re.findall(r"= (\d+)", table)) + [64, 80] + list(range(108, 113))
check(f"every CC the firmware sends is in it ({len(ccs)})", sorted(int(k) for k in dev["CC"]) == sorted(ccs))
check("none of the channel mode messages (120..127)", all(int(k) < 120 for k in dev["CC"]))
cc = dev["CC"]


def said(n, v):                                  # what MIDItoSpeech says for CC n at value v
    e = cc[str(n)]
    i = max(j for j, s in enumerate(e["split"]) if s <= v)
    return e["label"] + " " + e["enum"][i]


check("CC 14 0 / 127: rate 0.50 / 498 steps per second (as the screen shows them)",
      said(14, 0) == "rate 0.50 steps per second" and said(14, 127) == "rate 498 steps per second")
check("CC 18 (scale): scale chromatic .. fifths, pentatonic major",
      said(18, 0) == "scale chromatic" and said(18, 127) == "scale fifths" and
      "pentatonic major" in cc["18"]["enum"])
check("CC 27: \"sync rate sixteenth note triplets\" among its words",
      "sixteenth note triplets" in cc["27"]["enum"] and cc["27"]["label"] == "sync rate")
check("CC 72: \"envelope release\" in milliseconds and seconds", cc["72"]["label"] == "envelope release" and
      any(w.endswith(" milliseconds") for w in cc["72"]["enum"]) and any(w.endswith(" seconds") for w in cc["72"]["enum"]))
check("CC 108 0 / 64 / 127: coefficient 1, 0 / 50 / 100 percent (its place in the algorithm's range)",
      said(108, 0) == "coefficient 1 0 percent" and said(108, 64) == "coefficient 1 50 percent" and
      said(108, 127) == "coefficient 1 100 percent")
check("CC 118: \"harmonic 7\", 0 .. 100 percent", said(118, 0) == "harmonic 7 0 percent" and
      said(118, 127) == "harmonic 7 100 percent")
check("CC 86: octave minus 3 .. 3", said(86, 0) == "octave minus 3" and said(86, 127) == "octave 3")
check("CC 31: \"3 D spin\"", cc["31"]["label"] == "3 D spin")
check("HOLD, FREEZE: on / off", all(cc[str(n)]["data"] == "offon" for n in (64, 80)))
words = " ".join(e["label"] + " " + " ".join(e.get("enum", [])) for e in cc.values())
check("words only (no symbols the reader's rules bar)", not re.search(r"[/|><*_=#\[\]{}~^@&$+%]", words))
check("no abbreviation left (capitals: spelled letters and MIDI only)",
      not [w for w in re.findall(r"\b[A-Z]{2,}\b", words) if w != "MIDI"])
sys.exit(1 if failed else 0)
