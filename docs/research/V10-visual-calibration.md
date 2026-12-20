# V10：屏幕色彩校准（目视校准）— 设计与 host 端映射已做

时间 2026-12-20 13:40–14:10。用户指定方向：**屏幕色彩校准（目视校准），校准 UI 样式参考
nolan2628/ZVE10-Plugin**。

## 1. 参考（已读源码）

- `repos/ZVE10-Plugin-main/src/ui/page_color_cal.c` + `src/zvp_color_cal.c`（下载的 main，2026-12）。
  透明校色工作台（640×480，LVGL）：
  - 顶栏 y=0..56，黑 opa 68：`< 校色 | 开/关 | 预设 ▼ | 按住对比原色`；
  - 抽屉 y=56..108 opa119（亮度 6 档 / 校色预设 6 个）；点画面关闭；
  - 横向滚轮刻度尺 y=338..378，高 40，opa119：左 [参数+值]（点按归零）｜中滚动刻度（拖=滚轮，
    点左右 = -1/+1）｜右 [重置本档]；
  - 底部 8 项 dock y=378..428，高 50，opa119（非零显示琥珀点）；
  - 触控 + 物理方向键/前后波轮/OK 双输入；拖动时 Drag-to-Peek 大面积看画面。
- 8 参数（顺序）：`色温 色调 饱和 对比 伽马 红 绿 蓝`，范围 -30..+30。
  语义：色温 负冷蓝/正暖黄；色调 负偏绿/正品红；伽马 = 中间调明暗。
- 6 预设（值照抄）：
  - 自定义 (0,0,0,0,0,0,0,0)
  - D65标准 (6,2,0,2,0,0,0,0)
  - 老陈/苹果风 (-1,-3,-3,-2,-15,0,1,0)
  - 冷白 (-8,0,4,6,2,0,0,0)
  - 高对比 (2,0,6,12,5,0,0,0)
  - 低饱和 (0,0,-14,2,0,0,0,0)
- ZVE10 的曲线公式（用于我们映射）：
  gamma_exp = 2^(-G*0.015)；对比正值 `y += C*0.035*4*y*(1-y)*(y-0.5)`，负值往 0.5 blend
  `blend=-C/45`；饱和 `1+S*0.025`；红绿蓝增益 `1+val*0.012`。
- Erlla A7M4 的 `repo/native/display-color-calibration/ap_dcal_ui.c` 也是同款 B1 样式（注释写明参考
  ZVE10-Plugin）；它是 A7M4/libObj 专用，不能直接用于 A6700。

## 2. 已写：host 端 8 参数 → DCL2（`a6700-port/dcal_visual.py`）

- `compute_visual(vals)`：8 个 int → DCL2 字段（flags=0x1B ENABLE|MTX2|GAMMA_SCALE|GAIN）：
  - gain_q8: 256 * (1+R*.004)*(1+T*.003)*(1+Ti*.0015) 等（色温↔R/B 反向，色调→G 反、R/B 微正）；
  - mtx2 Q9：saturation mix toward luminance `Y=(.2126,.7152,.0722)`，sat=1+S*.025；
  - gamma[3][49]：Q10 SCALE；i=0 与 41..48 固定 1024；i=1..40：
    x=i/40 → y=x^(2^(-G*.015)) → 按 ZVE10 对比 S 曲线 → sc=round(1024*y/x)，clamp 64..2047。
    （DCL2 的 SCALE 是乘在原厂 gamma 上，这是近似：把 x 当作归一化输入；与 Erlla
      dcal_calibrate.py 的 gamma scale 做法一致。）
  - 预设 `PRESETS` 与上面 6 组完全一致；`find_preset()` 可识别当前参数对应的预设。
  - `build_visual(vals, master=1)` 输出 712B DCL2（header+CRC；EVF slot 恒为单位/off）。
  - CLI：`selftest` / `build --preset NAME --out X` / `show --preset NAME`。
- 自测 `python dcal_visual.py selftest` 已过（identity 严格=256/512/1024；warm→R↑B↓；tint→G↓；
  sat 正负；gamma+→mid>1024；contrast+→shadow<1024、highlight>1024；6 个预设往返 CRC）。
- 已生成 `dcal_visual_{custom,d65,laochen,cool,hicon,lowsat}.bin`（各 712B，master=1，供以后部署）。
  **目前没有写 SD/相机**，相机还在 HID 0D68（换模式/重启后才可测）。

## 3. 尚未做（下一步）

