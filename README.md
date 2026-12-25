# Sony A6700屏幕颜色校准

（Sony ILCE-6700 FW 2.00 · LCD 目视校准 · Pilot 模块）

Sony **ILCE-6700（A6700）固件 2.00** 的 LCD 目视校色：通过 [Himpq/Pilot](https://github.com/Himpq/Pilot)
框架加载的 AP 模块 + CP post-blend 显示引擎补丁。**LCD-only，EVF 保持原厂**；8 个参数改完**实时生效**，
冷启动/唤醒**开机自动生效**，可随时关回原色。

> **English**: LCD-only visual color calibration for the Sony ILCE-6700 (FW 2.00), implemented as a
> Pilot framework module plus a CP post-blend hook engine. 8 parameters (temperature, tint, saturation,
> contrast, gamma, R/G/B) and 6 presets; changes apply in real time and on cold boot; EVF is untouched.
> Requires the Pilot framework (AP DT_INIT patch + CP UIPC v4 patch). See [NOTICE.md](NOTICE.md) for
> upstream credits. GPL-3.0-only.

状态：在作者的一台 ILCE-6700 / 2.00 上做过真机验证（用户目视 + CP 内存探针，2026-12-20）。
**项目目前暂停（2026-12-20），仅供研究参考；不保证其他机器/固件版本。** 见 [docs/CALIBRATION-STATE.md](docs/CALIBRATION-STATE.md)。

## 成果总览（截至 2026-12-25）

| 范围 | 状态 |
|---|---|
| **A6700 2.00 LCD 目视校色 V13/V14**（8 参数 / 6 预设 / 实时 / 开机自动 / 可回退） | ✅ **已真机验证** |
| Powerful6700 + Pilot 共存 fork guard 兼容层（V19 核心 17 guard + V20 FL23 原生载荷） | 🟡 仅离线（tests OK），未上真机 |
| 安装器 GUI 源码（tkinter，写 SD + 校验 / 预设 / 8 参数） | 🟡 离线 selftest PASS；exe 未完成 |
| 一键移植工具（`tools/oneclick/`：bat 交互 + SD 组合包 menu_ui 0.5.0 + dcal V14 + pilot_auto_recog 0.1.0-test.1） | 🟡 离线 selftest PASS，未真机 |
| V17 三方混搭 / PowerBox+Pilot / 整机虚拟机 | ⛔ 未成功或不做 |

完整清单、证据、失败教训与下一步：[STATUS.md](STATUS.md)

## 特性

- 8 参数（−30..+30）：**色温、色调、饱和、对比、伽马、红、绿、蓝**（菜单里是 16 格滑动窗口 ENUM）
- 6 预设：自定义 / D65标准 / **老陈·苹果风** / 冷白 / 高对比 / 低饱和
- 「屏幕校色 (LCD)」总开关、重置、对比原色（临时）
- 改参数**实时**生效（v7 跳板：CP 置 dirty → `0xBC64FE(0)` → `0x54CAC8(0)` → 引擎）
- 冷启动 / 唤醒（watchdog 重装）后**自动 apply**
- 配置存 SD：`dcal.bin`（DCL2 712B）+ `visual.cfg`（8 参数文本）

## 安装（前提：已有 Pilot 框架）

需要相机上已经装好 **Pilot** 的 AP DT_INIT patch + **CP UIPC v4** patch（由 PilotManager 安装）。
然后把 `sd/pilot/` 整个目录拷到 SD 卡根（即 `/pilot/...`）：

```
/pilot/pilot_menu_ui.so               官方 menu_ui 0.4.0（MIT）
/pilot/pilot_dcal.so                  ← 本项目的模块（V14 最终版，32976B）
/pilot/modules.json                   {"modules":["pilot_menu_ui.so","pilot_dcal.so"]}
/pilot/modules/pilot_dcal/dcal.bin    当前生效的 DCL2（本仓库给的是「老陈」预设）
```

完整冷启动 → 开机即生效。
菜单：**MENU → 自定义设置 → Pilot → pilot_dcal.so** → 「屏幕校色 (LCD)」+「目视校准 ▶」。

回退：把「屏幕校色 (LCD)」改 OFF（立刻恢复原色）；或把 `pilot_dcal.so` 从 `modules.json` 去掉后冷启动。

### 6 个预设（向量：色温,色调,饱和,对比,伽马,红,绿,蓝）

| 预设 | ID | 值 |
|---|---|---|
| 自定义 | custom | (0,0,0,0,0,0,0,0) |
| D65标准 | d65 | (6,2,0,2,0,0,0,0) |
| 老陈/苹果风 | laochen | (-1,-3,-3,-2,-15,0,1,0) |
| 冷白 | cool | (-8,0,4,6,2,0,0,0) |
| 高对比 | hicon | (2,0,6,12,5,0,0,0) |
| 低饱和 | lowsat | (0,0,-14,2,0,0,0,0) |

## 一键移植工具（`tools/oneclick/`）

给已刷回官方 2.00 的相机恢复「Pilot 框架 + 校色/自动识别 SD 组合包」。
- **⬇ 开箱即用完整套件（内置 runtime，解压 → 双击 `一键移植.bat`）：[A6700-screen-color-portable-v1.0-win64.zip](https://github.com/06JS/Sony-A6700-screen-color-calibration/releases/download/portable-v1.0/A6700-screen-color-portable-v1.0-win64.zip)**

- 内容：`一键移植.bat`（交互菜单）+ `助手.py` + `cp_helper.py` + `sd/pilot/`
  （`pilot_menu_ui.so` **0.5.0** + `pilot_dcal.so` V14 + `pilot_auto_recog.so` 0.1.0-test.1 + `dcal.bin` 老陈预设 + `modules.json`）
- 前置：release 的**完整套件 zip 已内置 runtime**（开箱即用）。若用源码仓库里的 `tools/oneclick/`（仓库不带 runtime 二进制）：把 `...\PilotManager\runtime` 复制到 `tools/oneclick/runtime`，或设置环境变量 `PILOT_RUNTIME`。
- 用法：相机开机、USB 切到 **MSC** → 双击 `一键移植.bat` → 选 1 一键移植：
  只读检查 → 装 Pilot AP → 提示冷启动 → CP UIPC v4 检查/安装 → 提示冷启动 → 选 SD 卡写入组合包。
- 分步菜单：2 只读检查 / 3 AP 安装 / 4 CP 检查 / 5 CP 安装 / 6 写 SD / 7 清 staging / 8 日志。
- ⚠️ **尚未真机验证**（离线 selftest PASS）。`menu_ui 0.5.0` 是新组合，`pilot_dcal` 的菜单需真机确认；旧的 `sd/pilot/`（menu_ui 0.4.0 + dcal）仍是已真机验证的配置，留作回退。
- `pilot_auto_recog.so` 来自 Himpq/Pilot release `auto-recog-v0.1.0-test.1`（38,648 B，sha256 `9aa5db31…`），依赖 MenuUI。

## 仓库结构

```
src/       pilot_dcal.c（主模块：菜单 + 8 参数 → DCL2 + v7 跳板 + 开机 apply）
           visual_tables.h（生成的 gamma/contrast/sat 表）
           dcal_visual.py / gen_visual_tables.py（host 端映射与表生成）
           v07_kick6.S / v07_kick3.ld（v7 跳板汇编参考）
sd/pilot/  拷到 SD 的成品（含官方 menu_ui）
presets/   dcal_visual_*.bin × 6
docs/      IMPLEMENTATION.zh.md（思路与实现方式）、CALIBRATION-STATE.md（参数/哈希冻结档案）、research/（V02..V20 过程记录）
licenses/  menu_ui-LICENSE.txt (MIT) 等
tools/oneclick/  一键移植工具：bat + 助手.py + cp_helper.py + sd 组合包(menu_ui 0.5.0/dcal V14/auto_recog)
LICENSE    GPL-3.0-only
NOTICE.md  上游项目与许可
```

## 重新编译

```sh
zig cc -target aarch64-linux -shared -nostdlib -fPIC -O2 -s -o pilot_dcal.so src/pilot_dcal.c
```

必须 `-s`：不 strip 约 60 KB，会被 Jiritsu cmd16 的 ~40 KB 上限截断；strip 后 32976 B。
`src/` 里的 `.c` 需与 `visual_tables.h` 同目录（或 -I 指向 src）。
`v07_kick6.S` 是跳板参考源码，实际嵌入 C 的 208 字节 `kKickTramp[]` 已修正 BL 偏移。

## 实现原理（摘要）

- CP 的「上层 apply」入口 `0x54CAC8`，r0=0 是 LCD、2 是 EVF → 只改 LCD。
- 67 个 Thumb 钩子挂在 P1 setter / gamma writer；一张 712B 的 **DCL2**（`0x01ACD400`）描述校准：
  master、flags、gain_q8[3]、mtx2[9]、gamma[3][49]。
- 8 参数 → 通道因子 w[r] 折进 3×3 矩阵（`mtx2[r][c]=round(512*w[r]*satMtx[S][r][c])`），
  gain_q8 固定 256（因为 gain wrapper 只在切屏完整块被调）；gamma/contrast 用查表 Q10 scale。
- 实时：UIPC worker 返回点 `0x4A7E7A` → 跳板 `0x597300`（208B）→（CP 自己 store）
  dirty `0x0229A890`=1 → `bl 0xBC64FE(0)` → `0x54CAC8(0)` → 引擎 → 清 dirty。
- 开机：`install_engine()` 末尾 `kick_arm()`。
- 菜单：`menu_ui` ENUM 上限 16 → **滑动窗口**（当前值附近 ±8 的 16 个值，选完窗口重建）。

完整细节 / 地址 / 失败教训：[docs/IMPLEMENTATION.zh.md](docs/IMPLEMENTATION.zh.md)。

## 已知坑（务必看）

- ⛔ **不要写 guard / ext4 元数据扇区**（superblock/bitmap/inode）——曾因此变砖（V17）。
- ⛔ 不要从 UIPC worker 调 OSAL event setter `0xBCC5D8`（0x100/0x200 都会重启）。
- ⚠️ Pilot 与 **PowerBox** 不兼容（PowerBox 严格拦截 Pilot）；与 Powerful6700 的共存方案未验证成功。
- 只适配 A6700 2.00；地址全是该固件版本的。

## Keywords / 搜索关键词

Sony A6700, ILCE-6700, Sony Alpha, screen color calibration, display color calibration, LCD color calibration, LCD tint, color temperature, gamma, saturation, contrast, color matrix, Pilot module, A6700 firmware 2.00, 屏幕颜色校准, 屏幕校色, 屏幕色彩校准, 目视校准, 色温, 色调, 饱和, 对比, 伽马, 老陈, 苹果风

## 许可与致谢

本项目代码 **GPL-3.0-only**；详见 [LICENSE](LICENSE)。
第三方（Pilot、menu_ui、ZVE10-Plugin、Erlla A7M4 等）见 [NOTICE.md](NOTICE.md)。

与 Sony 无关；修改固件有变砖/保修风险，风险自负。
