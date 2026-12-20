# 屏幕校色（目视校准）— 思路与实现方式

面向 Sony ILCE-6700（A6700）固件 2.00。LCD-only 显示校色，EVF 保持原厂。
实现形态：**Pilot 框架的 AP 模块（pilot_dcal.so）＋官方 menu_ui 菜单 + CP 侧 hook 引擎**。

---

## 1. 目标与思路

A6700 没有开放的显示校色菜单。但它的显示管线有「post-blend」阶段的三个 writable 配置：

| 项 | 位置 | 说明 |
|---|---|---|
| MTX2 | 0xF42A7300..0x736C 区（signed 11-bit Q9，9 格） | 3×3 矩阵 |
| Gamma | 0xF42A7400(R)/7480(G)/7C00(B) 49 点×3 | 11-bit |
| RGB Gain | 0xF42A7328 | 3 字节 |

思路（参考 nolan2628/ZVE10-Plugin 的 8 参数目视校准语义、Erlla A7M4 的 Method 18）：

1. 在 CP 的「上层 apply」入口 **0x54CAC8** 判定当前是哪个屏（r0=0 是 LCD，r0=2 是 EVF）；
   只在 LCD 时改数据，EVF 原样透传。
2. 用 **67 个 Thumb 钩子**（V05 引擎，代码在 CP 死代码 cave 0x5965E4 起）截住 P1 的写路径，
   把一张 712 字节的配置表（**DCL2**）里的校准量应用到栈上临时数据。
3. 用户侧的 8 个「目视校准」参数 → 作用在 gain / matrix / gamma 上 → 重建 DCL2 → 写 CP → 立刻 apply。
4. 配置持久化到 SD（dcal.bin / visual.cfg）；开机从 SD 载入 → 自动 apply。
5. 用 Pilot 的 menu_ui 做菜单（8 参数 ENUM、6 预设、重置、对比原色）。

---

## 2. 整体架构

```
AP  (Pilot module pilot_dcal.so)                CP  (VPH P1 post-blend)
┌─────────────────────────────┐                ┌──────────────────────────────┐
│ menu_ui 2 顶层项             │                │ DCL2 @0x01ACD400  (712 B)    │
│  ├ 屏幕校色 (LCD)  BOOL      │  cp_mem       │ v05 引擎: 67 个 hook          │
│  └ 目视校准 SUBMENU          │ ──UIPC v4──►   │  0x54CAC8: r0==0→LCD 才改    │
│ 8 ENUM + 预设 + 重置 + 对比  │  (read/write)  │  MTX2 / Gamma (实时路径)      │
│ vis_build_profile()→DCL2     │                │ (Gain wrapper 仅切屏完整块调)  │
│ vis_apply(): 写 DCL + dirty  │                │                              │
│   → kick_arm()（v7 跳板）     │                │ v7 trampoline @0x597300 208B │
│ watchdog 400ms（CP 复位重装） │                │  UIPC worker hook @0x4A7E7A  │
│ install_engine(): hooks+跳板   │                │  kick_data @0x5973C0         │
└─────────────────────────────┘                └──────────────────────────────┘
```

### 2.1 DCL2（712 B，CP 0x01ACD400）

| 偏移 | 内容 |
|---:|---|
| 0 | magic "DCL2" (0x324C4344) |
| 4 | ver=1 |
| 8 | size=712 |
| 12 | crc |
| 16 | master_enable (0/1) |
| 32 | lcd.flags（0x1B = ENABLE\|MTX2\|GAMMA_SCALE\|GAIN） |
| 36 | gain_q8[3] (u16) — **V13 起恒 256**（增益折进 MTX2） |
| 42 | mtx2[9] (s16) Q9 行主序 |
| 60 | gamma[3][49] (u16) Q10 scale |

### 2.2 8 参数 → DCL2 的映射（`dcal_visual.py` v2 / `vis_build_profile`）

输入：`T 色温, Ti 色调, S 饱和, C 对比, G 伽马, R 红, Gc 绿, B 蓝`（每个 -30..+30）

