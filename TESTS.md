# Vertex Color Paint v0.2.3 Beta · 测试报告 / Test report

[版本说明 / Release notes](RELEASE.md) · [悬停问题 / Hover](#tooltip) · [性能 / Performance](#performance)

| Win64 Editor | 全新安装 / Fresh | 覆盖 v0.2.2 / Upgrade | 重启续画 / Restart | 测试方式 / Mode |
|---|---|---|---|---|
| UE 5.5.4 | ✓ 3 | ✓ 2 → 5 | ✓ 5 → 8 | D3D12 offscreen |
| UE 5.6.1 | ✓ 3 | ✓ 2 → 5 | ✓ 5 → 8 | D3D12 offscreen |
| UE 5.8.4 | ✓ 3 | ✓ 2 → 5 | ✓ 5 → 8 | NullRHI |

全新安装后确认内置资源仅有一张 512 × 512 的云雾遮罩。验证自定义贴图和云雾笔刷后，切回圆形并再次落笔。表内计数截至保存重载，不含最后一次试画。

Fresh installs contain only the 512 × 512 cloud mask in Resources. After testing a custom texture and the cloud mask, we switched back to round and painted again. The table excludes that final unsaved check.

数字为保存并重载关卡后的采样点数，包含擦除。使用发布 ZIP 和独立蓝图工程，在静态立方体上检查旧数据、空选拦截、选中绘制、自定义贴图切换至内置遮罩、擦除、撤销和重做。逐文件核对安装包与测试目录，三个材质资源沿用旧版。5.8 预览构建另通过 VCP.Test.Tips 预设测试。未逐版本手动验收缩略图交互、笔触像素效果或大型工程性能。

Counts include erase samples after saving and reloading. Each ZIP was checked against the installed files in isolated Blueprint projects. Tests covered a static cube, retained samples, selection filtering, switching from custom to built-in alpha, erase, undo and redo. The three material assets match v0.2.2. The 5.8 preview also passed VCP.Test.Tips. Thumbnail interaction, pixel fidelity and large-scene performance were not manually verified across releases.

旧版 5.5 和 5.6 在 NullRHI 创建测试关卡时崩溃，改用离屏 D3D12 完成测试。5.6 和 5.8 启动日志分别有 2 和 13 条 Condition failed，升级前后数量一致，原因未定位。各次正式验证均正常退出。

Old 5.5 and 5.6 fixtures crashed during NullRHI scene setup. Both were retested offscreen with D3D12. Startup logged 2 and 13 Condition failed messages on 5.6 and 5.8 respectively, unchanged from the previous build. Their cause remains unconfirmed. All final checks exited successfully.

## 跨模型撤销 / Cross-mesh undo

UE 5.5.4、5.6.1、5.8.4 Win64 离屏测试覆盖以下操作。先画 A 一笔，再画 B 两笔，第三次撤销回到 A。验证一笔跨模型、绘制和擦除交替、原生及面板各连续撤销和重做 50 笔、超出上限保护、分支重画、主动垃圾回收、云雾笔刷以及保存重开。用采样点计数及未改动模型的材质实例身份做断言。未进行逐像素比对。

Offscreen checks on all three versions included A → B → B, a shared drag, alternating paint and erase, 50 editor and panel undo/redo steps, the boundary, branching, garbage collection, cloud tips and save/reload. Assertions checked sample counts and the unchanged model's material instance identity. Pixel equality was not tested.

UE 5.8.4 D3D12 离屏，两个立方体，2 cm 圆形笔刷，连续 50 次原生撤销。上个候选包耗时中位数 38.83 ms，新包 0.16 ms。仅计 UE 内部撤销命令调用，在大型关卡、页缓存失效或超大笔刷下耗时可能增加。

UE 5.8.4 D3D12 offscreen, two cubes, 2 cm round tip, 50 editor undo commands. Median command time fell from 38.83 ms on the previous candidate to 0.16 ms. This measures command calls only. Larger scenes, cache misses or large brushes can cost more.

## 上一候选版起笔性能 / Previous candidate stroke latency

UE 5.8.4 Win64、D3D12 离屏、单个立方体、圆形笔刷半径 1 cm。每档交替绘制、擦除各 12 次，取中位数。通过 UE Python 在编辑器撤销事务中计时，分别测量首个 PaintRay 调用和事务结束。采样点数为各档结束时的累计数量。

UE 5.8.4 Win64, D3D12 offscreen, one cube and a 1 cm round brush. Medians of 12 paint and 12 erase strokes per group. UE Python measured the first PaintRay call and closing the editor transaction. Sample counts are totals at the end of each group.

| 采样点 / Samples | 绘制 / Paint (ms) | 擦除 / Erase (ms) | 绘制松手 / Paint end (ms) |
|---|---|---|---|
| 99 | 2.397 → 0.038 | 2.422 → 0.036 | 2.391 → 0.001 |
| 1,195 | 13.013 → 0.044 | 12.979 → 0.042 | 13.032 → 0.001 |
| 6,291 | 62.240 → 0.038 | 62.266 → 0.037 | 62.069 → 0.001 |

仅比较同一候选版修改前后的 CPU 调用，不代表整帧耗时。三个引擎版本均额外验证了跨两个模型绘制、反复原生撤销和重做、面板撤销后续画、撤回新笔迹后恢复原重做记录，以及保存重载。

These CPU timings compare two builds of the same candidate. Full viewport frames were outside the measurement. All three engines also passed an offscreen two-mesh test for repeated editor undo/redo, painting after panel undo, restoring the redo branch, saving and reloading.

## Historical results · Vertex Color Paint v0.2.2 Beta · 测试报告 / Test report

[中文说明](README.zh-CN.md) · [English](README.md) · [版本说明 / Release notes](RELEASE.md) · [悬停问题 / Hover](#tooltip) · [性能 / Performance](#performance)

**结论**　三个 Win64 安装包通过核心绘制、保存和续画验收。材质混合器及内容浏览器专项测试集中在 UE 5.8.4。低强度露底和单选编号仍有用户反馈。历史测试按当时的构建标注。

**Summary**　All three Win64 packages passed core editing, save and reload checks. Mixer and browser diagnostics focused on UE 5.8.4. Two open reports cover partial-strength painting and single-click numbering. Earlier results below identify the build under test.

## 1 · 成品安装包 / Final ZIPs

Win64 Editor · D3D12 · v0.2.2 Beta · 独立工程解压验证 / Fresh extraction into separate projects

| 项目 / Check | UE 5.5.4 | UE 5.6.1 | UE 5.8.4 |
|---|---:|---:|---:|
| 引擎 BuildId / Editor BuildId | 37670630 | 43139311 | 55116800 |
| 编译、加载、ZIP 结构、SHA-256 / Build, load, archive layout and digest | ✓ | ✓ | ✓ |
| 材质函数、三层模板、预览材质 / Load all three plugin assets | ✓ | ✓ | ✓ |
| 绘制、擦除、撤销、重做 / Paint, erase, undo, redo | ✓ | ✓ | ✓ |
| 保存、切图、重载原图、继续绘制 / Save, switch maps, reload, continue | ✓ | ✓ | ✓ |
| 正常退出 / Clean exit | ✓ | ✓ | ✓ |

在普通立方体上使用 `M_ThreeLayers`。绘制、擦除、撤销、重做后记录点数依次为 1、2、1、2。保存并切换到另一张地图，重开原图仍为 2，再画后为 3。这里核对的是记录和资源加载。屏幕像素、鼠标手感及低强度混合需另外检查。5.5 的额外 NullRHI 尝试在脚本执行前遇到启动断言，表中采用相同 ZIP 在 D3D12 下的完整结果。

With `M_ThreeLayers` on a cube, sample counts were 1 → 2 → 1 → 2. Reopening the map preserved 2 samples. The next stroke brought the total to 3. These assertions cover records and asset loading. Visual blending needs separate checks. An additional 5.5 NullRHI launch stopped at an engine assertion before the script ran. The table uses the completed D3D12 run with the same ZIP.

## 2 · 材质混合器和笔刷 / Mixer and brush

UE 5.8.4 · 专项构建和离屏编辑器 / Instrumented builds and offscreen editor

| 阶段 / Build | 测试与结果 / Checks and results |
|---|---|
| 0.2.0–0.2.1 | 普通混合、普通与 VT 双向副本转换、禁用 VT 时的处理通过。 / Created regular blends, exercised conversions in both directions and checked the VT-disabled path. |
| 0.2.1 | 普通及 VT 母材质编译，四层独立参数与材质属性接线通过。重开后三份实例均读回 12 张贴图绑定，检查每层 9 个标量参数名。 / Verified shader compilation, material attributes and layer independence. Reopened three instances and checked 12 texture bindings per instance and nine scalar parameter names per layer. |
| 0.2.1 | 旧混合实例生成可编辑副本，重载后核对四层的贴图和平铺。 / Verified all four layers of maps and tiling after upgrading an older blend into a separate instance. |
| 0.2.2 | 默认关闭、连续开关 20 次、改变选择后重选通过。真实内容浏览器中编号数量依次为 1、2、3，关闭后为 0，再开为 3。 / Verified default-off state, 20 toggle cycles and reselection. Browser badge counts were 1 → 2 → 3 → 0 → 3. |
| 0.2.2 | 笔刷光标进入和离开视口，100 次光标查询，三种半径共 36 帧圆环像素回读通过。 / Checked viewport entry and exit, 100 cursor queries and 36 frames of ring readback across three radii. |

编号恢复测试验证的是保留已知顺序。单击出现 1 的现状仍待调整。视口画笔圆环与下文的资产缩略图悬停属于两个不同的界面。

Restoring a known selection order passed. Showing 1 on a single click remains an open UX issue. The viewport brush and the Content Browser hover test concern separate UI elements.

<a id="tooltip"></a>
## 3 · 缩略图悬停闪烁 / Thumbnail hover flicker

**UE 5.8.4，Windows。** 鼠标停在内容浏览器靠屏幕右下角的静态网格缩略图上，手形和蓝色忙碌圈可能反复切换。UE 的资产信息提示框有时接走鼠标悬停，模型失去悬停后提示框消失，随后模型再次触发提示框。改变文件夹、筛选或缩略图大小会重排资产，受影响的数量会变化。

**UE 5.8.4 on Windows.** The pointer can alternate between a hand and a busy indicator near the bottom-right of the screen. Hit testing can move from the mesh tile to the tooltip, dismiss the tooltip and hit the tile again. Different filters and folders move the tiles. The affected count depends on layout.

| 对照 / Condition | 观察 / Result |
|---|---|
| 材质实例 + 静态网格体，共 17 项 / Both filters, 17 items | 右侧 3 个模型反复失去悬停 / Last three meshes lost hover |
| 同样筛选，进入 3D 文件夹，共 12 项 / Both filters, 12 items in the 3D folder | 同 3 个模型稳定 / Same three stable |
| 仅网格体，共 7 项，移到同一右下位置 / Meshes only, 7 items, same lower-right coordinates | 同 3 个模型再次触发 / Same three reproduced |
| 新工程，无绘制插件和生成的混合材质，共 16 项 / Clean project without the paint plugin or generated blends, 16 items | 同坐标复现 / Reproduced at the same coordinates |
| 加一份网格体和一份材质实例，共 19 项 / Added one mesh and its material instance, 19 items | 右侧 5 个触发，左边相邻 1 个稳定 / Last five reproduced, previous tile stable |

**19 项对照**　主屏 2560 × 1440，工作区 2560 × 1392。每个位置检查 100 帧，记录鼠标未命中原缩略图的帧数。离屏测试使用编辑器内部指针，固定横坐标，从左到右检查最后六个位置。帧数仅用于复现。

**19-item comparison**　Primary screen 2560 × 1440, work area 2560 × 1392. Each cell counts frames that missed the expected tile out of 100. A simulated pointer in the offscreen editor sampled the last six tiles from left to right at fixed horizontal positions.

| 位置与条件 / Layout | 14 | 15 | 16 | 17 | 18 | 19 |
|---|---:|---:|---:|---:|---:|---:|
| 靠下，提示开启 / Lower row, tooltips on | 0 | 14 | 16 | 31 | 19 | 19 |
| 原位置，提示关闭 / Same row, tooltips off | 0 | 0 | 0 | 0 | 0 | 0 |
| 上移 480 px，提示开启 / Moved up 480 px, tooltips on | 0 | 0 | 0 | 0 | 0 | 0 |
| 回到原位置，提示开启 / Returned to lower row, tooltips on | 0 | 13 | 16 | 31 | 19 | 19 |

三个原网格和各自原材质实例的文件校验值均与对照副本相同。用户另用实体鼠标确认，关闭提示后恢复正常，重新开启后再次触发。上述数字记录 UE 内部命中变化，未采集系统鼠标图像。没有证据表明此现象需要插件写入模型，也未确认其他 UE 版本是否受影响。

The three original meshes and their three original material instances matched the control copies byte for byte. A user separately confirmed the off/on result with a physical mouse. The counts measure UE hit testing. No OS pointer images were recorded. The case reproduced independently of plugin writes. Other UE versions remain untested for this issue.

**临时处理 / Workaround**　上拉内容浏览器顶边或进入子目录。必要时在 UE 控制台输入 `Slate.EnableTooltips 0` 临时关闭整个编辑器的提示，输入 `Slate.EnableTooltips 1` 恢复。插件不会改动此设置。

Raise the top of the browser or open a subfolder. For a temporary editor-wide workaround, use `Slate.EnableTooltips 0` and restore with `Slate.EnableTooltips 1`. The plugin leaves this setting unchanged.

## 4 · 待修反馈 / Open reports

| 操作 / Reproduction | 当前结果与验收条件 / Observed and expected |
|---|---|
| 启用混合器，不按 Ctrl 单击一个材质 / Enable the mixer and click one material without Ctrl | 当前出现黄色 1。预期普通单击不显示编号，开始 Ctrl 多选时保留底层顺序。 / A yellow 1 appears. Single selection should stay unnumbered until Ctrl selection starts, with the base order retained. |
| 在已画满积雪的区域换苔藓通道轻刷。反馈参数为半径 12 cm、强度 0.4176、衰减 0.8 / Brush moss lightly over solid snow using radius 12 cm, strength 0.4176 and falloff 0.8 | 过渡区可能露出底层岩石。预期只在苔藓与原有积雪之间过渡，满强度中心覆盖，A 能恢复底材。 / Base rock may show through. The transition should blend moss with existing snow, preserve full-strength replacement and let A restore the base. |

## 5 · 早期专项测试 / Earlier targeted checks

- **0.1.1**　连续重建材质函数两次，清理 11 个函数节点和 7 个示例节点，核对六个有效输出标识及接线。三个版本通过 SM6 验证，5.8.4 另测 SM5。 / Rebuilt twice, removed 11 redundant function nodes and seven template nodes, verified six valid output IDs and wiring. SM6 on all three builds and SM5 on 5.8.4.
- **0.1.2–0.1.5**　检查旧关卡引用、多个子关卡同时显示、跨模型撤销、控制器重用及旧记录转移。5.8.4 另测预览开关、绘制模式下直接切换子关卡和返回原图。 / Checked older records, simultaneous sublevels, cross-mesh undo and transfer to the owning level. On 5.8.4 we also switched maps with paint mode active and preview both on and off.
- **0.1.5**　三个版本的 SM5、SM6 各一轮，检查覆盖安装、移动、撤销、重做、保存重开、缓存重建后续画、单开目标关卡和复制后独立编辑。SM6 使用启用 Nanite 的网格。 / Tested upgrades, moves, undo and redo, save and reopen, editing after cache rebuild, opening the destination alone and independent duplicates under SM5 and SM6 on all three builds. SM6 used Nanite-enabled meshes.

<a id="performance"></a>
## 6 · 历史场景压测 / Historical scene measurements

UE 5.8.4 · RTX 4090 · D3D12 · 1,594 个目标岩石组件，2,711 个原材质槽。三层材质共 9 个贴图槽。各机位两轮，每轮 200 帧有效采样。

1,594 target rock components and 2,711 original material slots. Three layers and nine map bindings. Two runs of 200 measured frames per view.

| v0.1 Beta | 采样点 / Samples | 关卡 / MiB | 准备 / s | 遮罩 / GiB | 进程显存 / GiB | 进程内存 / GiB |
|---|---:|---:|---:|---:|---:|---:|
| 未绘制 / Unpainted | 0 | 7.06 | 8.45 | 0 | 4.01 | 4.70 |
| 多采样 / More samples | 25,280 | 24.31 | 14.26 | 3.96 | 12.01 | 15.54 |
| 大笔刷 / Broad strokes | 10,100 | 14.19 | 15.59 | 4.74 | 13.51 | 15.37 |

| v0.1.1，同场景复测 / Same-scene retest | 遮罩 / GiB | 进程显存 / GiB | 进程内存 / GiB | 准备 / s |
|---|---:|---:|---:|---:|
| 大笔刷，对照 / Broad, control | 4.74 | 13.60 | 15.70 | 22.51 |
| 仅减少重复更新 / Single resource update | 4.74 | 11.15 | 15.49 | 24.29 |
| 合并相同页并收紧分配 / Compact uploads | 2.09 | 6.28 | 11.02 | 13.24 |
| 优化版复测 / Repeat | 2.09 | 6.27 | 10.93 | 13.86 |
| 多采样，单独一组 / More samples, separate run | 2.20 | 6.41 | 10.84 | 24.82 |

大笔刷组的遮罩纹理逻辑容量减少约 **56%**。场内、鸟瞰、岩壁三个机位的 GPU 整帧中位数分别从 4.50、6.50、5.70 ms 变为 4.49、6.26、5.77 ms，无法据此承诺固定提帧。采样点是笔刷记录数。每个目标都被命中过，未统计每个表面的涂满比例。关卡大小只含持久关卡。准备时间受缓存和编译影响。进程显存含其他资源，不能与遮罩容量相加。重开后连续编辑仍可能增加显存占用。尚未在 8 GB、12 GB 显卡上复测，未测全场景实时拖刷或游戏打包。

Broad-stroke logical mask storage fell by about **56%**. Median whole-frame GPU time changed from 4.50 / 6.50 / 5.70 ms to 4.49 / 6.26 / 5.77 ms across three views. No consistent FPS gain was established. Samples count brush records. All targets were hit, with surface coverage unmeasured. Map sizes cover the persistent level only. Cache and compilation affect preparation time. Process VRAM includes other resources. Do not add mask size to that number. Continued editing can raise memory use. No 8 GB or 12 GB card, full-scene interactive brushing or cooked game was verified.

---

## 7 · 首次公开版历史记录 / Original v0.1 Beta results

### 验证范围 / Validation scope

Win64 Development Editor · D3D12 · r.VirtualTextures = 0

| 测试 / Test | 5.5.4 | 5.6.1 | 5.8.4 |
|---|---|---|---|
| 空白工程编译、加载 / Clean build and load | ✓ | ✓ | ✓ |
| 三层模板与 RGB 预览 / Template and preview bindings | ✓ | ✓ | ✓ |
| RGB 绘制、A 还原、空白还原无新增 / Paint, restore and restore on blank | ✓ | ✓ | ✓ |
| 跨模型撤回、重做 / Cross-mesh undo and redo | ✓ | ✓ | ✓ |
| 保存、重开 / Save and reload | ✓ | ✓ | ✓ |
| 普通关卡复制、独立编辑 / Duplicate level and edit separately | ✓ | ✓ | ✓ |
| 同版本迁移、重开和继续绘制 / Migrate to another project, reopen and edit | ✓ | ✓ | ✓ |
| Nanite 网格绘制、重开 / Nanite-enabled mesh painting and reload, SM6 | ✓ | ✓ | ✓ |

### 测试方法

测试通过 UE 编辑器内部接口离屏运行。两个普通立方体共用模板材质，关闭碰撞。对两个组件分别保存 2 和 1 个采样点，检查动态材质互相独立。关闭源关卡后复制，在新进程打开副本，追加笔迹并保存，确认副本为 3 和 1，原件仍为 2 和 1。通过 UE 迁移接口向另一个已安装相同插件的空白工程迁移原关卡，重新打开并检查能否继续绘制、撤销。

Nanite 测试单独复制引擎立方体，启用网格 Nanite 设置，在 SM6 下确认 r.Nanite 为 1，测试绘制、还原和保存重开。该项检查数据和材质绑定，没有用 GPU 抓帧确认每个像素走的渲染路径。中文、英文分别检查状态文字。未接管用户桌面，未对实际鼠标操作、菜单布局或像素外观进行人工验收。

### Procedure

Tests used editor APIs in isolated, offscreen sessions. Two static cubes shared the template with collision disabled. We saved two samples on one component and one on the other, checked separate dynamic material instances and duplicated the closed level. In a new session, one more stroke changed the copy to 3 and 1 while the original remained at 2 and 1. UE migration transferred the source level to a separate project with the plugin installed. We reopened it and tested editing and undo.

A separate SM6 run used a duplicated engine cube with Nanite enabled on the mesh and r.Nanite set to 1. Tests covered paint, restore, save and reload. These checks cover data and material bindings. They do not establish the per-pixel GPU rendering path. Chinese and English status messages were checked. Physical mouse interaction, menu layout and pixel appearance await manual review.

### 性能基线 / Timing sample

| UE | Editor BuildId | 中位数 / median (ms) | P95 (ms) |
|---|---|---:|---:|
| 5.5.4 | 37670630 | 2.045 | 3.480 |
| 5.6.1 | 43139311 | 2.070 | 3.582 |
| 5.8.4 | 55116800 | 1.997 | 3.216 |

同一台机器上每版各一次，每次在两块普通立方体中的一块连续调用 128 次 PaintRay，半径 5 cm、强度 1、衰减 0.43。表中为 Python 调用到返回的耗时，包含接口开销。多项任务可能同时运行。不能换算成帧率或作为三个版本的性能排名。

One run per engine build measured 128 consecutive PaintRay calls on one of two ordinary cubes. Radius was 5 cm, strength 1 and falloff 0.43. Wall time includes Python call overhead. Background workloads varied. These numbers do not measure GPU frame time, large-scene speed or comparative engine performance.

### v0.1 Beta · 当时未覆盖的项目 / Original exclusions

本轮覆盖同版本的普通关卡迁移。未验证跨版本降级、世界分区、控制器与模型分属多个关卡、游戏烘焙打包或大型场景压力。请先备份工程。

Same-version ordinary levels were tested. Back up the project first. Engine downgrades, World Partition, cross-level references, cooked builds and large-scene stress tests remain unverified.
