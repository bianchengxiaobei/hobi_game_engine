# 0009 HDRP mesh/material asset sync and GPU release counters

## Change

`hbg::render::MaterialSystem` in `E:\Learn\hdrp-bgfx` previously only synced
image revisions. A `RenderScene` mesh removal therefore left stale vertex/index
buffers and stale mesh indices in the renderer.

- HDRP `render/material/material_system.{h,cpp}`
  - add `sync()`, which runs image sync, material/decal sync, then mesh sync;
  - track `meshIds`, `materialIds`, `imageIds`, and `imageRevisions`;
  - diff meshes by stable id and reuse unchanged `GpuMesh` handles when scene
    indices shift;
  - extract `createMesh()`/`destroyMesh()` and destroy vertex, CPU vertex, index,
    wireframe, and skin buffers for removed meshes;
  - invalidate bindless vertex/index buffers and texture arrays when meshes,
    materials, or images change;
  - add `MaterialSystemStats::{meshUploads,meshReleases,textureUploads,textureReleases}`.
- HDRP `render/passes/forward_renderer.{h,cpp}`
  - expose `materialSystem()` for diagnostics;
  - call `sync()` before `updateDeformedMeshes()` each frame.
- `render/shadergraph/virtual_texture_cache.h`
  - fix `updateTexture()` arguments to `(layer, mip=0, x, y)`; the previous call
    passed `x` as mip and `y` as x, which also triggered `/W4 /WX` C4244.

No shader, uniform, vertex layout, or shader binary change is required.

## Verification

- `hbn_terrain_render_smoke` records `meshReleases`/`textureReleases` before
  chunk removal and asserts both counters increase after the same atlas slot is
  reused.
- ECS-graphics D3D11/Vulkan: `hbn.render.terrain_d3d11`,
  `hbn.render.terrain_vulkan`.
- HDRP D3D11: `hbn.render.terrain_d3d11` in the Parcel-enabled
  `hdrp-adapter` build.
- `hbn_terrain_tests` and the procedural material/asset test remain green.

## Reason

`RenderAssetRegistry::queueProceduralMeshRemoval` compresses `RenderScene`
meshes, but HDRP kept the old `m_meshes` vector. Reusing a terrain chunk slot
could render with stale buffers or the wrong mesh index, and removed GPU
buffers were never released. The smoke now fails if either backend skips the
release path.
