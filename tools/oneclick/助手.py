#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Sony A6700 屏幕校色 一键移植助手

做什么：
  1) 用 PilotManager 自带的 pilot.py 给相机装 Pilot 框架（AP DT_INIT patch + pilot.so）
  2) 用 cp_flash 装 CP UIPC v4（AP<->CP 通信补丁）
  3) 把 SD 组合包（menu_ui 0.5.0 + pilot_dcal V14 + pilot_auto_recog）写到 SD 卡 /pilot/

只调用 Pilot 官方/原有流程；不含 V20 Powerful 共存（未验证）。
"""
from __future__ import annotations
import sys, os, json, time, shutil, hashlib, ctypes, string, subprocess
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
PYEXE = RUNTIME / "python" / "python.exe"
PILOT_DIR = RUNTIME / "pilot"
PILOT_TOOL = PILOT_DIR / "tools" / "pilot.py"
MAP_A6700 = PILOT_DIR / "targets" / "a6700" / "patch.json"
WRITER = PILOT_DIR / "patch" / "pilot_ap_flash.so"
PILOT_SO = PILOT_DIR / "build" / "pilot.so"
TRANSPORT = PILOT_DIR / "patch"
STATE = HERE / "state"
LOGS = HERE / "logs"
SD_SRC = HERE / "sd" / "pilot"
CP_HELPER = HERE / "cp_helper.py"

SD_PAYLOAD = {
    "pilot_menu_ui.so": ("3b14a0a3cea3236b2d166fc1c5f69b598f9c8b6cdb45186710a46e19f2caf7d0", 109816),
    "pilot_dcal.so": ("d3a046c036343087d037785721dd157a8185f9670663cc215a5c6cedf810a154", 32976),
    "pilot_auto_recog.so": ("9aa5db31859f63a3900c8156eff83c58f4a7a292bd2ae7b956a559f46a1a8eff", 38648),
}
MODULES_ORDER = ["pilot_menu_ui.so", "pilot_dcal.so", "pilot_auto_recog.so"]


def sha256_file(p) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_sd_src() -> bool:
    ok = True
    for name, (sha, size) in SD_PAYLOAD.items():
        p = SD_SRC / name
        if not p.is_file():
            print(f"  [缺] {p}")
            ok = False
            continue
        good = p.stat().st_size == size and sha256_file(p) == sha
        print(f"  {'OK ' if good else 'BAD'} {name} {p.stat().st_size} B")
        ok &= good
    d = SD_SRC / "modules" / "pilot_dcal" / "dcal.bin"
    if not d.is_file() or d.stat().st_size != 712:
        print(f"  BAD dcal.bin {d}")
        ok = False
    return ok


def run_logged(name: str, argv) -> int:
    STATE.mkdir(exist_ok=True)
    LOGS.mkdir(exist_ok=True)
    ts = time.strftime("%Y%m%d-%H%M%S")
    log = LOGS / f"{ts}-{name}.log"
    argv = [str(x) for x in argv]
    print("运行:", " ".join(argv))
    print("日志:", log)
    sys.stdout.flush()
    with open(log, "w", encoding="utf-8") as f:
        f.write("CMD: " + subprocess.list2cmdline(argv) + "\n")
        f.flush()
        p = subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        for raw in iter(p.stdout.readline, b""):
            line = raw.decode("utf-8", errors="replace")
            sys.stdout.write(line)
            sys.stdout.flush()
            f.write(line)
            f.flush()
        rc = p.wait()
        f.write(f"\n[exit {rc}]\n")
    print("EXIT:", rc)
    return rc


def cmd_check():
    return [PYEXE, PILOT_TOOL, "flash", "check", "--map", MAP_A6700,
            "--transport-root", TRANSPORT, "--state-dir", STATE]


def cmd_ap_install():
    return [PYEXE, PILOT_TOOL, "flash", "install", "--map", MAP_A6700,
            "--writer", WRITER, "--pilot", PILOT_SO,
            "--transport-root", TRANSPORT, "--state-dir", STATE, "--yes"]


def cmd_clean():
    return [PYEXE, PILOT_TOOL, "flash", "clean", "--map", MAP_A6700,
            "--transport-root", TRANSPORT, "--state-dir", STATE]


def cmd_cp(action: str):
    return [PYEXE, CP_HELPER, action]


def ask_yes(prompt: str) -> bool:
    try:
        return input(prompt + " [y/N] ").strip().lower() in ("y", "yes")
    except EOFError:
        return False


def pause(msg: str = "按回车继续…"):
    try:
        input(msg)
    except EOFError:
        pass


def fmt_gb(n: int) -> str:
    return f"{n / (1024 ** 3):.1f} GB"


def list_drives():
    out = []
    try:
        mask = ctypes.windll.kernel32.GetLogicalDrives()
    except Exception:
        return out
    for i, ch in enumerate(string.ascii_uppercase):
        if mask & (1 << i):
            root = ch + ":\\"
            try:
                dt = ctypes.windll.kernel32.GetDriveTypeW(root)
                u = shutil.disk_usage(root)
                out.append(dict(root=root, dtype=dt, removable=(dt == 2), total=u.total, free=u.free))
            except Exception:
                continue
    return out


def write_sd(sd: Path) -> bool:
    pilot = sd / "pilot"
    moddir = pilot / "modules" / "pilot_dcal"
    if not sd.is_dir():
        print("目录不存在:", sd)
        return False
    moddir.mkdir(parents=True, exist_ok=True)
    for name in MODULES_ORDER:
        shutil.copyfile(SD_SRC / name, pilot / name)
    shutil.copyfile(SD_SRC / "modules" / "pilot_dcal" / "dcal.bin", moddir / "dcal.bin")

    mj = pilot / "modules.json"
    existing = []
    if mj.is_file():
        try:
            existing = json.loads(mj.read_text(encoding="utf-8-sig")).get("modules", [])
        except Exception:
            existing = []
        try:
            shutil.copyfile(mj, pilot / ("modules.json.bak-" + time.strftime("%Y%m%d-%H%M%S")))
        except Exception:
            pass
    new = list(MODULES_ORDER) + [x for x in existing if isinstance(x, str) and x not in MODULES_ORDER]
    mj.write_text(json.dumps({"modules": new}, ensure_ascii=False), encoding="utf-8")

    ok = True
    for name, (sha, size) in SD_PAYLOAD.items():
        p = pilot / name
        good = p.is_file() and p.stat().st_size == size and sha256_file(p) == sha
        print(f"  {'OK ' if good else 'BAD'} {p}")
        ok &= good
    print("  modules.json ->", json.dumps({"modules": new}, ensure_ascii=False))
    return ok


def do_write_sd():
    if not verify_sd_src():
        print("SD 源文件校验失败，停止。")
        return False
    drives = list_drives()
    print("\n检测到的盘符：")
    for i, d in enumerate(drives):
        tag = "可移动" if d["removable"] else ("固定" if d["dtype"] == 3 else f"类型{d['dtype']}")
        print(f"  [{i + 1}] {d['root']}  [{tag}]  可用 {fmt_gb(d['free'])}")
    print("  [m] 手动输入路径    [回车] 取消")
    try:
        c = input("选择 SD 卡: ").strip()
    except EOFError:
        return False
    if not c:
        return False
    if c.lower() == "m":
        s = input("输入 SD 卡根目录路径: ").strip().strip('"')
        if not s:
            return False
        sd = Path(s)
    else:
        try:
            sd = Path(drives[int(c) - 1]["root"])
        except Exception:
            print("无效选择")
            return False
    print("目标:", sd)
    if not ask_yes("把组合包写入这个目录的 pilot/ ？"):
        return False
    ok = write_sd(sd)
    if ok:
        print("SD 写入完成 ✓")
    else:
        print("SD 写入校验失败 ✗")
    return ok


def one_click():
    print("""
