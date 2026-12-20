# V15：尝试合并到 Powerful6700 — 接入评估 + 研究交接目录

时间 2026-12-20 14:50–15:10。用户：下一步尝试合并到 Powerful6700。

## 做了什么

读了 `repos/sony-a6700-powerful-main`（0.5.6，2026-12-07）的 README、AGENTS、docs/AI-CONTEXT.md、
docs/跨平台与插件化方案.md（§0/§4/§4.1）、docs/FEATURES.md、catalog/capability_packages 概览、
data 结构、研究/照片PPLUT 的目录惯例。

在 Powerful6700 仓库副本里新增 **`研究/屏幕色彩校准/`**（按 研究/照片PPLUT 的“研究交接”惯例；**应用/ 代码、
守卫、适配集一律没改**）：
- `README.md`：功能现状（V13/V14 真机证据）、架构、合并路线（阶段0/1/2/3）、SD 布局、试用/回退、文件清单 SHA。
- `payload/`：`pilot_dcal.so`(32976, v14)、`pilot_menu_ui.so`(85232, 官方0.4.0)、`modules.json`、
  `dcal_visual_{custom,d65,laochen,cool,hicon,lowsat}.bin`（各712）。
- `源码/`：pilot_dcal.c(v14) + visual_tables.h + dcal_visual.py + gen_visual_tables.py + v07_kick6.S + v07_kick3.ld。
- `许可/`：Pilot-LICENSE.txt(GPL-3.0)，menu_ui-LICENSE.txt(MIT, Himpq 2026)。
- `NOTICE.md`：归属（Pilot GPL、menu_ui MIT、ZVE10-Plugin GPL-3.0 预设/公式参考、Erlla 设计参考）。

## 关键评估（为何不是直接加个 feature）

1. **Pilot 依赖**：我们的目视校准是 Pilot 框架（AP DT_INIT patch + CP UIPC v4 patch + SD 模块）。
   Powerful6700 没有这套。
2. **固件身份冲突**：Powerful6700 的 `data/a6700-2.00.json` appFw `normalized_sha256=e65f…` 是 stock；
   Pilot AP patch 改了 appFw（DT_INIT+island），CP UIPC v4 改 CP（sha a103a5dc…）。
   → 无联合验证基线，直接安装会被身份/守卫挡住（或破坏已有组合）。合并需把两套补丁合成统一基线并重算/重验。
3. **能力包契约**（插件化方案 §4）：要「修改定义+流程+验收」三件套、reader/writer ELF、前态/目标/回退/独立回读。
   我们现在只有 Pilot 层实测（用户目视+CP 探针），没有他们的适配集格式。
4. **SD 写入**：Powerful6700 的 Python 源码没找到 SD 文件写入（Fsys / /pilot / DCIM 均无）。
   本功能要写 SD 四个路径；要么新增经审核的步骤，要么 phase1 让用户手动拷卡。
5. 版本 0.5.6；AGENTS 要求：公开仓库不得含个人备份/设备标识/私钥/私人日志；保留上游归属/许可证；
   自动化检查用合成数据、不访问真实相机 —— 我们只加研究目录，没跑/没改应用测试。

## 提议的合并路线（已写入 README）

- 阶段 0（已完成）：`研究/屏幕色彩校准/` 研究交接（源码+payload+许可+回退）。
- 阶段 1（低风险）：Powerful 加准备入口/说明：先决「已用 PilotManager 装 Pilot」，用户拷 payload 到 SD，
  冷启动→菜单调。应用只做文件/说明，不碰守卫/写入器。
- 阶段 2（需维护者）：把 Pilot AP/CP UIPC 与 Powerful 补丁合并成统一 AP/CP 基线、重算哈希/守卫/组合；
  新增声明式 capability（屏幕校色 8 参数→DCL2）。
- 阶段 3（可选）：去 Pilot 化（DCL2 引擎/菜单并入 Powerful 固件补丁）— 工作量大。

## 没做/待定

- 未改 Powerful6700 的 应用/ 任何代码、未新增 catalog feature、未跑其测试套件（无 git，副本改动就是文件）。
- 把改动提交成 PR / 联系维护者由用户决定。
- 现有 Powerful 用户如果已经装过它的功能（appFw 已改），当前 Pilot 的 AP patch 可能装不上（需要
  重新核对 stock hash）；这是阶段 2 的合并基线问题。