```
# 通道因子（输出增益）
wr = (1+R*.004)(1+T*.003)(1+Ti*.0015)
wg = (1+Gc*.004)(1-Ti*.003)
wb = (1+B*.004)(1-T*.003)(1+Ti*.0015)

# 饱和：向亮度混合，sat = 1 + S*.025
# 亮度权重 (0.2126, 0.7152, 0.0722) → 3x3 satMtx[S+30]（预生成表）

# ★ V13：把通道增益折进矩阵（否则实时路径不生效）
mtx2[r][c] = round(512 * w[r] * satMtx[S+30][r][c])   (clamp -1024..1023)
gain_q8 = 256,256,256

# 伽马/对比（预生成表，V10）：
exp = 2^(-G*0.015)
gamma_scale(G,i) = clamp(round(1024 * x^(exp-1)), 64, 2047)   x=i/40; i=0 与 i>40 固定 1024
contrast(C): y += C*.035*4*y*(1-y)*(y-.5)（正）；负向 0.5 收敛；与 gamma 合并：
             sc = (gamma_sc * contrast_sc + 512) >> 10, clamp 64..2047
```

表由 `gen_visual_tables.py` 生成 → `visual_tables.h`：
`kVisGamma[61][49]`, `kVisContrast[61][49]`, `kVisSatMtx[61][9]`, `kVisPresets[6][8]`,
`kVisValChoices[61]`, `kVisPresetNames`, `kVisParamNames`。

### 2.3 6 个预设（值与 ZVE10-Plugin 一致）

custom (0…0) / d65 (6,2,0,2,0,0,0,0) / **laochen 老陈/苹果风 (-1,-3,-3,-2,-15,0,1,0)** /
cool 冷白 (-8,0,4,6,2,0,0,0) / hicon 高对比 (2,0,6,12,5,0,0,0) /
lowsat 低饱和 (0,0,-14,2,0,0,0,0)

---

## 3. CP 侧引擎（V05, 「v05.hook」）

- **67 个 Thumb 钩子**：59 个 P1 setter（0xBA2CA0..0xBA30B8）＋ 3 个 Gamma writer
  （0xBA3140/317E/31BC）等；blob 放在 CP 死代码 cave。
- 在 **0x54CAC8**（上层 apply：r0 = output 号）读 r0 记 `last_out`：**LCD=0，EVF=2**
  （trace2 实测；LCD 与 EVF 的 record index 都是 1，不能用 record 区分）。
- 三处数据改写：
  - **kind63 / MTX2**：入口把 u16[9] 列主序 s11 读出来 → `M_out = M_cal * M_sony` →
    写回 row-major `out[col*3+row] = clamp_s11((sum+256)>>9)`；DCL2 mtx2 int16@42。
  - **kind65 / Gamma**：仅 `last_out==0` 时，把 r0 指向的 49 点 u16 用 Q10 scale 改写
    （`(stock*scale+512)>>10`，clamp 0x7ff）；EVF 不动。
  - **kind66 / Gain wrapper**（0xBCB250）：只在切屏完整块时被调（0x54CAC8 路径不调它）
    → V13 起 gain_q8 恒 256，增益因子折进 MTX2 矩阵。
- trace_record 保存 counters：mtx/gain/gamma 次数、last gamma sum 等（探针用）。

---

## 4. 实时 apply（V13 的 v7 跳板）

**问题**：`cp_mem->write` 的 data 区写是 PCIe DMA，不会唤醒显示 task；只有 **code 区写 / patch**
走 UIPC v4 inline 消息。所以「改完 DCL2 要立刻显示」必须让某条 UIPC 消息的返回路径帮我们做事。

**走过的弯路**：
- v4/v5：在 UIPC worker 返回路径（0x4A7E7A）装跳板 → `bl 0xBCC5D8(0x48,0x100)`（OSAL event setter
  唤醒 VPH task）→ **调一格色温就重启**。0x200 也一样重启 → 不能从 worker 调 setter。
