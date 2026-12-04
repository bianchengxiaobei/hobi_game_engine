# Changelog

All notable changes to hobi_new are documented here. The format follows
Keep a Changelog, and the project uses semantic versioning.

## [Unreleased]

### Added

- P2 rendering modernization starts with RM-100/110/120: both bgfx renderers persist Vulkan pipeline caches through `BgfxCallback` with validated/atomic files, D3D11 reports startup `warmupMs`, and `RenderDevice` exposes `psoCacheStats()`/`clearPsoCache()`/`setPsoCacheEnabled()` plus `r.pso.*` CVars. Cold/warm/truncated/versioned cache and D3D11 no-op are covered by `hbn.render.pso_*`.
- P2 secondary motion baseline: `hbn_secondary` adds SpringBone chains,
  Jolt SoftBody cloth/soft-body simulation, `.hbncloth` loading/validation,
  scene/Prefab/deferred/cell round-trips, and a backend-neutral
  `DynamicMeshSink` used by both ecs-graphics and hdrp-bgfx. Session presents
  interpolated soft-body states and exposes `RuntimeStats`; packager validates
  cloth sidecars. ECS and HDRP flag/cape plus real-Jolt cloth goldens cover
  D3D11/Vulkan where applicable. v1 intentionally omits Editor Inspector and
  C# secondary APIs; session now forwards source MeshRenderer material GUIDs
  and cast/receive shadow flags to dynamic meshes; shader material binding,
  dynamic shadows, and motion vectors remain follow-up work.
- `hbn_destruction` P2 covers DES-010..100: optional module,
  `Destructible`/`DestructibleState`/`DamageEvent`, POD `FractureProvider`
  request/chunk/mesh-update interfaces, `.hbnfracture` v1 parsing/validation/
  cache, and `DestructionSystem` cover flow that creates debris entities and
  hides the intact object through `CommandBuffer`. Debris get dynamic rigid
  bodies, convex-hull or box colliders, and first-step impulses. Character
  destruction activates Ragdoll, removes AnimationPlayer/CharacterController,
  preserves skinning, and detaches validated non-skinned parts with world
  transforms, bodies, colliders, and impulses. Destructible metadata now
  round-trips through Scene/Prefab/deferred/cell paths, `.hbnfracture` assets
  are validated by the packager, and a 32-chunk fracture benchmark is wired
  into `secondary`; `PrebakedFractureProvider` resolves and caches `.hbnfracture`
  RawFiles by GUID. Destruction render goldens remain pending external renderer
  recovery.
- `hbn::log` supports multiple removable sinks, and
  `hbn::diagnostics::CvarRegistry` provides typed runtime CVars with
  validation, reset, and change listeners.
- `hbn::diagnostics::ConsoleService` provides thread-safe command execution,
  history, bounded output entries, prefix completion, and worker-log capture.
- `hobi_cli` supports `--audit-log=<path>` JSONL records (UTC time, command,
  argv/options, result, duration, cwd), and `project doctor` reports dotnet,
  nethost, packager, renderer, Parcel importer, and shader tool diagnostics.
  Toolchain loading rejects unknown renderers and half-configured scripting
  runtimes; `tools/hobi.ps1` validates `HOBI_CLI` before execution.
- CLI-014 completes the editor command component codecs for `PrefabSource`,
  `AudioListener`/`AudioReverbZone` and the extended `AudioSource`, animation
  players/layers/BlendTree/LOD/rig/IK/MorphWeights, NavAgent/NavMeshVolume/
  BehaviorTreeAgent, TimelinePlayerConfig, VideoPlayer, and the full VfxEmitter
  field set. `component.schema` lists every supported field, and extended
  round-trip and range tests cover the new codecs.
- CLI-015/016/017/018 complete the hardening lane: `run --input-trace` writes
  per-frame JSONL action snapshots (10000-line cap), `package run` forwards
  input plan/report/trace/strict-plan to the packaged game, `hbn.cli.scale`
  guards 1000 entity/Script command creation, `project new --template`
  supports `game`/`minimal` with recursive `recipes/` copying, and CI adds a
  daily/manual Windows `-Mode cli` lane.
- Editor Console now runs JSON editor commands with history, completion, filter,
  dry-run, and colored output; write commands push scene-snapshot Undo entries
  and are rejected while PIE is active. `Run batch` accepts JSONL
  `{"cmd","args"}` commands, reports failing line numbers, and supports
  continue-on-error and dry-run; each successful write remains an Undo step.
- Game window builds now provide an ImGui console (`~`/`Esc`, colored entries,
  input bridge, and UI capture to block gameplay input); repeatable
  `--console-exec` commands run on the main thread and work in headless mode.
- First-batch CVars (`r.shadows`, `r.gpu_deformation`, `r.debug_view`,
  `time.scale`, `time.paused`, `profile.enabled`, `debugdraw.enabled`,
  `debugdraw.depth_test`, `gpu.markers`, `console.enabled`) are registered in
  game and editor, exposed through `cvar.list/get/set/reset` and
  `time.scale`/`time.paused` console commands, and applied through listeners.
- `RenderDevice` now exposes RenderDoc GPU capture status and single-frame or
  multi-frame requests through a dynamically loaded `renderdoc.dll`; the
  editor Profiler button, `Tools -> Capture GPU frame` (`Ctrl+F11`), and the
  game/editor `gpu.capture` console command use it. Missing RenderDoc disables
  the UI and returns an explicit error.
- Engine GPU markers are gated by the `gpu.markers` CVar and emitted for
  DebugDraw, UI, and the UI present view through the shared private marker
  helper; RenderGraph passes continue to emit their names when bgfx debug
  annotations are enabled in the capture build.
- HDRP D3D11 debug draw now has a pixel golden
  (`hbn.render.hdrp_debug_draw_d3d11`) covering depth-tested and overlay lines,
  with the existing HDRP smoke golden unchanged.
- `tools/run-tests.ps1 -Mode debugtools` runs only the capture, GPU marker,
  CVar/Console, Profiler model, and `hbn_min` smoke targets on the CPU lane
  without configuring the renderer or running render smoke tests.
- `AssetScene` now converts Parcel `AnimationClipAsset` clips to BoneLocal
  clips at scene activation, remaps channels to each `SkinBinding` joint order,
  and transfers root-player clips to skinned entities. Actual GLB validation
  reads 13 animators with `motion=12.7853` and renders a D3D12 screenshot.
- C# `Physics2D.SetJointMotor`/`SetJointLimits` can tune runtime 2D joint
  motors and limits without recreating the joint.
- C# `Physics2D.RaycastAll` collects multiple 2D ray hits into a caller-owned
  array without adding host ABI surface.
- `hbn_packager` copies and validates built language packs and an optional
  base `l10n.json`, regenerates `languages.json`, and writes `package.json`
  locale metadata; `release.ps1` accepts `-BaseL10n`, prebuilt packs, or builds
  them from `localization/`.
- `LocalizationRuntime` automatically mounts preinstalled language packs and
  loads their `l10n.json` tables; newly installed packs load translations
  before activation and keep the previous locale on table errors.
- `RuntimeSession` installs localization for scene runs, loads the package
  default table and installed packs, exposes locale switching/localization
  stats, and `hobi_new_game --scene` accepts `--language`,
  `--language-settings`, `--languages-root`, and `--default-locale`.
  When no default locale is configured, it reads `locale.default` from the
  packaged `package.json` before falling back to `zh-Hans`.
- Packaged `run.bat` now forwards the package default locale, `languages/`,
  and `language-settings.ini`, so packaged games use the packaged default and
  persist locale changes.
- `hobi_cli package run` and `package build --run` forward `--language`,
  `--default-locale`, `--language-settings`, and `--languages-root`.
- `hobi_cli package verify` validates `locale.default`, `l10n.json`, and staged
  language pack manifests including `files.json` path/size/SHA-256, reporting
  `defaultLocale/languagePacks/languageFiles/localizationValid`.
- `hbn.cli.package` now exercises `package build --base-l10n --languages
  --default-locale` and verifies the staged base table, language pack, and
  localization metadata.
- `hobi_cli release` accepts and forwards language-pack, base `l10n.json`, and
  locale options; `release.json` records localization metadata and
  `hbn.cli.release` verifies the localized package and zip.
- Native/C# `Physics2D.OverlapCircle` queries overlapping 2D bodies with layer
  masks, ignore handles, and a caller-owned result buffer. Host ABI is now v11.
- Sprite physics contours can now be simplified through
  `simplifySpritePhysicsShape` and the Sprite Editor “Simplify physics” action,
  removing duplicate/collinear points and enforcing a point budget before
  re-triangulation.
