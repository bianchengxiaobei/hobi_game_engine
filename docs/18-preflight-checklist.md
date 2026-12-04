# 18 开工前核查清单（Preflight）

本文件记录 2026-11-23 对 7 个模块的二次核查结果：已确认的事实、必须现在决定的问题、
以及进入 M0 前还应验证的项。实现时以本文件与 `docs/01-decisions.md` 为准。

## 1. 已确认（可直接依赖）

| 项 | 结论 | 证据 |
|---|---|---|
| EnTT 版本 | 本地 `E:\Learn\entt` 为 3.13.0；vcpkg manifest 解析为 3.16.0 | `src/entt/config/version.h`；`build/win-debug/vcpkg_installed` |
| Parcel 运行时依赖 | `parcel_runtime` PUBLIC 链接 `parcel_core/serialize/assets`；`parcel_assets` 链接 `parcel_scene` | `Parcel/cpp/CMakeLists.txt` |
| Parcel 场景保存 | `parcel::scene::EncodeScene/DecodeScene` 公开 | `parcel/scene/scene_data.hpp` |
| Parcel 场景实例化线程 | `OperationScheduler::Update` 在调用线程 tick；`ProviderBase::Integrate` 内调用 `InstantiateScene` | `operation_scheduler.cpp:59`、`resource_package.cpp:367` |
| Parcel 资产类型 | 无 AudioClip/Video 类型；有 `RawFileAsset`、`TextAsset`、`SceneAsset`、`AnimationClipAsset` | `parcel/runtime/asset_types.hpp` |
| parcel_hbg 兼容性 | **不可用**：对 fork 编译失败（5 个源文件约 255 个错误），改为引擎侧适配层 | 临时工程日志；见 §2.3 |
| Parcel 运行时集成 | `parcel_runtime` + `hbg_app` 链接通过；Parcel 必须从根目录引入 | `hbn-preflight-parcel` |
| hbg 双后端基线 | Debug `hbg.exe` 的 `--gfx-test` 与 `--render-test` 在 D3D11/Vulkan 均通过；Vulkan 仅缺 `renderdoc.dll` 警告 | 2026-11-23 运行记录 |
| 渲染器公开头 | `hbg_core` PUBLIC 暴露 `renderer/src`，可直接 include `render/...` | `renderer/CMakeLists.txt:88` |
| ForwardRenderer API | `init(resources, scene, w, h)`、`render(scene, w, h, time)`、`setDrawSource`、`setSettings`、`viewState()`、`frameDiagnostics()` | `render/passes/forward_renderer.h:173-231` |
| Device 初始化 | `bgfx::Init.swapChain.nwh = desc.nativeWindow`，HWND/NSView 均可 | `gfx/device.cpp:42-52` |
| 渲染器 shader | 已有 `shaders/manifest.json` 与 `build/dxbc`、`build/spirv`；仅 dxbc+spirv | `renderer/shaders/` |
| shaderc | 已在 `E:\Learn\hdrp-bgfx\build\vs2022\_deps\bgfx.cmake-build\cmake\bgfx\{Debug,Release}\shaderc.exe` | 文件存在 |
| 渲染器构建开关 | `HBG_BUILD_TESTS`、`HBG_BUILD_SHADER_TOOLS`、`HBG_BUILD_SHADERS`、`HBG_IDL_CODEGEN` | `renderer/CMakeLists.txt` 顶部 |
| Parcel 异常/RTTI | `parcel_runtime` 默认 `/GR-`、`/EHs-c-`，PUBLIC 定义 `PARCEL_HAS_RTTI=0`、`PARCEL_HAS_EXCEPTIONS=0` | `Parcel/cpp/CMakeLists.txt:679-704` |
| 动画库目标 | `anim`（`anim::anim`）、`anim_debug`；强制 `/MTd` | `AnimancerCpp/CMakeLists.txt` |
| 时间线库目标 | `timeline`（`timeline::timeline`）；强制 `/MT`；头文件在 `include/timeline/` | `TimelineCpp/CMakeLists.txt:12` |
| 时间线 Host | `ITimelineHost` 提供 clip/audioClip/avatarMask/nestedTimeline/各 Target | `include/timeline/ITimelineHost.h` |
| 相机库 | `CameraSystem(IEntityWorld&, IPhysicsWorld*, ISplineProvider*)`，`lateUpdate(dt)` | `include/cinerig/runtime/camera_system.hpp` |
| 输入库 | `insys::backend::Runtime` 可独立使用；`GlfwBackend::initialize(GLFWwindow*, Runtime&, Manager&)` | `insys/backend/runtime.h`、`glfw_backend.h` |
| .NET | 已安装 8.0.34 运行时与 9.x SDK，可编译/运行 net8.0 脚本 | `dotnet --list-runtimes` |
| vcpkg | `E:\Dev\vcpkg`；baseline `3cd21e48`；首批直接依赖已安装到 `build/win-debug/vcpkg_installed`；ffmpeg 9.0.2#1 已加入 manifest，ON 配置需完成 vcpkg 安装或设置 `HBN_FFMPEG_ROOT`；本地 `build/ffmpeg-lgpl` 为 LGPL 构建并已过 `tools/verify-ffmpeg-license.ps1`；旧 `E:/GameVideoPlay` GPL 树仅限开发 | `vcpkg.json`、`vcpkg-configuration.json`、`cmake --preset win-debug` |
| ImGui 停靠 | vendored `v1.92.8-docking`（commit `b61e563`）；`hbg_imgui` + `hbg_app` Debug 编译通过 | `third_party/imgui`、`renderer/CMakeLists.txt:120` |
| GLFW 单份 | 渲染器仅在没有 `glfw` target 时获取；insys 仅在无 target 时 find_package；vcpkg override 固定 3.4#1 | `renderer/cmake/Dependencies.cmake:47`、`insys/CMakeLists.txt:167`、`vcpkg.json` |
| insys 后端库 | GLFW 后端与 RmlUi UI 库由 `INSYS_BUILD_BACKENDS` 控制，不再被 `INSYS_BUILD_DEMO` 连带关闭 | `insys/CMakeLists.txt:10,166` |
| 模块可执行目标 | 6 个模块已审计；可用选项 + `EXCLUDE_FROM_ALL` 排除 | 见第 6 节 |
| 引擎仓库 | 已初始化；初始提交 `13b3b15`；LFS 已启用；vendored imgui 与文档入库 | `.gitattributes`、`git lfs ls-files` |
| Scene streaming | `SceneStreamer` 支持同步/异步 chunk、manifest、refcount、失败回滚；释放/析构销毁实体 | `src/ecs_asset/scene_streaming.h` |
| 资产管线（2026-12-04） | Parcel 有 `.parcelmeta`/ImportDB/`RunPack`/`EditorSimulate`/`ReloadManifest`；AIP-035 后显式源 `RunImport` 合并旧 DB、失败保留旧记录；AIP-080 `RescanSimulateAssets` 支持新增 GUID；Hobi AIP-030 已提供 source 扫描/状态/原始 meta 读写，AIP-040 提供导入规则 glob/合并，AIP-050 提供源码依赖图/反向闭包/环检测，AIP-060 提供后台 import/pack job/.hbn_import.lock/进度，AIP-100 提供 `--project` + Import 面板/数据层/typed controls，AIP-110 提供 watcher/debounce/manifest reload，AIP-120 提供 EditorPreviewAssets image/material 覆盖，AIP-200 提供 `.hbnmaterial` importer，AIP-210 提供材质文档/Undo/保存重开模型，AIP-220 提供 Material tab/材质编辑窗口，AIP-230 提供 parent GUID 依赖与子材质重导传播，AIP-240 提供 DCC 提取与事务式全局替换，AIP-250 完成材质 Phase 2 全流程测试/文档，AIP-300 生成并复制 asset_catalog，AIP-310 提供 meta v2/variant 地址与 report，AIP-320 提供 catalog/variant 选择服务，AIP-330 接入 registry logical alias，AIP-340 接入真实 load/register/release 与 remove API，AIP-350 提供编辑器 variant draft/group/catalog 预览，AIP-360 提供 C# HostApi v17 variant set/group/status，AIP-370 用真实 Parcel package 验证 texture/material/sprite/group/fallback/句柄，AIP-400 提供 scene metadata v9 `MaterialPropertyBlock` 场景/Prefab/deferred 往返，AIP-410 在 SceneResolve 写入/清理 ECS `HDRPMaterialProperty*`，AIP-420 已完成 ECS `MaterialPropertyRegistry` 实例属性打包与 HDRP variant material + D3D11 golden | `docs/44-asset-pipeline.md` §1；`Parcel/cpp/src/import/pipeline.cpp`、`resource_package.hpp`、`include/hbn/editor/editor_asset_import.hpp` |
| asset 热重载基础 | `hbn_asset` 已提供 EditorSimulate (`AssetConfig.playMode/simulateRoot/simulateManifest`)、`reloadManifest()` 与 `RenderAssetRegistry::reloadTexture/Material/Sprite`；Parcel `RescanSimulateAssets` 支持新增 GUID；reload 保持 index/id 并递增 revision | `include/hbn/asset/asset.hpp`、`src/asset/asset.cpp`、`include/hbn/asset/render_assets.hpp`、`src/asset/render_assets.cpp`、`Parcel/cpp/src/runtime/resource_package.cpp` |
| 变体/材质/LOD 缺口 | Parcel 无 per-asset import override；HDRP `RenderObject` 已提供 per-object variant；meshoptimizer 未编译 simplifier | `docs/44-asset-pipeline.md` §1；`hdrp-bgfx/src/render/scene/render_object.h`、`Parcel/third_party/CMakeLists.txt:99` |
| 渲染现代化基线（2026-12-04） | ecs-graphics `3d689b2` 与 hdrp-bgfx `d7cdbb1` 已本地冻结并记录 `deps.lock.json`；主 hdrp 工作树冻结后仍有其他会话改动，P2 使用 `*-modernization` worktree；origin 推送待做；两套渲染器都是 bgfx D3D11/Vulkan；`ForwardRenderer` 只取首相机，ecs offscreen 仅编辑器单视口；final pass 固定 linear->sRGB；RM-100/110 已实现 `PsoCacheConfig`/`BgfxCallback` cache 落盘、引擎 `psoCacheStats()`/`clearPsoCache()`/`setPsoCacheEnabled()` 和 `r.pso.*`；hdrp VT 仅在 `GraphMaterialSystem`；Parcel `TextureAsset` 有 mip 数组但无页目录；`AssetService::openRaw` 支持 archive range；FSR/DLSS 未接入；本机有 HDR 显示器与 CI GPU，无 RTX/NGX | `docs/50-rendering-modernization.md` §2/§6.2/§7.1；`src/render/render_device.cpp`；`E:/Learn/ecs-graphics-modernization/renderer/src/gfx/bgfx_callback.cpp`；`E:/Learn/hdrp-bgfx-modernization/src/gfx/bgfx_callback.cpp` |

