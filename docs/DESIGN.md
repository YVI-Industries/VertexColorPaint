# From a quarry rock to a material mask

[Home](../README.md) · [简体中文](DESIGN.zh-CN.md) · [Annotated references](REFERENCES.md)

The original question was whether GPU culling like that in Alan Wake 2 could let us leave Nanite and still paint individual rock placements. The practical requirement turned out to be narrower. **Two placements of one asset need distinct paint.** Storing that paint separately lets us keep Nanite and the existing geometry pipeline.

![Shared geometry with independent masks, conceptual diagram](workflow.svg)

## Three decisions

| Approach considered | Artist feedback | Decision |
|---|---|---|
| Paint the source mesh | All placements share the asset. Coarse regions limit small details. | Store strokes per ordinary static mesh component. |
| Log world-space brush points | Rearranging a rock would leave paint behind. | Anchor samples to source triangles. |
| Use an unwrapped paint texture | We want to paint meshes without preparing paint UVs or enabling virtual textures. | Populate a local 3D grid on demand and pack it into an ordinary 2D texture. |

Epic's Mesh Texture Color supports independent textures and can drive material masks. Try it first if you already have appropriate UVs and virtual textures. Our choice trades memory for independence from paint UVs. The underlying material can still use its own UVs.

## Trace one stroke

1. **Find a target.** [SurfacePainter.cpp](../VertexColorPaint/Source/VertexColorPaint/Private/SurfacePainter.cpp) manages records in the ordinary level owning each mesh and checks loaded levels for earlier records on mode entry. Connect a `MF_SurfaceMask` output to the material result. No per-rock Blueprint is needed. A disconnected function will have no effect.
2. **Hit the surface.** [SurfaceIndex.h](../VertexColorPaint/Source/VertexColorPaint/Private/SurfaceIndex.h) reads the LOD0 MeshDescription. It splits triangle centers at the median on the longest axis until a leaf contains at most twelve triangles. The editor ray tests candidate boxes and faces. Picking works without collision.
3. **Record the anchor.** [SurfacePainter.h](../VertexColorPaint/Source/VertexColorPaint/Public/SurfacePainter.h) describes the component, mesh, topology check and samples. Barycentric weights (u,v,w) locate uP₀ + vP₁ + wP₂ on the original face. Samples also carry brush parameters including channel, orientation and radius. A single drag usually adds many samples. Paint moves with the object. If reimport changes face ordering and the topology check fails, old paint is retained but display pauses.
4. **Rasterize the mask.** [MaskCache.h](../VertexColorPaint/Source/VertexColorPaint/Private/MaskCache.h) applies samples to a local grid. Drawing and erasing share the UE brush falloff. A solid full-strength G stroke over R replaces (1,0,0) with (0,1,0) in the core. Soft edges interpolate. A restores zero, leaving untouched surfaces unchanged. Shift can target one erase channel. Restoring the base is distinct from undoing a stroke.
5. **Read the mask.** Dynamic material instances bind the painted component's cache. Each pixel samples eight grid neighbors by local position and uses trilinear interpolation. Missing pages contribute zero. The level stores the editable stroke history. Dynamic instances and texture caches can be rebuilt after reopening.

## Why keep history outside the shader?

An early build capped history at 512 samples. One long drag used many samples. At the limit even erasing could no longer append a sample. Today 512 refers to the starting grid resolution along the longest axis. The material only reads nearby cells.

| Structure | Layout and cost |
|---|---|
| Page table | 32³ entries across the first 32 rows of a 1024-wide 2D texture. Zero means empty. |
| Data pages | 16³ RGBA8 cells, four rows or 16 KiB per populated page. Updates can cover just dirty rows. |
| Budget | 2048 pages per component correspond to 32 MiB of page payload, plus table, CPU copies, history and overhead. Exceeding the budget reduces resolution and replays the history. |
| Trade-off | Closely spaced surfaces can share neighboring cells. Fine marks may soften at a lower resolution. |

[SurfaceMask.hlsl](SurfaceMask.hlsl) mirrors the Custom node inside `MF_SurfaceMask`. The historical input name `StrokeCount` now carries the local-to-grid scale. Edits to this text do not update the material automatically. Change the node in UE and sync its text here. Sampling cost does not scale linearly with history, but save size and reconstruction time still depend on it.

On rebuild, byte-identical pages within one component can share upload space. Editing restores independently writable storage. The history stays in the level. The cache has no global VRAM limit or camera-based streaming.

## Material Mixer

[VCPBlend.cpp](../VertexColorPaint/Source/VertexColorPaint/Private/VCPBlend.cpp) tracks click order and checks texture types. [VCPBlendGraph.h](../VertexColorPaint/Source/VertexColorPaint/Private/VCPBlendGraph.h) copies supported attribute chains from the Fab template with distinct parameter names per layer. Each layer feeds `MakeMaterialAttributes`, followed by `BlendMaterialAttributes`. The paint mask uses local position. The Fab texture maps still use mesh UVs.

## Wire a material

Blend base and oxide with R, then blend that result with glaze using G. Each layer can have its own color, roughness and metallic. B is available for a custom effect such as wetness. A in the panel restores the base. Your own graph defines how masks affect the material.

## Reproduce or contribute

[Validation notes](../TESTS.md) cover duplication, migration and reloading. Useful reports include the UE patch version, Nanite setting, mesh scale, level structure, brush settings and expected result. Thin walls, long histories and cross-sublevel migration deserve more testing. Use assets you can share.

The artist provided the problem, interaction design, quarry trials and feedback. Codex assisted with research, implementation, debugging, automation and documentation. The discarded approaches are included so others can improve on them.

## Stroke undo

Stroke commands use a transient transaction object to update only affected bindings. The last 50 batches are eligible per editor world. Modified mask pages are cached in CPU memory with LZ4 and a raw fallback. The 128 MiB budget covers retained page payloads across caches. Allocator overhead, other undo data and GPU textures are separate. When pages are evicted or the resolution changes, the affected mask can be replayed from saved samples.