- `tools/sprite_shape_decomposer.py` accepts `physicsShapes` and
  `sprites` + `--sprite-id`, validating/decomposing every contour into a
  per-shape `shapes[]` report while preserving the single-shape output; it now
  also reports cross-contour overlaps for multi-shape sprites.
- `hbn::editor::EditorHlodBakePanel` builds and runs
  `hbn_world_bake --partition` on a worker thread, publishes success/failure,
  entity/cell counts and manifest paths, and is exposed from the editor World
  tab with grid, cell size, HLOD mesh dir, and progress controls.
- `hbn::streaming::HlodAssetProvider` owns manifest HLOD sidecars with
  local/packaged loading, per-update radius eviction/reload, resident-byte
  stats, and shutdown/reinitialize lifecycle; `WorldRuntime` now routes
  `hlodAssets()` and proxy selection through it.
- `hbn_water` adds `.hbnwater` schema 1, local/AssetService loading,
  terrain-clipped world-space surface meshes, shallow/deep shore textures, and
  procedural transparent materials. `WaterCellContentProvider` and
  `WaterRuntime` wire water volumes to streaming cell activation/unload, and the
  session/game runtimes initialize them from `cell.water` sidecars.
- World manifests gain `settings.water`; `WaterRuntime` loads the referenced
  settings-only `.hbnwater` once and uses its fields as defaults for cell water
  sidecars (cell settings and explicit volume fields still win).
- Water surface textures register as `TextureUsage::Water`; `WaterSystem::update`
  drives per-cell/per-distance mip residency from the camera, and the runtime
  updates it after streaming activation.
- Vegetation species material textures are discovered through
  `RenderAssetRegistry::materialTextures`, retagged as `TextureUsage::Vegetation`,
  and mip-resident by the nearest visible chunk's distance and cell.
- `hbn::editor::EditorWaterPanel` loads/saves `.hbnwater` sidecars and edits
  volume names, center/extents, surface/depth, shallow/deep colors, flow, foam,
  reflection/refraction, and render layer from the editor World tab; the
  viewport draws water volume proxies with a selected depth line and name,
  supports Alt+drag volume movement, Ctrl+drag volume creation on the terrain
  surface (y=0 fallback), and can snap the surface to terrain.
- Terrain Tier 2 adds a backend-neutral `TerrainSplatSink` with four tiled
  RGBA8 albedo/normal layers and a per-chunk weight map, drawn through new
  external terrain-splat passes in ecs-graphics and hdrp-bgfx. D3D11/Vulkan
  smoke uses `tests/golden/hbn_terrain_splat_d3d11.png`; scene lighting
  integration remains follow-up work.
- `hbn::terrain::TerrainEditor` adds raise/lower/smooth/flatten/slope height
  brushes and RGBA8 splat painting with per-stroke region snapshots, bounded
  undo/redo, raw R16/R32 payload save, and `applyTo(TerrainService)`. The
  editor World tab exposes brush settings, paint/undo/save, and a viewport
  ground-plane brush preview.
- `.spritesheet` v8 adds `physicsShapes` for disconnected alpha contours;
  Parcel `SpriteAsset` v6 and importer v6 preserve the multi-contour set.
  `buildSpriteCollisionMesh` triangulates each contour into one `MeshCollision`
  without sharing vertices across contours, and `Physics2DWorld` keeps them as
  independent convex fixtures. The Sprite Editor can generate all alpha
  components at once.

### Fixed

- Runtime `Joint2D` length, limit, motor, and spring edits now update the
  existing Box2D joint and wake both bodies instead of rebuilding the joint.
- `RigidBody2D.continuous` now maps to Box2D's bullet flag, with native
  `Physics2DWorld::isContinuous`, Inspector, scene/Prefab, and C# component
  support. Existing runtime bodies switch the flag in place.
- `Physics2DWorld::setContinuousCollision`/`continuousCollision` toggle the
  global Box2D continuous solver at runtime; the editor View menu exposes the
  option, PIE applies the selected state when it starts, and
  `Physics2D.SetContinuousCollision`/`ContinuousCollision` expose it to C#.
- `Physics2DWorld::setGravity`/`gravity` update and query the Box2D world
  gravity at runtime; C# exposes `Physics2D.SetGravity`.
- `Physics2DWorld::debugShapes()` exposes world-space runtime fixture geometry,
  and PIE draws collider outlines when View → 2D physics gizmos is enabled.
  Edit mode now draws the same gizmos for Box/Circle/Capsule/Polygon/Edge
  `Collider2D` components.
- Runtime `RigidBody2D.motionType` changes now switch the existing Box2D body
  type in place instead of recreating it, preserving linear/angular velocity
  and attached joints.
- Runtime `WheeledVehicle2D` component edits now rebuild the assembled wheel
  joints, so motor speed, suspension, limits, and per-wheel settings apply
  without recreating the entity or physics world.
- Sprite skin bind matrices and CPU collision sampling now apply `flipX`/
  `flipY` around the sprite pivot, so skinned geometry and collision stay
  aligned with the unskinned flipped sprite.
- Writable sandbox result shared memory now carries a low mandatory label so
  restricted low-integrity child hosts can write back component snapshots.
- Sandbox host sessions now treat child pipe EOF as a read failure instead of
  spinning, and `SandboxPluginRuntime` destroys plugin-owned entities on
  stop/terminate/attach failure even when plugin detach throws.
- `SandboxPluginRuntime::restart()` can now recover after a child crash instead
  of failing because the stop path already terminated the failed host. Added
  bounded `autoRestartAttempts` for transparent recovery from `beginFrame`
  crashes, with `restartCount()` reporting consumed attempts.
- C# Tools input/checkbox/vec3 values are now initialized once and preserve
  in-progress edits; panel/mutation refreshes clear the model cache so the next
  C# frame reloads the selected entity's current values.
- Renamed a shadowed local in `src/asset/render_assets.cpp` so `/W4`
  warnings-as-errors builds pass.
- Fixed the vegetation density brush hardness direction: `hardness = 1` now
  produces a hard edge and `hardness = 0` a soft falloff, matching the public
  comment and the viewport brush UI.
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
- `anim_converter_core` now uses the engine MSVC runtime (MD/MDd), fixing
  `hbn_anim_retarget` link failures caused by AnimancerCpp's static-runtime
  default.

### Added

- P2 rendering modernization starts with RM-100/110/120: both bgfx renderers persist Vulkan pipeline caches through `BgfxCallback` with validated/atomic files, D3D11 reports startup `warmupMs`, and `RenderDevice` exposes `psoCacheStats()`/`clearPsoCache()`/`setPsoCacheEnabled()` plus `r.pso.*` CVars. Cold/warm/truncated/versioned cache and D3D11 no-op are covered by `hbn.render.pso_*`.
- Runtime `RigidBody2D` mass/gravity/damping/fixedRotation changes now update the
  existing Box2D body in place, preserving linear/angular velocity and joints.
- 2D physics now exposes torque, angular impulse, angular velocity set/read, and
  world-point force/impulse overloads, with matching C# `Physics2D.AddTorque`/
  `AddAngularImpulse`/`SetAngularVelocity`/`TryGetAngularVelocity`/
  `AddForceAtPosition`/`AddImpulseAtPosition` through appended host callbacks.
- Sprite skin animation now drives `MeshCollision` through the same CPU lattice
  used for rendering; `SpriteResolveSystem` keeps the rest topology while
  `Physics2DWorld` rebuilds the fixture in place and preserves body velocity.
- Added a formal humanoid asset smoke path: `hbn_sample_pack --humanoid`
  produces Parcel Texture/Material/Mesh/RawFile animation and a SceneAsset;
  `hobi_new_game` loads them through `AssetService`, `SceneLoader`, and
  `AnimatorSystem`, renders scene entities through `EcsBridge`, and exposes
  `--scene-asset` for Parcel SceneAsset packages. Added
  `hbn.asset.humanoid_pack_create`,
  `hbn.integration.game_humanoid_assets`, and
  `game_humanoid_render/pixels` coverage.
- Added adaptive epsilon retry to `hbn_anim_compress`: verification overshoot
  retries at 0.9x epsilon (up to four attempts); the original Take001 clip now
  passes the default 0.001 epsilon and reports requested/effective epsilon and
  attempt count. `--no-adaptive-epsilon` restores the previous single attempt.
- Added V3 sandbox integration: `SandboxPluginRuntime` composes the child host,
  World applier, snapshots, and `SandboxAssetBridge`; game/editor accept
  `--sandbox-plugin=`, `--sandbox-asset-root=`, `--sandbox-appcontainer`,
  `--sandbox-network=`, and `--sandbox-host=`, and copy `hbn_plugin_host.exe`
  next to the application. Added `hbn_slow_plugin` game/editor sandbox smokes.
- Added `SandboxAssetBridge` for `LoadAsset`/`ReleaseAsset`/
  `RegisterAssetType`, enforcing UTF-8 locations, quotas, ownership, and
  backend resolved paths under allowed asset roots.