## 2. 关键决策项（P0）

### 2.1 ImGui 停靠（已决定并验证）

- 采用 **v1.92.8-docking**，vendored 到 `third_party/imgui`
  （tag `v1.92.8-docking`，commit `b61e56346a92cfcaf1f43a545ca37b0b32239654`）。
- 渲染器已改为 `HBG_IMGUI_DIR` cache 变量；配置时传
  `-DHBG_IMGUI_DIR=E:/Learn/hobi_new/third_party/imgui`，未设置时才回退到 bgfx 自带版本。
- 验证：`hbg_imgui` 与 `hbg_app` 在 Debug 下编译通过（2026-11-23），无需改 DebugUI 代码。
- 编辑器启动时启用 `ImGuiConfigFlags_DockingEnable`，用 `ImGui::DockSpace`
  在工作区下方建立主停靠区，布局保存到 `editor-layout.ini`；渲染器自身的调试面板
  仍保持普通窗口。
- 一个进程只链接这一份 ImGui。

### 2.2 GLFW 单份（已落地并验证）

- 渲染器 `Dependencies.cmake`：`if(NOT TARGET glfw)` 才 `add_subdirectory`/`FetchContent`。
- insys：`INSYS_BUILD_BACKENDS` 控制 GLFW/RmlUi 库；`if(NOT TARGET glfw)` 才
  `find_package(glfw3 CONFIG REQUIRED)`。
