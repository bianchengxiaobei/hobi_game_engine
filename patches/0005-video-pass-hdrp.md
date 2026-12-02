# 0005 Video surface pass: hdrp-bgfx

## Change

`hbn_video` uses the same external video-pass contract on hdrp-bgfx:

- `src/render/passes/forward_renderer.h`
  - add `ExternalVideoPassContext`, `ExternalVideoPassCallback`,
    `setExternalVideoPassCallback()`, and the callback member;
  - declare `addExternalVideoPass()`.
- `src/render/passes/forward_renderer.cpp`
  - record `External Video Surface` after
    `recordForwardFrame()`/`recordDeferredFrame()` and before volumetric fog
    and post-process;
  - bind color/depth, read depth, test depth, and pass view-projection, camera
    position, and screen size to the callback.

This preserves the existing HDRP VFX output pass and post-process order.

## Verification

- `hbn.render.video_surface_smoke` (D3D11) and
  `hbn.render.video_surface_vulkan` on hdrp-bgfx:
  `videoSurfaces=1`；legacy fullscreen instance `videoFullscreen=1`.
- `hbn.video.*` 13/13 manually in the `build/s2-hdrp` release configuration
  (FFmpeg DLLs loaded from the local package; CTest target discovery on that
  machine needs the vcpkg runtime DLL directory on `PATH`).

## Current limit

The pass is after scene submission and uses the same sorting limitation as
the ECS pass; merging with the transparent list remains a follow-up.