- Added sandbox plugin-root allowlists: `SandboxPluginRuntimeConfig` validates
  canonical plugin roots before launch, the host accepts repeated
  `--plugin-root` arguments, and game/editor expose `--sandbox-plugin-root=`.
  Child host and runtime both reject plugin DLLs outside the configured roots.
- Added a deterministic sandbox protocol fuzz corpus covering IPC
  frame/stream decoding, command decoding, and component snapshots with random
  and bit-flipped inputs; decoder size/consumed-bounds invariants are checked.
- Added `hbn_unauthorized_plugin`, a real child-host fixture that attempts
  unauthorized entity/component add/get/remove/destroy/release operations and an
  asset load outside allowed roots; it also exercises the authorized entity
  lifecycle and requires the sandbox to reject every unauthorized operation.
- Added `SandboxPluginRuntimeConfig::logSink` to forward child attach/frame log
  events to the host; error/fatal logs also update `lastError()`. Game and editor
  now print sandbox logs through `HBN_LOG_*` and `stderr` respectively.
- Wired editor plugin-panel load/unload/reload/setEnabled actions to sandbox
  runtimes by plugin name or path, using `stop()` and `restart()`.
- Added the host's allowed plugin roots to the DLL search path so sandboxed
  plugins can load dependency DLLs from explicitly allowed directories; added a
  real dependency-DLL fixture and runtime test.
- Host component registration now rejects malformed descriptors (oversized
  components, invalid alignment, or too many types). Asset-type and system
  registration likewise validate their descriptor sizes and system count.
- Added `SandboxPluginRuntimeConfig::expectedPluginSha256`; the runtime verifies
  plugin file content before launch and rejects malformed or mismatched hashes.
- Added AppContainer network capability allowlisting
  (`internetClient`/`internetClientServer`/`privateNetworkClientServer`) and
  verified capability SID injection into the child token.
- Added `asset import` (AIP-070): `hbn_asset_import::runImport` maps the full
  Parcel `ImportOptions` (source/output/db/target/jobs/force/dry-run, shader
  manifest/build, repeated `--source-file`) and exposes JSON reports through
  `hobi_cli asset import`. Explicit-source imports preserve unrelated ImportDB
  records; dry-run writes no metadata/output. Added
  `hbn.asset_import.asset import ...` tests, `hbn.cli.asset_import`, and extended
  `hbn.cli.smoke`.
- Added ASSET-002 `asset pack/verify/sync` (AIP-070): `hbn_asset_import::runPack`
  loads project/pack configs with cooked/output/package/version/target/compression/
  block-size/jobs/clean/verify-output overrides, `runVerify` validates
  manifest/bundles/catalog/hashes, and `runSync` sequences import -> pack ->
  verify. `hobi_cli` exposes all three commands with structured PackReport/verify
  JSON. Added `hbn.asset_import.asset pack ...` tests and `hbn.cli.asset_pack`.
- Completed ASSET-003: `project new` now copies `Assets/Models/template_cube.gltf`,
  imports it through `hbn_asset_import::runImport`, reads the resulting mesh/material
  GUIDs from `.parcelmeta`, and packs via `runPack`. The generated `pack.json`
  contains the real collector config; non-Parcel builds keep the programmatic asset
  fallback. CLI smoke now asserts source metadata, `import.db`, cooked mesh, and
  package output.
- Completed PKG-001: `hbn_packager --scene` copies the startup scene to
  `scenes/<filename>`, writes `scene` into `package.json`, and wires
  `--scene=%~dp0scenes\<filename>` into `run.bat`. `--report-json` writes a
  structured success/failure report with package metadata, scene/input/world/
  scripts, package-relative files, `exitCode`, and `error`. Added
  `hbn.packager.scene_report`.
- Completed CLI-011: `hobi_cli package build` runs script build, asset
  sync/pack/verify, `hbn_packager`, and static package validation, returning
  manifest hash and package files. `package verify` checks package.json,
  assets/runtime/scene/input/world and script paths; `package run` invokes
  `run.bat` with headless/frames/screenshot/report options and validates the
  process, screenshot, and run report. Added `hbn.cli.package`.
- Completed CLI-012: `hobi_cli release` runs project validation, script build,
  asset sync, packager, package validation, and a 60-frame smoke run into a
  versioned release directory. It writes `release.json` with stages,
  engine/project/package versions, optional git commit, per-file SHA-256,
  manifest/screenshot/zip hashes, writes a package-only zip with `--zip`, and
  preserves the manifest with an explicit failing stage. Added
  `hbn.cli.release`.
- Completed EDITOR-001: `hobi_editor --project <dir|hobi.project.json>` (and
  `--project=...`) resolves project directories, loads scene/Assets/package
  output/script paths, applies toolchain packager/game and scripting defaults,
  and displays the project/scene in the window title. Editor builds now emit an
  adjacent `hobi_toolchain.json`; startup logs project/toolchain/scene load
  status. Added `hbn.editor.project` plus directory-load coverage for
  `ProjectConfig`.
- Added P2c default game scene runtime: `hobi_new_game --scene` now uses
  `RuntimeSession` without requiring `--scene-runtime`; the flag remains as a
  compatibility alias. Windowed scene runs render through the session and can
  capture `--screenshot` without `--render`. Advanced tech-demo options
  (`--scene-asset`, `--vfx-effect`, streaming worlds, `--expect-scene`,
  animation sample checks, `--script-class`/compile/watch, plugins/sandbox, and
  asset budgets) still select the legacy path, and explicit `--scene-runtime`
  rejects mixing with them. `hbn.integration.game_scene_runtime` now covers the
  default source/package paths and the alias.
- Added SESSION-006 editor PIE runtime migration: `EditorPieSession` now attaches
  `hbn_session::RuntimeSystems` to the play World, reusing the editor
  `ScriptService`, stepping physics/2D physics/animation/audio/timeline/UI via
  `World::runFrame`, and detaching before the play World is destroyed. Added
  `hbn.editor.editor pie can start and stop ten times` coverage. `RuntimeSystems`
  gained `attachWithScripts`, physics/2D/script accessors, optional Box2D stepping,
  `enableRender`, and a `physics2DBodies` stat.
- Added SESSION-005 scene runtime to `hobi_new_game`: `--scene-runtime` runs
  `.hbnscene` files through `RuntimeSession`, supports source and package-root
  relative scenes, scene `Script` components, `--script-expect-instances`, and
  `--report-json` with runtime/scripts/render/features/errors. The legacy
  `--script-class` path remains until P2c. Added
  `hbn.integration.game_scene_runtime` coverage for both scene locations and
  copied the Box2D runtime DLL next to the game executable.
- Added SESSION-004 optional runtime services: `hbn_session` now initializes
  audio/timeline/UI/VFX/nav/AI/streaming when compiled and configured, reports
  active features and service counts in `run.json`, and degrades optional
  systems without failing the session. TimelineCpp/RmlUI-unavailable builds
  leave the corresponding feature off.
- Added CLI-010 demo coverage: `project new` now emits `plans/main.jsonl`, and
  `hbn.cli.demo.setup` runs project → batch → script build → headless run while
  `hbn.cli.demo` captures a windowed screenshot and `hbn.cli.demo.check` validates
  the run report and rendered pixels.
- `AssetService` now mounts multiple Parcel packages: base + language packs,
  active-pack address/GUID override, base fallback, `findByGuid` current/base/
  same-address fallback, and safe unmount that rejects live handles/readers.
  Added language-pack asset coverage for mount/override/fallback/unmount.
- Added installed language-pack scanning: validates `locale.json`, `l10n.json`
  and `manifest.bytes`, reports invalid packs, applies user-data overrides, and
  returns mount-ready descriptors for direct package switching.
- Added `UiService::attachAssetService`; `UiFileInterface` now reads relative UI
  files through `AssetService::openRaw` with range seeks and falls back to the
  configured filesystem root. Covered by a packaged raw RML document test.
- Added `UiService::reloadDocuments`: keeps document handles, reloads path and
  memory documents, releases RmlUi texture/geometry and style/template caches so
  images come from the active language pack, reapplies localization, clears
  runtime listeners, and invokes `UiConfig::onLocaleChanged`. Added
  `UiConfig::fonts`, `loadFonts`/`loadedFonts` for preloaded language-pack font
  faces; covered by filesystem and active-language-pack reload tests.
