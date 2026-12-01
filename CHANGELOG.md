# Changelog

All notable changes to hobi_new are documented here. The format follows
Keep a Changelog, and the project uses semantic versioning.

## [Unreleased]

### Fixed

- Renamed a shadowed local in `src/asset/render_assets.cpp` so `/W4`
  warnings-as-errors builds pass.
- Editor viewport mouse-wheel zoom now uses the standard direction: wheel up
  zooms in, wheel down zooms out. Right-button drag orbits the viewport camera,
  and vertical orbit drag direction now matches the cursor.
- Editor no longer draws a solid proxy cube for entities without
  `MeshRenderer`/`SpriteRenderer`; selected empty entities only show their AABB
  and gizmo. Entities with a `MeshRenderer` whose mesh asset is not resolved
  still use the cube fallback.
- Animator layered sampling now reads `SkeletonCache::layerSamples` instead of
  an out-of-scope local, fixing layered pose/morph blending and allowing
  `hbn_scene` to build under the HDRP adapter.
- Fixed a shadowed `transform` local in the animation IK target resolver so the
  HDRP adapter build passes `/W4` warnings-as-errors.
- Hardened the ECS render smoke screenshot wait to require a complete PNG
  `IEND` chunk before golden comparison, removing a partial-file race.

### Added

- Added the `hbn_video` V0 skeleton: `VideoPlayer` component, `VideoSystem`
  stub, `HBN_ENABLE_VIDEO` wiring, `hbn.video.*` unit tests, and the
  `hbn.contract.video_matrix` module-manifest check. Default remains OFF;
  decode, GPU YUV, audio, subtitles, and Timeline integration are pending.
  See `docs/27-video.md`.
- Added cross-backend sprite regression coverage: the ECS smoke scene renders
  Sliced and Tiled sprites on D3D11 and Vulkan against the shared
  `tests/golden/hbn_render_sprite_nine_slice.png`, and the HDRP smoke supports
  `--golden`/`--screenshot` and matches
  `tests/golden/hbn_hdrp_sprite_d3d11.png`. The HDRP screenshot includes its
  cube/pick/skinning workload plus the shared sprite geometry.
- Added `docs/26-sprite-pipeline.md` covering the `.spritesheet` v5 schema and
  coordinate conventions, Sprite Editor workflow, Simple/Sliced/Tiled draw
  modes, current authoring-only pitfalls, and the sprite regression commands.
- Added `/FS` to `tools/run-tests.ps1`, `tools/release.ps1`, and the Windows CI
  build so parallel MSVC builds can share source directories safely.
- Added the AI0 spike (`HBN_BUILD_AI0_SPIKE`, default OFF) verifying
  `recastnavigation` 1.6.0 Recast/Detour pathfinding and BehaviorTree.CPP 4.10
  XML/custom-node/blackboard integration, plus a Parcel type-25 component
  codec probe. Added `docs/25-ai-navigation.md` and D035 for the post-beta
  AI/navigation plan; `recastnavigation` and `behaviortree-cpp` are now vcpkg
  dependencies.
- Added Parcel scene component types 25-27 (`NavAgentComponent`,
  `NavMeshVolumeComponent`, `BehaviorTreeComponent`), engine
  `hbn::NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent`, SceneLoader/SceneWriter/
  Prefab mapping, and Parcel/engine round-trip tests. Bumped the Parcel pin to
  `35f8135e65bcaf77b0e48cf285938e64b712568c`.
- Added `hbn::AnimationBlendTree` (Linear1D, Directional2D, Cartesian2D) with
  phase-synchronized pose blending, dominant-clip events/root motion, layer
  composition, morph weight blending, and `blendTreeSamples`/
  `blendTreeDominantSwitches` stats. Unsupported state-machine combinations
  report explicit errors.
- `AnimationBlendTree` now persists through scene metadata v2 (v1/prefab-only
  metadata remains readable), Prefab create/override/encode/decode, deferred
  instantiation, cell copies, and HLOD skipping.
- The editor Inspector can add/remove `AnimationBlendTree` components and edit
  enabled/mode/parameterX/parameterY/synchronizePhase plus the sample list, with
  undo snapshots.
- Added the first IK slice: `hbn::animation::solveTwoBoneIK()` with reach
  clamping, `AnimationRig`/`AnimationFootIK`/`AnimationHandIK`/`AnimationLookAtIK`
  components, and `AnimatorSystem` hand/foot IK with world or entity targets plus
  an injected `AnimationGroundQuery`, plus head look-at with yaw/pitch clamping.
  IK runs after layers and before writeback/morph and does not modify raw
  previous poses or root motion; look-at body/eyes weighting and IK scene
  persistence/editor support remain pending.
- Optimized `AnimatorSystem` hot paths: cached clip pointers invalidated by
  clip generation, reusable layer/event scratch buffers, and skeleton-cache
  reservation.
- Added the Sprite Editor extension foundation: `SpriteEditorDataProvider` adapts
  `EditorSpriteEditor` for headless document access, and
  `SpriteEditorModuleRegistry` registers modules with required-provider checks
  and activate/deactivate/apply/revert lifecycle. Added the Assets-panel
  `Create Sprite` menu for default Square/Circle/Capsule/Hexagon Flat-Top/
  9-Sliced, Static/Dynamic Sprite, and Sprite Mask source assets. Generation
  writes a TGA plus `.spritesheet` v5 with matching outline/physics shapes,
  9-slice border, collision-safe unique filenames, and targeted editor tests.
- Added Sprite Secondary Textures data: `.spritesheet` v3 stores up to eight
  named texture bindings with reserved-name/duplicate validation; the Sprite
  Editor has add/remove/edit UI, `SpriteSheetDataProvider` implements a
  `SpriteSecondaryTextureDataProvider`, Parcel `SpriteAsset` v3 cooks the
  bindings as texture GUIDs, and `RenderAssetRegistry` resolves them into
  `SpriteView::secondaryTextures` with scene image indices.
