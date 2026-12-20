# 屏幕色彩校色（目视校准）— 冻结档案 / 参数保留

**状态：暂停。** 用户 2026-12-20 晚：「校色先不要动，进度和参数保留好」。
相机已送修刷回官方 2.00；校色模块当前不在机上（SD 上旧的 pilot 文件别动、别删）。

## 最后在机上可用的版本（V14）

- 模块：`pilot_dcal.so` = **32976 B**，sha256 `d3a046c036343087d037785721dd157a8185f9670663cc215a5c6cedf810a154`
  （源码 `pilot_dcal_v14.c` = 当前 `pilot_dcal.c`，sha `6cb6b034…`）
- menu_ui：`pilot_menu_ui.so` 85232 B，sha `12537d3a…`（官方 menu-ui 0.4.0）
- 依赖：Pilot 框架（AP DT_INIT patch + CP UIPC v4 patch）
- SD 布局：`/pilot/pilot_menu_ui.so`、`/pilot/pilot_dcal.so`、`/pilot/modules.json`、
  `/pilot/modules/pilot_dcal/dcal.bin`（dcal 当前应为 laochen）、同目录 `visual.cfg`（用户最后调的值，格式 `p=…`）

## 8 参数（值域 -30..+30，菜单 16 格滑动窗口 ENUM）

| 序号 | 名称 | 含义 |
|---:|---|---|
| 0 | 色温 T | 暖 (+) / 冷 (−) |
| 1 | 色调 Ti | |
| 2 | 饱和 S | sat = 1 + S*0.025 |
| 3 | 对比 C | |
| 4 | 伽马 G | exp = 2^(-G*0.015) |
| 5 | 红 R | |
| 6 | 绿 Gc | |
| 7 | 蓝 B | |

## 6 个预设（向量顺序：色温,色调,饱和,对比,伽马,红,绿,蓝）

| 预设 | 值 |
|---|---|
| 自定义 custom | (0,0,0,0,0,0,0,0) |
| D65标准 d65 | (6,2,0,2,0,0,0,0) |
| 老陈/苹果风 laochen | (-1,-3,-3,-2,-15,0,1,0) ← 最后用户选的是它 |
| 冷白 cool | (-8,0,4,6,2,0,0,0) |
| 高对比 hicon | (2,0,6,12,5,0,0,0) |
| 低饱和 lowsat | (0,0,-14,2,0,0,0,0) |

最后一次 probe 到的 DCL（老陈，V13 的 gain 折进 MTX2 映射）：
`gain_q8 = 256,256,256`；`mtx2 = 478,27,3,8,508,3,8,27,475`；
gamma_scale R 起头 = 1024,1013,865,828,817,817,820,826,832,840,846,854,860,868,875,881,886,893,899,905,911,916,…
（flags 0x1B，master=1）

## 映射公式要点（V13 起 = 已部署版本）

- w: wr=(1+R*.004)(1+T*.003)(1+Ti*.0015)；wg=(1+Gc*.004)(1−Ti*.003)；
  wb=(1+B*.004)(1−T*.003)(1+Ti*.0015)
- **mtx2[r][c] = round(512 * w[r] * satMtx[S+30][r][c])**（增益折进矩阵行）
- **gain_q8 恒 256**（gain wrapper 只在切屏完整块时调，折进 MTX2 才能在实时路径生效）
- gamma: exp=2^(-G*.015)；gamma_scale=clamp(round(1024*x^(exp−1)),64,2047)（i=0 与 i>40 固定 1024）
- contrast(C): 正 `y += C*.035*4*y*(1-y)*(y-.5)`；负向 0.5 收敛；与 gamma 合并 `(gamma_sc*contrast_sc+512)>>10`

## 关键文件 & sha256（本仓库）

| 文件 | 字节 | sha256 |
|---|---:|---|
| dcal_visual_custom.bin | 712 | 65762f97… |
| dcal_visual_d65.bin | 712 | 72a7e4d1… |
| dcal_visual_laochen.bin | 712 | bae93dc4… |
| dcal_visual_cool.bin | 712 | 4ef71106… |
| dcal_visual_hicon.bin | 712 | 6e40b574… |
| dcal_visual_lowsat.bin | 712 | 522b7083… |
| dcal_visual.py | 10051 | b75c8c58… |
| gen_visual_tables.py | 1824 | 8f64b348… |
| visual_tables.h | 32085 | 0b5c354d… |
| pilot_dcal_v14.c / pilot_dcal.c | 21650 | 6cb6b034… |
| pilot_dcal_v14.so / pilot_dcal.so | 32976 | d3a046c0… |
| pilot_menu_ui.so | 85232 | 12537d3a… |

## 技术结论备忘

- 引擎：CP v05，67 hooks，0x54CAC8(0) LCD 输出判定；MTX2/Gamma（/Gain）实时生效。EVF 不变。
- 实时 apply：v7 trampoline @0x597300（208B），kick_data @0x5973c0；UIPC worker hook @0x4A7E7A；
  CP 自己 store dirty 0x0229A890=1 → `bl 0xBC64FE(0)` → 0x54CAC8(0)。
- 冷启动/唤醒 install_engine 末尾 kick_arm → 开机即生效（V14）。
- **绝不能**从 UIPC worker 调 event setter 0xBCC5D8（0x100/0x200 都会重启）。
- **绝不能**动 guard / ext4 元数据扇区（V17 变砖教训）。
- menu_ui `PILOT_OPT_CHOICES_MAX=16` → 滑动窗口 ENUM（窗口 = kVisValChoices[base+30+i]）。

## 记录

V10（目视校准）、V13（实时生效 + gain 折 MTX2 + 窗口）、V14（开机自动生效）、
V16（stock appFw 提取）、V17（合并尝试变砖）、V18（低风险方案）见 `docs/research/`。

## 恢复/重启这条路时

先读 `docs/research/V18-lowrisk-coexist-plan.md`（但用户现在改走 PowerBox：PowerBox 严格拦截 Pilot，这是另一条路）。
**用户当前指示：校色先不要动 —— 不要删 SD 上 pilot_* 文件，不要动任何相关设置。**