- Added `hbn_lang_pack` (optional `HBN_BUILD_LANG_PACK` host tool): builds a
  language Parcel package from the base manifest and
  `localization/resources.json`, preserving base address/GUID/type for Raw,
  Text, and Texture assets. Texture imports are remapped from Parcel's canonical
  texture GUID to the base GUID; output is atomically staged and verified.
  Covered by `hbn.lang_pack.*` tests for parity, force replacement, and missing
  sources. LANGPACK-002 adds `locale.json`, sorted `l10n.json`, recursive
  `files.json` with SHA-256, and an aggregate `<output>/../languages.json`;
  `catalog.json` supplies name/fallback/fonts with CLI overrides, and invalid or
  missing explicit translation tables fail before publishing.
- Added TEST-002 coverage: `hbn_lang_pack` builds a language package for a UI
  fixture, then the UI file interface reads the same raw image address from the
  base package, active language pack, and base package again.
- Added AUDIO-001 language-pack support: `AudioSystem::clearClipCache` and
  `handleLocaleChanged` stop voices, unload system-resolved clips, and keep
  existing `AudioSource` slots from auto-restarting. Added an asset-backed test
  that switches a localized WAV from base to `en` and back.
- Added TIMELINE-001 localized Timeline loading: `TimelineService` resolves the
  active language-pack Timeline by base GUID, preserves each player's time/state
  across reloads, reports track/event and audio-duration differences, supports
  strict mismatch rejection, and falls back to the base Timeline when a pack has
  no localized override. Added an asset-backed integration test.
- Added RUNTIME-001 `hbn::app::LocalizationRuntime`: locale switches pause input,
  audio, and Timeline, activate the mounted pack, update localization, reload
  UI/Timeline, fire the locale callback, and resume; UI/Timeline failures restore
  the previous pack/locale and reload the old state. Added an asset-backed test.
- Marked TEST-003 acceptance complete: the AUDIO-001, TIMELINE-001, and
  RUNTIME-001 asset-backed tests cover localized audio, Timeline time restoration,
  and failed-switch rollback.
- Added INSTALL-001 language pack installation: `asset::installLanguagePack*`
  validates `files.json` sizes/SHA-256, rejects unsafe/executable paths, retries
  and cancels downloads, stages into `.installing-*`, and atomically replaces
  `<languagesRoot>/<tag>` with rollback. URL installs use Parcel WinHTTP on
  Windows; local directory and injected-fetcher paths are covered by tests.
- Added INSTALL-002 automatic locale installation: `LocalizationRuntime` can be
  configured with a `LanguagePackInstallSource` (custom installer or remote
  `{locale}` base URL); switching to a missing locale installs/mounts it and
  continues the switch, with old-locale preservation on install failure.
- Fixed `hbn_lang_pack` writing `files.json` before staging cleanup, which could
  list transient `cooked/` files instead of the published assets.
- Added EDITOR-004 Resources tab: `LocalizationProject` loads/saves/validates
  `resources.json` and builds a copyable `hbn_lang_pack` command; the editor tab
  shows resource status, preview hooks, and runs the build through a process
  runner with output in the editor console.
- Added an FFmpeg license guard: `tools/verify-ffmpeg-license.ps1` rejects
  GPL/nonfree `HBN_FFMPEG_ROOT` builds in `tools/release.ps1`, and CMake warns
  when local development uses one. Corrected the FFmpeg notices to require an
  LGPL release build. Verified `build/ffmpeg-lgpl` (vcpkg FFmpeg 9.0.2 source)
  through video tests, game/editor smoke and release rehearsal.
- Added `tools/check_l10n_coverage.py` to verify every static editor `tr()`/`trId()`
  literal exists in `editor/l10n/zh-Hans.json`, including adjacent multi-line strings,
  escapes/raw literals, status prefixes and dynamic-call skipping. Covered by tool
  self-tests and `hbn.contract.l10n_coverage` in CI and `-Mode l10n`.
- Added the `hbn_vegetation` first slice: `.hbnveg` schema 1 parse/serialize,
  R8/RGBA8 alpha density decoding and bilinear sampling, deterministic
  jittered-grid placement keyed by cell/layer/species/seed, slope/height
  filtering, 32 m chunk bucketing and an instance budget. New
  `hbn.vegetation.*` tests cover determinism, filtering, budgets and chunk
  assignment.
- Added `VegetationChunkRenderSystem`: merged prototype meshes per chunk/LOD,
  transform baking, distance LOD with hysteresis, per-update mesh build budgets,
  `Disabled` distance culling, and `RenderAssetRegistry`/`MeshRenderer` wiring
  through the world command buffer. Tests cover mesh merging, LOD strides,
  LOD switching, culling, removal and build budgets.
- Vegetation chunks now group instances by prototype material, with empty material
  falling back to the render-system default. Each group owns its mesh GUID and
  MeshRenderer entity; tests cover two-material group splitting.
- Added opt-in Tier 2 vegetation rendering: `VegetationRenderConfig::instancing`
  creates one ECS entity per retained instance with shared prototype LOD meshes
  so the ECS renderer can batch GPU instances; `lodFadeSeconds` writes the
  renderer-neutral `RenderLodFade` component, mirrored by `EcsBridge` to
  `unity_LODFade` dithering for both merged and instanced paths. The instanced
  path selects LOD per instance from its camera distance and the species
  `lodDistances` (falling back to the render config) and applies deterministic
  CPU wind sway scaled by the species `wind.strength`/`wind.speed`. Unit tests
  cover prototype LOD decimation, per-instance LOD, entity creation, wind, fade
  values and the 100k instance budget.
  `--instanced` vegetation smoke passes on ecs-graphics D3D11 and Vulkan; Vulkan
  also reuses the ECS vegetation golden. Shader wind remains pending a
  dual-backend custom shader.
- Added `RenderAssetRegistry::copyMesh` and
  `hbn_vegetation::buildVegetationPrototypes`: vegetation species mesh GUIDs
  resolve against registered meshes and copy CPU vertex/index data into
  prototypes. Tests cover successful resolution plus missing/invalid GUIDs.
- Added `hbn_vegetation::loadVegetation`: descriptor + per-layer R8/RGBA8 density
  payload loading from memory, files relative to the descriptor, or AssetService
  package addresses. Tests cover in-memory and file loading.
- Added `VegetationAsyncLoader`: request/poll/release for descriptors and density
  payloads on top of AssetService, with cancellation and package tests.
- Added `VegetationCellContentProvider`: mirrors `cell.vegetation` async loads onto
  `StreamingService` content-provider hooks and hands ready/deactivating data to
  callbacks. Tests cover registration, ready delivery and unload.
- Added `TerrainHeightSampler` and `loadTerrainHeightChunk`: configured terrain
  chunks are queried by world XZ, and local/packaged `.hbnterrain` files are loaded
  from world manifest terrain references. Session, game and editor PIE now pass the
  sampler into the vegetation runtime instead of the flat zero-height callback.
- Added `VegetationCellRenderer`: ready cell data is placed from partition bounds and a
  height sampler, species prototypes get globally remapped layer indices, chunks are
  registered/removed with the cell lifecycle, and tests cover generated rendering.
- Added `VegetationPrototypeLoader` and `VegetationRuntime`: species mesh/material
  GUIDs are loaded asynchronously and registered before placing a cell; the runtime
  composes the async loader, streaming provider, prototype loader, chunk renderer
  and render system for session, game and editor PIE.
- Vegetation chunks now use a nearest-first global instance budget, stable
  reload keys and reusable layer-base ranges; optional `gameplay` species settings
  create standalone static `RigidBody`/`Collider` entities while visual instances
  stay in merged chunks.
- Added `VegetationDensityEditor` with soft/erase brushes, statistics, Undo/Redo
  and raw density payload save. The World tab exposes normalized-coordinate painting
  and viewport painting: left-drag maps the ground-plane hit through a configurable
  world origin/extent, draws a brush cursor, and supports erase mode.
- Added `hbn_vegetation_render_smoke`: two material groups across adjacent chunks,
  near LOD0 and far LOD1, cell-boundary background checks, and ecs-graphics D3D11 /
  hdrp-bgfx D3D11 goldens for the vegetation render path.
- Added the editor Localization tab and `LocalizationProject`: flat catalog/table
  load and atomic save, key validation, RML `data-l10n` usage scanning, copy-default,
  and Undo/Redo. Added stable catalog/translation JSON serializers.
- Added `hbn_session` runtime composition v0: local scene loading, transform/physics/
  animation/script systems, render-asset polling, optional window rendering, and
  screenshot support; scene `.hbnscene` files containing `hbn::Script` instantiate
  those scripts on the first frame without a synthetic `--script-class` entity.
  `hbn_session` is linked into `hbn_full` but not `hbn_min`.
- Added `hobi_cli script build` and `hobi_cli run`: script compiler integration,
  fixed-step runtime execution, non-empty PNG screenshots, and project-relative
  `build/hobi_cli/run.json` reports containing script/physics/render statistics.
  Windowed runs tolerate unavailable input backends; screenshot failures exit 77.
