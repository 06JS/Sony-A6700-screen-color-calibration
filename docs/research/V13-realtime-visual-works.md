# V13：自动 apply 终于通了 — v7 跳板（CP 置 dirty → 直接 0xBC64FE(0)）+ gain 折进 MTX2 + 16 格滑动窗口 ENUM

时间 2026-12-20 14:25–14:45。**用户已真机确认：目视校准调色温/饱和等全部参数实时生效（不用切屏）。**

## 1. 自动 apply 成功的方案（v7 trampoline）

前两轮失败回顾：
- v4/v5：UIPC worker trampoline → `0xBCC5D8(0x48, 0x100/0x200)`（OSAL event setter 唤醒 VPH task）→
  **调一格色温就重启**。两个位都重启 → 不是位的问题，是 setter 唤醒 task 这条路不安全。
- v6：trampoline 直接 `bl 0xBC64FE(0)`（output0 的 dirty→apply：检查 dirty→0x54CAC8(0)→
  0x54D4BC/0x54C808/0xBC6B68→清 dirty）→ **不重启了**，但不生效。
  探针以前读错了地址（读旧 v2 的 0x1ACD3D0），修正读 v4+ 的 `kick_data @0x5973a0` 后才看到
  entry=337 kicked=4 → 直接调用确实执行过 4 次，只是没 apply。
- 根因：`0xBC64FE` 里的 `ldr r0,[r5,#0xC0]; cmp r0,#1` 读到 dirty=0 —— AP 用 PCIe DMA 写的
  dirty=1 在 CP 的 D-cache 里看不到（CP 之前缓存过 0）。切屏时 dirty 是 CP 自己 store 的所以能生效。
- **v7 方案（已通）**：trampoline 的 flag=1 分支里：
  1. （按 v4 起）DACR 存/临时 manager → 改 kick_data（flag 清 0、kicked++、entry++、DCCMVAC）→ 恢复 DACR；
  2. **用 CP 自己的 store 把 0x0229A890(output0 dirty) 置 1**：`ldr r0,=0x0229A890; movs r1,#1; str r1,[r0]`；
  3. `movs r0,#0; bl 0xBC64FE` → 看到 dirty=1 → 0x54CAC8(0) → v05 引擎 → 结束时清 dirty。
  4. 返回后照旧 DACR 存/manager 写 ret、DCCMVAC、恢复，再回原 `blx 0x5D5B90` 流程。
- 构建：`v07_kick6.S`（v7）208B @0x597300；**kick_data 移到 0x5973C0**（flag, entry, kicked, ret）。
  嵌入 pilot_dcal（`kKickTramp[208]`，KICK_DATA_VA=0x5973c0）。install_engine 里 `kick_install(cp)`：
  site orig → 写跳板回读 208B → patch site orig(`2df18aee`)→new(`eff041ba`)；已 new 跳过；冲突 -1。
  vis_apply / on_calibration_toggle / on_vis_compare 写完 dirty 后 `kick_arm(cp)`（cp->write
  KICK_DATA_VA, &1, 4；返回 -5 属正常，因跳板自增 entry 导致 verify 不符）。
- **踩的坑（已修）**：v7 初版 `kick_install` 回读仍是 `cp->read(...,176u)`（只读 176 字节去比 208）→
  永远失败 → 日志 "kick trampoline failed"。改成 208 后一次成功。
- 实测（用户确认）：冷启动后 site=eff041ba；调「饱和」→ 实时变色；
  probe：`kick_data_v7 entry=61 kicked=6 ret=491`、counters mtx=7 gamma=7 **gain=0**。
  → 实时路径（0x54CAC8）没调 RGB gain wrapper（与先前结论一致：gain 只在切屏完整块调）。

## 2. gain 折进 MTX2（让所有 8 个参数都能实时）

- 在 `dcal_visual.py`（v2）+ C `vis_build_profile` 里：
  - `w = (wr,wg,wb)` 还是 `(1+R*.004)(1+T*.003)(1+Ti*.0015)` 等；
  - **mtx2[r][c] = round(512 * w[r] * satMtx[S+30][r][c])**（diag(w) 左乘，等效输出增益）；
  - **gain_q8 固定 256**（不再用 GAIN 字段；flags 仍是 0x1B，无所谓）。
  - 预设表不变；6 个 dcal_visual_*.bin 已按新映射重生；selftest 已改。
