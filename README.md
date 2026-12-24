# Vertex Color Paint

**English** · [简体中文](README.zh-CN.md) · [User guide](docs/GUIDE.md) · [Design decisions](docs/DESIGN.md) · [References](docs/REFERENCES.md) · [Test results](TESTS.md)

## Download for Windows · V0.2.3 Beta

**Choose the row matching your UE version.** Works with Blueprint projects. No Visual Studio or build script required.

| Your UE version | Windows 64-bit editor |
|---|---|
| UE 5.8.4 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.8.4-Win64.zip)** |
| UE 5.6.1 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.6.1-Win64.zip)** |
| UE 5.5.4 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.5.4-Win64.zip)** |

**New in this release**　Custom tips, personal presets and 50-stroke undo across meshes. Faster stroke starts and undo, plus a fix for selected-only painting.

[Changes and upgrade guide](RELEASE.md) · [Tests and open issues](TESTS.md) · [Thumbnail hover workaround](TESTS.md#tooltip)

**Where do I put it?**

1. Close UE. Right-click the ZIP in Downloads and choose **Extract All**.
2. Copy the extracted **`VertexColorPaint`** folder into **`Plugins`** beside your project's `.uproject` file. Create `Plugins` if it is missing.
3. Open the project. Under **Edit → Plugins**, enable **Vertex Color Paint** and **Mesh Painting**. Restart if prompted. Open **Selection Mode → Vertex Color Paint** in the upper left.

[Check the folder layout](docs/GUIDE.md#install) · [Paint your first stroke](docs/GUIDE.md#first-stroke)

> **Modifying the plugin?** Use the green **Code → Download ZIP** button or Git clone. [Build from source](docs/GUIDE.md#build-source)
>
> If you have `VertexColorPaint-main.zip`, you have the source. To start painting, download your version above.

## Brush tools · v0.2.3 Beta

<table>
<tr>
<td width="40%" valign="top"><a href="docs/brush-panel-023-en.png"><img src="docs/brush-panel-023-en.png" width="350" alt="English brush panel guide with Alpha Settings expanded"></a></td>
<td valign="top">
<p><strong>Paint with a texture</strong><br>Choose the circle for a round brush or the checkerboard for the cloud mask. Drop a transparent PNG or grayscale texture into Custom texture to use your own tip.</p>
<p><strong>Adjust the alpha</strong><br>Open Alpha Settings to pick a channel, rotate or mirror the tip, stretch it, and adjust intensity and contrast.</p>
<p><strong>Save a favorite brush</strong><br>Name the preset and save it. Click its thumbnail to recall the tip, radius, strength, falloff and flow.</p>
<p><strong>Undo across meshes</strong><br>Paint rock A once and rock B twice. Undo three times to restore both rocks. Each drag counts once, even across meshes. You can undo the last 50 strokes.</p>
<p><a href="docs/GUIDE.md#tips">Brush guide</a> · <a href="docs/brush-panel-023-en.png">Full-size panel guide</a></p>
</td>
</tr>
</table>

[YUCHEN VIRTUAL INDUSTRIES](https://github.com/YVI-Industries) · [MIT License](LICENSE)

**V0.2.3 Beta** · Paint independent material masks on static meshes in UE5, including Nanite meshes. No dedicated paint UVs, extra vertices or virtual textures required.

![Concept diagram showing one shared mesh and material with different masks on two components.](docs/workflow.svg)

## Why we built this tool

[Quixel made the full Megascans library free on Fab again](https://quixel.com/news/update-megascans-are-going-free-again). With Nanite in Unreal Engine 5, we can bring the fine cracks, dents and weathering captured in those scans into our scenes.

Place the same rock beside a stream and halfway up a dry slope. We want to brush a damp line around the first rock, add moss on its shaded side and leave the second rock dry.

That’s where we hit a [limitation of Mesh Paint](https://dev.epicgames.com/documentation/en-us/unreal-engine/paint-vertex-colors-tool-in-unreal-engine). Nanite supports vertex colors on the mesh asset, but **we can’t paint independent vertex colors on each placement in the level** with Nanite enabled. Editing the asset’s vertex colors changes every copy that shares it.

## Rethinking vertex painting

> If all we want is a waterline on a rock, do we have to store the boundary between wet and dry on the vertices?

We anchor strokes to the mesh surface and save them separately for each component in the level. Connect `MF_SurfaceMask` to the parent material, paint effects with R, G and B, and brush with A to restore the base. Move the rock and the waterline goes with it. The original textures and vertex colors stay intact.

Mask resolution controls detail, so a stroke can vary between vertices. Read the mask through the material function. The built-in `Vertex Color` node cannot access it.

[Try it on two cubes](#try-it-on-two-cubes) · [Why open source](#why-open-source) · [Contributors and acknowledgements](#contributors-and-acknowledgements)

**Follow a stroke** · [Surface hit](VertexColorPaint/Source/VertexColorPaint/Private/SurfaceIndex.h) → [History and undo](VertexColorPaint/Source/VertexColorPaint/Private/SurfacePainter.cpp) → [Sparse cache](VertexColorPaint/Source/VertexColorPaint/Private/MaskCache.h) → [Material HLSL](docs/SurfaceMask.hlsl)

## Try it on two cubes

1. Choose your version from the download table above and [check the folder layout](docs/GUIDE.md#install).
2. Launch the editor. In Plugins, check **Vertex Color Paint** and the built-in **Mesh Painting** dependency. Restart if prompted. The tool follows the editor language at startup, with Chinese and English UI.
3. In Content Browser settings, turn on **Show Plugin Content**. Search for `M_ThreeLayers` and assign it to two ordinary static mesh cubes.

**Upper-left mode menu → Vertex Color Paint**. Check for “Activate Mode: Vertex Color Paint” on hover. The example shows Shift + 9. Use the shortcut shown in your editor.

![Illustrated guide to the Vertex Color Paint menu and its tooltip](docs/mode-menu.svg)

4. Choose **Vertex Color Paint** in the editor mode menu. Select R or G in the panel, then drag with the left mouse button on one cube. Check that the other cube stays unchanged. Choose A and paint to restore the base. Save all affected levels.
5. Turn off **Preview painted masks in RGB** to see the actual material. If nothing changes, check the active material slot, the selection filter and whether the mesh has finished compiling.

The tool manages paint controllers automatically. To upgrade, load, show and unlock both levels, enable the original controller and enter Vertex Color Paint. Check the result and save all affected levels. [Changes and upgrade instructions](RELEASE.md)

## Controls

| Input | Action |
|---|---|
| Left mouse | Paint. The solid center replaces other channels at full strength. Soft edges allow transitions. |
| Shift + left mouse | Erase the selected channel. Choose another erase channel or A to restore all. |
| [ and ] | Decrease or increase world radius in cm |
| Ctrl + Z | Editor undo. The panel also offers stroke undo and redo. |
| Esc | End painting or cancel an active actor picker |

Pick channels in the panel. Letter keys remain available for viewport navigation. Falloff ranges from 0 for a hard brush to 1 for a fade starting at the center. Strength and falloff affect paint and erase. The panel shows the active operation, brush values, painted and visible counts, sample history and controls. A stroke can contain many samples, including erase samples.

## Materials

| Plugin asset | Purpose |
|---|---|
| `M_ThreeLayers` | Three layers in total. The warm gray base is L0. R reveals oxide on L1 and G reveals glaze on L2. Each layer exposes color, roughness and metallic parameters for material instances. |
| `MF_SurfaceMask` | No required inputs. Returns RGBA, RGB or individual channels. Unpainted areas are zero. |
| `M_BrushPreview` | Temporary RGB visualization. Keep this asset inside the plugin. |

The template leaves **B** available for custom effects. Painting B replaces R and G, revealing the base until you connect B to a blend such as wetness. A restores all masks. The function retains the alpha output for compatibility.

To adapt a material, drag `MF_SurfaceMask` into its graph, connect R to the Alpha of a Lerp between two colors or material attributes, apply and save. At least one output must contribute to the final shading. Leave the internal `VCP_` parameters unchanged. The template needs no VT, RVT volume, extra UV channel, collision or third-party library. Your own material may have additional requirements.

## Save, duplicate and migrate

- Save the level containing the controller. Disabling masks keeps history. Deleting the controller deletes the strokes it stores.
- Move a painted actor through the Levels panel. Save both levels and open the destination on its own. Duplicate an actor to edit its paint independently.
- Install and enable the same plugin in the destination first. Use Migrate on the level, include its dependencies and select the destination Content folder. UE may copy the material and material function there as well. Open the migrated level, check visibility and save. Level migration does not install the C++ module.
- Tested in ordinary levels and sublevels. Existing paint requires valid component references. Back up before migration or reimport. World Partition, external actors and engine downgrades are unverified.

## How it works and limits

The editor indexes source LOD0 triangles, recording triangle IDs, barycentric coordinates and brush samples. Each painted component gets independent dynamic material instances and a sparse local 3D cache. A regular 2D texture holds the pages. A material function samples them by local position. Reloading replays the saved history. The longest axis starts at roughly 512 cells. Exceeding 2,048 pages per component reduces the resolution and rebuilds the cache. Rebuilt textures can reuse identical pages within a component. History still consumes memory and level storage.

Use ordinary StaticMeshComponents with source LOD0 available in the editor. ISM, HISM, batched foliage, skeletal meshes and animated deformation are outside this beta. Thin walls, nonuniform scale, tiny brushes and differences between Nanite geometry and source triangles may affect placement. Topology changes can suspend existing strokes. Cooked games, runtime painting and large-scene performance are outside the validated scope.

## License

The original plugin code, materials and documentation are available under the [MIT License](LICENSE). You may use, modify, redistribute and sell copies. Keep the copyright and permission notices in all copies or substantial portions.

Unreal Engine and third-party content remain subject to their own licenses. See the applicable [Unreal Engine EULA](https://www.unrealengine.com/eula/unreal) for use and distribution of engine content.

## Why open source

In a studio with engine programmers, technical artists and tools developers, an artist can bring a recurring problem to a colleague and work with them to improve the editor. The tools they build often stay inside the studio.

Independent creators and small teams face the same problems with fewer people to turn to. An artist may already know exactly how a brush should feel and which step slows them down. Turning that knowledge into a working tool is the hard part.

This project is one attempt to close that gap. We’re sharing the source, [design decisions](docs/DESIGN.md) and [test results](TESTS.md), including the mistakes. An early build stopped accepting samples after 512 points. Even the eraser stopped working. Seeing that happen during a painting session led us to rethink how we store strokes.

We hope the next artist with a similar problem can build on this work. We welcome reports of limitations, steps to reproduce them and ideas for improving the brush.

## Contributors and acknowledgements

**Project creator · [YUCHEN VIRTUAL INDUSTRIES](https://github.com/YVI-Industries) · Environment artist**

Defined the creative requirements, designed the brush interaction and workflow, tested the tool in real scenes and guided each iteration through hands-on feedback.

**AI technical collaborator · [OpenAI Codex](https://github.com/codex)**

Assisted with research, algorithm design, C++ plugin development, HLSL, debugging, performance improvements, automated checks across engine versions and bilingual documentation.

Thank you to Epic Games for Unreal Engine, to Quixel for making Megascans available to creators, and to the developers who share their research and source code. Our [annotated references](docs/REFERENCES.md) distinguish the engine APIs we use from the research that inspired the design.

> **Created by an environment artist in collaboration with AI. Shared freely with creators everywhere.**
