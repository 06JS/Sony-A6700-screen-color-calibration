# V04/V05：MTX2、Gain 接入 + 全部 DCL2 校色操作符（RAM-only，2026-12-20 上午）

## 文件与当前实现
- `v04cap.c`（v04 的 snapshot 版）、`v04.c`（+MTX2）、`v05.c`（**精简最终版**：Gamma+MTX2+Gain）。
- `gen_v05_hooks.py` → `v05.S` / `v05_hooks.json`：67 个钩子 = 昨天 66 个 + **kind66 @ 0xBCB250（RGB Gain wrapper）**。
  stub66=0x596C14；blob 大小 **2804 B**（0x5965E4 起，cave 3672 B）；trace_record 0x596C3C。均 ARM/Thumb 正常。
- `v05_install.so`：从 v04 卸 66 个 branch→orig，写 blob/state，patch **67/67** 并回读（实测 OK）。
  装完后 DCL2 区清零（master=0）。`v05_tables.h` 内嵌 67 钩子原字节/分支字节。
- 上传 profile 仍用 `run_v03_setcfg.py <dcal> [on|off]`（v03_setcfg 只写 712 B DCL2，不依赖版本）。
- 读取：`trace2_dump.so` 仍可用（state 已不再写 histogram/journal，只写 state+4592 last_out；它会读 0x1ACD200 的 512B snap）。
  **计数器在 0x01ACD3C0**（在 snap 偏移 0x1C0）：
  `[0]=mtx_count, [1]=gain_count, [2]=gamma_count, [3]=last_gamma_sum`。
  `parse_v05counters.py` 解析。

## v05.c 逻辑（只 LCD：state+4592 last_out==0；DCL2 头合法 master!=0、flags&1）
- **MTX2** kind63（0xBCB2A2 wrapper，r0=u16[9] 数据指针）：flags&2。
  - 原厂 stock 数据为 **单位阵 Q9**：`[512,0,0, 0,512,0, 0,0,512]`（snapshot 抓到的 stock）。
  - 硬件 raw u16 为 **列主序 signed 11-bit**：`hw[col*3+row]=M[row][col]`。
  - DCL2 `mtx2[9]` int16 在文件 **offset 42**，逻辑 row-major Q9。
  - 解 stock→row-major `b[row][col]=sign11(hw[col*3+row])`；`M_out=M_cal*M_sony`；
    `out[col*3+row]=clamp_s11((sum+256)>>9)`，写回 wrapper 数据缓冲 `m[col*3+row]=o&0x7ff`。
  - 验证：diag (0.75,1,1) → 用户：LCD 偏青绿，EVF 正常，回 LCD 又偏。计数 mtx=2。
  - **方向验证**：循环矩阵 row-major `[0,512,0, 0,0,512, 512,0,0]` → 用户确认 **红→蓝、绿→红、蓝→绿** ，
    说明按 A7M4 的列主序打包正确（反了会是红→绿…）。文件 `dcal_test_mtx_cycle.bin`，CRC 0x69BECA9C。
- **Gamma** kind65（0xBCB3A2 wrapper，r0=u16[3×49]）：flags&4 DIRECT 用 11-bit 值；flags&8 SCALE 用 Q10 因子
  `nv=(stock*gamma+512)>>10`，clamp 0x7ff；gamma 数组在 DCL2 **offset 60**。只在 mode!=0 时计 gamma_count。
  （修了 v03 一个 bug：先前 flags 只有 MTX 时也会增 gamma 计数；v05 不再。）
- **Gain** kind66（**0xBCB250** wrapper）。参数：r0,r1,r2 = 0x7328 三个字段 bits 0/8/16 = **R,G,B**，r3=record index。
  r0→[r6+0x404]（bit0，R），r1→[r6+0x400]（bit8，G），r2→[r6+0x3FC]（bit16，B）。
  DCL2 gain_q8[3] u16 在 **offset 36**。flags&16：`nv=(v*gq+128)>>8` clamp 0..255，写回 `frame[0..2]`
  （trace_record 的 frame 是 stub push 的保存寄存器区，返回时 pop 生效）。
  - **Gain wrapper 不在基础 apply 里被调**：上传 gain profile 后 counter=(6,0,0,0)，LCD 无变化；
    用户只切到 EVF 再切回 LCD 后 counter=(6,**5**,0,0)，用户确认 **LCD 偏青绿、EVF 正常**。→ 切屏完整字段块才写 gain。
  - 测试文件 `dcal_test_gain_r075.bin`（flags=0x11, gain=(0.75,1,1), CRC 0x02D6993C）。

## 运行/结束状态
- 上传 gain profile 的 master=1 时测完；已写回 `run_v03_setcfg.py dcal_test_gain_r075.bin off`
  （master=0, CRC 0xEB8AEB2A）。随后新的 apply 后读回 counters **仍 (6,5,0,0)** → 没再施加修改。
- 结束时 v05 的 **67 个钩子仍在 CP RAM**，DCL2 master=0（LCD 应恢复原色），相机在某次会话后可能 HID 096F。
  **冷启动清全部 RAM 钩子，CP 官方 UIPC v4 patch/Pilot 仍保留。**

## 剩下（到成品）
1. 真实测得/生成的完整 DCL2 profile（Gamma+MTX2+Gain 一起）端到端验证。
2. 持久化：从 SD `E:/`（Fsys 可`stat`，写未测）读 dcal.bin；开机自动装 v05 blob/写 DCL2；休眠/唤醒处理；
   Pilot 模块 + 简单 UI（开关/配置）。
3. 并入 Powerful6700 的扇区/守卫回归（或先做成 Pilot SD 模块）。
