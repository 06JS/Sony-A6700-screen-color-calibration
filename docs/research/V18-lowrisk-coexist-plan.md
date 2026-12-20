# V18：修回来后的「最低风险共存」方案（用户要求仍要尝试合并）

用户 2026-12-20 晚：机器已送修刷机；仍想尝试合并共存，但风险要最低。

## 核心改变（对 V17 的教训）

1. **绝对不写 guard / ext4 元数据扇区**（superblock、bitmap、inode 等）。V17 就是这么砖的。
2. **不再试图让 Powerful6700 的 inspect 在 Pilot 已装的状态下通过**；反过来：先 Powerful、后 Pilot。
3. **顺序**：Powerful 自己的流程先装完 → 之后只用 Pilot 的官方 patch 流程和一个小 CP-window 写入，
   不再打开 Powerful6700 做检查/关闭（它看到 mismatch 只影响它自己，不影响功能）。
4. 任何修改前留备份（appFw 完整镜像 / CP 镜像 / WBI 头），失败就回上一步；不要碰别的东西。

## 为什么先 Powerful 后 Pilot 能绕开 V17 的死结

- 上次 blocked / 状态3 都是 Powerful 的「守卫」：
  - device inspect 的 sector-guard 比对（v17 我们硬写 stock 元数据去满足它 → 砖）。
  - close-state observer 要求 appFw r-xp 映射大小 0x4489000，Pilot AP 补丁把它扩到 0x448a000 → 状态3。
- 如果先在干净 stock 上用 Powerful 装完 FL23/中文/快门声（它自己验证过的路径），之后**不再跑 Powerful 的任何检查/关闭**，
  那些守卫就无关紧要了。
- 我们之前核过：FL23 的 app 扇区/CP 扇区与 Pilot 的 AP patch 窗口(0x1769ddc、0x4489500..)、
  CP UIPC v4 的两个 window(0x39FE52 4B、0xB0AD68 568B) 没有重叠。→ 字节上可共存。

## 步骤（修回来之后）

0. 先只读确认相机回到 stock / 正常。可用 Powerful inspect（只读、别选写入）。
   先备份：appFw 镜像（读回保存）、CP 镜像、`wbi_hdr.bak`、SD 上的 pilot 模块文件（原样）。
   若有 Pico 通道 / 整盘快照能力更好（没有也能做本方案）。
1. **Powerful6700**：装 FL2／FL3 创意外观 + 创意外观中文名称（要自定义快门声就同时勾
   电子快门声音 + 自定义快门声）→ 完整断电重启 → 验收这些功能都在。
2. **Pilot AP patch**：此时 appFw 已被 Powerful 改过（不是 e65f），Pilot 的 canonical map 的 full-sha
   会 unmatched → 用 `pilot.py flash prepare-ap` 针对**当前 appFw 镜像**生成计划
   （或 `flash install --force`，实际以 prepare-ap 为准）→ install → 冷启动 → Pilot 运行。
3. **CP UIPC v4**：Powerful 的 FL23 已改过 CP（不是 61b7），pilot.py 的 cp-install 会因整包 baseline 拒。
   不要用会动整块 CP 的工具；用 Jiritsu 小模块**只写那 2 个 window**（0x39FE52 4B、0xB0AD68 568B）：
   先读确认原值匹配，pwrite，读回验证（类似 cp_plan_restore 的做法，但只 2 个窗口）。
   → 冷启动 → cp_mem 可用。
4. SD 模块（pilot_menu_ui.so + pilot_dcal.so(32976, v14) + modules.json + dcal.bin）已在 SD → 冷启动 →
   验证：屏幕校色 8 参数实时生效，同时 FL2／FL3+中文名称还在。
5. 全程不再跑 Powerful 的 inspect/close（会显示 guard mismatch，但不影响功能）。

## 仍需注意

- 不确定：Pilot AP patch 打在一个 Powerful 改过的 appFw 上，prepare-ap 是否顺利；我们确认过其 4 个窗口
  的 original bytes 没被 FL23 动到（与 0x1769ddc/0x4489500/ELF 头 0x60/0x68 无重叠）。
- 每一步冷启动验证通过再做下一步；失败就回上一步的备份（appFw pwrite 回原镜像；CP 同理）。
- 没有 Pico/整盘快照时，若又挂可能又要送修 —— 用户已知并仍要试。
