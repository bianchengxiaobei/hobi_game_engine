# Changelog

All notable changes to hobi_new are documented here. The format follows
Keep a Changelog, and the project uses semantic versioning.

## [Unreleased]

### Added

- Added the `hbn_camera` module with the `CameraRig` component and
  `CameraService`. The service syncs rigs by `PersistentId`, drives CineRig
  priority selection and Cut/Linear/EaseInOut blends from LateUpdate, and outputs
  a `CameraFrame` with transform, lens, aspect, clear color, culling mask, and
  active camera ID and priority. Without CineRig it falls back to the
  highest-priority rig and applies Dutch consistently with CineRig's final
  orientation. `CameraRig` now supports one follow target and one look-at target
  with offsets and CineRig damping; `CameraTargetGroup` aggregates weighted members
  with Center/Average position and Manual/Average rotation modes. The no-CineRig
  fallback solves entity follow/look-at directly. `hbn.camera.*` covers switching,
  blending, lens/Dutch output, follow/look-at targets, target groups, removal, and
  reset.
- `hbn::scene::CameraSyncSystem` now accepts a `camera::CameraFrame` override.
  The CineRig frame becomes the first RenderScene camera and active
  `CameraViewState` (lens, aspect, near/far, orthographic xmag/ymag, priority,
  clear color, and culling mask), while ECS cameras remain secondary views.
  `scene::CameraPipeline` fixes the rig → frame → RenderScene order and clears
  the override when no rig is active. `hbn.asset.camera sync` and
  `hbn.asset.camera pipeline` cover the override, ordering, and fallback paths;
  `hbn_render_smoke` now drives its camera sync through the pipeline each frame.
- Looping animation clips now extract root motion in segments across the loop
  seam instead of applying an end-to-start teleport delta. Forward, reverse, and
  multiple loops per frame are covered, and disabling `applyRootMotion` leaves
  the owner transform untouched.
- Added the `hbn_timeline` module with the `TimelinePlayer` component and
  `TimelineService`. JSON timeline assets bind slots to `PersistentId` targets;
  Animation tracks build a skeleton from `SkinBinding` and write decoded `.ab`
  poses to joint `LocalTransform`; Activation queues `Disabled` changes through
  `CommandBuffer`; Signal, Audio, and Control emit typed events into service
  vectors and the world dispatcher. Control `updateTimeControl` reaches bound
  targets through `timeControlsInHierarchy()` and emits Start/SetTime/Stop;
  `searchHierarchy` walks `Children` depth-first into child targets.
  `updateDirector` drives nested `TimelinePlayer` entities in the hierarchy.
  Prefab Control activates pre-instantiated roots registered through
  `registerPrefabInstance()` and returns them to the pool when the graph is
  destroyed, without runtime entity creation. Particle Control drives a
  caller-provided `TimelineParticleTarget` through `registerParticleTarget()`
  with TimelineCpp's incremental simulate/stop/seed semantics.
  `hbn.timeline.*` covers marker frames, seek suppression, pause/speed,
  activation cleanup, control hierarchy time, nested directors, prefab pooling,
  particle adapters, and animation playback.
- Added the `hbn_animation` module with an opaque `AnimationClip` decoder for
  AnimancerCpp `.ab` bytes, HBN `Skeleton`/`Pose` types, and BoneLocal clip
  sampling. The module degrades to a clear error when AnimancerCpp is unavailable
  and is covered by a unit test built against the sibling `anim` target.
- Added `hbn::scene::AnimatorSystem`: builds a skeleton from `SkinBinding` and
  joint hierarchy, loads raw `.ab` clips by GUID through `AssetService` (or
  accepts decoded clips), advances `AnimationPlayer` time, and writes pose TRS
  back to joint `LocalTransform` components. The existing `EcsBridge` then
  derives the dynamic skin palette after `updateLocalToWorld`.
- Added `hbn.animator.*` unit coverage and `hbn.render.animated_d3d11`, which
  encodes a looping clip at runtime and verifies GPU deformation over five frames.
- Animation events now flow from decoded `.ab` markers through
  `AnimationClip::events()`; `AnimatorSystem` detects crossings across frames and
  loops, de-duplicates boundary markers, and enqueues `AnimationEvent` through the
  world dispatcher with the Animancer-compatible FNV-1a name hash.
- Added `animation::extractRootMotion` and the `AnimationPlayer::applyRootMotion`
  switch. Enabled root motion accumulates root-bone world delta onto the owner
  `LocalTransform` and restores the top-level root joint to bind pose so skinning
  does not apply the motion twice.