- Added Sprite Bones authoring: `.spritesheet` v4 stores up to 256 per-sprite
  bones with stable ids, unique names, parent links, sprite-pixel local
  positions, clockwise rotations, and lengths. The Sprite Editor has a Bones
  panel, canvas bone rendering, add/root/child/remove controls, head dragging
  with Undo/Redo, and the `bones` data provider. `computeSpriteBonePoses`
  resolves local hierarchies for editor previews and tests; Parcel cooking of
  bone data awaits the runtime skeleton milestone.
- Added Sprite Atlas authoring: `.spritesheet` v5 stores page `maxSize` and
  `padding`; a deterministic height-sorted shelf packer emits one or more page
  layouts, the Sprite Editor has Atlas settings/Pack/page-rect previews, and
  `SpriteSheetDataProvider` implements the `atlas` data provider with
  rebuild support. This milestone produces authoring layouts only; atlas
  texture generation and runtime/Parcel cooking await a later milestone.
- Added an editor main menu bar (File/Edit/View/Play/Tools/Help), dockable
  Viewport/Panels/Inspector windows, persisted layout in `editor-layout.ini`,
  and `View -> Reset layout`.
- Added offscreen viewport rendering to `RenderDevice` (`setViewportRenderTarget`,
  external texture registration) for the ecs-graphics/HBG editor Viewport so it
  can be docked; camera aspect, picking, gizmos and selection boxes use the
  docked image rect.
- Added the C# declarative editor UI prototype: `managed/Hobi.Editor.UI` builds
  a net8 assembly, the editor loads it through nethost/hostfxr, and renders the
  returned `title/sections/rows` JSON in the dockable C# Tools tab. Action rows
  reuse existing editor action ids. Hot reload is not implemented yet.
- Editor Inspector now lists the selected entity's attached components with
  per-item Remove, marks attached component sections with `[attached]`, dims
  absent sections, shows an attach toggle on the right of every component
  header, shows a red `Remove <component>` at the bottom of each attached
  section, and auto-opens/scrolls to a component after `Add component`.
- Added sprite outline and physics-shape authoring. `.spritesheet` v2 stores
  normalized `outline`/`physicsShape` contours, the Sprite Editor has Outline
  and Physics polygon tools with add/move/delete vertices, and Parcel
  `SpriteAsset` v2 carries the same shapes (v1 payloads remain readable).
- Added planar sprite collision baking: `SpriteRenderer` plus a Mesh `Collider`
  triangulates the authored physics contour into a double-sided local
  `MeshCollision` and is consumed by Jolt as a planar mesh shape. Jolt has no
  separate 2D collider backend.
- Added sprite draw modes: `SpriteRenderer` now carries `size`, `drawMode`
  (Simple/Sliced/Tiled), `tileMode` (Continuous/Adaptive), and `sortPoint`
  (Center/Pivot). The shared `hbn::scene::buildSpriteGeometry` builder clamps
  9-slice borders, emits sliced/adaptive/continuous tiled quads, and is used by
  `SpriteResolveSystem` and the editor preview. Both ecs-graphics and hdrp-bgfx
  consume the same quads and honor the custom sort position.
- Extended Parcel `SpriteRendererComponent` with an `SPR2` payload extension;
  legacy payloads decode with Simple/Continuous/Center defaults. Updated the
  generated C# `SpriteRenderer` structure, inspector draw-mode/size/border
  preview, sprite geometry tests, and ECS/HDRP sprite screenshots.
- Added the `Sprite Editor` ImGui window: zoom/pan texture canvas with grid and
  selection handles, rect create/move/resize/copy/delete, pivot/alignment/border
  editing, unique names, Grid By Cell Size/Count slicing, Apply/Revert,
  Undo/Redo, `.spritesheet` JSON save/load, and Texture/.spritesheet asset
  browser entry points. Added headless `EditorSpriteEditor` JSON, slicing,
  model, undo, and save/reopen tests plus a screenshot smoke target.
- Added `.spritesheet` v1 support: Parcel cooks one `SpriteAsset` per entry with
  stable `source#id` addresses, and the editor groups generated sub-sprites by
  sheet. Added the pure-C++ `hbn::editor::SpriteSheetDocument` model for entry
  validation, alignment pivot resolution, and rect/pivot/border edits.
- Added true scene-depth soft particles to the portable VFX sprite path on both
  ecs-graphics and hdrp-bgfx. The sprite pass samples read-only scene depth and
  applies the original hdrp-bgfx soft-particle smoothstep fade; normal
  `SpriteRenderer` sprites keep `softDistance=0` and the old shader path. This
  includes the D033-authorized minimal ecs-graphics fork patch documented in
  `patches/0002-vfx-soft-sprite-depth.md`. Portable VFX `softDistance` is now a
  per-effect setting (default 0.1) exposed through scene/Prefab metadata v2,
  the editor Inspector, C# `VfxEmitterSettings`, and Timeline
  `CpuParticleSettings`; zero disables the depth fade.
- Added portable `.vfx.json` effect assets (D034): `parseVfxEffectAsset` and
  `VfxSystem` asset-root loading override inline `VfxEffectDesc` data, with
  one-time fallback warnings for missing or invalid files. `.vfxb` remains the
  HDRP GPU asset format. The editor asset browser now scans `.vfx.json` files,
  fills the selected VfxEmitter `assetPath` with a repository-relative path, and
  creates a portable VfxEmitter when the effect asset is added or dragged.
  Added `loadVfxEffectAssetFile` and an Assets-panel summary/error line for the
  selected `.vfx.json` effect.
