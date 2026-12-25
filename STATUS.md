# 成果总览 / Success Summary（截至 2026-12-25）

> 本仓库 = Sony ILCE-6700（A6700）固件 2.00 的 LCD 目视校色（Pilot 模块）。
> 这一页把截至目前「已成功」的内容集中列出：真机验证过的，以及仅离线完成、未上真机的。

## 一句话

- ✅ **真机成功：A6700 FW 2.00 LCD 目视校色（V13 实时生效 + V14 开机自动生效）** —— 8 参数 / 6 预设 / 可开关可回退 / EVF 不受影响。
- 🟡 **离线完成（未上真机）：Powerful6700 + Pilot 共存 fork 的 guard 兼容层（V19 核心 17 条 + V20 FL23 4 guard + entry 42）**。
- ⛔ **没有成功：三方混搭 V17（变砖，已送修回官方 2.00）、PowerBox+Pilot（严格拦截）、整机虚拟机（不做）**。

## 1. 已真机验证（✅ 真成功）

| 项 | 结果 | 验证 |
|---|---|---|
| 校色入口 | MENU → 自定义设置 → Pilot → pilot_dcal.so →「屏幕校色 (LCD)」+「目视校准 ▶」 | 用户真机 |
| 8 参数（−30..+30） | 色温 / 色调 / 饱和 / 对比 / 伽马 / 红 / 绿 / 蓝（16 格滑动窗口 ENUM） | 用户目视 |
| 6 预设 | 自定义 / D65标准 / 老陈·苹果风 / 冷白 / 高对比 / 低饱和 | 用户目视 |
| 实时生效（V13） | 调参数立即生效，无需切屏 | 用户确认「调色温/饱和等全部参数实时生效」 |
| 开机自动生效（V14） | 冷启动 / 唤醒后自动 apply，开机直接是老陈预设色调 | 用户确认「开机直接生效了」 |
| LCD-only | EVF 保持原厂（`0x54CAC8` r0=0 只走 LCD） | 设计 + 验证 |
| 开关 / 重置 / 对比原色 | 「屏幕校色 (LCD)」OFF 立刻回原色；对比原色为临时开关，调参后自动复位 | 用户验证 |
| 配置持久化 | SD：`/pilot/modules/pilot_dcal/dcal.bin`（DCL2 712B）+ `visual.cfg` | `sd_put` 回读 match=1 |
| 依赖框架 | Himpq Pilot：AP DT_INIT patch + CP UIPC v4（PilotManager 安装） | 已验证可用 |

### 成品（可直接用）

- `pilot_dcal.so` 32976 B，sha256 `d3a046c036343087d037785721dd157a8185f9670663cc215a5c6cedf810a154`（V14 最终版）
- `pilot_menu_ui.so` 85232 B，sha256 `12537d3a…`（官方 menu-ui 0.4.0，MIT）
- SD 布局：`/pilot/pilot_menu_ui.so`、`/pilot/pilot_dcal.so`、`/pilot/modules.json`、
  `/pilot/modules/pilot_dcal/dcal.bin`（仓库给的是「老陈」预设）、同目录 `visual.cfg`
- 源码 `src/`、预设 `presets/`、文档 `docs/`

### 验证过的关键数字（老陈预设 DCL）

- `gain_q8 = 256,256,256`
- `mtx2 = 478,27,3,8,508,3,8,27,475`
- 其余见 `docs/CALIBRATION-STATE.md`

## 2. 离线完成、未上真机（🟡）

| 成果 | 状态 | 验证 |
|---|---|---|
| V19 Powerful6700 fork：`pilot_guard_allowlist` 认 17 条 Pilot 态核心 guard（0,3,4,29,101,102,103,193..201,209） | 离线 | unittest 43 OK |
| V20 FL23 原生 reader/writer 补 Pilot 态：4 个 guard 标 `pilot_recognized` + entry 42 加 `pilot_unmanaged_sha256=7c39e75a…` + 重算 profile sha `e3afe279…` + 重建 ELF | 离线 | `test_fl23_package` 58 tests OK（含 unicorn 模拟） |
| 安装器 GUI 源码（tkinter）：SD 检测 / 6 预设滑杆 / 8 参数 / 写 SD + SHA 校验 / 移除模块 | 离线 | `python a6700_cal_installer.py --selftest` PASS；exe 打包未完成（叫停） |
| PowerBox guard 分析：拦截 Pilot 的是 base 1413 guard 里的 `/usr/lib` 0xE880000/0xE880200 + WBI2 nflasha5@0 | 分析 | 离线静态比对 |
| **一键移植工具** `tools/oneclick/`（`一键移植.bat`：AP → 冷启动 → CP UIPC v4 → 冷启动 → 写 SD） | 离线 | `助手.py --selftest` PASS；未真机 |
| **SD 组合包**：menu_ui **0.5.0**（109,816 B `3b14a0a3…`）+ `pilot_dcal` V14 + `pilot_auto_recog` 0.1.0-test.1（38,648 B `9aa5db31…`）+ 老陈 `dcal.bin` | 离线 | 3 个 .so 哈希校验 OK；未真机 |
| **完整套件 zip**（含 runtime，开箱即用）：GitHub Release `portable-v1.0` → `A6700-screen-color-portable-v1.0-win64.zip` | 离线 | selftest PASS；未真机 |

> ⚠️ 相机送修回来是官方 2.00 stock；V19/V20 共存 fork 还没在真机上跑过。只恢复**已成功的校色**：从装 Pilot 开始 → SD 模块即可。

## 3. 失败 / 已否定（⛔）

- **V17 三方混搭**（Powerful6700 + Pilot + FL23/中文/快门声）→ 写了 guard 元数据扇区 → 变砖 → 送修刷回官方 2.00。
  教训：**绝不动 guard / ext4 元数据扇区（superblock/bitmap/inode）**；不要拿 guard hash 当修复清单写回。
- **PowerBox + Pilot**：PowerBox 的 1413 base guard 直接拦截 Pilot（`/usr/lib` 目录、WBI2 头）；core 校验在闭源 ELF → 不走。
- **QEMU 虚拟机**：AlphaPrism `qemu-a6700` 是 research-only 的部分仿真（只到内核/启动链）→ 不做。
- 其他失败教训（v4/v5 event setter 重启、v6 直接 bl 不生效等）见 `docs/research/`。

## 4. 目前状态 / 下一步

- 相机：已送修刷回 **官方 2.00**；校色模块当前不在机上；SD 上的旧 pilot 文件保留未动。
- 下次接上相机（MSC，`054C:0E76`）：
  1. 只读 `device inspect` 确认 stock
  2. 装 Pilot（AP canonical `e65f→2523b2ad` + CP UIPC v4）→ 冷启动
  3. 走 V20：`run_v20_step.py inspect` → backup（可选）→ `pilot-ap` → 冷启动 → `cp-check` → `cp-install` → 冷启动 → `pinspect` → `unlock` → 冷启动验收
  4. 只恢复校色：装 Pilot → 放 SD 模块 → 冷启动 → 菜单验证
- 真机尚未验证：Powerful6700 共存（V19/V20 全部离线）。

## 5. 链接

- GitHub: https://github.com/06JS/Sony-A6700-screen-color-calibration
- 上游：Himpq/Pilot（GPL-3.0）、Himpq menu_ui（MIT）、nolan2628/ZVE10-Plugin、Erlla/sony-a7m4-custom-firmware、AlphaPrism-dev/prism-research、Himpq/FireHydrant 等（见 NOTICE.md）
- 许可：GPL-3.0-only
