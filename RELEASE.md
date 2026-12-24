# Vertex Color Paint v0.2.3 Beta

**笔刷 Alpha 与个人预设 · Brush alpha and personal presets**

从 v0.2.2 Beta 升级的用户可以直接安装本版。按编辑器的完整版本下载 **Win64 ZIP**，纯蓝图工程也能用。

Upgrading from v0.2.2 Beta? Install this version directly. Pick the **Win64 ZIP** for your exact editor version. Blueprint-only projects are supported.

| UE | Win64 Editor · 免编译 / Ready to use |
|---|---|
| 5.8.4 | **[下载插件 / Download ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.8.4-Win64.zip)** |
| 5.6.1 | **[下载插件 / Download ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.6.1-Win64.zip)** |
| 5.5.4 | **[下载插件 / Download ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.5.4-Win64.zip)** |

[中文安装与绘制](docs/GUIDE.zh-CN.md) · [English guide](docs/GUIDE.md) · [测试记录 / Test report](TESTS.md) · [SHA-256](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/SHA256SUMS.txt)

备份工程并关闭 UE，将解压出的 `VertexColorPaint` 放入 `.uproject` 同级的 `Plugins`。更新时替换旧版，保留一份安装。打开「编辑 → 插件」，确认 **Vertex Color Paint** 和 **Mesh Painting** 已启用。

Back up the project and close UE. Extract `VertexColorPaint` into `Plugins` beside your `.uproject`. Replace any previous copy. Enable **Vertex Color Paint** and **Mesh Painting** under **Edit → Plugins**.

## 中文更新说明

<details>
<summary>查看 UE5 笔刷面板</summary>

<a href="docs/brush-panel-023.png"><img src="docs/brush-panel-023.png" width="440" alt="顶点色绘制面板，已展开 Alpha 设置"></a>

</details>

**最近 50 笔**　同一编辑器世界里的模型共享撤销次数。按下并拖动一次算一笔，即使跨过多个模型。擦除也算一笔。画到第 51 笔时保留第 2 至第 51 笔，第 1 笔的效果仍在。撤销后落下新笔会清空原来的重做分支。保存并重新打开地图后，笔迹保留，撤销记录从新会话开始。Ctrl+Z 同时受 UE 编辑器事务历史限制。

**改善起笔卡顿**　绘制和擦除共用增量撤销记录，按下和松开鼠标时无需完整复制已有笔迹。保留 Ctrl+Z、面板撤销和重做，关卡存储格式不变。

**笔刷 Alpha**　在「02 笔刷」选择圆形或云雾遮罩。拖入自定义贴图即可使用透明 PNG 或灰度图，清空贴图后恢复内置云雾。展开「Alpha 设置」可以选择读取通道，调整旋转、宽高比、水平和垂直镜像、灰度强度及对比度。

**我的笔刷**　输入名称并保存，点击缩略图即可恢复 Alpha、半径、强度、衰减和流动。右键可以重命名、复制、覆盖或删除。预设保存在当前工程的个人编辑器配置中。自定义贴图按路径引用，请保留原贴图。切换预设会保留绘制通道和模型选择。

**仅画选中模型**　修复已选中模型却无法落笔的问题。开启后先选中目标，空选时不会落笔。细小散点仍受模型遮罩精度限制，无需开启 VT。

内置遮罩已缩为 512 × 512。提供圆形和云雾两种内置笔头。自定义贴图与已保存的笔迹不变。

以下为此前版本功能回顾与兼容说明。

### 用现有材质画苔藓、积雪和湿痕

1. 打开「顶点色绘制 → 04 材质混合器 → 启用材质混合器」。每次启动默认关闭。
2. 在内容浏览器单击岩石作底层，再按住 Ctrl，依次单击苔藓、积雪、湿痕。核对 **1 底层、2 R、3 G、4 B**。三份输入对应底层、R、G。网格有多个材质槽时可以选槽。
3. 右键「创建混合材质」。将生成的 `MI_…_Blend` 放进目标模型的材质槽。回到绘制面板，选 R、G、B 画对应效果，选 A 恢复底材。