- Added a game render entry: `hobi_new_game --window --render` initializes a
  `RenderDevice` from the FrameLoop window, syncs an AssetScene camera, renders
  the packaged sample mesh and portable VFX billboards in the asset RenderScene,
  and writes an optional `--screenshot`. Added `--expect-scene-objects` and
  `hbn.integration.game_vfx_render` for that path. The same test also runs on
  the HDRP build when `HBN_INPUT_ROOT` is configured; HDRP/D3D12 output includes
  the sample mesh and VFX.
- Added scene-driven game VFX: the sample package now contains
  `scenes/minimal.hbnscene`; `hobi_new_game --scene=...` decodes and instantiates
  its Camera/MeshRenderer/VfxEmitter through `SceneLoader`, resolves scene meshes
  to RenderObjects, then drives the existing portable VFX runtime. Added
  `hbn.integration.game_scene_vfx`.
- Added `hbn.integration.game_render_pixels`: it decodes the game screenshot and
  verifies the scene mesh and VFX both cover rendered pixels, instead of only
  checking that the PNG exists.
- Game rendering now passes `RenderDevice` into `VfxSystem`, enabling GPU
  `.vfxb` emitters from the CLI or scene. Added `--vfx-expect-gpu` and the
  `hbn.integration.game_gpu_vfx` test, which copies `minimal_unlit.vfxb` into
  the sample package and verifies a live GPU instance on both backends.
- Added the ECS GPU VFX backend: `hbn_vfx` keeps one asset/playback/entity
  implementation, while `VfxGpuBackend` adapts HDRP's native VFX path and the
  ECS `ExternalVfxPass` to the shared hdrp-bgfx VFX runtime. Added ECS
  `hbn.vfx.ecs_gpu_d3d11`, game GPU/pixel tests on both backends, and
  `patches/0003-ecs-gpu-vfx.md`. ECS currently renders unlit outputs.
- `hobi_new_game` scene/VFX camera sync now runs through `scene::CameraPipeline`,
  fixing the `CameraRigSystem -> CameraFrame -> RenderScene` order and failing
  fast if no camera can be synced.
- Added a packaged-game portable VFX runtime path: `hobi_new_game --vfx-effect`
  resolves `.vfx.json` from `--assets-root`, runs `VfxSystem` in the Update
  phase, appends billboard sprites to the asset RenderScene, and
  `--vfx-expect-particles` verifies packaged assets. The sample package now
  includes `effects/minimal.vfx.json`.
- Added `VfxSystem::setAssetRoot`/`resolveAssetPath`: relative `.vfxb` paths now
  resolve against the packaged asset root when the direct path is absent, and
  the HDRP GPU smoke verifies a relative asset path. The editor preview now
  passes `--assets-root` and its `RenderDevice`, so HDRP builds can preview
  `.vfxb` GPU instances while ECS keeps the portable sprite path.
- Fixed portable VFX playback lifecycle: `playOnAwake=false` now starts paused,
  `setPlaying(true)` starts or restarts a stopped runtime, and one-shot
  `duration` stops emission while existing particles continue aging instead of
  freezing.
- Added editor viewport VFX preview: `hobi_editor` runs `VfxSystem` once per frame,
  aligns portable billboards with the viewport camera via the new
  `VfxSystem::setCameraBasis` override, merges preview-registry sprites with the
  correct image offset, and resets the VFX runtime on PIE start/stop.
- Completed the P1 portable VFX backend: CPU particles now render as a shared
  soft-edged billboard sprite batch instead of one entity and one
  mesh/material per particle emitter; added camera-facing billboards,
  color/size/alpha/emission/lifetime curves, sorting keys, and the unified
  unlit contract. Added scene/Prefab `VfxEmitter` serialization, editor
  inspector editing, and the managed `Vfx` API (Add/Get/Set/Remove and playback
  controls). Timeline `CpuParticleTarget` now delegates to the shared
  `hbn_vfx::VfxSimulation`.
- Added the first stage of `hbn_vfx`: a renderer-neutral `VfxEmitter` /
  `VfxSystem` API with deterministic CPU particle simulation and procedural
  initial procedural visuals (P1 later replaced by the batched billboard path). The same code runs on ecs-graphics and
  hdrp-bgfx; hdrp also has an opt-in `.vfxb` GPU backend. Added procedural
  material/mesh registration to `RenderAssetRegistry`, plus D3D11 pixel smoke
  tests for both backends. Added the hdrp GPU path: non-empty
  `VfxEmitter::assetPath` submits `.vfxb` effects through
  hdrp VFX instance handles; ecs-graphics keeps the CPU fallback. Added dynamic
  spawn/despawn and play/pause/restart/step/play-rate control, full world
  transforms, renderer-neutral VFX property overrides, path-cached assets with
  explicit reload, and a warning-backed fallback when the asset or GPU runtime
  is unavailable.