- v6：直接 `bl 0xBC64FE(0)`（output0 的 dirty→apply：检查 dirty → 0x54CAC8(0) → 收尾清 dirty）
  → 不重启，但不生效。原因：**dirty 是 AP 用 DMA 写 0x0229A890=1，但 CP 的 D-cache 还缓存着 0**。
- **v7（成功）**：在跳板里先 **用 CP 自己的 store 把 dirty=1**，再 `bl 0xBC64FE(0)`。

### v7 跳板（`v07_kick6.S`，208 B @ 0x597300；kick_data @ 0x5973C0）

`kick_data[4]`: flag, entry, kicked, ret(r0 of 0xBC64FE)

```
入口（UIPC worker 的 0x4A7E7A 原为 blx 0x5D5B90，现在 B.W 到 0x597300）：
  save r0-r3,r4,r5,r12,lr
  r4 = DACR; r5 = 0xFFFFFFFF → DACR manager（开权限）；isb
  entry++ （kick_data+4）
  if flag == 0: goto out（只走 DC 维护 + 回原流程）
  flag=0; kicked++
  mcr p15,0,ip,c7,c10,1   (DCCMVAC kick_data)
  DACR = r4 (恢复)
  ldr r0, =0x0229A890 ; movs r1,#1 ; str r1,[r0]   ← ★ CP 自己 store dirty=1
  movs r0,#0 ; bl 0xBC64FE                          ← output0 的 dirty→apply
  ...
  DACR save+manager（写回 ret）, 恢复
  回原流程: ldr ip = 0x5D5B90 ; blx ip ; ldr lr=0x4A7E7F ; bx lr
```

- `kick_arm(cp)` = `cp->write(KICK_DATA_VA, &one, 4)` → 这属于 code 区写 → UIPC 消息 → 返回 0x4A7E7A
  → 跳板 → apply。（写后 rc 可能是 -5，因为跳板改了该行内容，正常）
- `kick_install(cp)`：读 site（0x4A7E7A）原值 `2df18aee` → cp->write 208B 跳板 → cp->read 回读比对
  → cp->patch(site, orig, new=eff041ba, 4) → 回读确认。已是 new 跳过；其它值返回 -1。
  **踩坑**：改 208 字节跳板后，`kick_install` 里回读长度还是旧值 176 → 永远失败；改 208 后 OK。

### 开机/唤醒自动 apply（V14）

`install_engine()` 末尾：`if (krc == 1) kick_arm(cp);`
- 冷启动 module init → 安装 hooks+跳板 → 立刻 apply（**开机直接生效**，用户确认）。
- watchdog 400ms：若发现 hook 被冲掉（CP 复位，如休眠唤醒）→ 重新 install_engine → 也会 kick。

---

## 5. 菜单 / UI（menu_ui 0.4.0）

- 顶层注册 2 项：BOOL **「屏幕校色 (LCD)」**（master）、SUBMENU **「目视校准 ▶」**。
- 子菜单：8 个 ENUM（色温/色调/饱和/对比/伽马/红/绿/蓝）＋「预设」ENUM（6）＋「重置全部」ACTION
  ＋「对比原色 (临时)」BOOL。
- 每次 on_change → `vis_apply(1)`：master=1、重算 DCL2、写 SD dcal.bin + visual.cfg、写 CP DCL2、
  写 dirty、kick_arm → **实时**。改参数后预设自动回「自定义」；调参会把「对比原色」复位。
- **menu_ui 的 ENUM 上限 `PILOT_OPT_CHOICES_MAX=16`**：61 个值的 ENUM 只会显示前 16 个（-30..-15）。
  → 改成 **16 格滑动窗口 ENUM**：窗口 = `kVisValChoices[base..base+15]`，
  base = clamp(cur-8,-30,15)，选一个=设为该绝对值；选完重建窗口（opt->value = cur-base），
  可以逐次走到 -30..+30。（踩坑：窗口索引忘了 +30 → 越界读 rodata → 乱值/混预设/崩溃）
