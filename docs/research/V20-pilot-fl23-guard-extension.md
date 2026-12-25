# V20：给 V19 路线的 FL23 原生载荷补 Pilot 态兼容（离线，未上真机）

时间 2026-12-21 00:47–00:58（Asia/Shanghai）。相机全程未连接（Windows 无 `VID_054C`；用户确认当时无法接相机）。
**本轮零真机操作**：`a6700-port\v20-state`、`v20-logs`、`v20-system-backups` 都不存在（没跑过 device/pilot/flash）。
状态：**已暂停，等相机回来再继续**。

## 1. 发现的 V19 漏洞（关键）

V19 的 `pilot_guard_allowlist` 只改 `device_profile.inspect_sectors()`（核心 260 guard 的 17 个 index），
**没有覆盖 FL23 包自己的原生 reader/writer**。FL23 走 `fl23_package.Package()`，自己的 recipe：
1415 条 `guards`（原生读/写器 `EXTRA_GUARDS` 预检逐个比对 sha256，带 `ignored_offsets` 的用 mask 归一化）
＋ 68 条 `entries`（目标扇区，用 mask 把 owned 字节清零后的 `unmanaged_sha256`）。

把 V19 allowlist 的 17 个 (device, offset) 与 FL23 recipe 坐标交叉比对（均按 device_offset 比较，device 0=nflasha15, 1=nflasha5, 2=nflasha8）：

| 类别 | 命中 | 说明 |
|---|---|---|
| FL23 guard | 4 个 | core idx **0** = (0,1024)；**3**=(0,2560)；**101**=(0,243794432)；**209**=(1,0)。stock guard sha == V19 `original_sha256`，Pilot 态 digest 不同（101 是 core volatile-overlay 归一化后的 digest） |
| FL23 目标 entry | 1 个 | core idx **29** = (0,156667904) = FL23 **entry 42**（`index`:42, scope `native_fl23`）。这是 **appFw.so 文件偏移 0..511 的扇区**（appFw 文件起始即 device0 0x9569000） |
| Pilot CP 窗口 | 0 | CP 两 window（CP 文件偏移 0x39fe52 4B、0xb0ad68 568B = nflasha8）与 FL23 device2 的 42 entries / 2 guards 不重叠 |

entry 42 细节：
- FL23 只改该扇区偏移 **0xa0** 的 2 字节：`20f1` → `a0f2`。这是 FL23 自己的目标（属于 native_fl23 代码补丁区）。
- Pilot AP patch 改了同一扇区的 ELF header：**0x60**（p_filesz）与 **0x68**（p_memsz），`ed8e4804…`(0x4488eed) → `009a4804…`(0x4489a00)。
  AP 窗口的 device0 坐标：`0xacd2ddc`(4B, hook)、`0xd9f2500`(1280B, island)、`0x9569060`(8B)、`0x9569068`(8B)；前两个不落 FL23 任何 guard/entry，后两个都在 entry 42 同一扇区。
- 于是即使 Pilot 没改 FL23 owned 的 0xa0 字节，也改变了该扇区 unmanaged 归一化摘要 → FL23 `plan_blocks()` 会在 `FL23 非目标内容发生变化` 处拒绝；原生 reader 的 `TARGET_HASHES[42]` 也会先拒。

**重建验证**（拿出 V19 数据里的实证）：
- stock `a6700-port\nflasha15.bin` 偏移 156667904 起的 512B：sha256 `bb2a64b2…9648f` == V19 `original_sha256`；把 0xa0/0xa1 清零后 sha256 `e8358f2f…fa55` == FL23 entry 42 `unmanaged_sha256`。→ 文件是 stock、坐标映射对。
- 在该 512B 上应用 patch.json 的 `target_bytes`（0x60/0x68）→ sha256 = `529b79f5a9ceb96c8c11484b7b4e103d0398a3a3dc539ef054fac0343ffb67dd`，与 V19 抓到的 idx29 `pilot_sha256` **完全一致**。
- 清零 0xa1/0xa0 后的 Pilot 归一化摘要 = **`7c39e75a78deabdb8151dce477a8db2aff2b5071a0106c34c00f741c78475a07`** = entry 42 的备用摘要。