========== 一键移植：Pilot 框架 + SD 组合包 ==========
将执行（与之前已成功的校色流程一致）：
  1) 只读检查（flash check）
  2) 安装 Pilot AP 补丁（AP DT_INIT + pilot.so）
  3) 【手动】完整冷启动
  4) CP UIPC v4 只读检查 → 安装
  5) 【手动】完整冷启动
  6) 写 SD 组合包（menu_ui 0.5.0 + pilot_dcal V14 + pilot_auto_recog）
要求：相机开机、USB 处于 MSC（海量存储器）模式、电量充足、连接稳定。
注意：步骤 2/4 会写相机固件（Pilot 官方流程）。
""")
    if not ask_yes("开始？"):
        return
    rc = run_logged("01-check", cmd_check())
    if rc != 0:
        print("只读检查失败：确认相机已开机、MSC 模式、USB 驱动（0E76）已装、数据线没问题。")
        pause()
        return

    rc = run_logged("02-pilot-ap-install", cmd_ap_install())
    if rc != 0:
        print("AP 安装失败（看上面的日志）。停止。")
        pause()
        return
    pause("\nAP 补丁已写入。请现在做【完整冷启动】：关机 → 取出电池 ≥10 秒 → 装回 → 开机。\n开机后若相机不是 MSC 模式，请切回 MSC（海量存储器）。\n完成后按回车继续…")

    rc = run_logged("03-cp-check", cmd_cp("check"))
    if rc != 0:
        print("CP 检查失败（确认已冷启动、相机在 MSC）。停止。")
        pause()
        return
    rc = run_logged("04-cp-install", cmd_cp("install"))
    if rc != 0:
        print("CP UIPC v4 安装失败。停止。")
        pause()
        return
    pause("\nCP UIPC v4 已写入。请再做一次【完整冷启动】。\n完成后按回车继续写 SD 组合包…")

    if do_write_sd():
        print("\n全部完成。最后做一次完整冷启动 → MENU → 自定义设置 → Pilot 查看三个模块。")
    else:
        print("\nSD 写入未完成（框架已装好，可稍后单独选「写 SD 组合包」）。")
    pause()


def show_logs():
    LOGS.mkdir(exist_ok=True)
    logs = sorted(LOGS.glob("*.log"), key=lambda p: p.stat().st_mtime, reverse=True)
    for p in logs[:10]:
        print(" ", p.name, p.stat().st_size, "B")
    if logs:
        print("\n--- 最近一个日志尾部 ---")
        txt = logs[0].read_text(encoding="utf-8", errors="replace").splitlines()
        print("\n".join(txt[-20:]))


def selftest() -> int:
    print("== selftest ==")
    for p in (PYEXE, PILOT_TOOL, MAP_A6700, WRITER, PILOT_SO, TRANSPORT, CP_HELPER):
        print("  ok " if p.exists() else "  MISSING ", p)
    print("sd payload:")
    ok = verify_sd_src()
    print("SELFTEST", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main():
    if "--selftest" in sys.argv:
        raise SystemExit(selftest())
    while True:
        print("""
