# V06：Pilot 模块 + SD 持久化自动加载（2026-12-20 中午）

## 重要发现：SD 的 Fsys 盘符每次会话/启动都会变
- 观测到的盘符：E(昨天最初) → K → M → N → B(读 log) → F → E → H …。**不能硬编码；每次会话内扫描 A–Z 的 `%c:/pilot`（或 `%c:/DCIM`）**。
- 有时会话刚连上时 Fsys 还未就绪（stat 全 NOT_FOUND / drive=none），需要在同一会话内重试几秒（`sd_read.c` 已加 80×100ms 重试）。
- Fsys 函数可通过 `dlsym(RTLD_DEFAULT, "Fsys_Stat"/"Fsys_Open"/"Fsys_Read"/"Fsys_Write"/"Fsys_Flush"/"Fsys_Close"/"Fsys_Mkdir")` 拿到（Jiritsu AP .so 与 appFw/Pilot 同进程）。
  `Fsys_Open(path,&handle,1)` 读；`Fsys_Open(path,&handle,0xE)` **创建/写**；`Fsys_Write`/`Fsys_Flush`/`Fsys_Close`。
  `Fsys_Mkdir(path)` 可建目录。
- 首次探测：`/pilot` 目录存在，但 `modules.json` 和 `/pilot/modules` 都不存在（NOT_FOUND）。
- 写测试 `K:/pilot/sd_probe.bin` 成功、回读一致。之后部署时盘符 N:，后来又变成其他；每次动态扫描。

## 相关文件（都在 a6700-port/）
- `sd_probe.c`, `sd_probe_k.c`, `sd_probe_dyn.c`, `sd_scan.c`：SD 探测/读 modules.json/测试写。
- `sd_read.c/.so` + `run_sd_read.py <相对SD路径> <本地输出>`：读 SD 文件（统计/回读/日志）；自动扫盘符并重试。
- `sd_put.c/.so` + `run_sd_put.py install|disable`：扫描盘符 → Fsys_Mkdir → 读 `/tmp/jiritsu/pilot_dcal.so` 与 `/tmp/jiritsu/modules.json` 写到 `<d>:/pilot/...` → 回读长度+FNV 验证。
  实测输出：found_drive=N，mkdir modules=0/pilot_dcal=0，pilot_dcal.so write=14152 readback=14152 match=1；modules.json=30 match=1。
- `pilot_dcal.c` → `pilot_dcal.so` (14152 B)：**Pilot 模块**（AArch64 freestanding，-nostdlib，导出 `pilot_module_init`）。
  - `#include "v05_module_tables.h"` (kHooks 67 + kTraceBlob 2804) 与 `v05_embed_dcl.h`（内嵌 DCL2 `dcal_test_mtx_r075.bin`，master=1 flags=0x3 MTX R 0.75）。
  - init：检查 api->cp_mem → 重试 read 0xBA3140 最多 120×50ms → 逐 site 读，只允许 orig/branch，有冲突就返回 0 并 log → 写 blob 0x5965E4 → 清 state+4592 与 counters 0x1ACD3C0 (16B) → 写 DCL2 0x1ACD400 → cp->patch 未装的 site → 回读 67/67，mlog 写日志，return 0。
- `v05_module_tables.h` 是 `v05_tables.h` 的拷贝（用于 module include）。

## 冷启动验收（成功）
1. 部署后引导（**完整冷启动**，RAM 钩子被清）：SD 文件 `<drive>:/pilot/pilot_dcal.so` 与 `modules.json`=`{"modules":["pilot_dcal.so"]}`。
2. Pilot SD `pilot/log.txt`（通过 Fsys 读回）：
   - `Pilot startup: Fsys mount succeeded on drive A ... gate=open`
   - `Pilot modules.json loaded count=1`
   - `name=pilot_dcal.so Pilot module loading index=1/1 path=/tmp_wbshd/pilot/modules/pilot_dcal.so`
   - `name=pilot_dcal.so Pilot module initialized index=1/1 status=0`
3. `pilot/modules/pilot_dcal/module.log`：`pilot_dcal: v05 installed and DCL2 written`（时间 1970-01-01T00:00:07Z，Pilot 的 RTC 尚未同步）。
4. **刚冷启动后 LCD 还没变色**——因为开机最初 apply 早于模块 init；用户做一次 **EVF→LCD 切屏** 后 LCD 偏青绿（内嵌 MTX R×0.75 生效）。
5. 随后 `trace2_dump` 读 CP：counters `(mtx=20, gain=0, gamma=0, sum=0)` → 确认 v05 钩子/模块在运行。
   （v05 slim 不写 snapshot，v04snap.bin 为 0 正常。）

## 收尾状态与待办
- 已用 `run_sd_put.py disable` 把 SD 的 `modules.json` 改为 `{"modules":[]}`（15 B，FNV 回读 match=1）。**下次冷启动起不会再自动加载模块**。
- 但本次运行中钩子仍已装、DCL2 master=1 → LCD 仍偏青；**请再做一次完整冷启动（或之后让 host 写 master=0）即可恢复**。
- 尚未做的清理/改进：
  - 验证 disable 后冷启动确实无模块（看 SD log "Pilot modules.json loaded count=0" 或 LCD 正常）。
  - **模块 embed 的 DCL2 是测试 profile**；要做真正持久：让模块从 SD 读 `dcal.bin`（api->file->read_bytes 或 Fsys），支持 on/off 配置文件；开机后若初始 apply 已过，需要触发一次 apply 或让钩子安装更早（如 AP appFw 补丁）。
  - Pilot 模块 UI/菜单：可做简单开关/载入。
  - 休眠/唤醒重注入：未测；Pilot 重启时可能清 CP，需要重新 init（模块是否重新加载？）。
  - 最后并入 Powerful6700。