1. **C 端 UI/逻辑**（还没有改 `pilot_dcal.c`）：把 8 参数和预设放进 Pilot 菜单。
   - 最小版：在现有 `pilot_ui_register_options_v1` 的 BOOL「屏幕校色 (LCD)」旁加一个 SUBMENU
     「目视校准」：8 个 ENUM(-30..30)、预设 ENUM、重置 ACTION、对比原色（可用 BOOL/开关）。
     每个 on_change：更新参数 → 重算 DCL2 → 写 CP 0x1ACD400 + dirty + 回写 SD `dcal.bin` +
     保存 `visual.cfg`。需要用表驱动把 gamma/contrast/sat 表做成 header（Python 生成）避免 C 里 pow。
   - 样式版（ZVE10 透明工作台）：A6700 Pilot 侧可用的底座是 `pilot_canvas` 的
     PilotSharedCanvas layer API（RGBA4444，`pilot_shared_canvas()`/`layer->draw`）直接叠在
     Live View 上（透明背景，只画顶栏/刻度尺/底部 dock），再挂触控/滚轮输入。SigmaUI 的
     Live UI page 是全屏不透明层（alpha=255），不适合照着看画面校色；可以用它的输入 hook 代码作参考。
     这套较大，需先确认 pilot_canvas.so 的版本/输出接口（sdk 头是 pilot_canvas.h）。
2. **实时生效**依赖自动 apply 触发：v4 跳板（`v07_kick3.*`）installonly 已成功，完整 arm 测试待做
   （见 V09）。没有它，改参数后还要切 EVF→LCD 才能看到变化。
3. 相机 MSC 测试：当前 HID 0D68。

## 4. 备注

- 这是"目视/主观"校准（不是色度计测量）；映射是经验公式，可后续按实看不满意再调系数。
- host 生成 bin 的 flags=0x1B 与已有 v05 引擎兼容（之前组合 profile 就是 0x1B）。

## 5. 追加（13:55）：C 端目视校准菜单已写并编译（未部署）

- `gen_visual_tables.py` → `visual_tables.h`（32KB）：kVisGamma[61][49]、kVisContrast[61][49]、
  kVisSatMtx[61][9]、kVisPresets[6][8]、kVisPresetNames、kVisParamNames、kVisValChoices("-30".."+30")。
  Python 已校验与 dcal_visual.py 的三张表逐项一致。
- `dcal_visual.py` 改成因子化：sc = clamp((gamma_sc[G]*contrast_sc[C]+512)>>10,64,2047)，
  与 C 完全同式（selftest 仍过；6 个预设 bin 已用新式重生）。
- `pilot_dcal.c` 修改（备份 `pilot_dcal_v07.c/.so` 保留旧版）：
  - 新增 `g_vis[8]`，启动读 SD `visual.cfg` (`p=...` 8 个整数) 只用于 UI 显示（不主动改 dcal.bin）。
  - 菜单从 1 个 BOOL 变为 2 个顶层项：`屏幕校色 (LCD)`(BOOL) + `目视校准`(SUBMENU)。
    SUBMENU 11 项：8 个 ENUM（色温/色调/饱和/对比/伽马/红/绿/蓝，kVisValChoices -30..+30）、
    `预设` ENUM(6)、`重置全部` ACTION、`对比原色 (临时)` BOOL（不是"按住"，是 toggle：
    ON 时向 CP 写 master=0 的临时副本，不改 g_dcl；OFF 写回 g_dcl）。
  - 任一参数/预设/重置 on_change → `vis_apply(1)`：master=1、重算 DCL2（gain double 算、
    sat 表、gamma*contrast 表）、写 CP 0x1ACD400、写 dirty、写 SD dcal.bin、写 SD visual.cfg。
  - 预设选后改参数 → 预设自动回到"自定义(0)"。
- 编译：`pilot_dcal_new.so` = **60240 B**，SHA256 888d60e4…；导出 pilot_module_init OK。
  **当前还没复制到 SD**；SD 上仍是旧 24672B 的 pilot_dcal.so。
- 部署方法（等相机 MSC/上传恢复）：`run_sd_put.py install dcal_visual_custom.bin` → 冷启动 →
  菜单应看到「屏幕校色 (LCD)」「目视校准 ▶」→ 进目视校准调一格看是否变色（现在仍需切 EVF→LCD 才 apply，
  v4 跳板成功后才实时）。
- 本轮 USB 继续失败：试了 fill-read 补丁（把 `UsbBackend.read` 改成循环补满请求长度）也不行；
  probe (112336B) 能上传，但 60KB 级 kick3 模块反复 Wrong senser sequence / GenericUsbException。
  (fill-read runner: run_v07_kick3_fillread.py，无效留档。)