==============================================================
  Sony A6700 屏幕校色 一键移植
  组合: menu_ui 0.5.0 + pilot_dcal V14 + pilot_auto_recog 0.1.0-test.1
==============================================================
  1. 一键移植（推荐：AP → 冷启动 → CP UIPC v4 → 冷启动 → 写 SD）
  2. 只读检查相机（flash check）
  3. 安装 AP 补丁（Pilot 核心）
  4. CP UIPC v4 只读检查
  5. 安装 CP UIPC v4
  6. 写入 SD 组合包
  7. 清理 Pilot staging 残留（flash clean）
  8. 查看最近日志
  0. 退出
""")
        try:
            c = input("选择: ").strip()
        except (EOFError, KeyboardInterrupt):
            break
        if c == "1":
            one_click()
        elif c == "2":
            run_logged("check", cmd_check()); pause()
        elif c == "3":
            if ask_yes("安装 AP 补丁（写相机）？"):
                run_logged("pilot-ap-install", cmd_ap_install())
                print("如成功：请完整冷启动后再做 CP 步骤。")
            pause()
        elif c == "4":
            run_logged("cp-check", cmd_cp("check")); pause()
        elif c == "5":
            if ask_yes("安装 CP UIPC v4（写相机）？"):
                run_logged("cp-install", cmd_cp("install"))
                print("如成功：请完整冷启动。")
            pause()
        elif c == "6":
            do_write_sd(); pause()
        elif c == "7":
            run_logged("clean", cmd_clean()); pause()
        elif c == "8":
            show_logs(); pause()
        elif c == "0" or c == "":
            break
        else:
            print("无效输入")


if __name__ == "__main__":
    main()
