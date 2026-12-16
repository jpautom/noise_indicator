#!/usr/bin/env python3
"""Verify main/a_weighting.cpp biquad coefficients for stability and IEC 61672-1 accuracy."""

import cmath
import math
import pathlib
import re
import sys

FS = 16000.0
TEST_FREQS = [31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 3150.0, 4000.0, 5000.0, 6300.0]
MAX_ERR_DB = 0.15


def iec_a_weight_db(f: float) -> float:
    f2 = f * f
    num = (12194.0 ** 2) * (f2 ** 2)
    den = (
        (f2 + 20.6 ** 2)
        * math.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2))
        * (f2 + 12194.0 ** 2)
    )
    return 20.0 * math.log10(num / den) + 2.0


def parse_biquads(cpp_path: pathlib.Path):
    text = cpp_path.read_text(encoding="utf-8")
    pattern = re.compile(
        r"\{\s*([-+]?\d+\.\d+)f\s*,\s*([-+]?\d+\.\d+)f\s*,\s*([-+]?\d+\.\d+)f\s*,\s*"
        r"([-+]?\d+\.\d+)f\s*,\s*([-+]?\d+\.\d+)f\s*,\s*0\.0f\s*,\s*0\.0f\s*\}"
    )
    sections = [tuple(float(v) for v in m.groups()) for m in pattern.finditer(text)]
    if len(sections) != 3:
        raise RuntimeError(f"Expected 3 biquad sections in {cpp_path}, found {len(sections)}")
    return sections


def eval_biquad(bq, f: float, fs: float) -> complex:
    b0, b1, b2, a1, a2 = bq
    z_inv = cmath.exp(-1j * 2.0 * math.pi * f / fs)
    return (b0 + b1 * z_inv + b2 * z_inv * z_inv) / (1.0 + a1 * z_inv + a2 * z_inv * z_inv)


def max_pole_radius(sections) -> float:
    max_r = 0.0
    for _, _, _, a1, a2 in sections:
        disc = a1 * a1 - 4.0 * a2
        if disc >= 0.0:
            r1 = abs((-a1 + math.sqrt(disc)) / 2.0)
            r2 = abs((-a1 - math.sqrt(disc)) / 2.0)
        else:
            r1 = r2 = math.sqrt(a2)
        max_r = max(max_r, r1, r2)
    return max_r


def main() -> int:
    repo_root = pathlib.Path(__file__).resolve().parent.parent
    cpp_path = repo_root / "main" / "a_weighting.cpp"
    sections = parse_biquads(cpp_path)

    pole_r = max_pole_radius(sections)
    print(f"Parsed 3 biquad sections from {cpp_path.relative_to(repo_root)}")
    print(f"Max pole radius: {pole_r:.6f} (must be < 1.0)")
    if pole_r >= 1.0:
        print("FAIL: Unstable pole detected!", file=sys.stderr)
        return 1

    worst_err = 0.0
    print(f"{'Freq (Hz)':>10} {'IEC (dB)':>10} {'IIR (dB)':>10} {'Error (dB)':>11}")
    for f in TEST_FREQS:
        h = 1.0 + 0.0j
        for bq in sections:
            h *= eval_biquad(bq, f, FS)
        db = 20.0 * math.log10(abs(h))
        ref = iec_a_weight_db(f)
        err = db - ref
        worst_err = max(worst_err, abs(err))
        print(f"{f:10.1f} {ref:10.2f} {db:10.2f} {err:+11.3f}")

    print(f"Max absolute error (31.5..6300 Hz): {worst_err:.3f} dB (limit: {MAX_ERR_DB:.2f} dB)")
    if worst_err > MAX_ERR_DB:
        print("FAIL: Error exceeds tolerance!", file=sys.stderr)
        return 1

    print("PASS: A-weighting filter is BIBO-stable and matches IEC 61672-1.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
