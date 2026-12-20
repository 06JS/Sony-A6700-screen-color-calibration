#!/usr/bin/env python3
"""A6700 目视校准 (visual calibration) -> DCL2 profile builder.

UI/design reference: nolan2628/ZVE10-Plugin screen calibration workbench
(Erlla A7M4 dcal visual workbench uses the same reference).  Eight integer
parameters in [-30, +30] (same indices as ZVE10-Plugin):

    0 色温 / Temperature   + warm (R up, B down),  - cool
    1 色调 / Tint          + magenta (G down),     - green
    2 饱和 / Saturation    + more saturated,       - greyer
    3 对比 / Contrast      + steeper (S-shape around 50%), - flatter
    4 伽马 / Gamma         + brighter mid-tones,   - darker mid-tones
    5 红 / Red gain
    6 绿 / Green gain
    7 蓝 / Blue gain

Mapping to the 712-byte 'DCL2' profile consumed by the A6700 CP engine:
  gain_q8[3]  : always 256 (identity) since v2; channel factors folded into mtx2
  mtx2[9]     : Q9 row-major = diag(w) * saturation-mix (sat = 1 + S*0.025)
  gamma[3][49]: Q10 SCALE curve (multiplies the stock gamma by sc/1024)
                x=i/40, y=x**exp, then ZVE10-Plugin's contrast curve:
                C>0: y += (C*0.035)*4*y*(1-y)*(y-0.5)
                C<0: blend y toward 0.5 by (-C/45)
                sc = 1024*y/x (i=0 and i>40 stay 1024)
                exp = 2 ** (-G*0.015)  (ZVE10 convention: +gamma = brighter mids)
The mapping is intentionally simple/eyeball-oriented; it is NOT colorimetric
calibration (no measuring instrument involved).  Sign conventions for the
eight controls follow ZVE10-Plugin's zvp_color_cal.h comments.
"""
from __future__ import annotations

import argparse
import struct
import zlib
from pathlib import Path

DCL2_SIZE = 712
DCL2_MAGIC = 0x324C4344

DCAL_F_ENABLE = 1 << 0
DCAL_F_MTX2 = 1 << 1
DCAL_F_GAMMA_DIRECT = 1 << 2
DCAL_F_GAMMA_SCALE = 1 << 3
DCAL_F_GAIN = 1 << 4

PARAM_NAMES = ["色温", "色调", "饱和", "对比", "伽马", "红", "绿", "蓝"]
PARAM_COUNT = 8
PARAM_MIN, PARAM_MAX = -30, 30

# Preset parameter vectors: same as ZVE10-Plugin zvp_color_cal.c (2026-12).
PRESETS = {
    "custom": ("自定义", (0, 0, 0, 0, 0, 0, 0, 0)),
    "d65": ("D65标准", (6, 2, 0, 2, 0, 0, 0, 0)),
    "laochen": ("老陈/苹果风", (-1, -3, -3, -2, -15, 0, 1, 0)),
    "cool": ("冷白", (-8, 0, 4, 6, 2, 0, 0, 0)),
    "hicon": ("高对比", (2, 0, 6, 12, 5, 0, 0, 0)),
    "lowsat": ("低饱和", (0, 0, -14, 2, 0, 0, 0, 0)),
}


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def _profile(name: str, flags: int, gain, mtx, gamma) -> bytes:
    nm = name.encode("ascii", "ignore")[:15].ljust(16, b"\x00")
    out = struct.pack(
        "<I3H9h147HH16s", flags & 0x3F,
        *[clamp(int(round(x)), 1, 512) for x in gain],
        *[clamp(int(round(x)), -1024, 1023) for x in mtx],
        *[clamp(int(round(x)), 0, 2047) for x in gamma], 0, nm)
    assert len(out) == 340
    return out


def pack_dcal(lcd_flags: int, gain, mtx, gamma, master: int = 1, name="visual") -> bytes:
    evf = _profile("evf_off", 0, [256] * 3, [512, 0, 0, 0, 512, 0, 0, 0, 512], [1024] * 147)
    body = struct.pack("<4I", 1 if master else 0, 0, 0, 0) + \
           _profile(name, lcd_flags, gain, mtx, gamma) + evf
    assert len(body) == DCL2_SIZE - 16
    crc = zlib.crc32(body) & 0xFFFFFFFF
    return struct.pack("<4I", DCL2_MAGIC, 1, DCL2_SIZE, crc) + body


