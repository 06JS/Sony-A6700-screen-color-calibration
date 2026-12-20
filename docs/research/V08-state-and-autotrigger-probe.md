# V08：相机状态确认 + 自动 apply 触发尝试（未成，已恢复）

时间：2026-12-20 12:45–13:10（Asia/Shanghai）。本轮只写 RAM，没有写 flash/SD 配置。
新工具都在 `a6700-port/`。

## 1. 先确认的相机状态（V07 状态完好）

- 用户开机接 USB → `054C:0E76` MSC；Jiritsu Session 可进。
- 新增只读探针：`v07_probe.c/.so` + `run_v07_probe.py`（结果 `v07_probe.result.txt`，原始 `v07_*.bin`）。
- **CP RAM**（`0x01ACD400`）：DCL2，`master=0`，`lcd.flags=0x03`（MTX2），
  `mtx2=(384,0,0, 0,512,0, 0,0,512)` = R×0.75 测试 profile，`crc=0x48DDD9CF` 校验 match；
  counters(0x1ACD3C0) = `(mtx=4,gain=0,gamma=0,sum=0)`（V07 菜单切换期留下的计数）。
  67 hook sites：`orig=0 branch=67 other=0`（v05 engine 在运行）。dirty(0x0229A890)=0。
- **SD**（Fsys 扫描到 `B:`）：`pilot/modules.json` = `{"modules":["pilot_menu_ui.so","pilot_dcal.so"]}`；
  `pilot/modules/pilot_dcal/dcal.bin` 同样 master=0 / CRC 0x48DDD9CF；
  sizes `pilot_dcal.so=24672`、`pilot_menu_ui.so=85232` 与 V07 一致。
  `module.log` 末尾：菜单 ENABLE → 之后 DISABLE（最后值 OFF）。
- 结论：V07 交接所述状态属实：模块+菜单在、菜单 OFF、LCD 正常原色、测试 profile 仅待命。
- 备注：Jiritsu Session 结束后相机常短暂 096F 再自动回 0E76，等几秒即可；多次连续会话偶发
  USB Pipe error / Wrong senser sequence / session state unknown，等它重新枚举后重试即可。

## 2. 自动 apply 尝试（RAM-only，失败，已恢复）

### 2.1 事件对象

- 静态（Pilot uipc_v4 的 hook 源 + CP 反汇编）：VPH task `0x54F828` 循环等事件 id `0x48`；
  task 内 `bl 0x5DD6B4(id=0x48, bits)` 是 setter（`0xBCC5D8` 是薄封装），wait 是 `0x5DDBD4`。
- 事件对象表 `0x01A7A8D4`，`ptr = *(0x01A7A8D4 + (id-1)*4)`；id 0x48 → slot `0x01A7A9F0`，
  值 `0x01A74A18`；**pending bits 在对象 +0xC**。
- 实测（`v07_event_probe.c` / `run_v07_event.py`）：直接用 `cp_mem->write` 把 pending |= `0x100`
  （VPH task 里 0x100 分支会无条件走 `bl 0xBCC544` 全帧 apply）→ 3 秒内 pending 仍是 0x100，
  counters 不变 → **只写 pending 不会唤醒睡着的 VPH task**（符合 wait/setter 的调度锁语义）。

### 2.2 从 UIPC worker 调 setter 的尝试

- 看 Pilot `targets/a6700/cp/uipc_v4/{hook.S,patch_handler.c}`：
  `0x4A7E52` hook → handler `0xC12D68`，处理完 `b.w 0x4A7E78`(orig_free_msg)→ `movs r0,#0x24` →
  **`0x4A7E7A: blx 0x5D5B90`** → 继续 `0x4A7E7E`。UIPC worker 函数在 `0x4A7DC4`。
  这条 receiver 路径是线程上下文，适合作为“从 AP 点火”的落点。
- **关键坑**：`PilotCpMemApi.read` 永远走 PCIe DMA（`cp_read_locked`），不发 UIPC 消息；
  `write/patch` 只有 **代码范围**（`cp_is_code_range` 为真）才走 `cp_code_patch_locked` 的 UIPC v4 inline。
  所以要用“写一个 code 地址”来产生一次 UIPC 消息。数据地址(dmac) `0x01ACD...` 的 write 不触发。
- 做了 CP 侧 Thumb 跳板 `v07_kick.S` link 到 **0x597300**（dmm code cave 尾部；v05 blob 0x5965E4+2804 到 0x5970D8，
  cave 到 0x59743C）。用 `zig cc -target arm-linux-gnueabihf -nostdlib -fno-pic -Wl,-T,v07_kick.ld`
  汇编链接；**clang 把 `bl 0xBCC5D8` 数字当 PC 相对**，需事后用 `encode_bl(src,dst)` 修正（脚本在 shell 历史/SDK 生成器之外，
  `v07_kick_test.c` 里内嵌最终 108B blob；`B.W` 的编码沿用 gen_v05_hooks 的 `encode_b_w`）。