- Added `hbn_physics` backed by Jolt Physics 5.6: ECS `RigidBody`/`Collider`
  synchronization, Box/Sphere/Capsule bodies, layer/mask filtering, sensor
  contact events, raycasts with surface normals, and dynamic `LocalTransform`
  write-back. Added force/impulse/angular-impulse application and linear/angular
  velocity accessors to `PhysicsWorld`. Added managed `Physics` raycast,
  force/impulse, and velocity APIs through the C# host callback table. Added a
  native Jolt `CharacterVirtual` controller with gravity, slope/ground state,
  teleport, and `PhysicsStats::characters`. Added managed `Character` create,
  move, state, teleport, and destroy APIs. Added the runtime
  `CharacterController` ECS component so `PhysicsWorld::step` synchronizes
  characters and writes their positions back to `LocalTransform`. Animation
  root motion now queues into the controller when present, so
  `PhysicsWorld::step` moves the character with collision and gravity response
  instead of directly translating the owner transform. Character controller
  configuration is now serialized through Parcel scenes and prefabs (Parcel
  component type 18), copied between prefab instances, and editable from the
  editor inspector. Added native Jolt Fixed, Hinge, and Distance joints with
  stable `PersistentId` handles, joint statistics, and cleanup when bodies are
  removed. Added the runtime `Joint` ECS component so `PhysicsWorld::step`
  creates, updates, and removes entity constraints automatically. Exposed
  `Physics.CreateJoint/DestroyJoint/HasJoint` to C# scripts with Fixed, Hinge,
  and Distance settings. Joint configuration now serializes through Parcel
  scenes/prefabs (component type 19), remaps target entity references across
  prefab instantiation/Apply/Revert, and is editable from the editor inspector.
  Added `createRagdoll`/`destroyRagdoll` to build and clear dynamic capsule bones
  and point constraints on existing skeleton entities, exposed to C# through
  `Physics.CreateRagdoll`/`Physics.DestroyRagdoll`. Added a Jolt WheeledVehicle
  API for creating/destroying vehicle constraints on dynamic chassis bodies,
  setting driver input, and reporting vehicle counts. Exposed vehicle creation,
  destruction, queries, and driver input to C# through `Physics`. Added a
  serializable `WheeledVehicle` ECS component with automatic chassis/wheel
  synchronization, Prefab entity-reference remapping, and editor inspector
  authoring. Vehicle tuning now exposes per-wheel max steer angle, brake and
  handbrake torque, suspension frequency/damping, and tire friction, plus
  engine idle/max RPM, a torque curve, differential torque split, and
  front/rear-pair anti-roll bars. The C# host callback ABI is now v2 with a
  managed `GetAbiVersion` handshake and tuning fields. `Mesh` colliders now
  use a `MeshCollision` snapshot baked from the
  entity's `MeshRenderer` asset and a Jolt `MeshShape`, falling back to a box
  when no baked data is available. The game FixedUpdate and
  editor PIE now step the physics world.
- Added a serializable `Ragdoll` ECS component with automatic
  `createRagdoll`/`destroyRagdoll` synchronization, one-frame-safe
  destroy/recreate on configuration changes, and `PhysicsStats::ragdolls`.
  Ragdoll bones now persist through Parcel scenes/prefabs (component type 21),
  remap `entity`/`parent` references across prefab instantiation/Apply/Revert,
  and are editable from the inspector, including a
  `Generate from hierarchy` action that builds bones and anchors from the
  selected subtree.
- Added persistent `MeshCollisionSettings` (Parcel component type 22) with
  `doubleSided` plus reserved `convex`/`walkable` flags. `SceneResolveSystem`
  copies the settings into runtime `MeshCollision`; double-sided meshes
  duplicate reverse-wound triangles for two-sided solid collision, and physics
  raycasts now request `CollideWithBackFaces`. The editor Collider panel exposes
  Double Sided for Mesh colliders.
- Added `CompoundCollider` (Parcel component type 24) for one rigid body built
  from multiple local Box/Sphere/Capsule/ConvexHull parts with per-part center,
  rotation, size, hull vertices, revision, and shared
  trigger/friction/restitution/layer/mask. Physics builds one Jolt
  `StaticCompoundShape` and wraps each part in `RotatedTranslatedShape`; when
  both colliders exist the compound shape takes precedence. Scenes, prefabs,
  and the editor persist and copy the component, and the inspector supports
  parts text editing plus add/remove while keeping collider types mutually
  exclusive.
- Added `ColliderShape::ConvexHull` from `MeshCollision` vertices using Jolt
  `ConvexHullShape`. Missing, degenerate, or coplanar inputs fall back to a box
  and increment `PhysicsStats::convexHullFallbacks` with a stderr warning.
  Added `hbn_convex_decomposer`, which splits an OBJ into budgeted convex hull
  parts and writes a `.hbnconvex` sidecar; runtime loaders validate the source
  hash and settings before `applyConvexDecomposition` fills a `CompoundCollider`.
  Decomposition is never executed in the realtime physics step.
- Added GPU scene-object picking for editor viewports: `ForwardRenderer` can
  collect `RenderScene` objects into its picking pass and read back the object
  slot, exposed through `RenderDevice::requestPick`/`pickResult`, with CPU
  triangle picking retained as fallback. Added `hbn.render.scene_pick_d3d11`.
- Added Camera `clearColor` to `hbg::render::Camera` and wired it through
  `CameraSyncSystem` and `RenderDevice` to the scene clear pass.
- Added editor ImGui docking: `hbg::DebugUI` enables
  `ImGuiConfigFlags_DockingEnable` + `DockSpaceOverViewport`, and `hobi_editor`
  draws its toolbar, Hierarchy/Scene/Assets/Console tabs, and Inspector entirely
  with ImGui. RmlUi remains runtime-only UI.
- Added the `examples/hello-cube` standalone sample: a windowed `RenderDevice`
  demo with cube/ground meshes, camera, directional light, resize handling,
  frame-bounded rendering, and a GPU-free `--headless` self-check. It now also
  builds and loads a managed `SpinScript` through an ECS `Script` component,
  plays a WAV through `AudioService`, and renders a RmlUi HUD with script/audio
  status. A generated `hello_cube` Parcel package supplies cube/ground
  meshes/materials, the WAV, and the RML document through `AssetService` +
  `RenderAssetRegistry` and `openRaw`, with built-in fallbacks. It builds as `hbn_example_hello_cube` when
  `HBN_BUILD_EXAMPLES=ON`. `examples/hello-cube/package.ps1` copies the exe,
  runtime DLLs, scripts and assets into a self-contained directory, writes
  `run.bat`/`package.json`, smoke-runs it, and produces a versioned zip.
