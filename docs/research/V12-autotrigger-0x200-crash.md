# V12：自动 apply 续 — 事件位 0x200 也重启，回退并停止 setter 方案

时间 2026-12-20 14:25–14:40。

## 1. 0x200 实验

- `v07_kick4.S`：把 v07_kick3.S 的 `mov.w r1, #0x100` 改成 `#0x200`；zig arm-linux-gnueabihf 重汇编，
  同样修正 `bl 0xBCC5D8` 相对偏移，得到 `v07_kick4.bin` 176B（布局/地址不变：kick_data 0x5973a0）。
  → task 收到 bit 0x200 时走 `0xBCC4E6(1)`（与切屏时 LCD 更新同一条：0xBA78DE→0xBC64FE→dirty→0x54CAC8(0)）。
- 把 `pilot_dcal_kick.c` 里的 `kKickTramp[]` 换成 v07_kick4.bin → 编译 stripped `pilot_dcal_kick200.so` 32224B。
  部署 `run_sd_put.py install dcal_visual_laochen.bin` 全部 match=1。冷启动后 probe：site=`eff041ba`、
  counters mtx=1/gain=0/gamma=1、kick_area 0、master=1 老陈预设。
- **用户进「目视校准→色温」改一格（不切屏）→ 相机又重启**。
- 结论：**0x100、0x200 两个位都会重启** → 不是某个事件位分支的问题；
  更可能是「从 UIPC worker 的返回路径（trampoline）调用 OSAL event setter `0xBCC5D8`，唤醒 VPH task」
  这一做法本身不安全（上下文/调度/重入等）。**停止该方案。**

## 2. 回退（已确认）

- `pilot_dcal.so` 写回 31072B 的 stripped 无 kick 目视校准版（`pilot_dcal_stripped.so`），dcal=laochen。
- 用户冷启动后 probe：`uipc_trigger_site=2df18aee`(orig)、kick_area 0、counters mtx=1/gain=0/gamma=1、
  master=1 老陈预设、pilot_dcal 31072、menu_ui 85232 → **回到可用的目视校准菜单态**。

## 3. 源码/文件现状

- `pilot_dcal.c` = 无 kick 目视校准版（-s 编译=31072，hash 92b02ab2…，= SD 上在用的）。
- `pilot_dcal_kick.c`（现为 0x200 版）/ `pilot_dcal_kick.so`(0x100 版 32224) / `pilot_dcal_kick200.so`(0x200 版)
  = 会重启的实验分支，**只作留档，不要部署**。
- `v07_kick3.*`=0x100 跳板、`v07_kick4.*`=0x200 跳板。

## 4. 还没试的方向（有重启风险，先问用户）

1. 不唤醒 task，直接在 trampoline（UIPC worker 上下文）里调 `0xBCC4E6(1)`（LCD output update）——
   与 0x200 分支会调的是同一个函数，但省掉 setter/调度。可能同样有问题（它可能假定运行在 VPH task）。
2. 直接调 `0x54CAC8(0)`（upper apply：建数据→写硬件 register），也需谨慎。
3. 找另一个不是 UIPC 返回路径的 hook 点（比如某些周期性、线程上下文的函数）。
4. 不再折腾自动 apply：用可用的目视校准菜单（改完切 EVF→LCD），或做透明工作台（pilot_canvas）。

**当前相机：MSC；目视校准菜单可用（需切屏）；master=1 老陈；site orig；hooks 67/67 branch。**