- 跳板 v2（`v07_kick.bin`，108B）：
  - 入口计数 `0x1ACD3D4++`；读 flag `0x1ACD3D0`，为 0 跳到恢复；
  - 非 0 → flag=0、`0x1ACD3D8++`、`movs r0,#0x48; mov.w r1,#0x100; bl 0xBCC5D8`，返回 rc 存 `0x1ACD3DC`；
  - 恢复寄存器 → `ldr r12,=0x5D5B90; blx r12`（原 callee ARM 模式）→ `ldr lr,=0x4A7E7F; bx lr`。
  - site patch：`0x4A7E7A` 原 `2df18aee`(blx) → 新 `eff041ba`(b.w 0x597300)。
- 实验模块 `v07_kick_test.c/.so` + `run_v07_kick.py test|uninstall`：
  1) 读 site → 写跳板读回 → patch site；2) 清 flag/counters 区 16B；记录 baseline；
  3) CP DCL 临时改 master=1（CRC 重算，RAM only）→ dirty(0x0229A890)=1 → DMA 写 flag=1 →
     做一次 code 范围 dummy write（`0x5973E0`，值 0x12345678）→ 睡 1.5s → 读 counters/dirty/pending/markers；
  4) 写回 master=0 的原始 712B → dirty=1 → flag=1 → 再一次 dummy code write → 睡 → 读。
- **结果**：
  - 测试内读到的 marker 一直 `entry_cnt=0 kicked_cnt=0`，counters 一直 `mtx=0`，pending=0，dirty=1；
  - 测试后 **隔了一段时间再加 probe**：site 仍是新 `eff041ba`，`entry_cnt=103`（后又 153）、
    `kicked_cnt=0`、flag=0 → **跳板实际被执行过（说明 UIPC 消息走到了 0x4A7E7A），但每次读 flag 都是 0 → 没调用 setter**；
  - 现象很像 **CP 数据缓存与 PCIe DMA 的不同步**：AP 经 DMA 写 `0x1ACD3D0` 的 flag=1，
    CP 的缓存行可能还是旧的 0；跳板自增的 entry 计数也是后来才在 DMA 读里出现（先是 0，后面 103）。
  - 另外 `module.log` 从 2760 增到 4215B，出现多次 `DCL source=SD`/`v05 installed`/`menu option registered`
    （`menu option registered` 从 1→7）：推测实验期间 Pilot/AP 被重启过数次（可能 UIPC worker 里调用 setter
    或实验动作导致；**不要把当前跳板/ setter 调用放进 pilot_dcal 部署**）。
- **已清理**：`run_v07_kick.py uninstall`（cp->patch site: new→orig）rc=0；
  最后 probe：`uipc_trigger_site=2df18aee`、entry 停在 153 不再涨、hooks 67/67 branch、master=0、dirty=0、
  DCL=测试 MTX diag（master 0，不生效）。即回到 V07 的运行时状态（仍是 RAM-only）。
  本实验没有写 flash、没有改 SD。

## 3. 下一步建议（自动 apply 方向）

1. **绕开 D-cache 不一致**：把 flag 放到跳板自己的 code literal（如 0x5973A0），
   AP 用 `cp_mem->patch/code write`（UIPC v4，自身 DCCMVAC+ICIALLUIS）把 literal 0→1；
   处理该消息的返回路径会立刻进跳板，读到的应是新值。或让跳板读 flag 前先 `mcr p15,0,r?,c7,c10,1` (DCCMVAC) 清理。
2. 或者不走 flag：AP 直接对某个“一次性跳板”打 code write，让那次消息的返回路径无条件 kick；
   用后把跳板恢复/换回。
3. UIPC v4 `classify_range` 其实允许 data 区间（0x011DA000..0x01ACF674）的 inline write，
   但 Pilot 的 `cp_mem` 层未暴露这个路径；若能在 AP 侧直接发 v4 帧，可写 data (flag/dirty) 并自带缓存清理。
4. 若最终成功：在 `pilot_dcal.c` 的 `install_engine()`（boot 后第一次）和 `on_calibration_toggle()` 之后
   触发一次 kick，即可解决“ON 后要切 EVF→LCD”和冷启动首次 apply。
5. 仍需要冷启动/取电池一次即可清掉本实验的全部 RAM 痕迹；目前无需用户操作。