- 验证工程：`C:\Users\chenfuling\AppData\Local\Temp\codemaker\hbn-preflight-glfw`，
  链接 `hbg_app` + `insys_backend_glfw`，Debug 构建通过；`glfw` 为单个 `STATIC_LIBRARY`。
- `insys_ui_rmlui` 也在 `INSYS_BUILD_DEMO=OFF` 下单独构建通过。
- 生产构建固定一份 GLFW 3.4（vendored 或 vcpkg override 3.4#1），由引擎先创建 target，或由渲染器创建。

### 2.3 parcel_hbg 不可用（已验证，D025 已改）

2026-11-23 临时工程把 `PARCEL_HBG_ROOT` 指向 `E:/Learn/ecs-graphics/renderer` 后，
`parcel_hbg` 编译失败：

- `asset_materializer.cpp` 100 个错误、`scene_render_bridge.cpp` 87 个、
  `parcel_material_system.cpp` 47 个、`material_mapping.cpp` 15 个、`settings_bridge.cpp` 6 个。
- 根因：源码按旧渲染器 API 编写。`hbg::asset` 缺 `TextureWrap/TextureFilter/TextureMipFilter/TextureSampler/SkinVertex`；
  `Mesh` 缺 `skinVertices`，`Skin` 缺 `name/joints`；
  `PipelineSettings/ShadowSettings` 字段漂移；`RenderScene` 缺 `nodes/animations/skins`。
