# 0008 Image revision GPU re-upload on both renderers

## Change

`hbg::render::RenderScene` now carries per-image content revisions:

- `render/scene/render_scene.h`
  - add `std::vector<std::uint64_t> imageRevisions`.
- ECS `render/material/material_system.{h,cpp}`
  - track the last-seen revisions;
  - when a revision changes, release cached textures for that image;
  - include the image revision in `materialDependencyKey` so materials rebuild
    with the new texture handles;
  - decal texture handles are rebuilt when revisions change.
- HDRP `render/material/material_system.{h,cpp}`
  - add `syncImages()`, storing the last-seen revisions;
  - on a revision change, release cached textures for that image, packed masks,
    and bindless texture arrays, then rebuild `GpuMaterial`/`GpuDecalTextures`
    from the updated `RenderScene`;
  - `render/passes/forward_renderer.cpp` calls the full asset sync (which
    includes `syncImages()`) before graph polling each frame.
- No shader, uniform, vertex layout, or shader binary change is required.

The same change is applied to `E:\Learn\ecs-graphics\renderer` and
`E:\Learn\hdrp-bgfx`. `hbn::asset::RenderAssetRegistry` initializes
`imageRevisions` for every image and increments the entry in
`updateProceduralImage`. Reusing a terrain atlas slot therefore re-uploads the
atlas texture instead of continuing to sample the old GPU contents.

## Verification

- `hbn_terrain_render_smoke` renders a red atlas, removes the chunk, reuses the
  same atlas slot with a green atlas, and verifies the screenshot center turns
  green.
- ECS-graphics D3D11 and Vulkan pass (`hbn.render.terrain_d3d11`,
  `hbn.render.terrain_vulkan`).
- HDRP D3D11 passes in the Parcel-enabled `hdrp-adapter` build.
- `hbn_asset_tests` checks `imageRevisions` changes with
  `updateProceduralImage`.

## Reason

Terrain streaming reuses a bounded atlas slot per active chunk. Without image
revisions both material systems kept whatever texture lived in the cache, so
slot reuse changed CPU pixels but kept rendering the previous chunk's atlas.
