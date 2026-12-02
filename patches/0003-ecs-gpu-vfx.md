# 0003 VFX: ECS GPU VFX backend

## Change

`hbn_vfx` keeps one VFX asset/simulation/lifecycle/playback/entity-binding
implementation. GPU submission now goes through `VfxGpuBackend`:

- `src/vfx/vfx_gpu_backend.hpp` (internal implementation header) defines `VfxGpuInstance`, `VfxGpuProperty`, and the backend
  create/update/destroy/restart/step/pause/play-rate/reload interface.
- `src/vfx/vfx_gpu_backend.cpp`
  - HDRP backend wraps the existing `ForwardRenderer` VFX instance API.
  - ECS backend builds the shared hdrp-bgfx VFX runtime/adapter against the
    ecs-graphics `hbg_gfx` target and renders through an external VFX pass.
- `src/vfx/vfx.cpp` no longer switches on `HBN_HAS_HDRP` for GPU submission;
  it selects the backend through `makeVfxGpuBackend()` and keeps the portable
  CPU fallback.

The ecs-graphics fork change is intentionally narrow:

- `renderer/src/render/passes/forward_renderer.h`
  - add `ExternalVfxPassContext` and `ExternalVfxPassCallback`;
  - add `setExternalVfxPassCallback()` and a callback member.
- `renderer/src/render/passes/forward_renderer.cpp`
  - record one `External VFX` raster pass with the current color/depth
    attachments after the forward/deferred scene passes;
  - fill view/projection, camera basis, screen size, time, and frame index for
    the callback.
- `renderer/src/gfx/resource_manager.h/.cpp`
  - add the existing-name `uniformHandle()` lookup required by the shared VFX
    adapter. This is a read-only convenience over the existing
    `m_uniformsByName` map.

`cmake/EcsGraphics.cmake` adds `HBN_ECS_VFX_ROOT` (auto-detected from
`HBN_HDRP_ROOT/vfx` or `E:/Learn/hdrp-bgfx/vfx`) and links
`hbg_vfx_adapter`/`hbg_vfx_runtime` into `hbn_vfx` with
`HBN_HAS_ECS_VFX=1`. `vfx_smoke.cpp` resets the VFX system before destroying
the render device so the callback is cleared while the renderer is alive.

## Reason

D036 permits a bounded ecs-graphics VFX exception. Reusing the existing
hdrp-bgfx VFX runtime/adapter avoids duplicating the VFX compiler, graph,
simulation, and `.vfxb` loader; the fork only provides the external pass
attachment and the uniform-name lookup.

## Verification

- `hbn.vfx.ecs_d3d11`, `hbn.vfx.ecs_soft_d3d11`,
  `hbn.vfx.ecs_gpu_d3d11`: pass on ecs-graphics/D3D12.
- `hbn.integration.game_gpu_vfx` and
  `hbn.integration.game_gpu_pixels`: pass on ecs-graphics; `gpu_instances=1`.
- HDRP `hbn.vfx.hdrp_d3d11`, `hbn.vfx.hdrp_soft_d3d11`,
  `hbn.vfx.hdrp_gpu_d3d11`, and the HDRP game GPU/pixel tests: pass.
- ECS and HDRP `minimal_unlit.vfxb` screenshots both render the scene mesh and
  the GPU particle output.

## Current limit

The ECS external pass currently supplies scene color/depth and camera data but
does not yet supply the full HDRP lighting/shadow context, so ECS `.vfxb`
outputs are unlit-first. HDRP retains its existing lit/shadow path. Lighting
and shadow parity for the ECS backend is a follow-up, not a silent capability
claim: `VfxCaps` reports `gpuSimulation/gpuInstancing` true and
`lighting/shadows` false on the ECS build.