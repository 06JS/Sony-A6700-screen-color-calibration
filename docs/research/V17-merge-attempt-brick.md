# V17：回 stock 合并失败 → 启动循环（砖了）

时间 2026-12-20 15:00–15:45。

## 目标与过程
想把 Pilot 目视校色与 Powerful6700 的 FL2/FL3+创意外观中文名称+自定义快门声 合并。
- Powerful6700 0.5.6 device inspect 被 guard 拒（16/17 个 sector guard mismatch on /dev/nflasha15 + nflasha5）。
- 从 firmware.tar 的 nflasha15 ext4 里提取 stock appFw（e65f…）→ `nflasha15_appFw.so`。
- 造 `ap_plan_restore.so`(Jiritsu) 把 appFw pwrite 回 e65f（198 windows；后来用 canonical patch 反做 4 windows）。
- 用 `guard_fix.so` 把 mismatch 的 guard 扇区从官方 firmware 原样写回。
- 中途成功：guard 修完 → Powerful6700 inspect通过 → 但其 close 的 close-state observer 因 appFw 被 Pilot 延伸了映射大小（0x4489000→0x448a000）返回状态3。
- 于是：flash restore→e65f → canonical install→2523 → 冷启动 → 我们自己 ap_restore(2523→e65f, 4 windows) → guardfix 再写 7 个扇区 → 冷启动。

## 结果：无限重启 / 黑屏

用户：一开机就无限重启、无任何显示。USB 只剩 HID 0D68 间歇枚举（~1.5s 一次），进不了 MSC/USB 服务。
试过：拔 USB/取SD/取电池60s → 仍 loop；SD固件更新（官方 BODYDATA.DAT 1,024,017,848 B sha d3c7… 放 exFAT 根目录）→ 不行。
判断：最后一轮 guardfix 把 7 个扇区（含 ext4 超级块/位图/元数据）写回 stock，与 Pilot 折腾后留下的实际 FS 状态不一致 → 开机挂载/检查失败 → 循环重启。**这是我的判断失误。**

## 剩余路线
- 硬件救砖：Powerful6700 项目的 Pico 注入（`源码/核心/注入入口.py`、`已验证文件/Pico-v2.uf2`、`相机只读引导.bin` 20992B），
  需要 Raspberry Pi Pico 接 multi 口 TX/RX/RST(GP28/29/27)；但公开的载荷只有「只读引导」，项目文档说 Pico 救砖是独立研究专题，本轮不扩展。
- Blue Potato 的 Multi 15针转接板 + Camera Recovery app（说明只列 a7 IV/a7R V，a6700 未列）。
- SONY 售后维修（上一次类似变砖也是送修好的）。

## 关键状态（砖前最后一次写入后的状态）
- appFw = e65f (stock)，CP = 61b7 (stock)，WBI=0（clear-wbi），SD 上还有 pilot 模块文件（无用，Pilot AP patch 已卸）。
- 我们做过的所有文件：a6700-port/{ap_plan_restore.c/.so, ap_restore_plan*.bin, guard_fix.c/.so, guard_fix_plan.bin, guard_all_plan.bin, ext4walk.py, run_ap_plan_restore.py, run_guard_fix.py, nflasha15_appFw.so…}
- PilotManager backups: appFw adbd/8b99/2523 各备份、cp-backups 等。