- `.ab` property channels are exposed through `AnimationClip::properties()` and
  `sampleProperty()`. `AnimatorSystem` binds them to `MorphWeights.targetNames`
  (or `morph.<index>`) and synchronizes the first eight weights to
  `hbg::ecs::BlendShapeWeights`; `SceneResolveSystem` derives target names from the
  resolved mesh.
- `hbn.render.animated_d3d11` now animates a morph target alongside the skin and
  compares against `tests/golden/hbn_render_animated_d3d11.png`.
- `AnimatorSystem` now accepts `AnimationPlayer` entities without `SkinBinding`.
  Morph-only objects advance their clip, dispatch events, and sample property
  channels into `MorphWeights`/`BlendShapeWeights`; covered by a unit test and
  `hbn.render.animated_morph_d3d11` with its own golden.
- Added `hbn.render.animated_sparse_d3d11`: eight animated bones drive a strip
  whose vertices use eight blended influences each, exercising the sparse GPU
  skin path and a dedicated golden.
- `AnimationPlayer.fadeDuration` now crossfades bone poses when `clipIndex`
  changes, and non-looping clips emit a single `AnimationEventKind::End` event
  when they reach their boundary. Covered by animator unit tests.
- Added `AnimationFadeMode` (the six Animancer modes) and an optional
  `AnimationFadeCurve` progress callback; normalized modes scale by target clip
  length and from-start modes reset the target time.
- Added `AnimationSequenceMode` (`Single`/`Once`/`Loop`): non-looping clips
  auto-advance through `clips` with the configured fade, suppress intermediate
  End events, and emit End at the sequence boundary.
- Added `AnimationLayer` override/additive layers with per-bone masks; layer
  times advance independently and blend on top of the base pose. Layer weights
  fade toward `targetWeight` at `fadeSpeed` units per second.
- Added `AnimationStateMachine` with End and marker-hash transitions. State
  changes restart the target clip and apply the transition's fade settings;
  state machines take precedence over sequence playback.
- `SceneResolveSystem` now imports glTF mesh default morph weights when a
  `MorphWeights` component is missing or its weight count mismatches, creates
  `MorphWeights`/`BlendShapeWeights` for resolved morph renderers, and preserves
  explicit scene weights of the correct size.
- Morph property channels now blend across clip crossfades and `AnimationLayer`
  stacks. Source and target channels interpolate with the fade weight, layers
  apply override/additive morph weights (including morph-only entities), and
  removed layers restore their base weights. Bindings are cached per clip and
  rebuilt when target names or counts change, covering multiple morphed targets;
  covered by three new animator unit tests.
- Added `AnimationClip::Sampler`, which caches the Animancer skeleton and sampled
  pose for repeated evaluation. `AnimatorSystem` reuses samplers per entity and
  clip, reuses pose buffers, and keys the clip table by GUID hash instead of hex
  strings, removing per-frame skeleton rebuilds and string allocations.
- Added `hbn.animator.bench_1000`: 1000 eight-bone skinned instances, 60 Release
  frames, measuring only `AnimatorSystem::update`. The CPU animation cost is an
  idle-host median of 0.48–0.65ms against the 2.0ms budget; CTest uses an 8ms
  host-contention guard and reports p10.
- `CameraSyncSystem` now preserves ordered `CameraViewState` data (clear color,
  culling mask, priority), and `RenderSubmitSystem::setCameraCullingMask` feeds the
  active camera mask into `EcsBridge`. The bridge filters opaque, transparent, and
  deformable draw items by `RenderFilterSettings.layer`; added D3D11/Vulkan layer
  culling coverage. The pinned `ForwardRenderer` still hardcodes its scene clear
  color, so clear-color rendering remains pending a renderer API.
- Light cookies and IES profiles now flow from `RenderAssetRegistry` through
  `LightSyncSystem`: cookie textures bake legacy/native luminance samples,
  IES profiles bake angular cutoff samples, and missing assets disable the
  corresponding light effect while reporting `missingAssets`. Added D3D11 and
  Vulkan cookie screenshot baselines and asset-backed light sync coverage.
- GPU ECS deformation now drives skinning and morph targets through
  `hbg::ecs_deform::DeformationFrame`: `EcsBridge` packs source vertices,
  palettes, morph ranges/deltas/weights, and the renderer dispatches
  dense1/dense2/dense4/sparse skinning plus morph in compute. `RenderDeviceConfig`
  enables it by default when compute is available, `RenderFrameStats` reports
  `gpuDeformation`/`deformationDispatches`, and D3D11/Vulkan morph screenshot
  baselines cover the new path.
- `hbn_input` wraps insys GLFW keyboard/mouse backends and exposes a typed
  Move/Jump/Fire `Snapshot`.
