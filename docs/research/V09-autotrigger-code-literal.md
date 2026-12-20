# V09：自动 apply 续 — flag 放进 code literal（DACR 修复部分成功）

时间：2026-12-20 13:10–13:40（Asia/Shanghai）。接 V08（第 1 项：code literal 方案）。
本轮仍全部 RAM-only；SD/flash 未写。

## 1. v3：flag 放进 code literal（无 DACR 处理）→ 崩溃

- 想法：V08 的 flag 在 .bss 被 CP D-cache 挡住，AP 的 DMA 写看不到。改成把 flag 放进跳板自己的
  code literal（32B 对齐），用 `cp_mem->write` 的 **code-range** 写 0→1；UIPC v4 handler 写后
  做 DCCMVAC + ICIALLUIS，处理消息的返回路径立刻进跳板，读到的应是新值。
- `v07_kick2.S`：跳板 link 0x597300；`kick_data` 在 0x597360（flag,entry,kicked,setter_rc）；
  读 flag→清→调 `0xBCC5D8(0x48,0x100)`→写 rc→DCCMVAC→回原 callee。
- 现象：module (60.9KB) 上传后多次 `written; polling` 后读结果出错，probe 显示 CP/RAM 被重置
  （site 回 orig、kick 区 0、hooks 由 SD 模块重装 branch 67）。
- 判断：**代码页是 RX 只读**（CP target 里 EXEC_MAP AP=111），跳板里普通 `str` 写 kick_data
  触发 data abort → CP/相机重启 → 状态被清。→ 改为 v4。

## 2. v4（`v07_kick3.*`）：DACR 临时 manager → 写入成功

- `v07_kick3.S`（176B，link 0x597300，kick_data @ **0x5973a0**）：
  - 入口 `mrc p15,0,r4,c3,c0,0` 保存 DACR；`mov.w r5,#0xFFFFFFFF; mcr p15,0,r5,c3,c0,0; isb`；
  - entry++；flag=0→清→kicked++；`mcr p15,0,r12,c7,c10,1`（DCCMVAC 该 cache line）；
  - 恢复 DACR → `movs r0,#0x48; mov.w r1,#0x100; bl 0xBCC5D8`；
  - 再次临时置 manager 写 setter_rc、DCCMVAC、恢复 DACR → 回原 `blx 0x5D5B90` → `lv=0x4A7E7F`。
  - 即：照 UIPC handler 的做法短暂把 DACR 全设 manager 再恢复。
- **installonly 成功**（`run_v07_kick3.py test installonly`，结果 `v07_kick3.result.test.txt`）：
  - site orig → 写 176B 跳板 readback=1 → patch site=`eff041ba` → rc=0；
  - baseline 读出 `kick_data flag=0 entry=1 kicked=0 setter_rc=0`：
    **site patch 那条 UIPC 消息返回时跳板确实执行了，且 AP DMA 能看到 entry=1**（DCCMVAC 有效）。
  - 这一步证明：DACR 修复后跳到 code literal 的写法可行；跳板入口/DCCMVAC 工作正常。
- 之后跑完整 test（要在 DCL master=1 时 arm flag）时遇到的问题：
  1) 第一次运行：代码里还会在 `site==new` 时重写 176B 跳板 → `cp->write` 的 verify 读回时
     跳板已把 entry++，与 replacement 不等 → `tramp update rc=-5 readback=0` → 我让它 ABORT。
     **注意**：之后凡是写 kick_data 那一行（arming、清零），UIPC 消息返回时跳板自增 entry 都会让
     `cp_code_patch_locked` 的 verify 失败（rc=-5）——**这 -5 是预期的，kick 已发生，不能当失败中止**。
     已改：site==new 时跳过重写；arm/zero 的 rc 只打印。
  2) 改完后再想上传 module，Jiritsu 开始连续失败：`Wrong senser sequence` / `GenericUsbException`。
     做了一个宽松版 `run_v07_kick3_tolerant.py`（复制 PMCA sendSenserPacket，遇 mismatch 打印并 drain）：
     日志显示 upload 前常先读到 `stray packet seq=5 expect=6 size=0`（上一条 select 的 response 又来一遍），
     drain 后下一包是垃圾 seq=0/size=0xffff...，然后 USB 错。USB reset（PMCA drv.reset）无效。
     小模块（sd_read 21KB / padded 60.9KB）曾成功，因此不是纯大小限制；到后面连 probe 也时好时坏。
     期间 CP 有一次被重置回 V07 状态（probe 看到 site orig、kick 区 0、master=0、hooks branch 67）。
- **当前相机状态**：最后一次 probe（13:3x）看到 V07 完好（master=0、67/67 branch、site orig）。
  随后再次上传失败，相机现枚举为 **HID PID 0D68**（非 MSC）——要再做实验需用户在相机菜单切回
  海量存储器(MSC)（或重插）；若相机再自动重启会回到 V07 SD 模块加载态。
- **未验证**：v4 的 arm→setter→VPH task→apply 整链没有任何一次跑到（transport 在上传阶段就失败了）。
  但 v4 跳板本身的执行/写入/可见性已由 installonly 证实。

## 3. 文件

- `v07_kick2.S / v07_kick2.ld / v07_kick2.bin`（v3，code literal 无 DACR，崩溃，作废但留档）
- `v07_kick3.S / v07_kick3.ld / v07_kick3.bin`（v4，176B，DACR 版，**当前用这个**）
- `v07_kick2_test.c → v07_kick3_test.c`、`run_v07_kick2.py → run_v07_kick3.py`
  （cfg 在 `/tmp/jiritsu/v07_kick3_cfg.txt`：`mode=test` 或 `mode=uninstall`，可加 `installonly=1`）
- `run_v07_kick3_tolerant.py`（USB 诊断用，宽松 sendSenserPacket）
- 汇编与 BL 修正：zig `arm-linux-gnueabihf` 链接后需用 `encode_bl()` 手改 `bl 0xBCC5D8`
  的 4 字节（clang 把数字目标当 PC 相对）；其余字面量地址由 ELF 符号确认：
  v4 的 kick_data=0x5973a0，字面量 0x597394=0x5973a0、0x597398=0x5D5B90、0x59739c=0x4A7E7F。

## 4. 下一步

1. 若相机仍可操作：相机切回 MSC → 再跑 `run_v07_kick3.py test`（state 从 orig 的话会先装 v4 跳板，
   再基线、改 master=1、arm=向 kick_data flag 写 1 → 期待 kicked=1 / pending 被消费 / mtx++）。
2. 若 run 成功 → 把 v4 跳板 + 这两处 arm 调用并入 `pilot_dcal.c`：
   - `install_engine()`：写 67 hooks/blob 之后写 176B 跳板到 0x597300 + patch 0x4A7E7A（先检查 orig）→
     写 dirty=1 → 对 kick_data flag 做一次 code write 0→1 → setter → VPH task → 自动 apply（冷启动首帧）。
   - `on_calibration_toggle()`：写完 CP DCL + dirty 后，同样做一次 code write flag 0→1。
   - 注意 `cp_mem->write` 到 kick_data 的返回值会是 -5（verify 因跳板自增不符）→ 忽略，读 flag/kick 计数判断。
3. 别忘了：写 code literal 需要先短暂把 DACR 设 manager（同 v4 跳板内做法）。
4. 真实 profile / Powerful6700 仍未动。
