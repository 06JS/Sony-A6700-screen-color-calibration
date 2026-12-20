# V07：Pilot 菜单 UI 开关（2026-12-20 午）

## 产物
- `pilot_menu_ui.so`：官方 Menu UI v0.4.0，85232 B；SHA-256 与 runtime `modules/modules.json` 记录一致：
  `12537d3a172cc73e474db7b6054452f04be4c7d2cde9b7ecc62b6b91ce1efec4`；
  下载 `https://github.com/Himpq/Pilot/releases/download/menu-ui-v0.4.0/pilot_menu_ui.so`。
- `pilot_dcal.c` → `pilot_dcal.so` 24672 B：新增 menu 选项注册：
  - 结构体 `PilotUiOptionLocal` 与 `modules/menu_ui/pilot_ui_registry.h` 的 `PilotUiOption` 布局相同（56B）。
  - `pilot_ui_register_options_v1` 由 `dlsym(0, ...)` 取得；模块名 `"pilot_dcal.so"`；一个 BOOL 选项
    label `"屏幕校色 (LCD)"`，初始 value = DCL2 master_enable (offset16 little-endian)。
  - on_change（`on_calibration_toggle`）：把 opt->value 写到 g_dcl[16..19]，重算 IEEE CRC32（覆盖 [16..712)）写 [12..15]；
    `api->file->write_bytes(file,"dcal.bin",g_dcl,712)` 回写 SD 模块目录；`cp_mem->write(0x01ACD400,g_dcl,712)`；再写 dirty flag。
- `sd_put.c`：新增 `put_menu_ui_chunks`。**Jiritsu cmd16 单次上传 >40000B 会被截断**（85232 被截成 40000，回读 match=0）→
  host 把 `pilot_menu_ui.so` 分 30000+30000+25232 三段写到 `/tmp/jiritsu/menu_ui.p0/p1/p2`，模块经 Fsys 合并写 SD，回读 85232 FNV match=1。
- `run_sd_put.py install` 的 manifest 改为 `{"modules":["pilot_menu_ui.so","pilot_dcal.so"]}`（顺序重要：menu_ui 先）；
  host 上传 menu_ui 三段 + pilot_dcal.so + modules.json + dcal.bin。`sd_put` 会写 `<drive>:/pilot/pilot_menu_ui.so`。
- deploy 输出：found_drive=D，menu_ui write=85232 readback=85232 match=1；pilot_dcal 24672 match=1；manifest 49 B match=1；dcal 712 match=1。

## 真机验收
1. 完整冷启动 → MENU → **自定义设置 → Pilot → pilot_dcal.so**，看到选项 **「屏幕校色 (LCD)」当前=ON**（部署的 dcal master=1）。
2. 菜单改成 OFF → 退出（必要时切一次 EVF→LCD）→ 用户确认 **LCD 恢复原色**。
3. 再完整冷启动 → 菜单值仍 **OFF**、LCD 正常原色、切 EVF→LCD 也正常（SD 持久化 OK）。
4. 菜单改回 ON → 切 EVF→LCD → 用户确认 **LCD 又偏青**（测试 profile 生效）。
5. 最后已从菜单改回 **OFF**，LCD 恢复原色。

## 当前状态（交接）
- SD 保留：`pilot_menu_ui.so`(85232)、`pilot_dcal.so`(24672)、`modules.json={"modules":["pilot_menu_ui.so","pilot_dcal.so"]}`、
  `pilot/modules/pilot_dcal/dcal.bin`（MTX diag R×0.75 测试 profile，**master_enable 已被菜单写成 0/OFF**）。
- 相机现在是正常原色（菜单 OFF）；下次开机自动加载 menu_ui + dcal 模块（master=0 所以无视觉变化），
  菜单可在“自定义设置→Pilot→pilot_dcal.so”里直接切换。
- 已知：菜单 ON 之后仍需一次显示 apply（切 EVF→LCD 等）才生效（dirty flag 不会自动唤醒 VPH task）。
- 下一步：真实测量 DCL2 profile（校色仪数据）；或继续研究首次 apply 自动触发；或并入 Powerful6700。