def unpack_dcal(raw: bytes) -> dict:
    magic, ver, size, crc = struct.unpack_from("<4I", raw, 0)
    assert magic == DCL2_MAGIC and ver == 1 and size == DCL2_SIZE
    assert (zlib.crc32(raw[16:]) & 0xFFFFFFFF) == crc
    u = struct.unpack_from("<I3H9h147HH16s", raw, 32)
    return dict(master=struct.unpack_from("<I", raw, 16)[0], flags=u[0], gain=list(u[1:4]),
                mtx=list(u[4:13]), gamma=[list(u[13 + c * 49:13 + (c + 1) * 49]) for c in range(3)],
                name=u[-1].split(b"\0", 1)[0].decode("ascii", "replace"), crc=crc)


def compute_visual(vals) -> dict:
    """8 visual params -> DCL2 profile fields (dict)."""
    assert len(vals) == 8
    v = [clamp(int(round(x)), PARAM_MIN, PARAM_MAX) for x in vals]
    T, Ti, S, C, G, R, Gc, B = v

    # --- channel factors: manual trims * temperature/tint factors ---
    wr = (1 + R * 0.004) * (1 + T * 0.003) * (1 + Ti * 0.0015)
    wg = (1 + Gc * 0.004) * (1 - Ti * 0.003)
    wb = (1 + B * 0.004) * (1 - T * 0.003) * (1 + Ti * 0.0015)
    w = (wr, wg, wb)

    # --- saturation: linear RGB mix toward luminance (ZVE10: 1 + S*0.025) ---
    # v2: channel factors are folded into MTX2 as a row scaling (output gain) so
    # that they take effect on the realtime 0x54CAC8 path (gain wrapper is only
    # called by the full-screen-switch block).  gain_q8 is always 256 now.
    sm = sat_matrix(S)
    mtx = []
    for r in range(3):
        for c in range(3):
            mtx.append(clamp(int(round(sm[r * 3 + c] * w[r])), -1024, 1023))
    gain = [256, 256, 256]

    # --- gamma/contrast: Q10 scale relative to stock gamma curve ---
    # factorised into two tables (identical to gen_visual_tables.py used by C):
    #   sc = clamp((gamma_sc[G] * contrast_sc[C] + 512) >> 10, 64, 2047)
    gs = gamma_scale(G)
    cs = contrast_scale(C)
    row = [clamp((gs[i] * cs[i] + 512) >> 10, 64, 2047) for i in range(49)]
    gamma = [list(row), list(row), list(row)]

    flags = DCAL_F_ENABLE | DCAL_F_MTX2 | DCAL_F_GAMMA_SCALE | DCAL_F_GAIN
    return dict(flags=flags, gain=gain, mtx=mtx, gamma=gamma, vals=v,
                preset=find_preset(v))


def gamma_scale(g: int):
    """Q10 multiplicative gamma curve for G in -30..30 (ZVE10: exp=2^(-G*0.015))."""
    exp = 2.0 ** (-g * 0.015)
    row = []
    for i in range(49):
        if i == 0 or i > 40:
            row.append(1024)
            continue
        x = i / 40.0
        row.append(clamp(int(round(1024.0 * (x ** (exp - 1.0)))), 64, 2047))
    return row


def contrast_scale(c: int):
    """Q10 multiplicative contrast micro-curve around 0.5 (ZVE10 S-curve)."""
    row = []
    for i in range(49):
        if i == 0 or i > 40:
            row.append(1024)
            continue
        x = i / 40.0
        y = x
        if c > 0:
            k = c * 0.035
            y = y + k * 4.0 * y * (1.0 - y) * (y - 0.5)
        elif c < 0:
            blend = -c / 45.0
            y = y * (1.0 - blend) + 0.5 * blend
        y = clamp(y, 0.0, 1.0)
        row.append(clamp(int(round(1024.0 * y / x)), 64, 2047))
    return row


