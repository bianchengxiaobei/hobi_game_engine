# 0016 hdrp-bgfx terrain splat pass

## Change

### hdrp-bgfx

`src/render/passes/forward_renderer.h`

- Add `ExternalTerrainSplatPassContext` with encoder, view/framebuffer, color and
  depth handles, view-projection, and render size.
- Add `ExternalTerrainSplatPassCallback`,
  `setExternalTerrainSplatPassCallback()`, the callback member, and
  `addExternalTerrainSplatPass()`.

`src/render/passes/forward_renderer.cpp`

- Store the callback in `setExternalTerrainSplatPassCallback()`.
- Record an `External Terrain Splat` raster pass after the external dynamic mesh
  pass and before post-process/hi-Z:
  - color attachment is the scene color;
  - scene depth is read/write;
  - culling stays disabled;
  - callback receives scene color/depth and view-projection.
- The pass is skipped when no callback is registered or the color/depth handles
  are invalid.

### hobi_new

- `src/render/terrain_splat_sink.cpp` compiles against `HBN_HAS_HDRP` through the
  same shared header, shader blobs, and CPU layer/weight submission path as ECS.
- The ECS smoke golden is reused for HDRP D3D11 until a dedicated HDRP golden is
  captured.

## Reason

The Tier 2 terrain overlay must be available on both renderer backends. The
external pass keeps shader/program ownership in `hbn_render` and only asks
hdrp-bgfx to provide the scene color/depth targets and pass ordering.

## Verification

- hdrp-bgfx configure succeeded with the shared Hobi source.
- `src/render/terrain_splat_sink.cpp` compiles under `HBN_HAS_HDRP=1`; the full
  Hobi HDRP target remains blocked by pre-existing `PsoCacheStats`/`psoCache`
  API drift unrelated to the terrain pass.
- ECS D3D11/Vulkan `hbn_terrain_splat_render_smoke` passed against the same
  shader and sink code.

## Risks / limits

- HDRP golden capture is pending until the pre-existing HDRP render-device API
  mismatch is resolved.
- The shader uses the same fixed directional approximation as ECS and blends
  four layer normal maps; scene-light integration remains follow-up work.
