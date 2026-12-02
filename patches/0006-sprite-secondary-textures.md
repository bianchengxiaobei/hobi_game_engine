# 0006 Sprite secondary texture slots on both renderers

## Change

`hbg::render::Sprite` now carries eight secondary image bindings plus a mask:

- `render/scene/sprite.h`
  - add `kMaxSpriteSecondaryTextures = 8`;
  - add `secondaryImageIndices[8]` (initialized to `-1`);
  - add `secondaryMask`.
- `render/passes/forward_renderer.{h,cpp}`
  - create `s_secondary0..7` sampler uniforms;
  - extend `SpritePassVertex`/`SpritePassLayout` with a fourth
    `TEXCOORD1` float carrying `secondaryMask`;
  - split sprite batches when primary image or secondary bindings differ;
  - bind slot textures to stages 2..9 and only set mask bits for valid
    bindings;
  - destroy the sampler uniforms on shutdown.
- `shaders/passes/sprite.fs.sc`
  - declare `s_secondary0..7` at stages 2..9;
  - when mask bit 0 is set, multiply main alpha by `_AlphaTex` R before
    alpha clip.
- `shaders/include/sprite_varying.def.sc`
  - widen `a_texcoord1`/`v_texcoord1` to `vec4`.

The same changes are applied to `E:\Learn\ecs-graphics\renderer` and
`E:\Learn\hdrp-bgfx`. Sprite batching without secondary bindings is unchanged.

## Shader regeneration

```powershell
py -3 renderer/tools/shader_build.py --root <ecs-graphics/renderer> --only sprite \
  --no-manifest --force --shaderc <shaderc.exe> --bgfx-src <bgfx-src>
py -3 tools/shader_build.py --root <hdrp-bgfx> --only sprite \
  --no-manifest --force --shaderc <shaderc.exe> --bgfx-src <bgfx-src>
```

The ECS `renderer/shaders/build.zip` was refreshed with the four sprite
binaries (`dxbc`/`spirv` vertex+fragment).

## Verification

- Existing ECS sprite golden (`hbn_render_sprite_nine_slice.png`) is unchanged
  on D3D11 and Vulkan.
- Existing HDRP sprite/cube golden (`hbn_hdrp_sprite_d3d11.png`) is unchanged.
- New ECS `_AlphaTex` golden (`hbn_render_sprite_alpha.png`) differs from the
  no-secondary golden only in the masked sprite pixels; D3D11/Vulkan match
  exactly.
- New HDRP `_AlphaTex` golden (`hbn_hdrp_sprite_alpha_d3d11.png`) matches the
  HDRP alpha run.

## Reason

D040 extends the existing dedicated sprite pass instead of adding a full
material system. Fixed slots keep shader names out of the data path, and the
per-vertex mask preserves batching for sprites without secondaries.