- 部署 gainfold 版 32336B → 用户确认 **色温也实时变了** ✓（但发现数值只有 -15..-30）。
- 新版 laochen dcl：gain=256,256,256；mtx=478,27,3,8,508,3,8,27,475；gamma 同前。

## 3. ENUM 问题 → 16 格滑动窗口

- menu_ui 的 `PILOT_OPT_CHOICES_MAX = 16`（`pilot_ui_option_2a7.inc`，`pilot_2a7_prepare_choices`
  直接 `if (count>16) count=16`）→ 61 个选项的 ENUM 只显示前 16 个 = -30..-15。用户反馈。
- 解法：**滑动窗口 ENUM**：每个参数仍 16 个选项，但内容是 `kVisValChoices[base..base+15]`，
  base = clamp(cur-8, -30, 15)，即当前值附近 ±8 的 16 个正确数值；选一个=设为该绝对值；
  选完 `vis_rebuild_window` 用新 cur 重建窗口（opt->value = cur-base）→ 可逐次走到 -30..+30。
  - `g_win_base[8]`、`g_win_choices[8][16]`（指针指向 kVisValChoices[]）。
  - `vis_init_options` 中 choices 指向 g_win_choices[i], choice_count=16；init 后 `vis_rebuild_all_windows()`。
  - `vis_sync_sub_values` = rebuild all windows + preset->0；on_vis_preset → `vis_rebuild_all_windows`。
- **踩的坑（已修）**：窗口取 `kVisValChoices[base+i]` 我忘了 +30 → base 为负时越界读 rodata →
  用户看到“数值不对、混入预设项目、拉到底重启”。改成 `kVisValChoices[base+30+i]` 后用户确认 ✓
  （“好了：”）。
- 最终部署：`pilot_dcal_window.so` → `pilot_dcal.so` **32848B**（= 当前 `pilot_dcal_window.c` /
  `pilot_dcal.c` 同步为它），sd_put 回读 match=1；dcal=vis_laochen 新映射。

## 4. 最终状态（probe）

- SD: pilot_menu_ui.so=85232, pilot_dcal.so=32848（window/gainfold/v7 kick 版）, modules.json 49,
  dcal=laochen 新映射（master=1）。`pilot_dcal_window.so` = deployed；`pilot_dcal.so` 同步。
- CP: hooks 67/67 branch；site=`eff041ba`；`kick_data_v7 flag=0 entry=175 kicked=24 ret=491`；
  counters mtx=46/gain=20/gamma=46（gain 的 20 来自切屏过）；master=1 flags=0x1B；
  gain_q8=256,256,256；mtx 478,27,3,8,508,3,8,27,475；gamma=laochen。
- 用户确认：滑动窗口 16 个正确值、可选、能到两端；调色温等**实时生效**不用切屏。
- 其他文件名：`pilot_dcal_stripped.so`(31072 无 kick 版)、`pilot_dcal_kick*.so`/`pilot_dcal_direct*.c`/
  `pilot_dcal_dirtykick.*` 为历史版本；`v07_kick3..6.S/bin` 各版跳板。
- **回退办法**：SD 写回 `pilot_dcal_stripped.so`(31072) + `dcal_visual_laochen.bin` → 冷启动。

## 5. 下一步可做

- 透明工作台样式（ZVE10 风：顶栏/滚轮刻度尺/底部 dock）— 用 pilot_canvas PilotSharedCanvas
  RGBA4444 layer；当前是 Pilot 菜单列表 + 16 格窗口。
- 开机首帧自动 apply：现在只在 vis_apply/on_toggle/compare 时 kick；可考虑 install_engine 完后
  `kick_arm(cp)`（同一条已通的路，低风险）。boot 后 counters=1 表明 boot 也有一次 apply（50% 字段）。
- 把「对比原色」做成按住；亮度档位；preset 等细节。
