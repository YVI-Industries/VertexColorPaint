# 顶点色绘制 · Vertex Color Paint

[English](README.md)　|　**简体中文**　·　[使用说明](docs/GUIDE.zh-CN.md)　·　[设计与取舍](docs/DESIGN.zh-CN.md)　·　[技术参考](docs/REFERENCES.md)　·　[测试记录](TESTS.md)

## 下载插件 · V0.2.3 Beta

**选与你的 UE 版本相同的一行，点击下载。** 纯蓝图工程可用，无需安装 Visual Studio 或运行脚本。

| 你的 UE 版本 | Windows 64 位编辑器 |
|---|---|
| UE 5.8.4 | **[⬇ 下载插件 · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.8.4-Win64.zip)** |
| UE 5.6.1 | **[⬇ 下载插件 · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.6.1-Win64.zip)** |
| UE 5.5.4 | **[⬇ 下载插件 · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.5.4-Win64.zip)** |

**本版更新**　自定义 Alpha、个人笔刷预设和跨模型 50 笔撤销。改善起笔与撤销卡顿，修复「仅画选中模型」。

[累计更新与升级说明](RELEASE.md) · [测试记录与已知问题](TESTS.md) · [缩略图悬停闪烁的临时办法](TESTS.md#tooltip)

**下载后放在哪里？**

1. 关闭 UE。在「下载」里右键 ZIP，选择「全部解压缩」。
2. 复制解压出来的 **`VertexColorPaint`** 文件夹，放进你的工程里，和 `.uproject` 文件同级的 **`Plugins`** 文件夹中。没有 `Plugins` 就新建一个。
3. 打开工程，在「编辑 → 插件」确认已启用 **Vertex Color Paint** 和 **Mesh Painting**，按提示重启。左上角「选择模式 → 顶点色绘制」即可找到画笔。

[看文件夹摆放图](docs/GUIDE.zh-CN.md#安装插件) · [跟着画第一笔](docs/GUIDE.zh-CN.md#画出第一笔)

> **想修改代码？** 用绿色「代码 → 下载 ZIP」或 Git 克隆。[源码编译说明](docs/GUIDE.zh-CN.md#build-source)
>
> 如果文件名是 `VertexColorPaint-main.zip`，你拿到的是源码。只想画画，直接选上表里的版本。

## 笔刷更新 · v0.2.3 Beta

<table>
<tr>
<td width="40%" valign="top"><a href="docs/brush-panel-023.png"><img src="docs/brush-panel-023.png" width="350" alt="UE5 顶点色绘制面板，展开了 Alpha 设置"></a></td>
<td valign="top">
<p><strong>用贴图画出笔触</strong><br>点圆形图标使用默认笔刷，点棋盘格图标切换到云雾遮罩。把已导入的透明 PNG 或灰度图拖进「自定义贴图」，就能换成自己的笔头。</p>
<p><strong>调整 Alpha</strong><br>展开「Alpha 设置」，选取通道，旋转或镜像笔头。调整宽高比、灰度强度和对比度，控制笔触的形状与浓淡。</p>
<p><strong>保存常用笔刷</strong><br>输入名称，点击「保存预设」。下次点一下缩略图，就能恢复笔头、半径、强度、衰减和流动设置。</p>
<p><strong>跨模型撤销最近 50 笔</strong><br>先在石头 A 上画一笔，再在石头 B 上画两笔。连续撤销三次，两块石头都恢复到这三笔之前的状态。一次拖过多个模型也只算一笔。</p>
<p><a href="docs/GUIDE.zh-CN.md#tips">笔刷使用说明</a> · <a href="docs/brush-panel-023.png">查看原图</a></p>
</td>
</tr>
</table>

[YUCHEN VIRTUAL INDUSTRIES](https://github.com/YVI-Industries) · [MIT License](LICENSE)

**V0.2.3 Beta** · 在 UE5 里，给共用同一模型和材质的物体分别绘制遮罩。保留 Nanite，无需专门展开绘制 UV、增加顶点或启用虚拟纹理。

![原理示意图。同一个模型和材质，两个组件可以分别画出氧化层和釉面层。](docs/workflow.svg)

## 为什么开发这个工具

[Quixel 在 Fab 上重新免费开放了整个 Megascans 资产库](https://quixel.com/news/update-megascans-are-going-free-again)。借助虚幻引擎 5 的 Nanite，我们可以把扫描模型上细小的裂纹、凹痕和风化痕迹带进场景。

但同一块岩石放在水边和山坡上，应该有不同的模样。我们想沿着水线刷一圈湿痕，给背阴面添些苔藓，让山坡上那块依旧干燥。

这时就会遇到一个[原生网格体绘制的限制](https://dev.epicgames.com/documentation/en-us/unreal-engine/paint-vertex-colors-tool-in-unreal-engine)。Nanite 支持网格资产自带的顶点色，但开启 Nanite 后，**无法在关卡里给同一网格的每个摆放副本单独绘制顶点色**。直接修改资产上的顶点色，所有共用它的副本都会跟着变。

## 重新思考顶点色绘制

> 想画的是岩石上的一条水线。决定哪里湿、哪里干的那份数据，一定要存在顶点上吗？

我们把笔迹锚定在模型表面，按关卡里的网格组件分别保存。把 `MF_SurfaceMask` 接进母材质，就能用 R、G、B 控制不同效果，选 A 刷回原来的底材。移动岩石，水线也跟着走。原始贴图和顶点色始终保留。

笔刷细节由遮罩分辨率决定，两个顶点之间也能画出变化。材质要通过上述函数读取这份遮罩，原生 `Vertex Color` 节点读不到它。

[第一次试画](#第一次试画) · [为什么选择开源](#为什么选择开源) · [贡献者与致谢](#贡献者与致谢)

**先读源码**　[表面命中](VertexColorPaint/Source/VertexColorPaint/Private/SurfaceIndex.h) → [笔迹与撤销](VertexColorPaint/Source/VertexColorPaint/Private/SurfacePainter.cpp) → [稀疏缓存](VertexColorPaint/Source/VertexColorPaint/Private/MaskCache.h) → [材质采样 HLSL](docs/SurfaceMask.hlsl)

## 第一次试画

1. 按上方下载表选好版本，照[目录图](docs/GUIDE.zh-CN.md#安装插件)放好插件。
2. 启动编辑器，在「插件」确认 **Vertex Color Paint** 和引擎自带的 **Mesh Painting** 已启用。需要时重启。界面跟随启动时的编辑器语言，中文环境使用中文，其他语言使用英文。
3. 在内容浏览器的设置中勾选「显示插件内容」，搜索 `M_ThreeLayers`。拖两个普通立方体到关卡，给它们指定这个材质。

**左上角「选择模式」▾ →「顶点色绘制」**。悬停时确认提示为「激活模式：顶点色绘制」。图中为 Shift + 9，快捷键以当前菜单为准。

![顶点色绘制的菜单入口与激活提示示意图](docs/mode-menu.zh-CN.svg)

4. 左上角模式菜单选择「顶点色绘制」。在面板中选 R 或 G，按住鼠标左键画。选 A 绘制可恢复底材。试着在其中一个立方体上绘制，确认另一个保持原样。保存所有受影响的关卡。
5. 如果看见的是纯红、绿、蓝，关闭「用示例色预览已绘制遮罩」即可看见真实材质。若没有效果，检查当前材质槽是否实际使用遮罩输出、是否勾选「仅画选中模型」，以及网格是否完成编译。

无需手动放置控制器。进入模式后，插件会在模型所属关卡保存笔迹。升级后请同时加载、显示并解锁原关卡和目标关卡，启用旧控制器，再进入绘制模式。检查笔迹后保存所有涉及的关卡。 [本版更新与升级说明](RELEASE.md)

## 笔刷

| 操作 | 结果 |
|---|---|
| 左键 | 绘制。满强度的实心部分覆盖其他通道，软边保留渐变 |
| Shift + 左键 | 默认擦除当前通道，面板可改为单独的擦除通道或 A 全还原 |
| [ 和 ] | 缩小或放大半径，单位为世界厘米 |
| Ctrl + Z | 使用 UE 撤销。面板也可按笔撤回和重做 |
| Esc | 结束绘制。使用吸管时先取消选取 |

R、G、B 和 A 通过面板选择。字母键留给编辑器。衰减 0 是硬边，1 从中心向外变软。强度和衰减同时用于绘制和擦除。半径、当前操作、强度、衰减、已画模型数、显示数、历史采样点和快捷键都在面板内。历史点含拖动和擦除采样，一笔可含多个点。

## 三层模板和自定义材质

| 资源 | 用途 |
|---|---|
| `M_ThreeLayers` | L0 暖灰底材、R 控制的 L1 氧化层、G 控制的 L2 釉面层。每层可在材质实例中设置颜色、粗糙度、金属度 |
| `MF_SurfaceMask` | 无必填输入，输出 RGBA、RGB 和单通道。未绘制区为零 |
| `M_BrushPreview` | RGB 调试预览，保留在插件内 |

模板与底层合计三层。**B 留作自定义遮罩**，模板未接入 B，画 B 会覆盖 R、G 权重，肉眼可见底层。A 是还原工具，函数 A 输出为兼容预留。若想画第三种附加效果，可把 B 接到湿润或粗糙度混合。

使用自己的母材质时，把 `MF_SurfaceMask` 拖进材质图，将 R 接到两种颜色或两套材质属性的混合 Alpha，应用并保存。至少一个输出必须参与最终着色。不要修改 `VCP_` 自动参数。示例采用普通材质属性，无需虚拟纹理、RVT 体积、额外 UV、碰撞或第三方库。你自己的材质所需的其他功能仍需保留。

## 保存、复制与迁移

- 笔迹保存在控制器所在的关卡。关闭「启用场景遮罩」可以暂时回到原材质并保留历史。删除控制器会删除它保存的笔迹。
- 通过关卡面板移动已绘制的 Actor，保存原关卡和目标关卡，再单独打开目标关卡检查。使用编辑器复制 Actor，副本和原件可分别编辑。
- 跨工程前，在目标工程先安装、启用相同插件。用 UE「迁移」选择关卡并包含依赖，目标选择对方工程的 Content。迁移工具可能同时复制材质和材质函数。打开目标关卡后检查笔迹并重新保存。迁移关卡不会安装 C++ 插件。
- 本版在普通关卡和子关卡中验证。旧笔迹需要有效的模型组件引用。世界分区、外部 Actor 和跨引擎降级未验收。迁移或重导前请备份。

## 实现与边界

编辑器对源 LOD0 三角面建立空间索引，记录命中面、重心坐标和笔刷参数。已绘制的组件分配独立动态材质实例与按需分块的局部三维缓存，使用普通二维纹理保存缓存页，材质函数按局部位置插值采样。重开关卡时从历史重建。缓存初始最长轴约 512 格，单组件超过 2048 页会降低分辨率并重算。重建时可合并同一组件内相同的上传页。笔迹历史仍占用存储和内存。

适用普通 StaticMeshComponent。ISM、HISM、植被批次、骨骼和动画变形暂不支持。薄壁、非均匀缩放、极小笔刷及 Nanite 表面与源网格差异可能造成偏差。拓扑变化后旧笔迹可能暂停显示。静态网格需要编辑器可访问的源 LOD0。项目发布打包、运行时绘制及大规模性能均不在本次验收范围。

## 开源许可

本项目的原创插件代码、材质与文档采用 [MIT 许可证](LICENSE)。欢迎免费使用、修改、商用和再分发。分发副本或实质性部分时，请保留版权声明和许可声明。

Unreal Engine 及其他第三方内容仍受各自许可约束。使用和分发涉及引擎的内容时，请查阅适用的 [Unreal Engine 最终用户许可协议](https://www.unrealengine.com/eula/unreal)。

## 为什么选择开源

在有引擎程序、技术美术和工具团队的工作室里，美术可以把一个反复遇到的问题带给同事，一起改进编辑器。这些为具体项目打磨过的工具，往往留在了团队内部。

个人开发者和小团队也会遇到同样的问题，却很少有专人能一起做工具。很多时候，美术已经很清楚笔刷该怎么用，甚至能指出哪一步最耽误时间。难的是把这些经验变成一个真正能用的工具。

这个项目是我们的一次尝试。我们把源码、[设计取舍](docs/DESIGN.zh-CN.md)和[测试记录](TESTS.md)一起分享，也保留了走过的弯路。比如早期版本画满 512 个采样点后，连擦除都失效了。一次试画就让我们重新设计了笔迹的存储方式。

希望下一位遇到类似问题的创作者，可以从这里接着做。也欢迎你分享遇到的限制、复现步骤和更好的办法。

## 贡献者与致谢

**项目发起人 · [YUCHEN VIRTUAL INDUSTRIES](https://github.com/YVI-Industries) · 环境美术创作者**

提出创作需求，设计笔刷交互和美术工作流程，在实际场景里试画、验收，并根据使用体验决定每轮改进的方向。

**AI 技术协作者 · [OpenAI Codex](https://github.com/codex)**

协助技术调研、算法设计、C++ 插件开发和 HLSL 编写，参与问题排查、性能优化、跨版本自动化验证与中英文文档整理。

感谢 Epic Games 提供虚幻引擎，感谢 Quixel 为创作者提供 Megascans 扫描资产。也感谢愿意公开研究成果和源代码的开发者。我们在[技术参考与致谢](docs/REFERENCES.md)中列出了用到的引擎接口和启发设计的研究。

> **由一名环境美术与 AI 共同开发，免费分享给所有创作者。**
>
> *Created by an environment artist in collaboration with AI. Shared freely with creators everywhere.*