- Added the `project new` game template: portable C# sample project, `SpinScript`,
  programmatic cube/material pack, and a Camera/Light/Cube/Player scene. New projects
  build scripts and run/screenshot immediately; `script build` passes the bootstrap
  assembly as `HobiScriptingPath` instead of embedding machine paths.
- Added D032 lightweight texture mip residency: `TextureResidencyService` selects
  resident mips by distance/coverage/importance with per-frame byte+time budgets,
  total/per-cell caps and LRU downgrades. `RenderAssetRegistry` keeps the full
  Parcel/procedural mip chain and publishes the selected mip through image revision;
  terrain chunk atlases now stream atlas/normal mips by distance.
- Editor UI localization now follows the system locale, persists `editor-language` in
  `editor-settings.ini`, supports `--editor-font`, loads CJK fonts from built-in/system
  candidates, and falls back to English when localization or fonts are unavailable.
- Added `hbn_video` V5d raw packaging coverage: cooked `RawFileAsset` webm/vtt
  assets use per-file `AddressRule::Address` collectors and are readable through
  `AssetService::openRaw`.
- Added `hbn_video` V5e runtime wiring: `VideoSystem::setAssetService` opens
  packaged webm/vtt assets, game updates video after scripts and bridges C#
  status, and editor PIE owns a per-session video system. Added packaged VP9
  playback, subtitle, 10-cycle lifecycle and 30-minute simulated soak coverage;
  asset/scene unit tests are now 56.
- Added C# `Video.TryGetStatus`/`Time`/`Duration` through a
  `ScriptVideoStatusCallback`; script host ABI is v7.
- Added the `hbn_video` V5c C# API: `Video.Add/Remove/Has/TryGet/Set` and
  `Play/Pause/Stop/Restart/Seek`, bridged through a fixed
  `HbnVideoPlayerV1` layout. The native host also fills the existing
  `Physics2D.Character` callback slot. Added a managed video driver test and
  updated script type counts.
- Added the `hbn_video` V5b editor inspector path:
  `EditorVideoPlayerSettings`, `readVideoPlayer`/`applyVideoPlayer`, Add/Remove
  and Inspector fields for asset/subtitle paths, playback, mute, volume/speed,
  render/aspect/surface size, double-sided/post-process, subtitles and sorting.
  Video clip GUID validation and scene-document component reporting are wired;
  the asset browser now scans `.webm`/`.vtt` sources. Editor tests now total 96
  including shell/sprite/vfx smoke.
- Added the `hbn_video` V5a scene/prefab path: `SceneVideoPlayerRecord`,
  HBNS metadata v4 video-player section (v1-v3 still decode unchanged),
  `SceneWriter` collection with transient restart/seek fields cleared,
  eager/deferred `SceneLoader` instantiation, `applyMetadata`, and Prefab
  create/subset/encode/decode/instantiate/override copy/count support. Added a
  scene+prefab+deferred round-trip test; `hbn.scene.*` now has 38 tests.
- Added the `hbn_video` V4b Timeline video track: `HBN.VideoTrack`,
  `TimelineVideoEvent` (Start/SetTime/Pause/Resume/Stop/Speed/Volume/Loop/Mute),
  `TimelineService::videoEvents()` and `stats().videoEvents`. A no-op
  `VideoTrackStubFactory` avoids TimelineCpp custom-track warnings; the runtime
  reads `clip`/`path`, `loop`, `speed`, `volume` and `mute` from track/clip
  params and drives the bound `VideoPlayer` (asset switch, seeks, pause/resume,
  speed/volume/loop/mute). Timeline time remains the master clock; subtitle
  lookup continues through `VideoSystem`. Added 1 timeline test (`hbn.timeline.*`
  now 14) and made `VideoCaps::timeline` true.
- Added the `hbn_video` V4 subtitle slice: `VideoSubtitleTrack` parses WebVTT
  (BOM/CRLF, NOTE/STYLE/REGION blocks, cue settings) and SRT timing, strips cue
  markup, and exposes overlapping cues by time. `VideoSystem` loads explicit or
  same-name `.vtt` paths on creation/path changes, honors `subtitlesEnabled`, and
  reports `subtitleActive`/`subtitleText`/`subtitleError` in `VideoPlayerStatus`;
  `VideoCaps::subtitles` is now true. `hbn_ui::VideoSubtitleOverlay` provides a
  bottom-centered RmlUi overlay with empty-text hiding. Timeline video tracks
  remain pending. Added 4 parser/integration video tests and 1 UI overlay test.
- Added S4B core independent 2D physics: optional `hbn_physics2d` Box2D 3.1.1
  module, `RigidBody2D`/`Collider2D`/`Joint2D` components, Parcel types 29/30/31,
  scene/prefab round-trip, sprite `physicsShape` mesh fixtures, layer masks,
  sensors, raycast and Distance/Revolute/Prismatic/Weld/Wheel joints. Editor
  `RigidBody2D`/`Collider2D`/`Joint2D` Inspectors and Undo/Apply are included.
  Added the C# `Physics2D` raycast/force/impulse/velocity, runtime joints,
  persistent contacts, normal impulses and Begin/Stay/End contact events, wired through the
  script host for game and editor PIE. `ScriptBehaviour` now receives
  `OnCollision*/OnTrigger*` 2D callbacks. `RigidBody2D`/`Collider2D`/`Joint2D`
  are also available through `Entity.Get/TryGet/Set/Has`; polygon colliders use
  a fixed 256-point bridge. Added the `Character2D` capsule mover with gravity,
  ground/steep-slope state, sweep protection, teleport and kinematic moving
  platform carry; kinematic transforms are written back after each step.
  Added `Collider2D.oneWay` dynamic-body one-way platforms; contacts from the
  platform underside/sides are rejected through the Box2D pre-solve callback.
  Added a runtime symmetric 32x32 layer collision matrix with effective
  `mask` filtering; matrix changes update shape filters in place. It is exposed
  as `Physics2D.SetLayerCollision`/`GetLayerCollision` in C#.
  Added native runtime 2D vehicle assembly (`createVehicle`, `setVehicleMotor`,
  `hasVehicle`, `destroyVehicle`) over Wheel joints, exposed to C# as
  `Physics2D.CreateVehicle`/`SetVehicleMotor`/`HasVehicle`/`DestroyVehicle`.
  Added the Parcel/Hobi `WheeledVehicle2D` component (type 32), scene/prefab
  round-trip with wheel reference remapping, automatic step-time assembly, and
  Editor Inspector editing/Undo for wheel references, anchors, suspension,
  limits, motor and drive settings, plus viewport wheel-link/suspension-axis
  debug lines. Added the C# `WheeledVehicle2D` component bridge with a
  fixed-capacity 32-wheel array (`GetWheel`/`SetWheel`). Added 2D joint anchor
  handles, selected-joint highlighting, PIE runtime-joint lines, and a View menu
  toggle for 2D physics gizmos. Added `inspectSpritePhysicsShape` diagnostics
  for sprite contour limits/convex parts, Sprite Editor warnings, and the offline
  `tools/sprite_shape_decomposer.py` validator/triangulator. Added editor
  alpha-contour extraction for sprite physics shapes with configurable cutoff,
  simplification tolerance, largest-component selection, and a 256-point budget.
  The same alpha contour can generate the sprite outline, with shared cutoff,
  tolerance and alpha-component controls. The offline sprite shape tool now
  merges adjacent triangles into convex parts. SpriteMask sources now reuse the
  SpriteRenderer CPU skin quads and skinned world bounds. Sprite Editor now has
  a skin-weight heatmap and radius brush with gesture Undo/Apply. 2D mesh
  colliders now merge adjacent coplanar triangles into convex polygon fixtures
  (up to Box2D's 8-vertex limit) before creating the body. Polygon colliders use
  ear clipping and the same convex merge, so concave and >8-vertex polygons are
  represented without hull fill or vertex truncation. Convex merging now prefers
  the smallest perimeter increase (with larger area as tie-break), producing fewer
  fixtures on asymmetric concave shapes. Edge colliders now build one segment
  fixture per consecutive point pair, forming open polylines. Sprite shape
  diagnostics now report the merged convex-part count used by the runtime.
  Sprite collision baking now writes the cleaned contour used for triangulation,
  so closed or duplicate authored points cannot shift triangle indices. Added
  `hbn.sprite_skin.bench_1000` for the 1000-instance, 8-bone CPU skin budget.
  Updating a 2D mesh collider or a Collider2D shape now rebuilds fixtures on the
  existing body, so dynamic bodies keep their linear/angular velocity.
  Added `Physics2DWorld::joints()` debug snapshots and editor viewport line
  drawing for `Joint2D` anchors.
- Added S4A Sprite Mask: `SpriteMask` and `SpriteRenderer.maskInteraction`,
  Parcel `SpriteRendererComponent` extension v2 plus `SpriteMaskComponent` type 28,
  Scene/Prefab/Editor round-trip, and sprite-pass stencil Inside/Outside with up to
  four nested masks. ECS D3D11/Vulkan and HDRP D3D11 mask goldens are included;
  normal sprite goldens remain unchanged.
- Added C# Tools component management: a `select` row renders an ImGui combo,
  the panel lists attached components, and `Add component` / `Remove component`
  route through the existing inspector undo path. The C# Tools body now scrolls
  independently inside its docked window.
- Added C# Tools `MeshRenderer` field editing for mesh/materials/submesh slots,
  shadow flags, sorting and light layers; Apply delegates to the existing
  `apply-mesh-renderer` action and undo snapshot.
- Added C# Tools asset pickers for Mesh/Material/Sprite selection and a full
  `SpriteRenderer` editor section (sprite, color, flip, alpha clip, sorting,
  shadow, size and draw/tile/sort modes); Apply delegates to the existing
  `apply-sprite-renderer` undo path.
- Added C# Tools `Camera` and `Light` field editors (projection, FOV/clip/mag,
  priority/culling/clear color; type/color/intensity/range/cone/shadow/layer).
  Apply delegates to the existing `apply-camera`/`apply-light` undo paths.