- `hbn_app::FrameLoop` drives window polling, TimeService, input updates,
  `World::runFrame`, and present callbacks.
- `hobi_new_game` supports `--headless`, `--window`, `--realtime`, and `--frames=N`.
- `tools/soak.ps1` runs a realtime empty-scene soak and samples process memory.
- Window `inputHandle`, resize, minimize/restore APIs, and a registry-based
  framebuffer callback that avoids GLFW user-pointer conflicts with insys.
- Frame-loop, app-window, input, and window-state smoke tests; input smoke
  injects W/D/Space and verifies Move/Jump state.
- `hbn_asset` with `AssetService`: Parcel runtime wrapper providing async
  handles, priority/frame-budget updates, manifest queries, raw-file bytes,
  leak reporting, and a stub build without Parcel.
- Asset tests cover an empty manifest, missing assets, a packed RawFile loaded
  asynchronously from a generated Parcel package, and a corrupt bundle failure.
- `RenderAssetRegistry` materializes Parcel Mesh/Texture/Material assets into
  `hbg::render::RenderScene`, remapping texture and submesh material indices,
  preserving GUID-to-asset IDs, converting skin/morph data, and providing
  placeholder image/material/mesh assets.
- Material texture dependencies load asynchronously through
  `AssetService::findByGuid` and `RenderAssetRegistry::addMaterialAsync`; pending
  loads finalize in `update` and release their temporary handles.
- The packed-scene asset test gates main-thread service/registry updates below
  2 ms per frame (about 0.435 ms locally).
- The sample game loads a generated Parcel asset pack through `AssetScene`,
  registers Mesh/Material/Texture into `RenderScene`, streams updates in
  BeginFrame, and verifies zero leaked handles on shutdown.
- `hbn_scene` adds `SceneLoader` with complete mapping for all 15 standard Parcel
  scene components, stable `SceneEntityId`/`PersistentId` binding, hierarchy
  construction, ID-range reservation, and rollback on decode or hierarchy
  failure.
- `SceneSettingsLoader` loads the five scene settings assets by GUID, maps them
  to engine-neutral pipeline/frame/post-process/shadow/volumetric-fog settings,
  applies Parcel validation, and falls back to engine defaults when unset.
- `SceneWriter` saves a World back to Parcel scene records and component chunks,
  preserving persistent IDs, hierarchy, names, transforms, layers, disabled
  flags, asset GUIDs, and the 14 scene components. `SceneWriter::encode` emits an
  `HBNS` versioned envelope; `SceneLoader::decode` accepts both the envelope and
  raw Parcel scene bytes.
- `registerSceneMigration` adds a byte-level migration chain for older scene
  envelope versions; unsupported or missing migrations fail before decoding.
- `Prefab` instantiates a scene subtree from an independent staging World,
  remaps persistent IDs and hierarchy, copies all scene components and skin
  joints, applies a root transform, and records `PrefabSource` provenance.
- Added the `hbn_render` module with `hbn::components` aliases, a hierarchy
  `updateLocalToWorld` transform pass, and an `EcsBridge` that extracts a
  `RenderWorld` and rebuilds batches through `EcsBatchBuilder`.
- `SceneResolveSystem` resolves `MeshRenderer` mesh/material GUIDs through
  `RenderAssetRegistry` into `MaterialMeshInfo`, `RenderBounds`, and
  `RenderFilterSettings`; unresolved assets are skipped. Every mesh submesh is
  resolved with its own material index.
- `RenderAssetRegistry` exposes scene indices for registered mesh, material, and
  image GUIDs in addition to stable asset IDs, and resolves per-entity material
  overrides into cached single- or multi-submesh mesh views.
- `EcsBridge::setRenderScene` exposes an `EcsDrawSource` backed by the shared
  `InstanceStore`: opaque batches emit one persistent draw item per opaque
  submesh, transparent submeshes expand to per-instance items, and filters/motion
  passes are applied.
- `EcsBridge::initializeWithResources` binds the instance store to GPU resources
  while preserving the existing CPU test path.
- Added `RenderDevice` for bgfx/`ForwardRenderer` lifetime, draw-source binding,
  resize, and frame presentation, plus `RenderSubmitSystem` for the
  ECS-update -> draw-source -> forward-render frame path.
- The D3D11/Vulkan render smoke now forward-renders an ECS cube and verifies GPU
  instance submission instead of only clearing a frame.
- Added `CameraSyncSystem` and `LightSyncSystem` to rebuild `RenderScene` cameras
  and lights from ECS components and world transforms; the render smoke now
  obtains its camera and light from these systems.
