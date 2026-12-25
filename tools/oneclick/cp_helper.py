#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""CP UIPC v4 patch helper (check / install / restore) using the bundled runtime.

usage: cp_helper.py <check|install|restore>
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def _find_runtime():
    cands = []
    env = os.environ.get("PILOT_RUNTIME")
    if env:
        cands.append(Path(env))
    cands.append(HERE / "runtime")
    cands.append(Path(r"D:\下载\PilotManager-win64\PilotManager\runtime"))
    for c in cands:
        if (c / "python" / "python.exe").is_file() and (c / "pilot" / "tools" / "pilot.py").is_file():
            return c
    return HERE / "runtime"


RUNTIME = _find_runtime()
PATCH_DIR = RUNTIME / "pilot" / "patch"
sys.path.insert(0, str(PATCH_DIR))
import cpload_run as cr
import cp_flash

spec = cp_flash.load_config(RUNTIME / "pilot" / "targets" / "a6700" / "patch.json")
state = HERE / "state"
state.mkdir(exist_ok=True)
action = sys.argv[1] if len(sys.argv) > 1 else "check"
print("CP action:", action, flush=True)
with cr.Session(skip_hasp=True) as s:
    if action != "check":
        try:
            s.select("/tmp/jiritsu/libJit.so")
            s.jiritsu(18, b"\0\xff", missing=True)
            print("deleted staging libJit.so", flush=True)
        except Exception as e:
            print("staging cleanup:", repr(e), flush=True)
    cp_flash.run(s, spec, action, state)
print("done", flush=True)