**结论**：不改的话，Pilot 冷启动后 FL23 原生 reader 预检第一个 guard 0 就 status=1 → `fl23_package.perform('inspect')` 会 blocked/error → V19 原定的「Pilot → inspect compatible → unlock FL23」走不下去。而且这份 fork 的 FL23 只能走 `desktop.physical.PhysicalService.perform()`（CLI `device unlock --feature fl23` 不存在，见下）。

## 2. 本轮本地改动（只动 fork 文件，不写相机扇区）

1. `应用\scripts\build_fl23.py`：
   - `header()` 的 `EXTRA_GUARDS` 初始化多一个 `pilot_recognized` 字段；`struct Guard` 加 `unsigned char pilot_recognized;`。
   - 预检模板改为 `if(!g->pilot_recognized && !guard_hash(buf,g->ignore,g->digest)){ …失败… }`（仅该 4 个 flag 为 1 的 guard 跳过 digest 比较）。
   - `TARGET_HASHES[i]`：若 row 有 `pilot_unmanaged_sha256` 就用它（stock 摘要仍在 recipe 的 `unmanaged_sha256` 里留档）。
2. `应用\src\a6700_unlock\data\fl23\recipe.json`：
   - 4 个 guard 加 `"pilot_recognized": true`：(0,1024) (0,2560) (0,243794432) (1,0)。
   - entry 42 加 `"pilot_unmanaged_sha256": "7c39e75a…5a07"`。
   - 重算 `profile_sha256`：新 `e3afe2796918a6eef5a7a77b4b07dcb2fc3f7ae83779c93921f4ed083e2f3d38`（旧 f88cff0c…）。
   - 由 `build_fl23.build()` 重建：`reader.elf` 173976B、`writer.elf` 176296B、`files.elf` 13560B，并重写 `transaction.c/profile.h/manifest.json`（manifest 其余字段除 payloads 外与旧一致；`source_sha256` 不变）。其余重写但内容相同的文件：`carrier.bin`、`sha256.h`、`fl23_files.c`、`file-profile.h`、`legacy-carriers.json`。
