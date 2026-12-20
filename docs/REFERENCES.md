# 技术参考与致谢 · References and credits

[中文设计文档](DESIGN.zh-CN.md) · [Design notes](DESIGN.md)

## 引擎接口 · Engine APIs

- Epic Games · [UMeshPaintingSubsystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Plugins/MeshPaintingToolset/UMeshPaintingSubsystem) — `ComputePaintMultiplier` 用于计算笔刷影响权重。编辑器复用 Mesh Painting 工具属性，实际写入由 [MaskCache.h](../VertexColorPaint/Source/VertexColorPaint/Private/MaskCache.h) 处理。The editor uses Epic’s brush properties and weight calculation. Our cache handles the write.
- Epic Games · [UTexture2D::CreateTransient](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/UTexture2D/CreateTransient) — 运行时创建临时二维纹理，存放分块遮罩。Transient texture allocation for the mask atlas. [HLSL sampling code](SurfaceMask.hlsl).
- Epic Games · [Mesh Paint Tool Reference](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-paint-tool-reference-in-unreal-engine) — 半径、强度、衰减、绘制与擦除的交互参考。Interaction reference for radius, strength, falloff and erasing. RGB replacement and A restore are specific to this plugin.

## 可选工作流 · Alternatives

- Epic Games · [Paint Vertex Colors](https://dev.epicgames.com/documentation/en-us/unreal-engine/paint-vertex-colors-tool-in-unreal-engine) — 资产顶点色与组件顶点色的区别。Nanite 支持资产级顶点色。Asset colors can be shared across placements, including Nanite assets. This tool addresses independent placement masks.
- Epic Games · [Mesh Texture Color](https://dev.epicgames.com/documentation/unreal-engine/getting-started-with-mesh-texture-color-painting-in-unreal-engine?lang=en-US) — 原生组件纹理绘制也能可逆地驱动材质，需考虑绘制 UV 和虚拟纹理。Native per-component texture painting is a useful alternative when UVs and virtual texturing are available.

## 研究背景与延伸阅读 · Background and further reading

These are comparisons and design context. No external renderer, Ptex library or octree package is required. 以下工作仅供对照，不代表使用了其源码或复现了论文。

- Brent Burley & Dylan Lacewell, Walt Disney Animation Studios · [Ptex: Per-Face Texture Mapping for Production Rendering](https://disneyanimation.com/open-source/ptex/) (2008). Ptex 按面存纹理。这里用面定位笔迹，采样读局部三维格子。Ptex stores per-face textures. Here, faces anchor samples while shading uses a local volume.
- Sylvain Lefebvre, Samuel Hornus & Fabrice Neyret · [Octree Textures on the GPU](https://www.antexel.com/sylefeb-research/octreetex/octree_textures_on_the_gpu.pdf). 同样探讨绕过二维展开、在物体周围稀疏存储。该文用八叉树，本版用固定页表。Related work on sparse volumetric textures. This plugin uses a fixed page table instead of an octree.
- Remedy Entertainment · [How Northlight makes Alan Wake 2 shine](https://www.remedygames.com/article/how-northlight-makes-alan-wake-2-shine). 最初讨论几何剔除的背景。插件保留 UE 渲染路径，没有引入新的 meshlet 管线。This inspired the original geometry discussion. The brush keeps UE’s rendering path.

Epic 文档可能默认显示较新版本。已测版本和限制以[验证记录](../TESTS.md)为准。Epic documentation may default to newer releases. See the [validation matrix](../TESTS.md) for tested builds.