混合器基于 Fab 的 `M_MS_Base` 或 `M_MS_Base_VT`，读取基础色、法线、ORM 三类贴图。各层可分别调整平铺、颜色、亮度、对比度、饱和度、粗糙度、法线强度、AO 和高光。普通贴图和 VT 混选时，插件先征求确认，只转换副本。原始贴图和项目设置保持不变。基础绘制无需启用 VT 或 RVT。详见[混合器说明](docs/GUIDE.zh-CN.md#mixer)。

### 此前版本累计更新

- **关卡与笔迹**　多个普通子关卡可以同时显示遮罩。通过关卡面板移动已绘制的 Actor 时，笔迹跟随移动。复制 Actor 后可以独立绘制。跨关卡的一笔支持一起撤销和重做。
- **切换场景**　修复绘制模式下切换地图时旧世界可能无法释放的问题，修复部分蓝图组件重开后遮罩不显示的问题。移动或复制时排除临时材质实例。
- **材质和预览**　清理 `MF_SurfaceMask` 重复的 RGB、G 和未连接节点，保留六个有效输出。更新 Nanite 网格的预览材质使用标记。保留旧控制器类型及旧遮罩参数的兼容读取。
- **缓存**　重建遮罩时合并同一组件内内容完全相同的上传页，减少重复分配。早期同场景压测中，遮罩纹理逻辑容量从 4.74 降至 2.09 GiB。显存仍随场景和编辑操作变化。[性能测试条件](TESTS.md#performance)
- **选择与光标**　关掉再打开混合器时，选择没变就恢复原编号。无法确定顺序时提示重选。笔刷轮廓按屏幕像素绘制，小半径下也能看清画笔中心。

### 升级前请注意

先备份关卡。若旧笔迹和网格分属不同关卡，同时加载、显示并解锁相关关卡，启用旧控制器后进入绘制模式。核对笔迹，再保存所有受影响的关卡。核对前请保留旧控制器。失去组件引用的旧笔迹无法仅靠位置找回。旧材质若误接了空的 RGB 或 G 引脚，升级后请重接对应的有效输出。

### 已知问题与临时办法

- **内容浏览器右下角的缩略图可能让鼠标在手形和蓝色忙碌圈之间闪烁。** 在 UE 5.8.4 上，缩略图靠近屏幕右下角时，UE 的资产信息提示框可能反复抢走悬停。新增资产或同时筛选材质实例和静态网格体，会改变资产位置。无绘制插件的新工程中也复现了悬停中断。优先把内容浏览器上沿往上拖，或进入子文件夹。需要临时关闭提示时，在 UE 控制台输入 `Slate.EnableTooltips 0`，用完输入 `Slate.EnableTooltips 1` 恢复。此开关影响整个编辑器。插件不会自动修改它。[复现记录](TESTS.md#tooltip)
- **普通单击显示黄色 1。** 开启混合器时，单选也会标记底层。日常浏览时可关闭混合器。
- **低强度绘制可能露底。** 在已覆盖的材质上换通道轻刷，过渡区可能露出原始底材。建议先在副本试画，检查交界处。单选编号和低强度露底仍待修复。

## English release notes

<details>
<summary>View the English brush panel guide</summary>

<a href="docs/brush-panel-023-en.png"><img src="docs/brush-panel-023-en.png" width="440" alt="Brush controls with Alpha Settings expanded"></a>

</details>

**Last 50 strokes**  Models in the same editor world share one undo window. One drag counts once, even across meshes. Erasing also counts. After stroke 51, strokes 2–51 remain eligible and stroke 1 stays visible. Painting after undo clears the redo branch. Reopening a saved map retains the masks and starts a new undo session. Ctrl+Z also depends on the editor transaction history.

**Stroke latency**  Painting and erasing now use incremental undo records. Mouse press and release no longer need a full history snapshot. Ctrl+Z, panel undo/redo and the saved map format are preserved.

**Brush alpha**  Choose the round or cloud tip under Brush. Drop a custom texture to use a transparent PNG or grayscale mask. Clear it to return to the cloud. Expand Alpha Settings for channel, rotation, aspect ratio, horizontal and vertical mirroring, intensity and contrast.

**My brushes**  Name a preset and save it. Click its thumbnail to recall the tip, radius, strength, falloff and flow while keeping the current paint channel and selection. Right-click to rename, duplicate, overwrite or delete. Presets live in your per-project editor settings and reference custom textures by path. Keep those assets available.

**Selected models only**  Fixed a case where selecting a model prevented painting. With the option on, an empty selection blocks painting. Mask resolution still limits fine dots. VT is optional.

The built-in mask now ships at 512 × 512. The two built-in tips are round and cloud. Custom textures and saved strokes are unchanged.

The sections below recap earlier features and compatibility notes.

### Paint surfaces from existing materials

Enable **Vertex Color Paint → 04 Material Mixer → Enable material mixer**. It starts off each session. Click the base, then Ctrl-click overlays in order. Check **1 Base, 2 R, 3 G, 4 B**. Three inputs fill Base, R and G. Choose a slot when a mesh has several materials. Right-click **Create Blend Material**, assign the new `MI_…_Blend` to a mesh and paint. A restores the base.

The mixer reads Base Color, Normal and ORM using Fab's `M_MS_Base` or `M_MS_Base_VT`. Each layer has separate tiling, tint, brightness, contrast, saturation, roughness, normal, AO and specular controls. Confirm any VT conversion before creation. Only copies are converted. Source maps and project settings stay intact. Painting itself requires neither VT nor RVT. [Mixer guide](docs/GUIDE.md#mixer)

### Changes since v0.1 Beta

- Ordinary sublevels can display masks together. Moving an actor through the Levels panel transfers paint. Duplicates are independently editable. Undo or redo a stroke across levels in one operation.
- Fixed retained worlds during level changes and missing masks on some Blueprint components after reload. Temporary materials are excluded from actor transfers.
- Removed duplicate RGB and G outputs and unused nodes from `MF_SurfaceMask` while preserving the six valid outputs. Updated Nanite preview material usage and retained compatibility with legacy controller types and mask parameters.
- Identical upload pages within a component can share storage on rebuild. In an earlier controlled test, logical mask texture size fell from 4.74 to 2.09 GiB. Actual memory use varies. [Measurements](TESTS.md#performance)
- The mixer restores numbering across toggles when the selection stays unchanged and asks for a new selection when order is uncertain. Screen-space brush outlines stay thin at small radii.

### Upgrading older scenes

Back up the levels. Load, show and unlock the old and new levels together. Enable the original controller and enter paint mode. Verify the strokes before saving all affected levels. Keep the old controller until you have checked the result. Recovery needs valid component references. If an older material used an empty duplicate RGB or G pin, reconnect the corresponding valid output.

### Known issues

- **Flickering over thumbnails near the lower-right corner.** On UE 5.8.4 the asset tooltip can repeatedly interrupt hover. Adding assets or combining filters shifts tiles into this area. We reproduced the hover loss in a clean project without Vertex Color Paint. Drag the top edge of the browser upward or open a subfolder. To temporarily disable tooltips across the editor, enter `Slate.EnableTooltips 0` in the UE console. Restore them with `Slate.EnableTooltips 1`. The plugin leaves this setting alone. [Reproduction](TESTS.md#tooltip)
- The mixer currently shows a yellow **1** even on an ordinary single click. Switch it off for everyday browsing.
- Painting lightly over an existing channel may reveal some base material in the transition. Check blends on a copy first. Both paint tool issues remain open.

**范围 / Scope**　普通静态网格组件。暂不支持 ISM、HISM、植被批次和骨骼网格。世界分区、外部 Actor、打包游戏及其他引擎版本未验收。

Ordinary static mesh components only. ISM, HISM, foliage batches and skeletal meshes are unsupported. World Partition, external actors, cooked games and other engine builds remain unverified.

**源码 / Source**　`VertexColorPaint-v0.2.3-beta-GitHub.zip` 和 GitHub 自动生成的 Source code 均需编译。Both source archives require compilation. [Build guide](docs/GUIDE.md#build-source)

[MIT License](LICENSE) · YUCHEN VIRTUAL INDUSTRIES · AI technical collaborator · OpenAI Codex
