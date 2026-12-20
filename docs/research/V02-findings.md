# V0.2：可开关的三通道 Gamma 缩放（RAM-only，2026-12-20）

## 产物
- `v02.c` → `v02.elf` → `v02_blob.bin`（2336 B，trace_record 仍 0x596C24）→ `v02_tables.h`；`v02_install.so`（66 钩子）。
- `v02_setcfg.c/.so`：读 `/tmp/jiritsu/v02.cfg` = 4 个 LE u32 `{enable, r_q16, g_q16, b_q16}`，用 `cp_mem->write`
  写 CP 控制块 `0x01ACD400`（32 B）；`run_v02_setcfg.py <enable> <r> <g> <b>` 写好 cfg 并上传触发。
- `trace2_dump.c/.so` 现在额外读 0x01ACD400 控制块、写 `/tmp/jiritsu/v02_ctrl.bin`，文本行 `CTRL ...`。

## 控制块 0x01ACD400（8×u32）
`[0]=0x324C4143 magic, [1]=enable, [2]=r_q16, [3]=g_q16, [4]=b_q16, [5]=applied_count, [6]=last_sum, [7]=marker(0x5A5A0002)`。
旧 proto 的 state+4592 仍记 last_out（kind62 的 r0）。journal 等 trace2 状态不变。

## v02.c 逻辑
kind65（Gamma wrapper 入口）：若 last_out==0（LCD）且 ctrl.magic==CAL2 且 enable!=0，则对 frame[0] 指向的栈上
u16 数据按通道做 `nv=(v*f+0x8000)>>16`（clamp 0x7ff）：R 从 g+0，G 从 g+49，B 从 g+98（对应 disasm +0/+0x62/+0xC4）；
随后 applied_count++、last_sum=三通道和、marker。EVF（last_out==2）不改。每次 apply 栈缓冲从 record 重建，不累积。

## 实测
- 冷启动后 v02_install：orig_ok=66/66、pre_uninstalled=0、blob 2336 B、patched 66 verify 66/66；
  ctrl 初值 `enable=0 r=g=b=0x10000`。**装后未再改钩子。**
- `run_v02_setcfg.py 1 0xC000 0x10000 0x10000`（R=0.75）→ ctrl 读回 enable=1；随后 dump 读出
  `applied=2 sum=74059 marker=5a5a0002`；用户目视 **LCD 又偏色（与 proto 的 R×0.75 相同）**。
- `run_v02_setcfg.py 0 0xC000 0x10000 0x10000` → 读回 enable=0, applied=0, sum=0；之后 8 轮 LCD apply 没再改数据；
  用户目视 **LCD 已恢复原色**。→ 开关生效，无需重装钩子/冷启动。
- 想把 G 通道也做同样目视验证时，相机又枚举成 HID 096F（多次 Session 报 no Sony MSC）；该步未执行。
  G/B 的偏移来自 Gamma 循环反汇编（+0/+0x62/+0xC4），逻辑已验证 R 通道。
- **结束状态**：v02 66 个钩子仍在 CP RAM，enable=0（LCD 正常）；相机为 HID 096F。冷启动即清除全部 RAM 钩子。
  若继续，先让用户拔插切回 MSC。

## 下一步
1. 切回 MSC 后做 G/B 单通道视觉验证，确认三通道偏移（`r=1,g=0.75,b=1` 应偏品红）。
2. 接真实校准 profile / DCL2；再扩 MTX（0xBCB2A2 的 9 个 u16）与 Gain（0x7328 三字节，0xBA2DD2/DE4/DF6，
   需在对应 wrapper 的 buf 上改）。Gamma 已能 per-channel 调整。
3. 用 Fsys（SD=E:）把配置写到 E:/pilot/...；之后做 Pilot 模块/UI，并最终并入 Powerful6700 能力包。