- 只有 `shader_library_bootstrap.cpp` 能编译。

决策：不链接 `parcel_hbg`。只链接 `parcel_runtime`，在 `hbn::asset` 自研
Materializer / SettingsMapper / ShaderPackBuilder（D025）。

已验证的可用基线：临时工程 `hbn-preflight-parcel` 链接 `hbg_app + parcel_runtime`，
Debug 构建通过；`parcel_hbg` 已关闭。

构建要点：

- Parcel 必须 `add_subdirectory(E:/Learn/Parcel ...)`；只加 `cpp/` 会缺 `lz4.h`，
  因为 `third_party/` 才定义 `parcel_lz4/parcel_zstd/parcel_flatbuffers`。
- 禁用适配器：`PARCEL_HBG_ROOT` 指向不含 `src/render/scene/render_scene.h` 的目录，
  并留空 `PARCEL_HBG_BGFX_INCLUDE_DIR`；M0-01 给 Parcel 加 `PARCEL_BUILD_HBG=OFF`。

### 2.4 仓库历史与本地差异（2026-11-23 核实）

| 模块 | 发布仓库/HEAD | 本地状态 | 差异与处理 |
|---|---|---|---|
| ecs-graphics | `ecs_bgfx_render` main `ca3f9c2` | HEAD=`ca3f9c2`，工作区干净 | 已发布 8 个提交：CMake 覆盖、box picking/wireframe、instance property budget、box-pick smoke、docs、scene streaming、poll 错误传播/1M CI、streaming docs |
| input | `input_system` main `ed714d8`（子树仓库） | 父仓库 Unity fork；发布树含 `INSYS_BUILD_BACKENDS` | 发布树与本地代码一致，新增 backend 拆分开关 |
| anim | `hobi_animator` main `0b33e8e`（子树仓库） | 父仓库 `AnimancerPro` master `d19d582` | 本地 `AnimancerCpp/` 与发布树 **0 diff**；pin 有效 |
| camera | `cine_camera` main `0a642ab`（子树仓库） | 父仓库 `com.unity.cinemachine` main `59603d3` | 本地 `CineRig/` 与发布树 **0 diff**；pin 有效 |
| Parcel | `resource_manager` main `b066cfc` | HEAD=`b066cfc`，工作区干净 | 已发布 importer、文档与 ASan 计时 3 个提交 |

结论：三个曾滞后的远端已更新并推送；anim/camera pin 不变；`deps.lock.json` 已指向
`48928d4` / `b066cfc` / `ed714d8`。

## 3. 待核实（P1，进入对应里程碑前）