- Added a C# Tools `AudioSource` editor with a RawFile asset picker, bus/priority,
  volume/pitch, loop/awake/spatial, distance and rolloff; Apply delegates to the
  existing `apply-audio-source` undo path.
- Added C# Tools `RigidBody` and `Collider` editors (motion/mass/drag/gravity/
  constraints/interpolation; shape/size/center/trigger/friction/restitution/
  layer/mask/double-sided); Apply delegates to the existing physics undo paths.
- Added a C# Tools `VfxEmitter` editor with effect/asset path, emission/lifetime/
  speed/gravity/size/duration, particle limits/seed, colors and curves, soft/unlit/
  playback, GPU desc and sorting; Apply delegates to `apply-vfx-emitter`.
- Added a search field to the C# Tools asset-picker popup, filtering address,
  path and asset type case-insensitively.
- Added C# Tools `RigidBody2D`, `Collider2D` and `Joint2D` editors, plus a `vec2`
  row kind; Apply delegates to the existing 2D physics undo paths.
- Added an `entity` row kind and used it for the `Joint2D` connected target,
  listing hierarchy entities instead of requiring a raw id.
- Added a C# Tools `Joint` editor (connected entity, kind, anchors, axis,
  distance/angle limits); Apply delegates to the existing `apply-joint` path.
- Added a C# Tools `CharacterController` editor (radius/height/mass/strength/
  slope/mask/gravity); Apply delegates to the existing character-controller path.
- Added a C# Tools `WheeledVehicle` editor with a hierarchy chassis picker, up/
  forward axes, engine/differential/anti-roll fields, torque curve and wheel text;
  Apply delegates to `apply-wheeled-vehicle`.
- Added a C# Tools `Ragdoll` editor (active/gravity/layer/mask/bones) plus
  `Generate from hierarchy`; Apply delegates to `apply-ragdoll`.
- Ragdoll bones now expose per-bone entity/parent hierarchy pickers plus anchor/
  radius/half-height/mass rows; a hidden row carries the bone count.
- Added C# Tools `AudioListener` and `AudioReverbZone` editors (enabled, preset,
  priority, transition and half extents); Apply delegates to the existing paths.
- Added the C# Tools `Decal` editor (albedo asset, position/rotation/size,
  color/opacity and layer/channel masks); Apply delegates to `apply-decal`.
- Added the C# Tools `ReflectionProbe` editor (image asset, position/rotation,
  box extents, blend distance and intensity); Apply delegates to the existing path.
- Added the C# Tools `LocalFog` editor (shape/falloff, center/rotation/size,
  albedo, mean free path, anisotropy, distance fade and mask); Apply delegates to `apply-local-fog`.
- Added the C# Tools `Morph` editor (target names and weight list); Apply
  delegates to `apply-morph`.
- Added the C# Tools `Animation` editor (playing/root motion, clip index,
  speed/time, fade duration/mode and sequence mode); Apply delegates to `apply-animation`.
- Added the C# Tools `AnimationBlendTree` editor (enabled/sync, mode,
  parameters and samples); Apply delegates to `apply-blend-tree`.
- Added the C# Tools `Animation IK` editor for rig bones, foot/hand/look-at
  targets and weights; Apply delegates to `apply-animation-ik`.
- Added the C# Tools `CompoundCollider` editor (trigger/friction/restitution,
  layer/mask and parts); Apply delegates to `apply-compound`.
- Added the C# Tools `VideoPlayer` editor (paths/GUID, playback flags, volume/
  speed, render/aspect/surface and sorting); Apply delegates to `apply-video-player`.
- Added the C# Tools `Script` editor (class/enabled and dynamic property
  values, add/remove); actions delegate to the existing script paths.
- Added the C# Tools `SpriteMask` editor (sprite asset, alpha cutoff, front/
  back range, enabled); Apply delegates to `apply-sprite-mask`.
- Added the C# Tools `NavAgent` editor (type, radius/height/speed, stopping,
  avoidance, area mask, enabled); Apply delegates to `apply-navagent`.
- Added the C# Tools `NavMeshVolume` editor (center/extents, area, source,
  enabled); Apply delegates to `apply-navvolume`.
- Added the C# Tools `BehaviorTreeAgent` editor (enabled, tick interval,
  blackboard display); Apply delegates to `apply-behavior-tree`.
- C# `SpriteRenderer` now also edits mask interaction via the existing
  `apply-sprite-renderer` path.
- Added `hbn.editor.csharp_ui_contract` to verify every C# Tools section,
  component Apply action, Script property row and IK hidden row.
- Added dynamic plugin lifecycle V1 (multi-plugin manager, frame-boundary quiesce,
  hot reload, PIE suspend/resume, editor Plugins panel) and V2 main hardening
  (main-thread validation, exception/SEH isolation, entity/type/byte/asset quotas,
  system watchdog, component byte/per-type allocation stats, detach quarantine,
  hostRefs/stickyRef reporting; crash/quota/thread/leak fixtures; 30-minute soak).
- Added the first V3 sandbox spike: strict IPC frame codec, validated hello
  handshake schema and echo-child pipe round-trip, parent-side sandbox command
  queue with authorization/quotas, host-side entity handles and a
  `CommandBuffer` applier, Win32 Job Object child supervisor, anonymous and
  ACL-protected named pipe transport with low integrity labels, read-only named
  shared memory with a double-buffered snapshot and a restricted-child
  cross-process snapshot read, an optional restricted low-integrity child
  token, an AppContainer profile launch, package-SID ACLs for named shared
  memory and named pipes, a dual-principal AppContainer file ACL probe
  (current-user-only denied, package SID added to grant read, write still
  denied), a no-capability AppContainer loopback connect denial probe, a
  writable child result snapshot read back by the host, a queued
  SandboxCommand-to-Ack typed named-pipe round-trip, a fragmented
  Ack/Log/Heartbeat event stream, a typed event wire with bounded
  Log/Heartbeat/Stop/Error payloads plus an ordered SandboxEventStreamDecoder,
  and a parent-side SandboxHostSession that owns child startup, hello
  handshake, command/ack routing, typed event delivery, and exit waiting.
  A production `hbn_plugin_host` loads the hello DLL and routes HostApi
  create/destroy/add/set/remove operations through command/ack, with the host
  returning assigned entity handles. Per-frame input/result component snapshots
  synchronize child reads and system output with the host world; the same host
  loads a DLL and exchanges snapshots under an AppContainer package. The child
  host restricts default DLL search directories and adds only the plugin
  directory; plugin paths reject relative/UNC/traversal components and are
  canonicalized with regular-file/reparse checks; UTF-8 plugin paths are
  preserved through canonicalization and library-cache normalization. A parent-side
  `SandboxHostController` now provides lifecycle states, graceful stop with
  command acknowledgement, timeout-driven termination, restart, exit-code
  tracking, and unexpected-crash detection. The runtime path remains disabled
  for game/editor loading and is not a security boundary.
- Added the S1 sprite atlas pipeline: `.spritesheet` v6 adds `atlas.mode`
  (`none`/`single`/`multi`); Parcel importer v4 packs integer sprite rects into
  deterministic RGBA8 page textures with full mip chains, rewrites runtime
  `SpriteAsset.texture/rect` to the page, and records `source_texture`/
  `source_rect`/`atlas_page`. Hobi still derives sprite UVs from the page rect,
  so the existing ECS/HDRP sprite geometry path is unchanged. Added Parcel
  atlas-cook tests and a page-rect UV unit test; `atlas.mode=none` preserves v5
  behavior.