def sat_matrix(s: int):
    sat = 1.0 + s * 0.025
    Y = (0.2126, 0.7152, 0.0722)
    out = []
    for row in range(3):
        for col in range(3):
            m = (sat if row == col else 0.0) + (1.0 - sat) * Y[col]
            out.append(clamp(int(round(m * 512.0)), -1024, 1023))
    return out


def find_preset(vals) -> str:
    for k, (_, v) in PRESETS.items():
        if tuple(vals) == tuple(v):
            return k
    return "custom"


def build_visual(vals, master: int = 1, name=None) -> bytes:
    p = compute_visual(vals)
    nm = name or ("vis_" + p["preset"])[:15]
    return pack_dcal(p["flags"], p["gain"], p["mtx"],
                     [x for row in p["gamma"] for x in row], master=master, name=nm)


def selftest():
    # identity
    p = compute_visual([0] * 8)
    assert p["gain"] == [256, 256, 256], p["gain"]
    assert p["mtx"] == [512, 0, 0, 0, 512, 0, 0, 0, 512], p["mtx"]
    assert all(x == 1024 for row in p["gamma"] for x in row), p["gamma"][0][:5]
    raw = build_visual([0] * 8)
    assert len(raw) == 712
    d = unpack_dcal(raw)
    assert d["flags"] == 0x1B and d["master"] == 1 and d["gain"] == [256] * 3
    # warm: R up, B down
    p = compute_visual([30, 0, 0, 0, 0, 0, 0, 0])
    assert p["mtx"][0] > 512 and p["mtx"][8] < 512, p["mtx"]
    # tint magenta: G down
    p = compute_visual([0, 30, 0, 0, 0, 0, 0, 0])
    assert p["mtx"][4] < 512, p["mtx"]
    # saturation > 1: positive diagonal+positive overlap; <1 opposite
    p = compute_visual([0, 0, 30, 0, 0, 0, 0, 0])
    assert p["mtx"][0] > 512, p["mtx"]
    p = compute_visual([0, 0, -30, 0, 0, 0, 0, 0])
    assert p["mtx"][0] < 512, p["mtx"]
    # gamma +30: mid-tone scale > 1024
    p = compute_visual([0, 0, 0, 0, 30, 0, 0, 0])
    assert p["gamma"][0][20] > 1024, p["gamma"][0][20]
    # contrast +: steeper around midpoint (mid unchanged at x=.5, shadows lower)
    p = compute_visual([0, 0, 0, 30, 0, 0, 0, 0])
    assert p["gamma"][0][10] < 1024 and p["gamma"][0][30] > 1024, p["gamma"][0][10::20]
    # all presets roundtrip
    for k, (nm, vals) in PRESETS.items():
        raw = build_visual(vals)
        d = unpack_dcal(raw)
        assert len(raw) == 712 and d["flags"] == 0x1B
    # clamp
    assert compute_visual([999] * 8)["vals"] == [30] * 8
    print("dcal_visual selftest OK")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    sp = sub.add_parser("selftest")
    sb = sub.add_parser("build")
    sb.add_argument("--preset", choices=list(PRESETS))
    sb.add_argument("--vals", help="8 comma-separated ints -30..30")
    sb.add_argument("--out", required=True)
    sb.add_argument("--master", type=int, default=1)
    sps = sub.add_parser("show")
    sps.add_argument("--preset", choices=list(PRESETS), default="custom")
    args = ap.parse_args()
    if args.cmd == "selftest":
        selftest()
    elif args.cmd == "show":
        nm, vals = PRESETS[args.preset]
        p = compute_visual(vals)
        print(nm, vals)
        print("gain", p["gain"], "mtx", p["mtx"])
        print("gamma_scale", p["gamma"][0])
    else:
        vals = PRESETS[args.preset][1] if args.preset else [int(x) for x in args.vals.split(",")]
        raw = build_visual(vals, master=args.master)
        Path(args.out).write_bytes(raw)
        print(f"wrote {args.out} ({len(raw)} B) preset={find_preset(vals)} master={args.master}")


if __name__ == "__main__":
    main()
