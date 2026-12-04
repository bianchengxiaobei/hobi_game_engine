# 0012 HDRP material property overrides

## Change

### hdrp-bgfx

`src/render/scene/render_object.h`

- Add `MaterialPropertyOverrides` with a mask and bounded fields for
  `_BaseColor`, `_EmissiveColor`, `_AlphaCutoff`, `_Metallic`, and `_Smoothness`.
- Add `RenderObject::materialOverrides` and `RenderObject::materialIndices`.

`src/render/culling/draw_list.cpp`

- Resolve each submesh material from `RenderObject::materialIndices` when present;
  otherwise keep the mesh submesh material. The resolved index drives the draw
  state key and `DrawItem::materialIndex`, so forward, prepass/depth, shadow, and
  motion-vector passes all consume the same per-object variant.

### hobi_new

`src/scene/scene_resolve.cpp`

- Convert an entity `MaterialPropertyBlock` into `MaterialPropertyOverrides`.
- Create/cached a copy of the resolved material with the overrides applied and
  assign its index to `RenderObject::materialIndices`. Smoothness maps to PBR
  roughness as `1 - smoothness`; emissive overrides force emissive strength 1.
- Unsupported or non-finite values warning once and are ignored. Removing the
  block clears `materialIndices`/`materialOverrides`, preserving the base material.

## Reason

HDRP already uploads material uniforms per draw batch. Material variants keep the
existing forward/depth/shadow/motion-vector code paths unchanged, including
bindless and batch sorting, while adding only the per-object override state.

## Verification

- `hbn.scene.hdrp_sync` passes, covering base color/metallic/smoothness overrides
  and clearing the block.
- `hbn.render.hdrp_material_override_d3d11` passes with a new D3D11 golden
  (`tests/golden/hbn_hdrp_material_override_d3d11.png`).
- Existing `hbn.render.hdrp_smoke_d3d11` remains 0-diff.
- `hbn_hdrp_draw_list_tests` verifies `RenderObject::materialIndices` selects the
  variant material per draw item.

## Risks / limits

- Overrides use material variants rather than per-instance attributes; distinct
  override combinations add scene materials. AIP-440/AIP-610 must measure the
  variant count and batch impact.
- Asset reload invalidates the variant cache but does not compact unused
  variants yet.
- Custom shader properties remain out of scope (AIP-670).
