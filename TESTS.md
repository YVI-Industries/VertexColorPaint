# Vertex Color Paint · V0.1 Beta

[English](README.md) · [中文](README.zh-CN.md)

## 验证范围 / Validation scope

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

## 测试方法

测试通过 UE 编辑器内部接口离屏运行。两个普通立方体共用模板材质，关闭碰撞。对两个组件分别保存 2 和 1 个采样点，检查动态材质互相独立。关闭源关卡后复制，在新进程打开副本，追加笔迹并保存，确认副本为 3 和 1，原件仍为 2 和 1。通过 UE 迁移接口向另一个已安装相同插件的空白工程迁移原关卡，重新打开并检查能否继续绘制、撤销。

Nanite 测试单独复制引擎立方体，启用网格 Nanite 设置，在 SM6 下确认 r.Nanite 为 1，测试绘制、还原和保存重开。该项检查数据和材质绑定，没有用 GPU 抓帧确认每个像素走的渲染路径。中文、英文分别检查状态文字。未接管用户桌面，未对实际鼠标操作、菜单布局或像素外观进行人工验收。

## Procedure

Tests used editor APIs in isolated, offscreen sessions. Two static cubes shared the template with collision disabled. We saved two samples on one component and one on the other, checked separate dynamic material instances and duplicated the closed level. In a new session, one more stroke changed the copy to 3 and 1 while the original remained at 2 and 1. UE migration transferred the source level to a separate project with the plugin installed. We reopened it and tested editing and undo.

A separate SM6 run used a duplicated engine cube with Nanite enabled on the mesh and r.Nanite set to 1. Tests covered paint, restore, save and reload. These checks cover data and material bindings. They do not establish the per-pixel GPU rendering path. Chinese and English status messages were checked. Physical mouse interaction, menu layout and pixel appearance await manual review.

## 性能基线 / Timing sample

| UE | Editor BuildId | 中位数 / median (ms) | P95 (ms) |
|---|---|---:|---:|
| 5.5.4 | 37670630 | 2.045 | 3.480 |
| 5.6.1 | 43139311 | 2.070 | 3.582 |
| 5.8.4 | 55116800 | 1.997 | 3.216 |

同一台机器上每版各一次，每次在两块普通立方体中的一块连续调用 128 次 PaintRay，半径 5 cm、强度 1、衰减 0.43。表中为 Python 调用到返回的耗时，包含接口开销。多项任务可能同时运行。不能换算成帧率或作为三个版本的性能排名。

One run per engine build measured 128 consecutive PaintRay calls on one of two ordinary cubes. Radius was 5 cm, strength 1 and falloff 0.43. Wall time includes Python call overhead. Background workloads varied. These numbers do not measure GPU frame time, large-scene speed or comparative engine performance.

## Beta

本轮覆盖同版本的普通关卡迁移。未验证跨版本降级、世界分区、控制器与模型分属多个关卡、游戏烘焙打包或大型场景压力。请先备份工程。

Same-version ordinary levels were tested. Back up the project first. Engine downgrades, World Partition, cross-level references, cooked builds and large-scene stress tests remain unverified.