- Dependency resolution now supports optional renderer patches from
  `deps.lock.json`; `ecs_graphics` is pinned to `31483f1`, which includes GPU
  scene picking, camera clear color, debug docking, and a prebuilt shader pack.
  The lock also advances Parcel to `4c7a0cf` and timeline to `3d1302a`;
  executables now deploy `TracyClient.dll` next to their outputs.
- Added M11 user docs: `docs/20-quick-start.md`, `docs/21-script-api.md`, and
  `docs/22-editor-manual.md` for build/run, C# scripting, and editor usage.
- Added `tools/release.ps1` for M11 release rehearsal: builds, runs full tests,
  creates sample/fixture assets, packages the game and (when built) the
  `hello-cube` example, smoke-runs both packaged outputs and their extracted
  ZIPs, collects game/runtime PDBs, and writes ZIPs, `SHA256SUMS`, and
  `release-manifest.json`. MSVC optimized builds now emit PDBs by default, and
  `hobi_new_game` links with `/DEBUG:FULL`.
- Added `hbn_packager`: copies the game runtime/DLLs, cooked Parcel assets, and
  optional managed script assemblies into a self-contained directory with
  `package.json` and `run.bat`; guards non-empty output with `--force`.
- Added the editor Package panel, which builds the `hbn_packager` command from
  `--packager`/`--game-exe`/`--assets-root`/`--package` settings, shows the
  editable output path, and logs packager output and exit status.
- Added the editor asset browser: initializes `AssetService` from
  `--assets-root`/`--package`, lists Parcel manifest address/type entries, and
  supports case-insensitive filtering and selection.
- Added the editor Add mesh asset action, which inserts a selected MeshAsset
  as an entity with `Name`, `LocalTransform`, `MeshRenderer`, and Undo support.
- Added asset drag-to-viewport: dragging a MeshAsset from the browser inserts
  it at the ground-plane hit point with Undo support and an orange drop preview.
- Added `Prefab::instantiateDeferred`, which queues prefab entity/component/parent
  creation through `CommandBuffer`, and editor Create/Instantiate prefab actions.
- Added `Prefab::encode/decode` and editor `Save prefab`/`Load prefab` for
  `.hbnprefab` files (HBPF header plus scene-subset payload).
- Asset browser now discovers `.hbnprefab` files as `PrefabAsset` entries and supports
  click/drag instantiation with an undo snapshot.
- Editor can enter an isolated prefab staging World for hierarchy/inspector/gizmo editing,
  then exit back to the scene or save the edited template.
- Added prefab instance override apply/revert for component values and presence;
  instance root placement is preserved when reverting.
- Prefab HBPF v2 records nested `PrefabSource` entries so nested instances keep
  their source identity through save/load and instantiation.
- Prefab instance apply now appends instance-only child entities and removes
  template entities absent from the instance, using new source IDs for additions.
- Added `Prefab::rebuildInstance` and editor `Rebuild instance` to recreate an
  instance from its template while preserving parent, root transform, and sibling order.
- Added editor `Refresh nested`, which resolves nested prefab templates by GUID under
  the configured assets root and rebuilds top-level nested instances.
- HBNS scene envelopes now carry engine-only `PrefabSource` metadata, preserving
  prefab instance identity through scene save/load and editor undo snapshots.
- Prefab Apply/Revert now matches nested instances hierarchically, so property
  overrides inside nested prefabs can be written to or restored from the outer
  prefab template without modifying the nested asset.
- The editor gained a Q select tool that hides the gizmo and supports screen-space
  box selection, CPU triangle picking, Script property editing/add-remove, component add/remove, hierarchy collapse/enable toggle, New scene, camera preview, multi-selection outlines and MeshRenderer material/submesh overrides and material picker; the inspector can
  read/edit MeshRenderer mesh, shadow, sorting, and light-layer settings, plus
  Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/
  LocalFog/RigidBody/Collider/Animation/Morph core parameters, with Undo support.
- The editor viewport now loads manifest materials and meshes and renders real
  MeshRenderer geometry with hierarchy-aware world transforms; other entities
  keep the cube proxy, and selected meshes get an AABB wireframe.
- Added `AssetService::dependencies` and an editor dependency list for selected
  assets, resolved through Parcel manifest bundle dependencies into a depth-limited dependency tree with clickable rows.
- Added the initial C# scripting host: `hbn_script_csharp` loads a managed
  `Hobi.Scripting` bootstrap through hostfxr/nethost, supports collectible ALC
  project loads, type discovery, lifecycle updates, exception isolation, and
  state-preserving hot reload with failed-load rollback. The managed API includes
  `ScriptBehaviour`, `Entity`, and a primitive `State` dictionary; a 1000-instance
  update benchmark is covered by `hbn.script.*`.
- Added managed `Time` (DeltaTime/UnscaledDeltaTime/Elapsed/Frame) and `Input`
  (move/jump/fire/frame snapshot), stable `ScriptTypeInfo` IDs through
  `ScriptService::types()/typeId()`, and build/reload/total millisecond metrics
  in `ScriptHotReloadStatus`. `Scene.Load(path)` delegates through a
  `ScriptService` scene-load callback. `Assets.Exists(address)` delegates through an
  asset-exists callback (wired to the game AssetScene), and `Audio.Play`/`Ui.SetText`/`Ui.SetVisible` callbacks.
- Added `[ScriptField]`/`[ScriptState]` field reflection to `ScriptTypeInfo.fields`
  with bool/int/float/string/Vector2/Vector3/Vector4/Entity types.
- Added a generated script component bridge (`tools/gen_csharp.py`) for typed
  `Entity.Get<T>/TryGet<T>/Set<T>/Has<T>` access to `LocalTransform`, `Layer`, and
  `Camera`; unsupported or absent components fail without structural changes.
