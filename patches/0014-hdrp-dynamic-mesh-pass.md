# 0014 hdrp-bgfx dynamic mesh pass

## Change

### hdrp-bgfx

`src/render/passes/forward_renderer.h`

- Add `ExternalDynamicMeshPassContext` with encoder, view/framebuffer, color and
  depth handles, view-projection, and render size.
- Add `ExternalDynamicMeshPassCallback`, `setExternalDynamicMeshPassCallback()`,
  the callback member, and `addExternalDynamicMeshPass()`.

`src/render/passes/forward_renderer.cpp`

- Store the callback in `setExternalDynamicMeshPassCallback()`.
- Record one `External Dynamic Mesh` raster pass after the external video pass
  and before fog/post-process:
  - color attachment is the scene color;
  - scene depth is read/write;
  - culling stays disabled;
  - callback receives scene color/depth and view-projection.
- The pass is skipped when no callback is registered or the color/depth handles
  are invalid.

### hobi_new

- Generalize `src/render/dynamic_mesh_sink.cpp` to compile against either
  `HBN_HAS_HBG` or `HBN_HAS_HDRP`; both backends share the same dynamic
  vertex/index buffer implementation and external-pass contract.
- `RenderDevice` now creates `DynamicMeshSink` for both GPU backends.
- Add `hbn.render.hdrp_dynamic_mesh_d3d11` and
  `hbn.render.hdrp_dynamic_mesh_vulkan` smoke tests through
  `hbn_hdrp_render_smoke --dynamic-mesh`.

## Reason

SEC-090 needs the hdrp-bgfx backend to submit soft-body/cloth geometry through
the same `DynamicMeshSink` API as ecs-graphics, without touching the global
`frame.cpuSkinning` switch.

## Verification

- `cmake --build build/s2-hdrp --config Release --target hbn_render -- /m
  /p:BuildProjectReferences=false`: HDRP `hbn_render` compiled.
- `ctest --test-dir build/s2-hdrp -C Release
  -R "hbn\\.render\\.hdrp_dynamic"`: D3D11 and Vulkan 2/2 passed.
- `hbn_hdrp_render_smoke --dynamic-mesh --backend=d3d11` reports
  `dynamicLive=1 dynamicDraws=2`.
- ECS regression: `ctest --test-dir build/agents/sec080/base -C Release
  -R "hbn\\.render\\.dynamic"`: 5/5 passed.

## Risks / limits

- The HDRP pass also uses the debug vertex shader and normal-derived colors; PBR
  material binding, shadow/motion-vector submission, and golden coverage remain
  in SEC-130.
- `hbn_asset` in the shared workspace currently fails to compile under the HDRP
  configuration (`MaterializedTexture` undeclared in `render_assets.cpp`); the
  renderer target was verified with `BuildProjectReferences=false` against the
  existing `hbn_asset.lib`. This is unrelated to the dynamic mesh patch.
