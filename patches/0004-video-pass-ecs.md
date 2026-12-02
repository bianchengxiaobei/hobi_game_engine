# 0004 Video surface pass: ecs-graphics

## Change

`hbn_video` now submits video surfaces through an external pass in the
ecs-graphics forward renderer, independent of the existing external VFX pass:

- `renderer/src/render/passes/forward_renderer.h`
  - add `ExternalVideoPassContext` with encoder, view/framebuffer, color/depth,
    view-projection, camera position, and screen size;
  - add `ExternalVideoPassCallback`, `setExternalVideoPassCallback()`, and a
    callback member;
  - declare `addExternalVideoPass()`.
- `renderer/src/render/passes/forward_renderer.cpp`
  - record one `External Video Surface` raster pass after
    `addExternalVfxPass()` and before fog/Hi-Z/post-process;
  - bind the scene color/depth attachments, read depth, test depth and do not
    write depth;
  - invoke the callback with the current frame data.

The pass is separate from `External VFX` so VFX and video callbacks can coexist
without one replacing the other. Surface video therefore receives scene depth,
transparent blending, and the scene post-process chain.

## Verification

- `hbn.render.video_surface_smoke` (D3D11) and
  `hbn.render.video_surface_vulkan` on ecs-graphics:
  `videoSurfaces=1`；legacy fullscreen instance `videoFullscreen=1`.
- `hbn.video.*` 13/13 in the ecs-graphics/VIDEO=ON release build.

## Current limit

The pass is placed after opaque/transparent scene submission. It is not yet
merged into the transparent draw-list sort key, so a video surface is submitted
after all scene transparent objects. Video surfaces are depth-tested against
opaque geometry; sorting parity with `SpriteRenderer` is a follow-up.