| 项 | 要确认什么 | 影响里程碑 |
|---|---|---|
| RmlUi 渲染接口 | 6.3 的 `Rml::RenderInterface` 已实现 geometry/字体纹理/图片纹理/scissor/transform + UI pass（view 4095）；`InputService::uiFrame` 已接鼠标/键盘文本/手柄虚拟导航与捕获阻断；1080p 10 文档 GPU 中位约 0.75–0.79ms；PNG 截图 golden、离屏 layer、opacity/brightness/color-matrix/blur/drop-shadow filter、clip mask、mask-image 与 box-shadow 已接入；PNG 容差 runner（单通道 <=2、差异像素 <=0.1%）已接入 | M7（部分） |
| openal-soft vcpkg | 已接入 OpenAL 设备/3D/WAV/OGG 解码、HRTF 请求、per-bus EFX reverb preset/crossfade/low-pass、逐 voice 遮挡 resolver、服务级 listener AABB environment zone、ECS `AudioReverbZone` 发布、原生 Parcel `AudioSourceMixComponent`/`AudioReverbZoneComponent` 与 archive raw WAV range streaming；`HBN.Audio.*` Script 保留为 legacy fallback | M7（部分） |
| 音频解码器 | WAV 内置 RIFF PCM/float、OGG 内置 `stb_vorbis`；clip/file/memory/asset 增量流式与后台 `StreamDecoder` 已落地 | M7（部分） |
| C# 宿主 | nethost/hostfxr 头文件位置、ALC 卸载实测、FlatBuffers C# 生成、PropertyBag managed bridge | M9 |
| Timeline 绑定 | 已实现 `PersistentId` 槽位、Animation Pose、Activation `Disabled`、Signal/Audio/Control 事件（含 TimeControl Start/SetTime/Stop、`searchHierarchy` 子层级、嵌套 Director、预实例化 prefab 池/运行时 source 与 particle 适配器）、`PrefabAssetSource`、`CpuParticleTarget` 与 `HBN.CameraTrack`；`CameraPipeline` 已接入 `render_smoke`，CineRig procedural body/aim 与 `SceneOcclusionQuery` 物理 provider 已接入；OpenAL `AudioService` 消费 Timeline audio 事件；音频总线/ECS AudioSystem 与游戏主循环接线已完成，文件/资产后台增量音频解码、HRTF/EFX reverb preset/crossfade/low-pass、逐 voice 遮挡 resolver、服务级 environment zone、ECS `AudioReverbZone` 与原生 Parcel `AudioSourceMixComponent`/`AudioReverbZoneComponent` 已接入，游戏主循环已接 `SceneOcclusionQuery`；包级 raw range streaming 已接入；GPU 粒子/VFX 按 D029/D036 在 hdrp-bgfx 与 ecs-graphics 双后端启用；D030 的 hbn_vfx CPU 便携后端两套渲染器共用，A/P1 已改共享 billboard sprite 批处理、曲线/排序/unlit、场景/Prefab 序列化、编辑器 Inspector、C# `Vfx` API 与 Timeline 共用模拟；B1 hdrp `.vfxb` GPU 路径已接；B2 ecs `.vfxb` 通过 `ExternalVfxPass` 接共享 VFX runtime（当前 unlit），双后端都有 GPU 截图/像素测试，ECS `vfx_smoke` 覆盖 reload/playback/spawn/despawn 与缺失资产回退；便携 `.vfx.json` 可用 `gpuAsset` 指向 `.vfxb` companion（双后端 `*_gpu_json_d3d11` 与游戏 `game_gpu_json` 覆盖）；编辑器视口已接一次/帧 `VfxSystem` 预览与视口相机 basis 覆盖；便携 sprite pass 已双后端接入 scene-depth 软粒子（D033，补丁 0002） | M6（ecs 后端完成） |
| 每实例动态 Skin | 已评估 1000×8 palette ≈512KiB/帧，动画空闲中位 0.48–0.65ms；绘制项 palette 偏移后置 | M5（已评估） |
| Metal | 渲染器 `RendererType` 分支清单、shader profile、能力降级 | M9/M15 |
| Parcel 导入器 | FBX/glTF 导入设置、材质映射与 hbg 材质差异 | M2 |
| Prefab 资产 | Parcel 是否有 Prefab 资产类型；无则用场景子集方案 | M3 |
| 本地化 | `hbn_l10n` 的 catalog/平铺表/fallback/占位符与跨语言校验已实现；`UiService` 已接 attach/自动 `data-l10n`/refresh/setLocalizedText，`attachAssetService` + `UiFileInterface` 已支持 `AssetService::openRaw` 内存流并回退文件根；编辑器已有 `tr()`/`editor/l10n/zh-Hans.json`、系统语言/`editor-settings.ini`/CJK 字体回退、可见文案接入、Localization Strings 面板与 `tools/check_l10n_coverage.py` 文案覆盖检查；`AssetService` 已支持基础包 + 语言包挂载与覆盖回退，并可通过 `scanLanguagePacks` 扫描/校验 package 与 userdata 下的已安装语言包；UI 已支持 `reloadDocuments`（保留 handle、释放 texture/geometry 缓存、重应用本地化、触发 `onLocaleChanged`）与 `UiConfig::fonts`/`loadFonts` 字体列表；`hbn_lang_pack` 已能按基础包 address/GUID 构建语言包 assets（Raw/Text/Texture parity），并生成 `locale.json`/`l10n.json`/`files.json`/`languages.json`（catalog/language table 输入、SHA-256、baseUrl/size）；`hbn.ui.ui raw image follows the active language pack` 覆盖语言包构建 + UI raw 图片双 Package 切换；`AudioSystem::handleLocaleChanged` 覆盖 active WAV 切换与 clip 缓存清理；`TimelineService::reloadLocalizedAssets` 覆盖 active Timeline、player 时间恢复、事件/时长校验与 strict 拒绝；`LocalizationRuntime` 覆盖 input/audio/Timeline pause → pack/locale 切换 → UI/Timeline reload → resume 与失败回滚，AUDIO-001/TIMELINE-001/RUNTIME-001 资产级测试共同覆盖 P2 验收；语言包安装已由 `asset::installLanguagePack*` 覆盖（本地/HTTP、SHA-256、原子替换、重试/取消），`LocalizationRuntime::setLanguagePackInstallSource` 已覆盖未安装语言自动下载/安装并切换，并会自动挂载已安装包、加载 `l10n.json` 翻译表；PKG-001 已让 `hbn_packager` 校验/复制语言包与可选基础 `l10n.json`、重建 `languages.json` 并写 `package.json` locale 元数据，`release.ps1` 支持 `-BaseL10n`/`-LanguagesDir`/`-LocalizationDir`；`RuntimeSession`/`hobi_new_game --scene` 已挂载本地化服务、支持 `--language`/`--language-settings`/`--languages-root`/`--default-locale` 并持久化 locale，packager 生成的 `run.bat` 已传入包内默认 locale/语言包/设置路径，未显式配置时 `RuntimeSession` 会读取 `package.json` 的 `locale.default`；TEST-004 已补回环 HTTP URL 下载、packager 语言包 smoke 与编辑器本地化面板测试；见 `docs/33-localization.md` | M7（部分） |

