# V16：stock appFw 找到（e65f…）——解 nflasha15 ext4

时间 2026-12-20 15:10–15:30。

## 结果

- `a6700-port/nflasha15.bin`（673,741,824 B，从 firmware.tar 的 `0700_part_image/dev/nflasha15` 抽出）是 **ext4**
  （1KB block，inodes_per_group=2032，inode_size=256，无 extents → 老式 ext2 间接块）。
- 手写只读 ext4 walker `ext4walk.py`（直接块 + 单/双/三级间接块）→ `/lib/appFw.so`（inode 24583，mode 0555）
  89027992 B，SHA-256 = `e65fd595052be5d0e98ce8000dfcb94f90a2f8309de70ef140375052009b0ef3`
  → **= Powerful6700 data/a6700-2.00.json 的 app normalized_sha256**（stock）。
- 已存：`a6700-port/nflasha15_appFw.so`（=stock appFw）。之前缺的就是这个。
- 附带：pip 装了 `ext4` 1.4.1 到 `pylibs/`（但它不支持 old indirect inode: `Inode.open` raises
  NotImplementedError；所以自己写 walker）。WSL 没装。

## Powerful6700 blocked 的诊断（接 V15）

- 用户截图：`已读取相机，固件兼容性检查未通过` / `已识别 2 个已登记的兼容守卫状态。内容或布局不匹配，
  已停止；没有写入功能目标。`（operations.py:343/363 → plan['compatible']=False；guard_compatibility len=2）
- 我们算过：当前 appFw=adbd（pilot-patched，基于 8b99）；Pilot 前备份 8b99 用 0.5.6 catalog 归一化后
  = 43f76c02…，**也不等于 e65f** → 8b99 不是 0.5.6 认的 stock（旧版 Powerful 状态）。所以光卸 Pilot 不够。
- CP 当前 a103a5dc（UIPC v4）；stock CP 61b7（cpapp-b.bin / cpapp-b.after.bin 有）。
- 当前状态的完整镜像都有：AP adbd = backups/before-write-bm55zkbz/appFw.so（也 kqdd3xl7、adbd 等）；
  CP a103 = a6700-port/cpapp-uipc-v4.patched.bin。回退还有 8b99 backup、CP 61b7。

## 下一步（待用户同意再做）

路线：刷 stock appFw e65f + CP 61b7 → Powerful6700 0.5.6 应可 inspect → 装 FL2/FL3 + 创意外观中文名称
→ 再装回 Pilot AP patch（计划基线可能要从 8b99 重做）→ 手动补 CP UIPC v4（它的整包 baseline 会
因为 FL23 改过 CP 而拒绝，要按不重叠的两个 window 手动打）→ 装 SD 校色模块 → 验证共存。

风险：刷 appFw 中断电可能变砖（没有已验证救砖）；FL23 后 Pilot 计划可能对不上；都是未实测环节。
用户说"可以"先做只读解包 → 已完成（本节）。