- Added `EditorHierarchy` and editor hierarchy/inspector text panels: named
  entities, depth-first parent/child ordering from `Children`, parent depth, click
  selection, case-insensitive filtering with ancestor context, and `LocalTransform`
  details.
- Added `UiService::onClickDelegated` for rebuilding identified rows without
  reattaching click listeners, and form-control `value`/`setValue`.
- Added `EditorInspector` plus editable inspector position/rotation/scale fields
  with finite-number validation, normalized quaternion storage, and
  LocalTransform add/remove.
- Added `EditorCommandStack` with capped undo/redo history and wired transform
  apply/undo/redo buttons into `hobi_editor`. Structural/component edits now use
  scene snapshots for undo/redo; undo is paused while PIE is active.
- Routed editor window key/text events into RmlUi and added Ctrl+Z / Ctrl+Y
  undo/redo, Ctrl+D duplicate, Delete, F focus, F5 PIE, and Shift+F5/Esc stop
  shortcuts when a text field is not focused.
- Added `EditorViewportCamera` orbit/zoom/focus state and wired camera controls
  into `hobi_editor`; viewport picking remains pending.
- Added `EditorPieSession` snapshot PIE using SceneWriter/SceneLoader (requires
  Parcel) to clone the edit World into an independent play World.
- Scene serialization now emits entities in parent/child order so sibling order
  survives save/load and PIE snapshots.
- Added `EditorSceneSnapshot` and editor scene-file save/load through
  `--scene-file`, a path input, Save/Load buttons, Ctrl+S/Ctrl+O, and `--save-scene`.
- Added a right-side editor panel with a procedural cube preview; the demo
  Player `LocalTransform` is mirrored into the RenderScene object.
- Added editor viewport mouse orbit/wheel zoom and CPU AABB picking that syncs
  viewport selection back to the hierarchy/inspector. Hierarchy multi-select
  toggles rows into a selection set; Shift/Ctrl-click adds or removes items,
  Ctrl+A selects every visible row, and Delete/Duplicate apply to the set. The
  gizmo is centered on the selection and applies group translate/rotate/scale.
- Added `EditorEntityOps` and Add/Delete buttons using the CommandBuffer; root
  deletion is blocked, deleting a parent recursively removes its descendants, and
  structural edits stay outside the transform undo stack.
- Added a 20x20 unlit ground grid and a live entity/transform/script/draw stats line.
- Preview every `LocalTransform` entity as a RenderScene cube, highlight the
  selected entity with a distinct material, pick any preview object with the CPU
  camera ray, and drag world-axis X/Y/Z gizmo handles in move/rotate/scale modes
  selected with W/E/R, local/world space toggled with L, and Shift snapping.
- Run scripts in the PIE play World with `--script-class/--script-assembly`,
  render play-World transforms while active, and clear the managed World on Stop.
- Edit `Name`, `Layer`, and `Disabled` in the inspector with the same validation and
  CommandBuffer-backed component updates.
- Add, update, enable/disable, or remove a `Script` component from the inspector,
  with a clickable list of script types loaded by the script service.
- Duplicate entities with a shallow copy of `Name`, `LocalTransform`, `Layer`,
  `Disabled`, and `Script`, keeping the same parent.
- Reorder siblings with the hierarchy Up/Down controls. Drag hierarchy rows to
  reparent entities (or drop on empty hierarchy to detach);
  reparenting rejects cycles and keeps `Parent`/`Children` consistent.
- Added an editor Watch toggle/`--script-watch` that polls the script project,
  reloads the managed assembly, and refreshes script types/log output.
- Added `hobi_editor`, a minimal RmlUi editor shell with a script compile
  button, status line, and build output/error console. It uses the existing
  `hbn_editor` core and `hbn_ui`; viewport/PIE remain pending.
- Added the optional `hbn_editor` core: bounded, filtered `EditorConsole` and
  `ScriptBuildPanel` (compile button model, watch control, build output/error
  routing). The ImGui editor shell and viewport/PIE panels are still pending.
- Added `ScriptFileWatcher`/`ScriptHotReloadController`: polling source changes,
  rebuilding with `ScriptCompiler`, reloading the assembly, and exposing build
  output/errors for the future editor console. `hobi_new_game --script-watch`
  attaches it at BeginFrame.
- Added `ScriptCompiler` to run `dotnet build`, capture compiler output/exit
  code, and return the built assembly for reload. `hobi_new_game` exposes
  `--script-compile`/`--script-project`/`--script-output-dir`; the editor error
  panel remains part of M10.
- Added an end-to-end game script runtime: `hobi_new_game` can load a managed
  assembly from `--script-assembly`, create a scene `hbn::Script`, attach the
  update systems, and validate active instance count. Covered by
  `hbn.script.game_runtime`.
- `ScriptState.blob` now restores managed `State` when a script system rebuilds
  instances; values are injected after `OnCreate` and before the first update.
- Added managed `State` capture to native FlatBuffers `ScriptState.blob` after each
  ECS `UpdateOne`. Host callbacks export bool/int/float/string/Vec2/Vec3/Vec4/Entity values; restore
  from blob injects those values into managed `State` after `OnCreate`.
- Scene `hbn::Script` properties now seed managed `ScriptBehaviour.State` before
  `OnCreate` (bool/int/float/string/Vec2/Vec3/Vec4/Guid). Host callbacks expose
  property count/name/type/value without copying native objects into C#.
- Switched `ScriptUpdateSystem` to the existing scene `hbn::Script` authoring
  component (`className`, `language`, `enabled`) instead of a parallel runtime
  component. Runtime handles live in a system binding map keyed by entity;
  synthetic `HBN.AudioMetadata` and non-C# scripts are ignored.