## 4. 许可证缺口（开源前必须补）

| 仓库 | 现状 | 动作 |
|---|---|---|
| ecs-graphics | 无 LICENSE | 加 MIT |
| Parcel | 根目录无 LICENSE（仅 third_party 自带） | 加 MIT + THIRD_PARTY_NOTICES |
| input_system | 无 LICENSE | 加 MIT |
| hobi_animator | 无 LICENSE | 加 MIT，且公开前做 IP 溯源 |
| cine_camera | 有 LICENSE | 核对是否 MIT，补 THIRD_PARTY_NOTICES |
| hobo_timeline | 无 LICENSE | 加 MIT，且公开前做 IP 溯源 |
| hdrp-bgfx | 无 LICENSE | 仅作上游参考；公开前决定是否补 |

## 5. 建议的 M0 前置验证（1-2 天）

1. **已完成（2026-11-23）**：Debug `hbg.exe` 在 D3D11/Vulkan 下 `--gfx-test` 通过
   （draw=2、compute=1、triangles=24）；再用 embedded BoxTextured 场景执行
   `--render-test --frames=3`，两后端均通过并写出 1280×720 截图。Vulkan 仅有
   `renderdoc.dll` 缺失警告（环境项，非渲染失败）。
2. **已完成（结论：不兼容）**：临时工程验证 `parcel_hbg` 对 fork 编译失败；改为
   `hbg_app` + `parcel_runtime`，Debug 构建通过；适配层改由引擎实现（D025）。
3. **已完成**：临时工程链接 `hbg_app` + `insys_backend_glfw`，确认单份 GLFW target 并构建通过。
4. **已完成**：用 v1.92.8-docking 编译 `hbg_imgui` 与 `hbg_app`，确认无需改渲染器 DebugUI 代码。
5. **已完成并发布（2026-11-23）**：anim/camera 子树与发布 HEAD **0 diff**；
   input `ed714d8`、Parcel `b066cfc`、ecs `ca3f9c2`（含 scene streaming 与 1M CI）已推送；
   `deps.lock.json` 已更新。Parcel 全量测试 228/228 通过；ecs 211/15917 通过，
   `--stream-test=1000000` 在 D3D11/Vulkan 通过 chunk 切换与清理。

这五项完成后再进入 M0-03 之后的构建骨架，可避免返工。

## 6. 模块库化（D028）

审计结果（2026-11-23）：

