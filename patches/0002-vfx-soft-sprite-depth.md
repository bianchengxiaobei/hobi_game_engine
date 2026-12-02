# 0002 VFX: scene-depth soft sprites on the portable path

## Change

The portable `hbn_vfx` backend now publishes a per-sprite `softDistance` to both
renderers. The sprite pass treats a positive value as a scene-depth soft
particle:

- `render/scene/sprite.h`
  - add `float softDistance = 0.0f`;
- `src/vfx/vfx.cpp` in hobi_new
  - emit the per-effect `softDistance` (default 0.1) for portable
    billboards when `VfxEffectDesc::softParticles` is enabled; plain sprites
    stay at 0.
- `render/passes/forward_renderer.cpp`
  - extend `SpritePassVertex`/`SpritePassLayout` with the soft distance;
  - bind the scene-depth texture to the existing `s_depthSource` sampler at
    stage 1;
  - mark the sprite pass depth attachment read-only.
- `shaders/passes/sprite.vs.sc`, `sprite.fs.sc`,
  `shaders/include/sprite_varying.def.sc`
  - pass world position through the sprite varying;
  - reconstruct scene/self view depth from `u_global_invViewProj` and
    `u_global_view`, then apply the smoothstep fade used by the original
    `hdrp-bgfx/vfx` `softParticleFunction`.
- `render/graph` and `gfx/framebuffer_cache` in the ecs-graphics fork
  - add the read-only depth attachment flag required to sample a bound depth
    target on D3D11.

The hdrp-bgfx tree already had the read-only depth graph support; only the
sprite pass, sprite vertex layout, and shaders changed there.

## Shader regeneration

Compiled sprite shader binaries were regenerated for both trees with the
checked-in scripts:

```powershell
py -3 tools/shader_build.py --root <hdrp-bgfx> --only sprite --no-manifest --force \
  --shaderc <shaderc.exe> --bgfx-src <bgfx-src>
py -3 renderer/tools/shader_build.py --root <ecs-graphics/renderer> --only sprite --no-manifest --force \
  --shaderc <shaderc.exe> --bgfx-src <bgfx-src>
```

The ECS `renderer/shaders/build.zip` must be refreshed from `build/` when the
external tree is packaged; the embedded build uses `build/dxbc` and
`build/spirv` directly.

## Reason

D033 permits this minimal ecs-graphics fork exception so both renderers provide
the same portable VFX soft-particle semantics. The implementation follows the
original hdrp-bgfx VFX soft-particle reference rather than introducing a second
VFX pass.

## Verification

- `hbn_vfx_tests`: 12/12, 117 assertions on ecs-graphics and hdrp-bgfx.
- `hbn.vfx.ecs_d3d11` and `hbn.vfx.ecs_soft_d3d11`: pass.
- `hbn.vfx.hdrp_d3d11`, `hbn.vfx.hdrp_gpu_d3d11`, and
  `hbn.vfx.hdrp_soft_d3d11`: pass.
- `hbn_vfx_smoke --occluder` produced fading center pixels on both backends;
  `--soft-off --occluder` produced the un-faded baseline.