- Added S2 sprite secondary textures: `_AlphaTex` is accepted as the built-in
  alpha mask (slot 0), other names use stable slots 1-7, and missing/overflow
  bindings warn once without blocking the main sprite. `hbg::render::Sprite`
  now carries eight image indices plus a mask; ECS and HDRP sprite passes bind
  `s_secondary0..7` and apply `_AlphaTex.r` before alpha clip. Added
  `hbn_render_sprite_alpha.png` and `hbn_hdrp_sprite_alpha_d3d11.png`; existing
  no-secondary goldens remain unchanged. See
  `patches/0006-sprite-secondary-textures.md` and D040.
- Added S3 sprite skin: `.spritesheet` v7 adds a per-sprite CPU control lattice
  (`columns`/`rows` up to 16, 1-4 normalized bone weights per point); Parcel
  importer v5 and `SpriteAsset` v5 cook rest bones plus skin, and the schema/docs
  cover the new fields. Hobi exposes bones/skin on `SpriteView`, matches
  `SkinBinding.joints` by bone name/id, and deforms each generated quad on the
  CPU using the asset rest pose as bind pose. The Sprite Editor adds Skin
  columns/rows, Auto weight, Clear, Undo/Apply/Revert, and v7 JSON round-trip.
  ECS/HDRP `Sprite` now accepts optional four world-space corners with no shader
  change; no-skin sprites remain byte-identical. Added 2/4-bone and fallback unit
  tests plus `hbn_render_sprite_skin.png` / `hbn_hdrp_sprite_skin_d3d11.png`,
  and recorded the renderer change in
  `patches/0007-sprite-custom-vertices.md`.
- Added the `hbn_video` V0 skeleton: `VideoPlayer` component, `VideoSystem`
  stub, `HBN_ENABLE_VIDEO` wiring, `hbn.video.*` unit tests, and the
  `hbn.contract.video_matrix` module-manifest check. Default remains OFF;
  decode, GPU YUV, audio, subtitles, and Timeline integration are pending.
  See `docs/27-video.md`.
- Added the `hbn_video` V1 VP9 decode path: FFmpeg 9.0.2#1 via vcpkg,
  local-file and Parcel raw-asset AVIO, VP9/Opus/WebM allowlist, probe and owned
  I420/NV12 frames, per-player decode workers with a bounded queue, seek,
  restart, loop and EOF handling, plus `VideoSystem::playerStatus/playerFrame`.
  `hbn.video.*` now covers probe, first-frame, seek/EOF, async playback and
  error paths; GPU YUV, audio, subtitles and Timeline remain pending.
- Added the `hbn_video` V2 audio path: `AudioService` PCM streams with
  `playPcmStream`/`pushPcm`/pause/seek/time and a no-device logical clock,
  Opus-to-48k-stereo resampling, `VideoDecoder` audio output, `VideoSystem`
  voice ownership and pause/seek/EOF synchronization. Added `vp9_opus.webm` and
  audio/video tests (12 video, 15 audio). The renderer-stub fallback now
  provides `Vec2`/`Vec3` scalar multiplication for minimal builds.
- Added the `hbn_video` V3a fullscreen GPU YUV path: `RenderDevice` owns a
  fullscreen I420/NV12 overlay with BT.601/709, limited/full range, Fit/Cover/
  Stretch, and bgfx DXBC/SPIR-V shaders generated by
  `tools/compile-video-shaders.py`. `VideoSystem::setRenderDevice()` uploads
  fullscreen frames; `gpuYuv/fullscreen` caps are true in GPU builds.
- Added the `hbn_video` V3b surface path: per-source YUV textures,
  `VideoRenderInstance`, `u_videoMvp` surface shader, depth-tested transparent
  rendering, and separate external video passes in ecs-graphics and hdrp-bgfx.
  `VideoSystem` builds instances from `LocalToWorld`/`WorldTransform` and
  uploads each source once per frame. D3D11/Vulkan surface smokes pass on both
  renderers and compare against `tests/golden/hbn_video_surface.png` / `_hdrp.png`.
  The fullscreen overlay now submits to view 4094 after backbuffer presentation;
  ECS and HDRP fullscreen compare against `tests/golden/hbn_video_fullscreen.png`
  / `_hdrp.png` on D3D11 and Vulkan.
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
- Added the `hbn_nav` module (`HBN_ENABLE_NAV`, default OFF): single-tile
  `.hbnnav` v1 builder/loader, `NavMeshService` sample/project/raycast/path
  queries, and `NavAgentSystem` path following with `CharacterController`
  velocity output. `hbn_nav_tests` covers build determinism, invalid input,
  path queries, agent follow, and unreachable targets. Added the
  `hbn_nav_bake` host tool (`HBN_BUILD_NAV_BAKE`) to collect static scene
  meshes from `.prca` assets and write a single-file `.hbnnav`.
- Added the `hbn_ai` module (`HBN_ENABLE_AI`, default OFF) with a
  BehaviorTree.CPP-backed `BehaviorTreeService`: XML/JSON `.hbnbt` loading,
  per-entity trees and typed blackboards, fixed-step tick intervals,
  halt/reload/restart, debug snapshots, and `NavRequest`/`AiCommand` output
  queues. Built-in nodes include Wait, SetBlackboardValue, BlackboardCondition,
  NavMoveTo, NavStop, FaceTarget, PlayAnimation, Signal, and Log.
- Added C# `NavAgent`/`NavMeshVolume` generated components (ids 5/6) and a
  `Nav` helper for `SetDestination`/`Stop`/`TryGetDestination`, driven by the
  runtime-only `NavAgent.Destination`/`DestinationSet` fields.
- Added editor `--navmesh=<file>` loading with navmesh-edge and selected-agent
  path overlays, plus a BehaviorTree inspector panel showing blackboard defaults
  and loaded node type/name/status snapshots. Fixed the AI tab leaving the shared
  ImGui tab bar open (`EndTabBar` was on a preprocessor directive line).
- Wired editor PIE to optional nav/AI services: play-world navmesh loading,
  behavior-tree loading, BT tick → `NavRequest` → `NavAgentSystem`, and service
  teardown on PIE stop. Added `--pie-cycles=N` start/stop soak mode; verified
  10 navmesh PIE cycles in the editor shell and added
  `hbn.editor.pie_nav_cycles` (demo bake + two editor PIE cycles).
- `hbn_packager` now scans assets and rejects malformed `.hbnnav` headers/sizes
  or non-XML/JSON `.hbnbt` files before staging; added `hbn.packager.ai_assets`.
- Added `tools/run-tests.ps1 -Mode ai` for nav/AI unit and contract tests, plus
  auto-selection for AI/nav source changes.
- Added C# `BehaviorTree` blackboard/control helper and script host ABI v4
  (`behaviorTreeSet/Get/Control/Enabled/Status`), with component fallback and
  PIE `BehaviorTreeService` callbacks. Added C# `Nav.SamplePosition`/
  `IsPathPending`/`Warp` through script host ABI v7, plus `ScriptAction`
  nodes dispatching to `OnBehaviorTreeNode`.
- Sample asset pack now includes a `BehaviorTreeAgent` entity and raw `.hbnbt`
  asset; packaged editor PIE loads it successfully.
- Added `NavMeshService::addTile/removeTile` multi-tile container, `.hbnnav` v2
  grid metadata, and `buildNavMeshTiles` global-bake clipping with normal/portal
  links; 4-tile cross-cell path and add/remove unit coverage. `hbn_nav_bake`
  --grid-output-dir writes all split tiles, covered by `hbn.nav.bake_grid`;
  bake now accepts `--source=render|collision|both` and `--report=<json>`.
- PIE navmesh cells now read v2 tile coordinates correctly and fall back from
  sibling `.hbnnav` files to packaged raw assets through `AssetService::openRaw`.
  Added `NavMeshService::tileState`/`PathPending`, tile memory accounting, and
  `setTileBudget`/`trimTiles`, and pinned alwaysLoaded tiles; 26 nav tests /
  4306 assertions.
- Added DetourCrowd/steering avoidance with priority and separation, per-frame
  path query budgeting/cancel, area mask/costs, off-mesh links with path flags
  and traversal callbacks, direct-movement fallback, Tracy zones, and 4x4 /
  1000-cycle / 200-agent coverage. Door links emit `Door` path flags and
  `NavTraversalEvent`; session runtime forwards them as animation events.
- Editor nav baking now consumes MeshRenderer, `Collider`, `CompoundCollider`,
  `MeshCollision`, and `HeightFieldCollider`; triangulates ConvexHull/Compound
  hull vertices, clips collected triangles to the enabled `NavMeshVolume`
  center/extents union, runs on a cancellable worker with progress, and shows
  missing-tile heatmaps and PIE tile overlays.