| 模块 | 可执行目标 | 现有开关 | 库模式处理 |
|---|---|---|---|
| ecs-graphics | `hbg`、`ecs_static_bench`、`ecs_render_smoke`、`ecs_graphics_tests`、`hbg_tests` | tests 有；`hbg` 与 `tools/` 无 | `EXCLUDE_FROM_ALL`；建议补 `HBG_BUILD_RUNTIME_APP`、`ECS_GRAPHICS_BUILD_TOOLS` |
| Parcel | `parcel_import_cli`、`parcel_pack_cli`、`parcel_tests`、fuzz、bench | tests/fuzz/bench 有；两个 CLI 无 | `EXCLUDE_FROM_ALL`；建议补 `PARCEL_BUILD_CLI_TOOLS` |
| input | `insys_demo`、`insys_editor*`、`insys_tests`、`asset_bake` | `INSYS_BUILD_TESTS/DEMO/BACKENDS/TOOLS/EDITOR` | `BACKENDS=ON`，其余 OFF；GLFW/RmlUi 库不再被 DEMO 连带关闭 |
| anim | `anim_validate`、`anim_converter`、`anim_calibrate`、`anim_bench`、`anim_tests` | 除 `anim_validate` 外均有 | 设 OFF；建议把 validator 纳入 `ANIM_BUILD_TOOLS` |
| camera | `cinerig_*` examples/tests | `CINERIG_BUILD_TESTS/EXAMPLES` | 全部设 OFF |
| timeline | `timeline_dump/bench/playable_to_json/studio_service` | `TIMELINE_BUILD_*` 齐全 | 全部设 OFF |

2026-11-23 已改 input：新增 `INSYS_BUILD_BACKENDS`，把 `insys_backend_glfw` 与
`insys_ui_rmlui` 从 `INSYS_BUILD_DEMO` 拆出；引擎以 `BACKENDS=ON`、`DEMO=OFF` 消费。

Parcel 必须从根目录引入（`third_party/` 定义 lz4/zstd/FlatBuffers）；`parcel_hbg`
因 API 不兼容不参与构建（D025）。

机制（除已列出的个别拆分外，不需要改模块源码）：

1. 引擎在 `add_subdirectory` 之前把模块的 test/demo/tool 选项设为 OFF。
2. 所有模块用 `add_subdirectory(... EXCLUDE_FROM_ALL)`，未被引擎链接的可执行目标不会构建。
3. 模块仓库独立开发时默认仍为 ON，测试/demo 不受影响；引擎不删除、不复制这些目标。
4. 引擎只链接库 target，禁止链接模块可执行文件或把它们加入 `add_custom_command`。
5. 构建期工具（shaderc、IDL 生成、导入器）使用预生成产物，或由显式的
   `HBN_BUILD_HOST_TOOLS=ON` 单独构建，不进入游戏/编辑器依赖图。

选项矩阵：

```cmake
set(ECS_GRAPHICS_BUILD_TESTS OFF)
set(HBG_BUILD_TESTS OFF)
set(HBG_BUILD_SHADER_TOOLS OFF)
set(HBG_BUILD_SHADERS OFF)
set(HBG_IDL_CODEGEN OFF)
set(PARCEL_BUILD_TESTS OFF)
set(PARCEL_BUILD_FUZZER OFF)
set(PARCEL_BUILD_BENCHMARKS OFF)
set(INSYS_BUILD_TESTS OFF)
set(INSYS_BUILD_DEMO OFF)
set(INSYS_BUILD_BACKENDS ON)
set(INSYS_BUILD_TOOLS OFF)
set(INSYS_BUILD_EDITOR OFF)
set(INSYS_BUILD_EDITOR_WEB OFF)
set(ANIM_BUILD_TESTS OFF)
set(ANIM_BUILD_TOOLS OFF)
set(ANIM_BUILD_SAMPLES OFF)
set(ANIM_BUILD_ANIM_PACK OFF)
set(CINERIG_BUILD_TESTS OFF)
set(CINERIG_BUILD_EXAMPLES OFF)
set(TIMELINE_BUILD_SAMPLES OFF)
set(TIMELINE_BUILD_TOOLS OFF)
set(TIMELINE_BUILD_TESTS OFF)
```

建议的模块内加固（等 M0-01 把各仓库纳入版本管理后再提交）：

- input：**已应用**（`INSYS_BUILD_BACKENDS` 拆分 + GLFW target 守卫）。
- `ecs-graphics/CMakeLists.txt`：用 `ECS_GRAPHICS_BUILD_TOOLS` 包住 `add_subdirectory(tools)`。
- `ecs-graphics/renderer/CMakeLists.txt`：用 `HBG_BUILD_RUNTIME_APP` 包住 `add_executable(hbg ...)`。
- `Parcel/cpp/CMakeLists.txt`：用 `PARCEL_BUILD_CLI_TOOLS` 包住两个 CLI 及其 POST_BUILD；
  新增 `PARCEL_BUILD_HBG`（默认 OFF 时跳过 `parcel_hbg`）。
