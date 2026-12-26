#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 R. Luke DuBois
"""Find STRANGE.JS attractors for the factory presets (firmware/app/presets.c), as Sprott's search does
(Strange Attractors, 1993, ch. 2.4 / 3.3): random coefficients A..E in -2..+2 (strange.js reset()), kept when the
orbit stays bounded, does not settle on a fixed point or a short cycle, and its largest Lyapunov exponent (bits per
step, the book's L) is positive. The same test the firmware runs for SEARCH (attr.c attr_search), in double here.

  python3 tools/find_strange.py [N] [SEED]      prints N C initialisers {A, B, C, D, E} in thousandths, and L

Deterministic for a seed, so the presets can be regenerated and checked.
"""
import math
import random
import sys


def step(c, x, y, z):
    a, b, cc, d, e = c
    return (math.sin(a * y) - z * math.cos(b * x),
            z * math.sin(cc * x) - math.cos(d * y),
            e * math.sin(x))


def lyapunov(c, n_skip=1000, n=4000):
    """(L in bits per step, spread of x, y, z) or None when not chaotic"""
    x = y = z = 0.0
    for _ in range(n_skip):
        x, y, z = step(c, x, y, z)
    d0 = 1e-7
    xe, ye, ze = x + d0, y, z
    lsum = 0.0
    mins, maxs = [x, y, z], [x, y, z]
    for _ in range(n):
        x, y, z = step(c, x, y, z)
        xe, ye, ze = step(c, xe, ye, ze)
        if max(abs(x), abs(y), abs(z)) > 1e3:
            return None
        dx, dy, dz = xe - x, ye - y, ze - z
        d = math.sqrt(dx * dx + dy * dy + dz * dz)
        if d == 0.0:
            return None
        lsum += math.log2(d / d0)
        xe, ye, ze = x + dx * d0 / d, y + dy * d0 / d, z + dz * d0 / d
        for i, v in enumerate((x, y, z)):
            mins[i] = min(mins[i], v)
            maxs[i] = max(maxs[i], v)
    spread = [maxs[i] - mins[i] for i in range(3)]
    return lsum / n, spread


def main():
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 16
    rnd = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 1993)
    found = 0
    while found < count:
        c = tuple(round(rnd.uniform(-2.0, 2.0), 3) for _ in range(5))
        r = lyapunov(c)
        if not r:
            continue
        lyap, spread = r
        # chaotic, and every axis wanders enough to be heard as more than one pitch (a quarter of the patch's
        # -2..+2 window)
        if lyap < 0.05 or min(spread) < 1.0:
            continue
        found += 1
        print("    {{%s}, %d},   /* L = %.3f, spread %.1f %.1f %.1f */" % (
            ", ".join("%d" % round(v * 1000) for v in c), round(lyap * 1000), lyap, *spread))


if __name__ == "__main__":
    main()