- Added the first managed ECS API on `Hobi.Scripting.Entity`: `Exists`, queued
  `Destroy`, `TryGetTransform`/`SetTransform`, `Position`/`Rotation`/`Scale`, and
  `Debug.Log`. A main-thread host context binds the active `World` during
  `ScriptUpdateSystem::update`; entity destruction is queued through
  `CommandBuffer`. `hbn.script.*` covers transform reads/writes and deferred
  destruction from C#.
- Added native C# script PropertyBag (FlatBuffers-backed typed values) plus ECS
  `Script`/`ScriptState` components and `ScriptUpdateSystem`. The system creates
  instances by stable type id, calls per-instance Update/LateUpdate, skips disabled
  scripts, destroys handles when components/entities are removed, and reports
  missing types without crashing. `hbn.script.*` now covers PropertyBag roundtrip
  and ECS lifecycle behavior.
- Added asset load/unload stability coverage: 1000 load/release cycles per test
  run verify zero active handles and an empty Parcel leak report. `AssetService`
  now reuses released entry slots instead of growing its entry vector.
- Added `hbn.render.bench_composite_d3d11`: a 1920x1080, 1M-entity + 10-document
  RmlUi frame-budget benchmark with CPU/GPU median gates at 16.6ms.
- Added runtime Tracy gating via `HBN_TRACY`; TracyClient is delay-loaded on
  Windows so builds without a profiler do not start the client or grow memory.
- Extended `tools/soak.ps1` with asset-package and extra-argument support, and
  added `--no-audio` to the sample game for isolated process soak runs.
- System scheduling now reuses per-phase snapshot storage instead of allocating a
  vector on every frame phase.
- Fixed Parcel `OperationScheduler` retaining completed operations in its
  `scheduled_` set. A new operation allocated at the same address could be
  skipped and remain permanently loading during repeated asset reloads.
- Added the `hbn_ui` module with `UiService` (RmlUi 6.3): lifecycle, file/memory
  RML documents, visibility, dimensions/DPI, update, primary/fallback fonts,
  flat JSON localization with `data-l10n` application and missing-key fallback,
  and `UiInputEvent` routing for pointer/wheel/keyboard/text.
- Added Tracy profiling plumbing: a reusable `hbn_profile` interface target links the
  Tracy client and enables `TRACY_ENABLE` for app/world/asset/render/UI modules.
  `FrameLoop` names the main thread, emits `FrameMark` after present, and records
  frame/poll/input/world/present zones; `World`, `SystemScheduler`, `AssetService`,
  `RenderAssetRegistry`, `UiService`, `AssetScene`, and `RenderDevice` emit key
  zones for load and frame profiling. `AssetService::updateStats()` reports
  last/max service update milliseconds and update count; `AssetScene` also tracks
  total update milliseconds. The game log records both when the asset scene
  becomes ready. `hobi_new_game` accepts `--asset-budget-ms` and an optional
  `--max-scene-update-ms` gate; `hbn.integration.game_assets` enforces an 8 ms
  shared-host CI ceiling against the 2 ms reference budget.
- Added `hbn::render::UiRenderer`, an engine-side RmlUi render interface backed
  by `hbg_gfx`: geometry compilation, RGBA8 generated textures, scissor,
  premultiplied-to-straight alpha conversion, and a view-4095 UI pass submitted
  by `RenderDevice` after the 3D scene. `UiService::attachRenderDevice` wires
  the overlay; `hbn.ui.render_d3d11` asserts UI geometry reaches the GPU.
- Implemented RmlUi `LoadTexture` through the FileInterface and `bimg` decode:
  PNG/JPEG and other bimg-supported images are converted to RGBA8 and uploaded
  through `UiRenderer::createTextureFromEncoded`. The GPU smoke decodes a 2x2
  PNG and renders an `<img>` element.
- Added RmlUi `SetTransform` support: the 4x4 matrix is copied per geometry
  batch and applied to UI vertices before translation/scissor submission. The
  GPU smoke document applies a CSS transform to its panel.
- Extended the UI GPU smoke to ten simultaneous documents, configurable
  resolution/document/frame counts, warmup exclusion, median/p95 GPU timing,
  and an optional `--budget-ms` median budget check. The 1080p ten-document
  D3D11 run measures about 0.75–0.79 ms median against the 0.8 ms reference budget.
- Added checked-in RmlUi screenshot goldens for the ten-document smoke and the
  advanced effects document; the GPU smoke validates PNG signature/dimensions
  and compares decoded pixels with an optional tolerance.
- Added a screenshot golden tolerance runner for the UI smoke: `--golden-tolerance`
  sets the per-channel absolute delta (0–255), `--golden-max-diff-percent` sets
  the allowed percentage of differing pixels, and omitting both keeps byte-exact
  PNG comparison. The UI CTest uses a 2-channel / 0.1% threshold; PNG decoding is
  provided by bimg and failures report diff count, max delta, and first pixel.
- Added RmlUi layer and filter support in `UiRenderer`: full-screen RGBA8
  offscreen targets, premultiplied-alpha composition, present-view overlay,
  opacity/brightness/color-matrix/blur/drop-shadow filter compilation, stencil
  clip masks, shared D24S8 stencil buffers, `mask-image` mask filters, and
  `SaveLayerAsTexture` for box shadows. Layer content is rendered into full-size
  targets and clipped during layer composition. The UI smoke covers
  opacity layers plus a dedicated effects document; both compare against
  checked-in goldens. Filter shaders are rebuilt with
  `tools/compile-ui-filter-shaders.py` into the checked-in embedded header.
- Added basic `hbn` RmlUi data-model bindings through `UiService::bindData`,
  `setData`, and `data`; string expressions such as `{{ title }}` update after
  `DirtyVariable`. Unit tests cover bind, update, and missing-variable paths.
