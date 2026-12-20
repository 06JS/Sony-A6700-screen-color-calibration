# V11：目视校准模块真机部署成功（菜单版）；kick 集成→调参后相机重启→回退

时间 2026-12-20 14:00–14:25（Asia/Shanghai）。

## 1. SD 部署踩坑：cmd16 >40000B 截断 → strip 后 31KB 可直传

- 首次用 `run_sd_put.py install dcal_visual_custom.bin` 部署新版 `pilot_dcal.so`（60240B）：
  menu_ui 85232 回读 match=1，dcal/manifest 正常，但 **pilot_dcal 被截成 40000B → SD 上读回 `readback=40000 match=0`**。
  这就是 V07 记的 Jiritsu cmd16 >~40000B 截断。SD 一时是坏的 pilot_dcal。
- 解决：`zig cc ... -O2 -s`（strip）。60240 → **31072B**，<40000，单次 cmd16 上传成功：
  `local /tmp/jiritsu/pilot_dcal.so len=31072 ... readback=31072 match=1`。
- 重新部署 `run_sd_put.py install dcal_visual_custom.bin`：menu_ui 85232 match=1、pilot_dcal 31072 match=1、
  manifest 49 match=1、dcal 712 match=1。→ SD 状态：`pilot_dcal.so=31072`（stripped，目视校准版），
  `dcal.bin=vis_custom`（master=1，8 参数全 0=恒等，flags 0x1B）。
- 冷启动：探针看到 DCL master=1 flags=0x1B gain 256/256/256 mtx 单位 gamma 1024，hooks 67/67 branch。
- **用户实测：MENU→自定义设置→Pilot→pilot_dcal.so 能看到「屏幕校色 (LCD)」+「目视校准 ▶」；
  菜单能进去调参/选预设，但 LCD 要切一次 EVF→LCD 才变化（没有实时）。**
  用户选了「老陈/苹果风」预设 → 探针读 DCL：master=1 flags=0x1B，
  gain 254,259,256；mtx 482,27,3,8,501,3,8,27,476；gammaR=1024,1013,865,828,...（= dcal_visual_laochen），
  counters mtx=53/gain=49/gamma=53（那段时间多次 apply）。→ **目视校准菜单逻辑（8 参数/预设/重建 DCL/写 SD+CP）真机可用。**
  期间 probe 的 `v07_probe.c` 增加读 `0x4A7E7A` 的 4 字节和 kick_area 16B（仍保留）。

## 2. 把 v4 跳板集成进 pilot_dcal → 调参后相机重启 → 已回退

- 改 `pilot_dcal.c`（副本 `pilot_dcal_kick.c`）：
  - 加入 `kKickTramp[176]`（v07_kick3.bin）+ `kick_install()`：site 为 orig 时写跳板 0x597300（回读）→
    patch 0x4A7E7A orig→`eff041ba`；若已是 new 就跳过；冲突返回 -1。
  - `install_engine()` 67 hooks verify 之后调用 `kick_install(cp)`（只装跳板，**不在开机时 arm**）。
  - `vis_apply()` / `on_calibration_toggle()` / `on_vis_compare()` 写完 dirty 后调用 `kick_arm(cp)`：
    `cp->write(KICK_DATA_VA(0x5973a0), &1, 4)` → UIPC code write → 返回路径进跳板 → flag=1 →
    `bl 0xBCC5D8(0x48,0x100)`（setter）。
  - 编译 stripped：`pilot_dcal_kick.so` **32224B**；部署（`run_sd_put.py install dcal_visual_laochen.bin`）
    回读 match=1；冷启动后 probe：site=`eff041ba`（跳板装上），counters mtx=1/gain=0/gamma=1，
    kick_area flag=0 entry=0 kicked=0。
  - **用户去「目视校准」把色温改一格 → 相机重启**（用户报“重启”）。
  - 重启后 probe：site 仍 `eff041ba`（模块 boot 时重新装跳板），counters mtx=10/gain=9/gamma=10
    （比刚开机多）。kick_area 0/0/0（CP 被重置过）。→ kick（事件0x48 bit 0x100）→ VPH task 醒来做
    0xBCC544 全帧 apply → **某种异常导致相机重启**；具体崩在哪（setter 调用本身？0x100 分支？
    UIPC worker 上下文调用 setter 不安全？）还没有定论。**不要把这个路径当可用方案。**
- **回退**：SD 再写回 31072B 的 no-kick 版（`pilot_dcal_stripped.so`，= 用当前 `pilot_dcal.c` 重建 hash 一致
  92b02ab2…）；`dcal=laochen`。用户冷启动后 probe：
  `uipc_trigger_site=2df18aee`(orig)、`kick_area=0`、`counters mtx=1/gain=0/gamma=1`、master=1、
  gain 254,259,256 / laochen、size pilot_dcal.so=31072 → **回到可用的目视校准菜单态**。
- 当前源码状态：`pilot_dcal.c` = 无 kick 的目视校准版（编译 -s → 31072，与 SD 上一致）；
  `pilot_dcal_kick.c` = 带 kick 的崩溃分支（留档，不要部署）；`pilot_dcal_v07.c/.so` = 旧 V07 无目视校准版。

## 3. 结论 / 下一步

- ✅ 真机可用：目视校准菜单（8 参数 ENUM ±30、6 预设、重置、对比原色 toggle）→ 重建 DCL2 → 写 CP/SD；
  需切一次 EVF→LCD 才 apply。**用户已经用过「老陈」预设。**
- ❌ 自动 apply：经 UIPC worker→trampoline→`0xBCC5D8(0x48,0x100)` 会重启相机，已回退。
  下一步可以试其它事件位：如位 **0x200**（task 里走 `0xBCC4E6(1)`，与切屏时同一条“output 更新”路径：
  0xBA78DE→0xBC64FE→dirty→0x54CAC8(0)）；或别从 UIPC worker 调 setter。
  每次试都有重启风险，先确认回退路径（SD 放回 31072 no-kick 即可）。
- 🔲 样式版（透明工作台，ZVE10 风）还没做：需要 pilot_canvas 的 PilotSharedCanvas RGBA4444 layer 叠 Live View。
- 当前相机：MSC，V07-衍生可用状态：module 31072、menu_ui 85232、dcal laochen master1、site orig、hooks 67/67 branch。
  USB 传输仍不稳定：sd_put（<40KB 分块）能成功，>40KB 的 Jiritsu 测试模块（kick3 60KB）反复失败——以后
  跑实验模块也要能用 SD 部署或 strip。