- `AnimancerCpp/CMakeLists.txt`：把第 162 行 `add_subdirectory(tools/anim_validate)` 移入 `if(ANIM_BUILD_TOOLS)`。

验收：引擎构建输出目录中不出现上述任何模块可执行文件；`hbn_min` 只链接库 target。

## 7. 当前缺口（按优先级）

1. hdrp-bgfx 主工作树在本地冻结后仍有其他会话改动；P2 patch/验证使用
   `E:/Learn/hdrp-bgfx-modernization`，origin 推送待做。
2. 模块 LICENSE/公告文件、hdrp-bgfx 处理与剩余模块库化加固；引擎仓库已初始化。
3. Parcel→hbg 适配层（Materializer/SettingsMapper/ShaderPackBuilder）按 fork API 实现（M2）。
4. C# 宿主、Metal、每实例 Skin 性能（第 3 节）；RmlUi 截图容差 runner（layer、
   opacity/color-matrix/blur/drop-shadow、clip mask、mask-image、box-shadow 与
   1080p UI 预算）已完成。
5. 2026-12-04 15:27 并行 terrain splat 改动依赖 ecs 主工作树未提交的
   `ExternalTerrainSplatPassContext`；RM-100 前需提交/冻结该 API 或合入现代化基线。

## 8. P2 次级运动/布料/软体/破坏 preflight（2026-12-03）

以下事实用于 `docs/45-secondary-motion.md` 与 `docs/46-destruction.md` 的实现，
不改变 beta 已发布范围：

| 项 | 结论 | 证据 |
|---|---|---|
| Jolt 版本 | 5.6.0；vcpkg 已安装；`SoftBody` 头文件与源在构建内 | `build/vcpkg_installed/vcpkg/status`、`Jolt/Jolt.cmake` |
| Jolt SoftBody 状态 | 官方注释仍标为 development；有 `CreateAndAddSoftBody`、`SoftBodySharedSettings`、`SkinVertices` | `Jolt/Physics/SoftBody/*` |
| 引擎软体缺口 | `PhysicsWorld` 当前没有 soft body API；现有同步模式可复用 Joint/Vehicle/Ragdoll | `src/physics/physics.cpp` |
| 场景 metadata | 当前最高 v6（v5 + SpringBone）；SoftBody/Destructible 继续追加 v6 记录 | `src/scene/scene_format.cpp` |
| ECS 变形冲突 | `EcsBridge::updateDeformation` 的 `frame.cpuSkinning` 是整帧全局开关 | `src/render/ecs_bridge.cpp` |
| HDRP 动态顶点 | `MaterialSystem` 已有 skin/morph 动态顶点缓冲与 `updateDeferredMeshes` | `hdrp-bgfx/src/render/material/material_system.*` |
| Ragdoll | ECS `Ragdoll` 已有自动同步与 `active` 开关；角色死亡可激活 | `src/physics/physics.cpp:2396` |
| 动画覆盖 | `AnimationPlayer.playing=false` 仍会采样写 joint；角色死亡需移除组件 | `src/scene/animator.cpp` |
| 破坏接触 | `PhysicsContact` 无冲量字段；v1 用显式伤害/相对速度阈值 | `include/hbn/physics/physics.hpp` |
| 模块模式 | 新模块应走 `hbn_module_add`、可选选项、`EXCLUDE_FROM_ALL`、contract 测试 | `cmake/Modules.cmake`、`src/CMakeLists.txt` |

实施前仍需在 SM0 实测：

- 1k 顶点旗帜 × 8、512 顶点披风 × 4 的 Jolt step/提取/上传耗时。
- 同帧蒙皮角色 + 布料在 ecs-graphics/hdrp-bgfx 的 D3D11 + Vulkan 出图。
- `SkinVertices` 使用上一帧 joint world 的视觉延迟是否可接受。
- 软体顶点/面数上限与全局 active soft body 上限。

2026-12-04 更新：`SceneDestructibleRecord` 已使用 v6 预留 section 落地，
Scene/Prefab/deferred/cell 往返与 detachableParts 重映射通过；角色破坏通过
激活 Ragdoll、移除 AnimationPlayer/CharacterController 实现；`.hbnfracture`
已接入 packager 校验。破坏 render golden 仍受外部渲染器构建阻塞。