- Added dedicated corrupted payload rollback coverage for AI component types
  25-27.
- Added `hbn_ai_nav_bench` (200-agent BT+nav, 1000-agent nav, path queries) and
  `hbn.ai.bench_bt_nav_200`/`hbn.nav.bench_agents_1000`/`hbn.nav.bench_path_1000`,
  plus 600-frame soak and 1 km² bake benchmarks; Release p95 1.27 ms (BT+nav),
  0.37 ms (1000 agents), 0.006 ms (1000 paths). NAV/AI none/nav/ai/both
  contract and `hbn_min` smoke matrix verified. Added `peak_ws_mb` to the
  benchmark and documented the 30-minute realtime soak command.
- Nav Tracy zones now gate on `hbn::profile::tracyEnabled()` like the rest of the
  engine; profiler-off 200k-frame soaks stay flat at 4.1 MB (1000 agents) and
  17.2 MB (200-agent BT+nav) instead of growing ~80 MB. A 1200-frame asset-scene
  realtime soak (5 s warmup, `--expect-scene`) reported 0 MB PrivateMemory growth.
- Added `hbn::AnimationBlendTree` (Linear1D, Directional2D, Cartesian2D) with
  phase-synchronized pose blending, dominant-clip events/root motion, layer
  composition, morph weight blending, and `blendTreeSamples`/
  `blendTreeDominantSwitches` stats. Unsupported state-machine combinations
  report explicit errors.
- `AnimationBlendTree` now persists through scene metadata v3 (v1/v2/prefab-only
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
  previous poses or root motion. Look-at now distributes body rotation across
  the spine chain, supports LeftEye/RightEye weighting, and blends target
  clamping through `clampWeight`. Foot IK aligns to ground normals or explicit
  target rotations and applies pose-space hip offsets. IK stats expose
  `AnimationIKIssue`, ground query/hit/miss counters, target misses, and
  `setIKChainBudget()` limits solved chains per update. Added
  `hbn.animator.bench_ik_100` for 100 characters with 200 foot-IK chains per
  frame, plus `hbn.animator.bench_blend_1000` for 1000 characters with
  Linear1D two-clip blending. IK components persist through scene metadata v3,
  Prefab
  create/instantiate, deferred loading, and the editor Inspector.
- Added the first animation LOD slice: `AnimationLOD` with full/half/low/cull
  distances and maximum update stride, `AnimatorSystem::setViewPosition()` /
  `clearViewPosition()` for camera-relative throttling, accumulated-dt sampling
  so events/root motion/morph stay continuous across skipped frames, cull
  recovery, IK suppression on reduced frames, and
  `lodFull`/`lodReduced`/`lodSkipped` stats. Sampling is staggered by a stable
  per-entity phase so distant characters do not update on the same frame.
  Added LOD unit coverage for phase staggering, root motion/morph continuity,
  cull recovery, and reduced-frame IK; added
  `hbn_animator_bench --lod-realistic`; `AnimationLOD` now persists through scene
  metadata v5, Prefab create/instantiate/override, deferred loading, and cell
  copies. Native Inspector and C# Tools add/edit/apply are wired.
- Added the first offline humanoid retarget slice: `hbn_anim_retarget`
  (`HBN_BUILD_ANIM_RETARGET`) reads `.ab`/`.anim`, loads source/target
  skeleton + avatar JSON, bakes a target-skeleton BoneLocal `.ab` at a fixed fps,
  auto-scales by hips height, preserves markers/properties, and verifies the
  written clip by decode + fixed-frame resampling. `--skeleton-output` and
  `--manifest` emit a versioned target skeleton JSON plus source/target FNV-1a
  hashes, settings, and verification report. `--validate <manifest>` rechecks
  hashes, decodes the baked clip, and repeats the fixed-frame pose comparison.
  Tests cover 1.35x targets, missing target bones, invalid fps, file roundtrip
  with loadable sidecars, manifest validation/bad-hash rejection, and CLI help.
- Added the first offline animation compression slice: `hbn_anim_compress`
  (`HBN_BUILD_ANIM_COMPRESS`) writes `.abh` v1 containers with source/payload
  FNV-1a hashes, key counts, epsilon, and a keyframe-reduced BoneLocal `.ab`
  payload. `--decompress` restores the reduced clip, `--info` prints the header,
  and `--verify` checks the per-curve component error before writing.
  `--chunk-size` optionally stores the payload with a chunk table for future
  streaming, while the runtime verifies and reassembles chunks before decoding.
  `AnimationClip::decode` now recognizes the shared `.abh` header and decodes the
  embedded payload after validating its hash, so existing RawFile/AnimatorSystem
  paths can load `.abh` directly. Tests cover reduction/roundtrip, chunking,
  invalid input, bad payload hashes, runtime `.abh` decode, and CLI help.
- Added the first `AnimatorSystem` clip-cache budget slice:
  `setClipCacheBudget(maxBytes, maxClips)` evicts idle clips by last-used frame
  after sampling, invalidates sampler/morph/skeleton caches through the clip
  generation, and exposes `residentClips`, `streamingBytes`, `evictedClips`, and
  `decodeMs`. `AnimationClip::memoryBytes()` estimates decoded residency.
  Clips referenced by any `AnimationPlayer.clips` are pinned, and clips used in
  the current update are not evicted. Added `AnimationClip::decodeAsync()` to run
  `.ab`/`.abh` decoding on a worker and return a move-only clip/error result.
  `AnimatorSystem::decodeClipAsync()` queues that future and `update()` installs it
  without blocking. AssetService RawFile-ready clips now reuse the same worker
  decode queue, and `setDecodeWorkerCount()` can adjust the worker count
  (default one). `setDecodeBudget()` caps completed worker results installed per
  update; ready results stay queued for later frames and skipped installs are
  reported as `decodeBudgetSkipped`.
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
  reuse existing editor action ids. Selectable rows list up to 64 hierarchy
  entities and route `hierarchy-<PersistentId>` through the existing delegated
  hierarchy click handler. The Entity section adds C#-driven name/disabled
  input and checkbox rows; `Apply entity changes` writes them back through
  `EditorInspector::applyMetadata` while preserving the layer. The Transform
  section adds C#-driven Position/Rotation/Scale vec3 rows; `Apply transform`
  writes them back through `EditorInspector::apply` with Undo. `Hobi.Editor.UI.Bootstrap` loads the UI into
  a collectible `AssemblyLoadContext`; the editor polls the DLL timestamp and
  hot-reloads it after `hobi_editor_csharp_ui_assets` rebuilds, keeping the old
  panel active if a reload fails.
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
  `patches/0003-ecs-gpu-vfx.md`. ECS `vfx_smoke` also covers GPU reload,
  playback, dynamic spawn/despawn, and missing-asset fallback. Portable
  `.vfx.json` assets can now name a `.vfxb` GPU companion via `gpuAsset` /
  `gpuAssetPath`; relative names resolve next to the JSON before the asset
  root. `hbn.vfx.ecs_gpu_json_d3d11` and
  `hbn.vfx.hdrp_gpu_json_d3d11` cover both backends, and
  `hbn.integration.game_gpu_json` covers packaged-game resolution. The
  editor asset inspector also reports the companion path.
  `reloadGpuAsset` accepts either the JSON or its companion, and
  `serializeVfxEffectAsset` / `saveVfxEffectAssetFile` round-trip the full
  effect and GPU path, with `validateVfxEffectAsset` rejecting invalid ranges
  and curves before writing; the editor can save the selected emitter to
  `effects/<name>.vfx.json`, preserving its existing GPU companion in
  `gpuAsset`, and updates its asset path. Added a standalone VFX Asset Editor
  with field/curve editing, CPU particle preview, validation, and
  save/revert/reload, graphical curve key editing with presets, undo/redo,
  New/Save As, Copy JSON, preview single-step, an unsaved-changes prompt for
  close/new, and viewport preview through an isolated temporary emitter (GPU
  companion when available, CPU sprite fallback otherwise), with the VFX pane
  embedding the live main-Viewport texture and an optional isolate toggle;
  shared companion resolution reports missing `.vfxb` paths in the editor,
  saved assets can be assigned back to the selected VfxEmitter, GPU companions
  can be hot-reloaded, and the asset-root audit reports parse errors or missing
  companions. ECS currently renders unlit outputs.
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

- P2 rendering modernization starts with RM-100/110/120: both bgfx renderers persist Vulkan pipeline caches through `BgfxCallback` with validated/atomic files, D3D11 reports startup `warmupMs`, and `RenderDevice` exposes `psoCacheStats()`/`clearPsoCache()`/`setPsoCacheEnabled()` plus `r.pso.*` CVars. Cold/warm/truncated/versioned cache and D3D11 no-op are covered by `hbn.render.pso_*`.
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