- Added `RenderDevice::capabilities()` with backend shader profile, compute,
  indirect draw, occlusion, 3D texture, readback, and texture/draw limits; render
  smoke validates the reported capabilities.
- Added deferred screenshot requests to `RenderDevice`; D3D11/Vulkan smoke tests
  now write and validate a 640x360 PNG of the final frame.
- Added a static scene benchmark: 1M ECS entities with 100k visible instances in
  Release, reporting import, bridge build, culling, draw calls, and frame time for
  D3D11 and Vulkan.
- The static benchmark now uses the `ecs-graphics --ecs-bench` lit scene, camera,
  and sun (shadows off), reports CPU-submit/GPU-timer and p95 frame time, and
  brings D3D11 forward frame time in line with the reference while keeping both
  backends within budget.
- Render smoke screenshots are now compared byte-for-byte against a checked-in
  golden image shared by the D3D11 and Vulkan paths.
- Added an ECS reference scene test that reproduces the `ecs-graphics`
  `ecs_render_smoke --mode=reference` 3-cube lit scene; D3D11 and Vulkan output
  matches the original tool's checked-in screenshots byte-for-byte.
- Added `RenderDevice::setShadowsEnabled` so render settings can follow the
  reference scene configuration.
- Added skinned ECS draw support: `SkinBinding` now lives in
  `hbn/world/skin.hpp`, and `EcsBridge` resolves joint `LocalToWorld` matrices
  into per-entity vertex-LBS palettes with per-instance draw items. Added
  D3D11/Vulkan skin screenshot baselines and palette unit coverage.
- Added the ECS command path with frustum batch/instance culling, compacted
  instance ranges, automatic GPU-compaction dispatch when supported, and a CPU
  copy fallback. The 1M benchmark now verifies commands and compaction; added a
  culling screenshot baseline that culls one of two instances.
- Moved `hbn::LocalTransform` into `hbn/world/components.hpp` so transform and
  render systems share the core component vocabulary.
- `SceneWriter::save` writes `<path>.tmp` and atomically replaces the target
  through `IFileSystem::replaceFile`; failures preserve the previous file and
  remove the temporary file. `IFileSystem` also exposes `removeFile`.
- `SceneData` keeps Parcel behind a pimpl; `SceneLoader::decode` accepts Parcel
  scene bytes and `SceneLoader::load` accepts `AssetKind::Scene` handles from
  `AssetService`.

### Fixed

- GLFW is resolved once before renderer/input integration, preventing static
  GLFW and `glfw3dll` duplicate symbols in full builds.

## [0.0.1-m0] - 2026-11-24

### Added

- C++20 CMake project with `hbn_min` and `hbn_full` aggregate targets, module
  manifest generation, and the M0 test suite.
- Core, platform, world, plugin, and diagnostics modules, including logging,
  crash dumps on Windows, Tracy markers, CommandBuffer, SystemScheduler,
  PersistentIdIndex, ModuleRegistry, and the C plugin ABI.
- `hello` and `bad_api` sample plugins with load/unload and ABI rejection tests.
- Dependency lock with local-root and CI fetch modes for ecs-graphics, Parcel,
  input, anim, camera, and timeline.
- hbg/ecs-graphics D3D11/Vulkan render smoke, Parcel/insys/anim/timeline/CineRig
  linking, and the `hobi_new_game` 3-second integration smoke.
- GitHub Actions for rules, Windows full build, and Linux/macOS headless builds.
- `check_layering.py`, `check_modules.py`, and their self-tests.
- `hbn_min --smoke`, optional-module disable matrix, and 10-cycle plugin
  lifecycle tests.

### Changed

- MSVC runtime is `/MD`; anim/timeline `/MT` targets are overridden after import.
- Platform-specific thread name/priority code lives under
  `src/platform/backends/*/thread_*.cpp`.
- Public-header exceptions are limited to EnTT and the hbg math alias.

### Verified

- Windows Debug and Release: 50/50 CTest tests.
- Full Windows integration Debug: 52/52 CTest tests.
- `hbn_min --smoke` and `hobi_new_game` exit successfully.
- Rules scripts and five tool self-tests pass.

### Known limitations

- Linux and macOS workflows are defined but have not run on a remote runner;
  they build the headless `hbn_min` path.
- GitHub Actions has not run because the repository has no remote yet.
- The `ecs-graphics` `glfwWindow()` patch is local-only; the fetch lock does not
  include it. Render smoke does not require the patch.
- Module LICENSE/NOTICE files and the hdrp-bgfx cleanup remain open.
- spdlog file sinks use narrow paths; non-ASCII Windows profile paths may fail.
