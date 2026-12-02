# 0007 Sprite CPU-skinned custom vertices on both renderers

## Change

`hbg::render::Sprite` now accepts an optional four-corner world-space quad:

- `render/scene/sprite.h`
  - add `bool customGeometry = false`;
  - add `std::array<Vec3, 4> vertices`.
- `render/passes/forward_renderer.cpp`
  - when `customGeometry` is true, use `vertices[0..3]` directly for the
    transient `SpritePassVertex` positions;
  - otherwise derive corners from `world/pivot/size` exactly as before.
- No sampler, vertex layout, shader, or shader binary change is required.

The same change is applied to `E:\Learn\ecs-graphics\renderer` and
`E:\Learn\hdrp-bgfx`. Hobi computes the four corners on the CPU in
`hbn::scene::buildSpriteSkinGeometry`; world bounds are expanded from those
corners before submission. Batching is unchanged because custom vertices are
per-sprite transient data and do not add draw state.

## Verification

- Existing ECS sprite/alpha goldens remain unchanged because
  `customGeometry` defaults to false.
- Existing HDRP sprite/alpha goldens remain unchanged.
- New ECS `hbn_render_sprite_skin.png` is shared by D3D11/Vulkan.
- New HDRP `hbn_hdrp_sprite_skin_d3d11.png` covers the same custom-quad path.

## Reason

D041 keeps sprite skinning on the CPU so the two backends do not need GPU
palette/shader changes. The renderer only consumes final world-space corners;
the static path and batching behavior remain untouched.
