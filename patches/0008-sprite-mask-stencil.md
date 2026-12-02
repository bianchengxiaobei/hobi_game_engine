# Patch 0008: Sprite Mask stencil pass

Applies to `ecs-graphics` and `hdrp-bgfx` renderers.

## Struct

`hbg::render::Sprite` adds:

- `bool maskSource`: source is drawn only into stencil, not color.
- `float maskCutoff`: alpha cutoff used by a mask source.
- `SpriteMaskMode maskMode`: None / VisibleInside / VisibleOutside.
- `std::uint8_t maskDepth`: number of matching masks, capped at 4.

`SpriteMaskMode` and `kMaxSpriteMaskDepth = 4` live in `render/scene/sprite.h`.

## Pass behavior

- When the scene has no mask source, the Sprites graph pass keeps its depth/stencil
  attachment read-only and the normal sprite path is unchanged.
- When a mask source exists, the Sprites pass marks the depth/stencil attachment
  writable, clears stencil at view start, and renders sources first with color writes
  disabled. Sources alpha-clip and increment stencil (`INCRSAT`).
- Normal sprites group by mask mode/depth in addition to image and secondary bindings;
  each group uses `LEQUAL` for inside and `GREATER` for outside against the accumulated
  depth. Multiple matching masks are an intersection.
- Mask scenes do not bind the soft-depth sampler because the depth attachment is
  writable in that pass.
