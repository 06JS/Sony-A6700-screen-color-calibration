# V0.3：DCL2 profile → LCD Gamma（RAM-only，2026-12-20）

## 产物
- `v03.c` → `v03.elf` → `v03_blob.bin`（2508 B）→ `v03_tables.h`；`v03_install.so`（66 钩子，trace_record 仍 0x596C24）。
- `v03_setcfg.c/.so`：读 `/tmp/jiritsu/dcal.bin`（712 B），`cp_mem->write(0x01ACD400, data, 712)`，回读头部写结果。
- `run_v03_setcfg.py <dcal_path> [on|off]`：可改 master_enable（offset 16）并重算 CRC32（offset12，IEEE，覆盖 [16..712)），上传 dcal.bin，触发并等 `v03_setcfg.result`。
- 测试 profile 由 Erlla `repo/native/display-color-calibration/dcal_calibrate.py build --out ... --lcd-gamma-exp X` 生成；
  `dcal_test_exp105.bin`、`dcal_test_exp130.bin`、`dcal_test_exp130_off.bin`（master=0）。
- 状态计数仍在 state+4592(last_out)/4596(applied)/4600(last_sum)/4604(marker=0x5A5A0003)。trace2_dump 的 `CTRL` 行会按旧 v02 格式误读 DCL 头，仅供 raw 读出，用 `check_proto_state.py`/原始 state 判断。

## CP 中 DCL2 布局（0x01ACD400，712 B）
- 0: magic `DCL2` = 0x324C4344；4: version=1；8: size=712；12: CRC32；
  16: master_enable；20..31 reserved；32: lcd.flags；36..: gain_q8[3]；42: mtx2[9] int16；**60: gamma[3][49] u16**。
- flags：1=ENABLE，4=GAMMA_DIRECT，8=GAMMA_SCALE（见 Erlla dcal_common.h）。
- v03.c 在 kind65（Gamma wrapper 入口，仅 LCD 即 last_out==0）：
  - 若 DCL 头合法且 master_enable!=0 且 lcd.flags&1：
    - flags&4：`gamma[c][i] = dcl_gamma[c][i] & 0x7ff`（DIRECT）；
    - 否则 flags&8：`nv=(stock[c][i]*dcl_gamma[c][i]+512)>>10; clamp 0x7ff`（SCALE，Q10）。
  - EVF（last_out==2）不动。始终只改栈上的临时 u16[3×49]；DCL 配置不被改。

## 真机验证
- 冷启动后装 v03（pre_uninstalled=66；patched 66，verify 66/66），控制区清零（magic 0）。
- 上传 exp1.05 profile（CRC 0x87EBE7B4，flags=0x9 enable+scale，γR[20]=989）：applied=2，sum=79701（原约 80800，轻微变暗）。
- 上传 exp1.30 profile（CRC 0xC782B582，γR[20]=832）：applied=6，sum=74790。用户目视：
  **LCD 变暗/对比变强；切 EVF 正常；切回 LCD 又变暗**（DCL2→闸门→重新 apply 路径成立）。
- 把 master_enable 改 0（重算 CRC=0x2EDEC794）上传后，读回 CP 头 master=0；用户确认 **LCD 恢复原色**。
  （从接用户切屏测试到关闭，mod_count 6→18 是 master=1 期间切 EVF/切回产生的，不是异常。）
- 注：DCL 的 MTX2/GAIN 字段还没有在 A6700 实现；v03 只处理 Gamma；EVF profile 未用。

## 结束状态
- v03 66 钩子在 CP RAM；DCL2 区 master_enable=0；LCD 正常；相机最后应切回 LCD，USB 可能 HID 096F。
- 冷启动清除全部 RAM 钩子（DCL 区在 .bss tail，也清）。CP 官方 UIPC v4 patch 仍在。

## 下一步
1. 用真实测量（dcal_calibrate fit / Argyll .cal）生成 profile；或先接 DCL2 的 MTX2 / GAIN（A7M4 的 M_cal×M_sony、gain×q8）到 A6700 的 wrapper。
2. 把 DCL2 来源改为 SD/持久存放（Fsys E: 可写）；做 Pilot 模块/UI；最终并入 Powerful6700 能力包。
