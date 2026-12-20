# V14：boot/wake 自动 apply 也通了（用户确认开机直接生效）

时间 2026-12-20 14:45–15:00。

## 改动（`pilot_dcal_v14.c` → `pilot_dcal.so` 32976B）

1. `install_engine()` 末尾：`if (krc == 1) { kick_arm(cp); logmsg("boot/wake auto-apply kicked"); }`
   —— 冷启动 module init、休眠唤醒后看门狗重装、任何 install_engine 完成后都会：
   CP 侧置 dirty=1 → 直接 `0xBC64FE(0)` → `0x54CAC8(0)` → 引擎 → 立刻生效。
2. `vis_apply(1)` 里把 `g_vis_sub[10].value = 0`（「对比原色」开关在正常调参后自动复位为 OFF，
   不会出现 UI 说对比但实际已是校准态）。
3. v13 的 8 参数（gain 折进 mtx）、16 格滑动窗口 ENUM 不变。
   编译 `-O2 -s` → 32976B，sd_put 回读 match=1，dcal=vis_laochen 新映射，master=1。

## 验证

- 用户完整冷启动、**未切屏未调参**：**「开机直接生效了」**（LCD 直接是老陈预设的色调）。
  → A6700 目视校准的完整链：SD 载入 → module init → 装 67 hooks + v7 跳板 → kick_arm →
  实时写 DM/dirty → 0xBC64FE(0) 直接 apply。开机首帧、调参、切换 master、对比、唤醒全部自动生效。
- 冷启动后相机 USB 暂时不在（用户可能没插/还在 HID）；待重新接 MSC 后可再 probe 记录 counters。
  之前 v13 状态：site eff041ba, kick_data_v7 entry=175 kicked=24 ret=491, counters mtx=46/gain=20/gamma=46；
  v14 冷启动后 counter 预计仍有 boot apply 的计数。
- 回退：SD 写回 `pilot_dcal_stripped.so`（31072 无 kick 旧版）+ dcal_visual_laochen.bin → 冷启动。
  更早的 `pilot_dcal_kick*.so`/`pilot_dcal_direct*` 为重启历史版，勿用。

## 仍可继续完善（非必须）

- 休眠→唤醒实测（watchdog 会 install_engine → 现在应自动 kick，需用户验证）。
- 自定义预设的保存（现在 6 个预设固定；「自定义」=全 0）；可存用户自定义 vector。
- 亮度档位（ZVE10 有 6 档，我们暂无）。
- 对比原色目前是 toggle（不是按住）；菜单 UI 无法做按住。
- 透明悬浮工作台（已决定不做）。