## 追加（12:06）：模块已改为从 SD 读取 dcal.bin（成功）
- `pilot_dcal.c` 增加 PilotFileApi 读取：`api->file->read_bytes(api->file, "dcal.bin", buf, 712, &gotlen)`
  验证 DCL2 头/长度 712 后用该内容写 CP 0x01ACD400；读不到才回退内嵌 profile；
  mlog 会写 `pilot_dcal: DCL source=SD dcal.bin` 或 `... embedded`。重编后 `pilot_dcal.so`=15448 B。
- `sd_put.c` 现在也写 `/tmp/jiritsu/dcal.bin` → `<drive>:/pilot/modules/pilot_dcal/dcal.bin`；`run_sd_put.py install <dcalpath>` 默认传 `dcal_test_mtx_cycle.bin`。
  部署输出：module 15448 / manifest 30 / dcal 712 全部 write 后回读 FNV match=1（盘符当时 B:）。
- **冷启动验收**：用户切 EVF→LCD 后 LCD 出现 **颜色循环（红→蓝、绿→红、蓝→绿）** —— 这是 SD 上 dcal.bin 的 cycle MTX，不是内嵌的偏青 diag → 证明模块确实读取并应用了 SD dcal.bin。
- 之后又跑 `run_sd_put.py disable ...` 写回 `modules.json={"modules":[]}`（15B，回读 match=1）。
  **本次启动仍是 cycle profile，LCD 仍颜色循环；需再冷启动一次恢复原色（下次不再加载模块）。**

## 追加（12:20）：休眠/唤醒 watchdog
- 用户测试：休眠→唤醒后 LCD 恢复原色 → CP 重启清掉了 RAM 钩子（DCL2 也清）。
- 改 `pilot_dcal.c`：新增 `install_engine(api)` + `dcal_watchdog` 线程。init 读 SD dcal 存全局 g_dcl → install → 用 `dlsym(0,"pthread_create")`
  启动 watchdog；watchdog 每 400ms `cp_mem->read(0xBA3140,4)`，若回到原厂 6ff00302 就自动重装 v05+DCL2（install_engine）。
  新模块大小 19824 B。包含 `dlsym` 未定义符号（由进程 global libc 解析），-nostdlib 编译通过。
- 部署后冷启动：等 15 秒**这次没有**自动偏青（第一次测“等15秒自动偏青”的结果未能复现）→ 用户切 EVF→LCD 后偏青。
- 然后休眠→唤醒 → 用户：**唤醒后等几秒 LCD 仍偏青** → watchdog 重装并生效成功（watchdog 工作）。
- 之后已再次 `run_sd_put.py disable` 写空 modules.json（15B 回读匹配）；当时运行态仍带 v05+DCL → 需冷启动恢复原色。
- 注意：下次若要继续开发，SD 里模块文件仍在（pilot_dcal.so 19824B、dcal.bin=MTX diag 偏青），只是 modules.json 为空；host 可用 run_sd_put.py install 重新启用。

## 追加（12:26）：dirty-flag 自动触发尝试失败
- 静态看：`0xBA78DE` 循环 i=0..4 调 `0xBC64FE(i)`；`0xBC64FE` 读 `0x0229A7D0 + 0xE8*i + 0xC0`，==1 则调用 `0x54CAC8(i)` apply 并清 0。
- 已在 module init 末尾写 `0x0229A890=1`（i=0 的 dirty flag，新模块 20416B），日志有 `dirty flag posted`。
- 冷启动后不按键等 15 秒：用户仍看到原色（必须切 EVF→LCD 才偏青）。→ 该 worker 不是空闲轮询，写 flag 不够；以后需找真正事件/周期入口或改钩。
- 已再用 `run_sd_put.py disable` 清空 modules.json（15B 回读匹配）；到当前运行态仍有 v05+DCL（偏青），**需最后一次冷启动恢复**。

## 追加（12:35）：组合 DCL2 端到端
- 生成 `dcal_test_combined.bin`：flags=0x1B(ENABLE|MTX2|GAMMA_SCALE|GAIN)，gain_q8=(230,256,269)，MTX2 轻微混合矩阵，gamma-exp=1.10，CRC 0x382A6E95。
- 用 run_sd_put install 部署（module 20416/modules.json 30/dcal 712 回读匹配），冷启动→切 EVF→LCD→接 USB→MSC→trace2_dump。
- counters = `(mtx=11, gain=10, gamma=11, sum=78630)` → 三套操作在同一 profile 组合下都实际生效（gamma sum 变化）。端到端通过。
- 随后 `run_sd_put disable` 写空 modules.json（15B 回读匹配；当次盘符 C:）。**当前运行态仍是组合 profile（钩子活性），需再冷启动一次恢复原色**。

## 追加（12:50）：自动触发可行性分析（未解）
- 静态追到：VPH task 入口 `0x54F828` 用 `blx 0x5ddbd4` 等待事件（r0=0x48，handle=0x003f3f13 一带），事件分发中到 `0x54FA74/0x54FAAC` 才调用 `0xBCC4E6`，后者内部才调 `0xBA78DE`(循环 i=0..4 调 `0xBC64FE(i)`)。
- 所以 `0xBC64FE` 的 dirty flag 只在事件到来时消费；模块写 `0x0229A890=1` 后无事件 → 不 apply（与实测一致）。
- 要自动触发需注入 VPH task 事件/唤醒等待，或挂周期 ISR 后安全地调用 0x54CAC8(0)；未做，有风险。
- **当前可靠做法**：冷启动后让显示事件发生一次（切 EVF→LCD、或休眠→唤醒，watchdog 会重装）→ 之后亮度/切屏等事件都会走校准。