- Added `InputService::uiFrame()` and `InputUiFrame`: pointer position/buttons/
  wheel, keyboard virtual-key states, text input, and gamepad virtual navigation
  (arrows/Enter/Escape). `UiService::pollInput` routes the frame into RmlUi;
  `UiService::capturesPointer/Keyboard/Text` feeds back through
  `InputService::setUiCapture`, masking game Move/Jump/Fire while UI owns input.
  `hbn.input.smoke` verifies the W/D frame and capture masking; the UI unit
  suite covers frame routing and capture reporting.
- Added the `hbn_camera` module with the `CameraRig` component and
  `CameraService`. The service syncs rigs by `PersistentId`, drives CineRig
  priority selection and Cut/Linear/EaseInOut blends from LateUpdate, and outputs
  a `CameraFrame` with transform, lens, aspect, clear color, culling mask, and
  active camera ID and priority. Without CineRig it falls back to the
  highest-priority rig and applies Dutch consistently with CineRig's final
  orientation. `CameraRig` now supports one follow target and one look-at target
  with offsets and CineRig damping; `CameraTargetGroup` aggregates weighted members
  with Center/Average position and Manual/Average rotation modes. `CameraRig`
  can select `Follow`/`ThirdPersonFollow` bodies and `HardLookAt`/`ThirdPersonAim`
  aims with third-person offset, damping, arm, distance, and aim settings. The
  no-CineRig fallback solves entity follow/look-at directly and approximates the
  third-person body/aim modes without damping or collision. `CameraOcclusionQuery`
  drives CineRig's `Deoccluder` through `CameraRig` occlusion settings.
  `hbn.camera.*` covers switching, blending, lens/Dutch output, follow/look-at
  targets, target groups, third-person modes on both paths, deocclusion, removal,
  and reset.
- Added `scene::SceneOcclusionQuery`, a `CameraOcclusionQuery` backed by
  `Collider` components. It composes parent transforms and tests world-space
  AABBs for ray/sphere casts and bounds, honoring collider layer masks, triggers,
  and the ignore id. `CameraPipeline` installs it automatically so rigs with
  `occlusionEnabled` deocclude against scene colliders.
- Added `hbn::timeline::PrefabAssetSource`, a `TimelinePrefabSource` that loads a
  Parcel scene asset through `AssetService`, creates a prefab from its root (or a
  caller-selected subtree), instantiates it on demand, and destroys the full
  subtree. `SceneData::rootEntity()` and `Prefab::instantiate(..., outRoot)` make
  the asset-backed path usable directly.
- Added `hbn::timeline::CpuParticleTarget`, a deterministic CPU particle
  `TimelineParticleTarget` with emission rate, lifetime, speed, gravity, max
  particle count, looping, duration, and seeded snapshots.
- Added the `HBN.CameraTrack` Timeline custom track. Clips drive the bound
  entity's `LocalTransform` and `CameraRig` (position/rotation/lens/priority/
  clear color), emit `TimelineCameraEvent`s, and restore the original state when
  the clip exits.
- Added the `hbn_audio` module with an OpenAL `AudioService`: WAV and OGG
  Vorbis decoding to float PCM, clip/voice handles, listener/3D source setup,
  loop/pitch/gain,
  AssetService loading, clip/file/memory/asset incremental queue streaming
  (WAV/OGG) with a bounded background `StreamDecoder` for file/memory/asset
  chunks, and
  `TimelineAudioEvent` consumption. Master/Music/Sfx/Voice bus gains,
  per-bus EFX reverb presets/crossfades, per-bus low-pass filters, listener AABB
  environment reverb zones on an additive EFX send, `AudioReverbZone` ECS
  publishing, HRTF device
  requests/capability reporting, and per-voice position/spatial updates are
  available, and
  `AudioSystem` drives ECS `AudioSource`/`AudioListener` with hierarchy
  transforms, clip GUID resolution, `playOnAwake`, and a priority/distance-sorted
  virtual voice queue and low-priority voice preemption when the voice cap is
  reached. The game loop now initializes and updates both services. Without an
  audio device the service keeps logical voices for headless tests. Per-voice
  occlusion (`AudioOcclusionSettings`, `AudioService::setVoiceOcclusion`) adds
  gain and a per-voice low-pass filter combined with bus low-pass; ECS
  `AudioSource` exposes occlusion targets and `AudioSystem::setOcclusionResolver`
  maps a caller-provided 0..1 query (for example a collider raycast) to those
  settings. Parcel scenes now use native `AudioSourceMixComponent` for source
  bus/priority/occlusion and `AudioReverbZoneComponent` for reverb zones; the old
  `HBN.Audio.*` Script properties remain a load-only fallback. The game loop
  installs a `SceneOcclusionQuery` resolver, and the scene writer groups component
  chunks by type so multiple Script components can round-trip.
- Added `AssetService::openRaw()` / `RawAssetReader` and Parcel
  `ResourcePackage::OpenRawFile()`. Archive raw assets are read by logical bundle
  ranges without creating a Provider or copying the full payload; non-archive raw
  assets materialize once. `AudioService::playAssetStream()` now reads WAV data
  chunks from package ranges and keeps OGG as a full-materialization fallback.
  `hbn.asset.audio streams WAV from packaged archive ranges` covers the end-to-end
  range stream.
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
  destroyed; an empty pool can fall back to a caller-provided
  `TimelinePrefabSource` registered with `registerPrefabSource()`. Particle
  Control drives a caller-provided `TimelineParticleTarget` through
  `registerParticleTarget()` with TimelineCpp's incremental
  simulate/stop/seed semantics.
  `hbn.timeline.*` covers marker frames, seek suppression, pause/speed,
  activation cleanup, control hierarchy time, nested directors, prefab pooling,
  runtime prefab sources, particle adapters, and animation playback.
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
- Guarded the hierarchy-ordering helper in `SceneWriter` so builds without
  Parcel compile instead of referencing the Parcel-only `EntityEntry` type.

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