- master 关 OFF：写 DCL master=0 + kick → 立刻恢复原色。
- 「对比原色」：临时 master=0。

---

## 6. 关键地址（A6700 2.00，Pilot 环境）

| 名字 | 地址 |
|---|---|
| CP DCL2 | 0x01ACD400 (712B) |
| counters | 0x01ACD3C0 |
| dirty (output0) | 0x0229A890 |
| UIPC worker hook site | 0x004A7E7A （原 2df18aee → eff041ba） |
| v7 trampoline | 0x00597300 (208B) |
| kick_data v7 | 0x005973C0 (flag, entry, kicked, ret) |
| 0x54CAC8 | 上层 apply 入口（r0=屏号） |
| 0xBC64FE | output0 dirty→apply |
| 0xBCC5D8 | OSAL event setter（禁用！会重启） |
| hook blob | 0x5965E4 起（cave） |
| 67 hooks 起点 | 0xBA2CA0 起 |

---

## 7. 文件与构建

成品：`pilot_dcal.so` 32976 B（= `pilot_dcal_v14.so`），sha256 `d3a046c0…`；
`pilot_menu_ui.so` 85232 B 官方 menu_ui 0.4.0；`modules.json`；`dcal_visual_*.bin` 712B ×6。

构建（`src/` 里）：
```
zig cc -target aarch64-linux -shared -nostdlib -fPIC -O2 -s -o pilot_dcal.so pilot_dcal.c
```
- **必须 `-s`（strip）**：不 strip 是 ~60240B，会被 Jiritsu cmd16 的 ~40000B 上限截断；strip 后 31072/32976B 才传得上去。
- `v07_kick6.S`：zig 汇编器把 `bl 0xBC64FE` 的数字当 PC 相对，实际嵌入 C 里的 `kKickTramp[]` 字节是
  用 Python 修正过 BL 偏移的（照抄 S 的字节不一定对）。C 里是 208 个字节的数组。
- `dcal_visual.py`: host 端生成 DCL2（`build --preset … --out`）与 selftest，与 C 端公式一一对应。

完整版本记录见 `docs/research/`：
V10（目视校准）、V13（实时生效/gain 折 MTX2/滑窗）、V14（开机自动 apply）。

---

## 8. 真机验证（用户目视 + CP 探针）

- V13：改 8 参数（色温、饱和等）→ **LCD 立即变化，不用切屏**；EVF 正常；
  探针：`site=eff041ba`、`kick_data entry=… kicked=…`、counters mtx/gamma 增加。
- V14：完整冷启动后 **未切屏未调参** → 「开机直接生效了」。
- 最后生效：老陈 preset；gain_q8 256,256,256；mtx 478,27,3,8,508,3,8,27,475；flags 0x1B；master=1。

---

## 9. 失败教训（务必记住）

1. **不要从 UIPC worker 调 0xBCC5D8 setter**（0x100 或 0x200）→ 相机重启。
2. **gain wrapper 只在切屏完整块里被调** → 实时路径只有 MTX2/Gamma；所以把增益折进 MTX2。
3. **menu_ui ENUM 最多 16 项** → 滑窗；窗口索引是 `base+30+i`，别忘 +30。
4. **DMA 写的 dirty CP 看不见** → 要 CP 自己 store 0x0229A890=1 再调 0xBC64FE(0)。
5. ⛔ **绝不写 guard / ext4 元数据扇区**（V17 变砖）：guard 的 expected 是 pristine 快照，
   不是「修复清单」；把 superblock/bitmap/inode 写回 stock 会让文件系统自相矛盾 → 开机挂载失败 → 无限重启。
6. Pilot 与 PowerBox **不兼容**（PowerBox 的 1413 条 guard / `/usr/lib` 目录里 pilot.so 会 mismatch，
   其引擎明确 blocked）；与 Powerful6700 的共存方案 V18 未成功验证。