3. `应用\src\a6700_unlock\fl23_package.py` `plan_blocks()`：`normalized` 摘要接受 `row['unmanaged_sha256']` 或 `row.get('pilot_unmanaged_sha256')`。
4. `应用\src\a6700_unlock\data\custom-sound\capability\manifest.json`：`carrier.fl23_manifest_sha256` 由旧 `5d6fc3ca…29eb` 改为新 `fl23/manifest.json` 文件 sha `58fdeb5c65a0cb58c3a67c162cf4ff0eed535f6375921924d60774c9c0e4751a`。不改会 `CustomSoundCapabilityPackageError: 自定义快门声载体清单不一致`（`Package()` 直接抛）。已查：全库只有这一处 pin 旧 FL23 manifest；无别处引用旧 profile digest。
5. `应用\tests\test_fl23_package.py`：`test_bundled_superblock_guard_reports_raw_hash_before_any_write` 改用 `recipe['guards'][1]`=(0,1536)（guard 0 现在按 Pilot 态放行），machine_profile 带 guard0+guard1 两个块；新增 `test_pilot_recognized_guards_and_entry_variant_are_registered` 断言 4 个 flag 与 entry42 摘要。
6. 新工具（`a6700-port\`）：
   - `v20_rebuild_tools.py`：用本机 `zigpy\ziglang\zig.exe` (0.17.1) 重建 FL23。注意 zig 0.17 不认 `aarch64-none-elf`，用 `-target aarch64-freestanding`；cc 额外 `-g0`（原 clang 无 debug section；不加会多 20KB debug 段）；链接 `zig ld.lld -shared -Bsymbolic -z noexecstack --build-id=none`。入口 `v20_rebuild_tools.rebuild(dest)`；无参数=在临时目录试重建并对比（只比 payload hash）。
   - `v20_patch_fl23_recipe.py`：本轮 recipe 修改脚本（内容见上）。
   - `v20_zigshim.py` + `v20-toolshim\{clang.cmd,ld.lld.cmd,py\}`：给调用 `clang`/`ld.lld` 的测试与构建脚本用的垫片；`py` 是 PilotManager runtime Python 的 ASCII 路径副本（25MB，因为原路径含中文，cmd 批处理编码不通）。用法：`$env:PATH="a6700-port\v20-toolshim;$env:PATH"`，并 `sys.path` 加 `a6700-port\pylibs`（有 unicorn 2.1.4、pyelftools、capstone）。
   - `v20-fl23-rebuild-scratch\`：试重建的 scratch，可删。
7. 备份（回滚源）：`a6700-port\v20-backup\fl23-orig\` 有原始 `recipe.json manifest.json transaction.c profile.h reader.elf writer.elf files.elf fl23_package.py build_fl23.py test_fl23_package.orig.py`；`v20-backup\custom-sound-capability-manifest.orig.json` 是原 custom-sound manifest。已核对 backup 的 fl23_package.py/build_fl23.py 与 `powerful-main-new.zip` 内的 sha256 一致。

## 3. 验证

- `Package()` 加载 OK（15 carriers）；`availability()` → (True, True)。
- **`tests\test_fl23_package.py`: 58 tests OK**（含 native 模拟：需要 unicorn+pyelftools 与 shim PATH；修改前未装 unicorn 时 23 skipped）。含重建后 reader/writer 的模拟执行。
- 更广的相关测试集（test_fl23_state / test_fl23_normal_restore / test_guard_compatibility / test_guard_volatile / test_reinstallation / test_planner / test_pilot_guard_allowlist / test_custom_sound_capability_package / test_cine_ei_package / test_choice_state）那次调用被打断，**无结果**，下次可重跑。
- 重建 ELF 与原不是 bit-identical（zig vs 原 clang 版本）：已查结构正常：`.init_array`+`.rela.dyn` RELATIVE 重定位指向 constructor，section 尺寸与入口正常。**unicorn 通过 ≠ 真机运行**。

## 4. 下次相机回来的步骤

相机接上并设为 MSC → 先只读：

```
cd <workspace>\a6700-port
$py = '<PilotManager>\runtime\python\python.exe'
& $py run_v20_step.py inspect      # 只读；期望 compatible，17 recognized guards
& $py run_v20_step.py backup       # 稀疏功能状态备份（可选，非整盘）
& $py run_v20_step.py pilot-ap     # pilot.py flash install canonical map（哈希已核对）
# 冷启动（关机→取电池≥10s→装回→开）
& $py run_v20_step.py cp-check     # 只读
& $py run_v20_step.py cp-install
# 冷启动
& $py run_v20_step.py pinspect     # PhysicalService.perform('inspect')：核心 + FL23 package 预检
& $py run_v20_step.py unlock       # PhysicalService.perform('unlock', features=['fl23','creative_look_names'])
# 冷启动验收 FL2/FL3、中文名称、Pilot 菜单
```

- `run_v20_step.py <step> --print` 可只打印命令；日志写到 `a6700-port\v20-logs\`。
- `pinspect` 现在应是 `status=inspected`、fl23 行 state=disabled；若仍 blocked，看 SUMMARY 里 `fl23_error`。
- 冷启动后如果 camera 掉到 HID 096F，需用户在相机菜单切回 MSC。
- 回滚 fork：把 `v20-backup\fl23-orig\` 的 7 个 data 文件+fl23_package.py 复制回原位、build_fl23.py 回 scripts、test 用 `test_fl23_package.orig.py` 覆盖、custom-sound manifest 用原备份覆盖。

## 5. 风险 / 未验证

- 跳过 4 个 guard 的 digest 比较＝这些扇区意外变化时 FL23 原生预检不报；但 FL23 写入目标集合没变（仍 68 entries），只是“认”Pilot 态。
- entry 42 备用摘要是按 patch.json 重建的；若 real camera 的 Pilot 结果与 map 不同 → `plan_blocks` 仍会拒绝（安全方向）。
- 重建的 ELF 真机没跑过；第一次 pinspect 要盯结果，失败就保持只读、不要重试写。
- 其他 7 个固定扇区功能（shutter/sound/ftp/exposure 等）走 CLI `device unlock` 时只用核心 inspect（V19 allowlist 覆盖）→ 尚未验证它们有没自己的原生 guard；本轮没动它们。
