# 0013 ECS dynamic mesh pass

## Change

### ecs-graphics

`renderer/src/render/passes/forward_renderer.h`

- Add `ExternalDynamicMeshPassContext` with encoder, view/framebuffer, color and
  depth handles, view-projection, and render size.
- Add `ExternalDynamicMeshPassCallback`, `setExternalDynamicMeshPassCallback()`,
  the callback member, and `addExternalDynamicMeshPass()`.

`renderer/src/render/passes/forward_renderer.cpp`

- Store the callback in `setExternalDynamicMeshPassCallback()`.
- Record one `External Dynamic Mesh` raster pass after the external VFX/video
  passes and before Hi-Z:
  - color attachment is the scene color;
  - scene depth is read/write with `DepthTest`;
  - culling stays disabled;
  - callback receives scene color/depth and view-projection.
- The pass is skipped when no callback is registered or the color/depth handles
  are invalid.

### hobi_new

- Add `include/hbn/render/dynamic_mesh_sink.hpp` with the backend-neutral
  `DynamicMeshDesc`, `DynamicMeshSink`, and validation API.
- Add `src/render/dynamic_mesh_sink.cpp`: ECS backend owns dynamic vertex/index
  buffers, validates indices and auxiliary spans, and draws through the external
  pass without touching the global `frame.cpuSkinning` switch.
- `RenderDevice` owns the ECS sink and exposes `dynamicMeshSink()`.
- Add `hbn.render.dynamic_mesh_*` API tests and D3D11/Vulkan smoke checks.

## Reason

SoftBody cloth and runtime fracture geometry need a dynamic submission path that
is independent from the existing ECS skinning global switch. The external pass
keeps dynamic buffers and draw submission inside `hbn_render` while the renderer
only owns pass ordering.

## Verification

- `ctest --test-dir build/agents/sec080/base -C Release -R "hbn\\.render\\.dynamic"`:
  3 API tests passed.
- `ctest --test-dir build/agents/sec080/base -C Release
  -R "hbn\\.render\\.dynamic_mesh_(d3d11|vulkan)"`: 2/2 GPU smoke passed.
- `hbn_render_smoke --scene=dynamic_mesh --backend=d3d11|vulkan` reports one
  live dynamic mesh and non-zero draw calls.

## Risks / limits

- The first ECS pass uses the debug vertex shader and normal-derived colors; PBR
  material binding is still pending.
- Shadow and motion-vector submission for dynamic meshes, plus golden coverage,
  remain in SEC-130.
- The hdrp-bgfx backend is wired by `patches/0014-hdrp-dynamic-mesh-pass.md`.
