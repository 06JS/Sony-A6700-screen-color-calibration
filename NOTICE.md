# NOTICE / 致谢与上游归属

本仓库（Sony A6700 屏幕色彩校准 · Pilot module）以 **GPL-3.0-only** 发布。
下面列出它借助 / 参考的项目，以及具体借了什么。**没有索尼固件文件、设备标识或私人备份**被包含。

## 上游项目

| 项目 | 许可 | 借用了什么 |
|---|---|---|
| [Himpq/Pilot](https://github.com/Himpq/Pilot) | GPL-3.0-only | 运行框架 / SDK：AP DT_INIT loader、`cp_mem`（UIPC v4）read/write/patch、menu_ui 的选项注册 API、SD 文件 API；本仓库 `sd/pilot/pilot_menu_ui.so` 是官方 **menu-ui v0.4.0** 发布件（85232 B，原样，模块许可 MIT，© 2026 Himpq，见 `licenses/menu_ui-LICENSE.txt`）。 |
| [nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) | GPL-3.0 | 8 参数目视校准的**语义/预设值/公式**：色温/色调/饱和度/对比/伽马/红/绿/蓝、sat=1+S·0.025、gamma exp=2^(−G·0.015)、对比 S 曲线、6 个预设的数值（含「老陈/苹果风」）。我们在 A6700 的 C/Python 里独立重写，未抄其代码。 |
| [Erlla/sony-a7m4-custom-firmware](https://github.com/Erlla/sony-a7m4-custom-firmware) | GPL-3.0 | **Method 18「屏幕色彩校准（目视校准）」的总思路**：CP VPH P1 post-blend、RGB Gain / MTX2 (Q9) / 49 点×3 Gamma 的布局、DCL2 配置概念和校准数学。我们把它移植到 A6700 2.00（未用 A7M4 地址）。 |
| [AlphaPrism-dev/prism-research](https://github.com/AlphaPrism-dev/prism-research) | MIT | A6700 CP 的静态普查/契约文档（VPH 单元、cp-map 等）——研究参考。 |
| [Himpq/FireHydrant](https://github.com/Himpq/FireHydrant) | MIT | A6700 CP 内存研究 / CP_RESEARCH 参考。 |
| [OlliV/fx30_fw](https://github.com/OlliV/fx30_fw) | 见其仓库（Other） | 固件 `.dat` 解密/解包工具（用于离线分析官方固件；未包含其代码）。 |

## 开发/分析工具（非代码来源）

- Zig（`zig cc` 交叉编译 aarch64）
- Python 3 + Capstone、pyelftools、unicorn、ext4（分析 / 生成）
- Himpq PilotManager（安装/管理 Pilot 框架与 patch 的工具）

## 引用说明

- 本仓库的 `src/`、`sd/pilot/pilot_dcal.so`、`presets/*.bin`：作者自写，GPL-3.0-only。
  `sd/pilot/pilot_menu_ui.so` 为 Himpq 官方发布件（MIT）。
- `tools/oneclick/sd/pilot/` 中的 `pilot_menu_ui.so`（官方 MenuUI 0.5.0，MIT）与 `pilot_auto_recog.so`（Auto Subject Recognition 0.1.0-test.1，Himpq/Pilot release 发布件）来自 Himpq/Pilot；`pilot_dcal.so` 与 `dcal.bin` 为本项目。
- 若转载/二次分发，请同时保留本 NOTICE 与 `licenses/` 下的许可文本。
- 本仓库与 Sony 公司无关；修改固件可能影响保修、导致数据丢失或无法启动，风险自负。
