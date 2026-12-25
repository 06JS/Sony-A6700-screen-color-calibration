# V19：改 Powerful6700 源码接受 Pilot 状态 — Pilot guard allowlist overlay（离线，未上真机）

时间 2026-12-21 00:20–00:50。用户：「如果是改 powerfull 的源码呢」→「试一下」。

## 思路

Powerful6700 的设备守卫是**纯 Python + 数据**（`device_profile.py::inspect_sectors`），
不像 PowerBox 的 core 在闭源 ELF 里。所以可以**把 Pilot 造成的 guard 差异登记成 recognized 变体**，
而不是去改相机扇区（V17 就是改扇区变砖的）。

## 改动位置（本地 new 源码副本 `a6700-port/powerful-main-new/sony-a6700-powerful-main/应用/`）

1. 新增 `src/a6700_unlock/data/pilot-guard-allowlist.json`
   - `schema:1, kind:"pilot-guard-allowlist"`, `profile_sha256 = c886c999…`（=device-profile.json canonical digest，验证过）
   - `indices`: [0,3,4,29,101,102,103,193,194,195,196,197,198,199,200,201,209]（**17 个**）
   - `records`: 每个 index 的 device/offset/original_sha256（guard 原 sha）/pilot_sha256（Pilot 状态实际 digest）
   - 数据来源：`<local-path>`
     （canonical Pilot install 后：appFw=2523b2ad、CP=61b7 的 device inspect 17 条 issue）
2. `src/a6700_unlock/device_profile.py`
   - 新函数 `pilot_guard_allowlist(profile)`（按 profile digest 校验；返回 index set）
   - `inspect_sectors()`：`pilot_guards = pilot_guard_allowlist(profile) if allow_guard_compatibility else set()`
     ；guard 不匹配时，如果 index 在 allowlist → `recognized_guards.append(index, source="Himpq Pilot a6700 2.00 (AP DT_INIT patch + CP UIPC v4)", patches=["pilot-a6700-2.00-state"])`
     而不是 issues → compatible。
3. 新测试 `tests/test_pilot_guard_allowlist.py`（unittest）：
   - allowlist == 17 indices
   - 合成全 0 sectors → allowlisted index 不进 sector-guard-mismatch issues；recognized ⊆ allowlist。

## 验证（离线）

- `PYTHONPATH=src;tests python -m unittest tests.test_pilot_guard_allowlist tests.test_guard_compatibility tests.test_guard_volatile tests.test_planner`
  → **43 tests OK**。
- smoke：`pilot_guard_allowlist` 返回 17；零扇区合成 → recognized 8 个（其余 9 个 expected=zero 本来匹配），
  没有 allowlist index 落在 guard mismatch 里。

## 待做（需要相机）

1. 相机修回来是官方 2.00 → 用**这个 fork 的源码**跑 `device inspect`（CLI 的 sys.path 要指到 new 源码）。
2. 装 Pilot（AP+CP UIPC v4）→ 再 `device inspect` → 期望兼容（17 条被 recognized）。
   - 若出现新 index → 把它加进 pilot-guard-allowlist 的 indices（数据驱动）。
3. 通过后试 `device unlock --feature fl23 …`（FL23/中文/快门声走 `fl23_package` 自己的 68 条 guard，
   之前查过覆盖不重叠 Pilot 区——但它的运行检查也要实测）。
4. 注意：**没有写过相机扇区**；这个 fork 只是改了软件预期。
5. 这是本地实验 fork，不要提交上游（违反其安全假设，需维护者审核）。

## 记得的旧数据

17 条（index: original guard sha → Pilot actual sha）在 `data/pilot-guard-allowlist.json` records 里。
其中 209 = nflasha5@0 WBI2 头（actual=076a=全零）；101 = /usr/lib 目录（actual 6928…）；
103 = pilot_wbi_hdr.bak 的块内容(4988…) 等。
