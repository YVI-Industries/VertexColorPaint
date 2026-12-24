# User guide · Vertex Color Paint

[Home](../README.md) · [简体中文](GUIDE.zh-CN.md) · V0.2.3 Beta · UE5 Editor

[Material Mixer](#mixer) · [Upgrading and known issues](../RELEASE.md) · [Hover flicker](../TESTS.md#tooltip)

[Install](#install) · [First stroke](#first-stroke) · [Wire a material](#wire-a-material) · [Replace vertex color masks](#replace-vertex-color-masks) · [Brush and saving](#brush-and-saving) · [Troubleshooting](#troubleshooting)

## Install

**Just want to paint?** Check **Help → About Unreal Engine** for your version and choose one ZIP below. These downloads target the 64-bit Windows editor.

| Your UE version | Windows 64-bit editor |
|---|---|
| UE 5.8.4 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.8.4-Win64.zip)** |
| UE 5.6.1 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.6.1-Win64.zip)** |
| UE 5.5.4 | **[⬇ Download plugin · ZIP](https://github.com/YVI-Industries/VertexColorPaint/releases/download/v0.2.3-beta/VertexColorPaint-v0.2.3-beta-UE5.5.4-Win64.zip)** |

### 1 · Extract in Downloads

Close UE. For UE 5.8.4 the file should be named **`VertexColorPaint-v0.2.3-beta-UE5.8.4-Win64.zip`**.

Right-click the ZIP → **Extract All** → keep the default location → **Extract**. Open the extracted folder. Look inside **`VertexColorPaint`** for `VertexColorPaint.uplugin`, `Binaries` and `Content`. Go back up one level and copy the entire **`VertexColorPaint`** folder.

> If you see `Build-Win64.cmd`, you downloaded the source. Use the matching row above. You can skip the script.

### 2 · Paste into your project

Find the file you normally double-click to open your project, such as `MyGame.uproject`. Open or create **`Plugins`** beside that file and paste the folder there. Leave the engine installation's `Engine/Plugins` unchanged.

```text
MyGame
├── MyGame.uproject
├── Content
└── Plugins                          ← Create if missing
    └── VertexColorPaint             ← Paste the whole folder here
        ├── VertexColorPaint.uplugin
        ├── Binaries
        ├── Content
        └── LICENSE.txt
```

**Check the folder depth.** Opening `Plugins → VertexColorPaint` should immediately show `VertexColorPaint.uplugin`. Move it up if you have an extra version or wrapper folder. Back up older copies outside the project before updating. Keep one installed copy.

### 3 · Enable in Unreal Editor

1. Open the project. Under **Edit → Plugins**, enable **Vertex Color Paint** and **Mesh Painting**. Restart if prompted.
2. In Content Browser **Settings**, enable **Show Plugin Content** and search the plugin content root for `M_ThreeLayers`. Once you find this material, follow the first-stroke example below.

If UE reports missing or incompatible modules, check the version and folder depth first. Custom engine builds may require a new binary. If no download matches, a developer can [build from source](#build-source).

## First stroke

**Find the brush in the upper-left corner of the Level Editor → Selection Mode ▾ → Vertex Color Paint.**

![English menu guide showing the highlighted Vertex Color Paint mode and its activation tooltip.](mode-menu.svg)

> Hover over the brush icon to confirm **“Activate Mode: Vertex Color Paint”**. Mesh Paint is a separate entry. **Shift + 9** is the shortcut shown in this example. Check the binding in your own menu or click the row directly if there is no shortcut.

Use your usual lit level or create a level from **File → New Level → Basic**.

1. Place two separate **Static Mesh Actors** side by side using Place Actors → Shapes → Cube. Avoid foliage, ISM and HISM for this test.
2. Drag **`M_ThreeLayers`** from the Content Browser onto both cubes. Let shaders finish compiling. **Both cubes should look warm gray.** Check the lighting and material slots before continuing if you cannot see them.
3. Choose **Vertex Color Paint** as shown above. The brush lives in its own editor mode, outside the selected cube's Details panel.
4. Look for **01 Paint**, **02 Brush** and **03 Data**. Entering the mode activates the brush. Turn on **Enable masks**. Leave **Selected meshes only** and **Preview painted masks in RGB** off. No Blueprint or per-object component setup is required.
5. In **02 Brush** choose **R**. For a default cube, try a **12 cm** radius, **1** strength and **0.3** falloff. Move over the front face of the left cube until you see a brush circle. Hold the left mouse button and drag.

| Action | Expected result |
|---|---|
| Paint R on the left cube | An orange oxide mark appears. The right cube stays warm gray |
| Paint G across that mark | A teal glaze replaces the center with a soft transition at the edge |
| Brush with A across both colors | The base returns. Untouched areas remain unchanged |
| Select R or G and Shift-drag | By default only that channel is erased. Use A to clear all weights locally |
| Press Esc, save the level and reopen | Both cubes still use the template. The marks stay on the left cube |

**Why does B look like an eraser?** The three layers are base, R and G. B is available for your own effect. Painting B replaces existing R and G weights. Enable **Preview painted masks in RGB** to inspect the blue mask, then turn it off to view the material.

<a id="tips"></a>
## Brush alpha and My brushes

**Last 50 strokes**  Models in the same editor world share one undo window. One drag counts once, even across meshes. Erasing also counts. After stroke 51, strokes 2–51 remain eligible and stroke 1 stays visible. Painting after undo clears the redo branch. Reopening a saved map retains the masks and starts a new undo session. Ctrl+Z also depends on the editor transaction history.

**Brush alpha**  Choose the round or cloud tip under Brush. Drop a custom texture to use a transparent PNG or grayscale mask. Clear it to return to the cloud. Expand Alpha Settings for channel, rotation, aspect ratio, horizontal and vertical mirroring, intensity and contrast.

**My brushes**  Name a preset and save it. Click its thumbnail to recall the tip, radius, strength, falloff and flow while keeping the current paint channel and selection. Right-click to rename, duplicate, overwrite or delete. Presets live in your per-project editor settings and reference custom textures by path. Keep those assets available.

**Selected models only**  Fixed a case where selecting a model prevented painting. With the option on, an empty selection blocks painting. Mask resolution still limits fine dots. VT is optional.

<a id="mixer"></a>
## Material Mixer

Use the mixer to turn compatible Fab assets into a paintable material. Skip this section if you use `M_ThreeLayers` or wire `MF_SurfaceMask` yourself.

1. In **Vertex Color Paint → 04 Material Mixer**, check **Enable material mixer**. Each editor session starts with the mixer off.
2. In the Content Browser click the base first. Ctrl-click additional materials, material instances or static meshes one at a time. Check the numbered badges. Avoid box or Shift range selection. Reselect in sequence if the order cannot be confirmed.
3. Right-click **Create Blend Material**. Choose a slot for any mesh with multiple materials. Review the conversion prompt. Declining cancels creation.
4. The browser selects the new instance. Assign it to a mesh material slot, turn off the example color preview and paint. Save the affected levels.

| Badge | Example | How to use |
|---|---|---|
| 1 | Rock | Unpainted base. Brush with A to restore it |
| 2 | Moss | R |
| 3 | Snow | G |
| 4 | Wet rock | B |

Select up to four inputs. Empty slots reuse the base. With three inputs, B has no separate appearance. A restores the base. Switching the mixer off keeps the assets. Turning it back on restores the badges if the selection stayed unchanged.

### Inputs, outputs and requirements

- The mask needs no dedicated UVs. Fab surface textures still use mesh UVs. Each layer needs an unambiguous Base Color, Normal and ORM map (occlusion, roughness, metallic). A B texture suffix commonly means Base Color. Brush channel B selects overlay three. Custom graphs and special shading models may need manual work.
- First creation requires Fab's `M_MS_Base` or `M_MS_Base_VT`. Import a matching Fab asset if the template is missing. The plugin ships without Fab assets.
- The first material sets the target texture type. The mixer checks Fab's regular or VT parent first, otherwise it uses the base color map. When VT is unavailable, you can confirm a regular blend. Only copies are converted, under `BlendTextures` beside the first material. If conversion cannot proceed safely, check source data, dimensions, mips and UDIM tiles.
- The mixer creates `M_MS_SurfaceBlend` under `Content/Fab/Materials/Standard` or `M_MS_SurfaceBlend_VT` under `Content/Fab/Materials/VT`, then reuses a compatible master. An older graph may cause a new `_Layers` variant to be created.
- The new `MI_…_Blend` goes beside the **first material** in project Content. For a mesh, this means the chosen slot's material. Matching tiling, tint, brightness, saturation, contrast, specular, roughness range, normal intensity and AO controls carry over and remain editable per layer. To upgrade an older 0.2.0 test instance, select it alone and create a blend. Recognized maps and tiling are copied. Controls absent from the older instance need manual adjustment.

**Known issues**　A plain click currently shows badge 1. A light stroke over another painted channel may reveal the base. For thumbnail flicker, raise the top edge of the browser or open a subfolder. If needed, enter `Slate.EnableTooltips 0` in the UE console to disable editor-wide tooltips temporarily. Restore with `Slate.EnableTooltips 1`. [Reproduction and tests](../TESTS.md#tooltip)

## Wire a material

Start with a single **LinearInterpolate** (Lerp) node. To brush moss onto a rock, let R control the amount of moss. Unpainted areas return zero and show the original rock.

![Connect the original color to A, moss color to B and the R output of MF_SurfaceMask to Alpha. Send the Lerp result to Base Color.](wiring.svg)

1. Duplicate your **parent material** first. For a material instance, follow its Parent to the editable node graph. Point a test instance to your duplicate.
2. Drag **`MF_SurfaceMask`** into the duplicate's graph. It has no required inputs. The function belongs in the graph. Assign the material or its instance to the mesh slot.
3. Right-click empty space in the graph and search for `LinearInterpolate` (Lerp). Drag the color output that previously fed `Base Color` to Lerp **A**. Search for `Constant3Vector`, double-click the swatch, choose a bright green and connect the color to **B**. Later replace it with the RGB of a moss texture.
4. Wire the function's **R** output to Lerp **Alpha**, then wire the result to **Base Color**. **Apply → Save** and assign this material or its instance to a test object.
5. Once compilation finishes, enter Vertex Color Paint, disable RGB preview and paint R. **Only the brushed area should turn green. A should restore the original surface.** Refresh materials and anchors under **03 Data** after changing an existing parent if needed.

Lerp **input A** is the original surface. **Paint channel A** activates the restore brush. Use R, G or B as Lerp Alpha. The function's A output is reserved for compatibility.

### Full graph · R moss, G snow, B wet rock, A restore

This is an extension for your own parent material. The included three-layer template uses base, R and G. Keep the first Lerp from the single-channel example and add two more. Keep your original rock color. Try three `Constant3Vector` nodes with RGB values **(0.2, 0.6, 0.05)** for moss, **(1, 1, 1)** for snow and **(0.05, 0.08, 0.12)** for wet rock. Replace them with textures once the graph works.

![Three Lerps blend base, moss, snow and wet rock using R, G and B as Alpha. The final output feeds Base Color. Brush A restores the base without another material wire.](wiring-full.svg)

Work from left to right. **Lerp A takes the previous result, B takes the new color and Alpha controls how much of B to show.** The numbers identify three copies of the same LinearInterpolate node.

| Node | A | B | Alpha | Output goes to |
|---|---|---|---|---|
| Lerp 01 | Original rock | Moss color | Function R | Lerp 02 input A |
| Lerp 02 | Lerp 01 result | Snow color | Function G | Lerp 03 input A |
| Lerp 03 | Lerp 02 result | Dark wet rock color | Function B | Material Base Color |

**Connect only Lerp 03 to Base Color.** To add a wet sheen, use another Lerp. Connect the original roughness to A, a scalar value of 0.2 to B, and the same function B output to Alpha. Send the result to Roughness.

**Check each channel.** Apply and save. Turn off RGB preview, set Strength to 1 and Falloff to 0. Select R, G and B in turn and paint the same spot. Its center should change from green to white to dark gray. Now paint with A. The weights drop to zero and the original surface returns. Leave the function's A pin disconnected. Lower strength or softer falloff also softens the restore brush.

## Replace vertex color masks

Follow the existing `Vertex Color` connections to their blend weights. Replace just the mask connections. Keep the original textures, normals and material layers.

| Existing graph | Rewire |
|---|---|
| R for moss, G for snow | Connect `MF_SurfaceMask.R` and `.G` to the same weight inputs |
| B for wetness | Use `.B` as Alpha in a Lerp between dry and wet roughness |
| Alpha, white defaults, inversion or normalized weights | Check the all-zero case first. It should show the base. Move any painted alpha effect to R, G or B |
| Vertex colors also drive other properties | Keep unrelated connections intact. Existing vertex colors are not imported into stroke history |

**For complete material layers**, open `M_ThreeLayers`. The first `BlendMaterialAttributes` takes base on A, oxide on B and R on Alpha. The second takes the previous result on A, glaze on B and G on Alpha. The template breaks the result into Base Color, Roughness and Metallic. For a third overlay, add another blend controlled by B.

Wire each parent once. Ordinary components sharing the material keep separate strokes. On a multi-slot mesh, only connected slots participate. Leave `VCP_` parameters untouched. The plugin manages temporary `MID_` instances automatically.

## Brush and saving

- **Left-drag paints, Shift-drag erases.** Choose channels in the panel. Letter keys remain available for navigation. A solid full-strength stroke replaces other channels. Falloff 0 gives hard edges and 1 fades from the center. Both operations share strength and falloff.
- **[ / ]** adjust radius. **Ctrl + Z** undoes an edit. The panel also offers stroke undo and redo. **Esc** exits or cancels an active picker first. History counts samples, so a single drag can add many points.
- **To isolate one object**, enable Selected meshes only and select it in the Outliner or use the target picker. Disable Paint across meshes to keep a drag on the component where it started.
- **Saving and moving** — Paint follows the mesh to its destination level. When upgrading, show and unlock both levels, enable the original controller and enter the paint mode. Review the result, save both levels and check the destination on its own. See [upgrade instructions](../RELEASE.md).
- **For a local reset**, brush with A. To remove the stored history of an object, verify the target in 03 Data before clearing its masks. Clear all affects every object recorded by the controller.
- **Before migration**, install and enable the matching plugin in the destination. Migrate the level with dependencies using UE. Include both levels if controller and targets live separately. Back up before migration, mesh reimport or topology changes. See [test coverage](../TESTS.md).

## Troubleshooting

| Symptom | First checks |
|---|---|
| No brush panel | Verify plugin activation, restart and select Vertex Color Paint from the upper-left mode menu |
| Missing or incompatible modules | Check the folder nesting and Win64 build. A BuildId mismatch requires matching binaries or a source rebuild |
| No brush cursor or stroke | Try the template on a regular cube. Check Enable masks, selection filters, level locks, finished mesh compilation and source LOD0. ISM, HISM, foliage batches and skeletal meshes are unsupported |
| Everything looks dark | Check the level lighting on an ordinary object. [UE Unlit mode](https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-modes-in-unreal-engine) (Alt + 3) isolates base color for diagnosis. Return to Lit to check the material |
| Only RGB colors, or masks show but the material stays unchanged | Turn off preview. Check the active slot, the actual channel wired to the result and the contrast between base and overlay |
| Paint missing on reload | Check which level was saved and whether its controller is loaded and enabled. A changed mesh or topology can pause old strokes |

<a id="build-source"></a>

## Developers · Build from source

To modify the plugin or target a different build, use **Code → Download ZIP** to get [VertexColorPaint-main.zip](https://github.com/YVI-Industries/VertexColorPaint/archive/refs/heads/main.zip) or clone the repository. Older release source archives may lack the helper.

1. Close UE. In Visual Studio Installer, install **Game development with C++** for Visual Studio 2022 with MSVC v143 and a Windows SDK compatible with your engine. Extract the entire ZIP to a short local path outside the project.
2. **Blueprint or C++ project** — double-click `Build-Win64.cmd` beside the README. Paste the path to the UE installation folder that contains `Engine`, such as the folder named `UE_5.8`. Press Enter. The script runs Unreal's `Build.bat` for the Win64 editor in a new folder. It leaves your project untouched. Wait for `SUCCESS` and the output path. If it fails, check the first build error. A partial output cannot be installed.
3. Create `Plugins` next to your `.uproject` if needed. Copy only **`Build-…/VertexColorPaint`** from the printed path into `Plugins`. Skip `Host` and the source folder beside the script. No C++ class is needed in a Blueprint project.
   - **Alternative for C++ projects** — skip the script and copy the source folder `VertexColorPaint` directly into `Plugins`. Regenerate project files and build the project's **Development Editor / Win64** target in Visual Studio 2022.

Build one engine version at a time. If `MarketplaceRules.dll` is in use, wait for other UE builds to finish and retry. The `Host` folder contains temporary build files. Keep only the generated plugin for installation. Build logs and binaries may contain local paths, so review them before sharing.
