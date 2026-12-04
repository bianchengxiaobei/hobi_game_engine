# 03 模块与插件

## 1. 两级模块

| | 静态模块（Native） | 动态插件（Extension DLL） |
|---|---|---|
| 构建 | 静态库 + `hbn::IModule` | DLL + C ABI 描述符 |
| 组件 | entt 组件 + `entt::meta` | 仅 POD，稳定 64 位 ID，存入 `ForeignComponentStore` |
| 系统 | 直接注册 `SystemScheduler` | 通过 `HbnHostApiV1` 回调 |
| 生命周期 | 编译期开关 | 启动加载；PIE 重启时重载；不做任意时刻卸载 |
| 性能 | 全速 | 扩展级（不承诺热路径） |
| 用途 | 引擎内置 | 第三方扩展、Mod、工具 |

## 2. 静态模块契约

```cpp
namespace hbn {

struct ModuleContext {
    World& world;
    RenderService* render;
    AssetService* asset;
    AudioService* audio;
    UiService* ui;
    InputService* input;
    PlatformService* platform;
    DiagnosticsService* diagnostics;
};

class IModule {
public:
    virtual ~IModule() = default;
    virtual const ModuleDesc& desc() const = 0;
    virtual bool attach(ModuleContext& ctx) = 0;
    virtual void detach(ModuleContext& ctx) = 0;
};

struct ModuleDesc {
    const char* name;
    uint32_t apiVersion;              // HBN_MODULE_API_VERSION
    const char* const* dependencies;  // nullptr 结尾
    bool optional;                    // 缺失时是否允许降级
};

}

#define HBN_MODULE(DESC, TYPE) \
    extern "C" HBN_EXPORT const hbn::ModuleDesc* hbn_module_desc() { return &(DESC); } \
    hbn::IModule* hbn_create_module() { static TYPE instance; return &instance; }
```

CMake：

```cmake
hbn_module_add(hbn_audio
    SOURCES src/audio/...
    PUBLIC_INCLUDE include
    DEPS hbn_core hbn_world hbn_asset
    PRIVATE_DEPS openal-soft::openal
    OPTIONAL)
```

`hbn_module_add` 负责：创建 target、设警告/CRT、写入模块清单、生成 `modules.gen.cpp`、
注册契约测试。新增模块只改一行。

M0-08 已落地 `hbn::IModule`/`ModuleDesc`/`ModuleContext` 与 `ModuleRegistry`；
服务指针在对应模块接入前保持空，可选模块缺依赖时跳过。

## 2.1 库模式与独立模式（D028）

- **引擎构建 = 库模式**：模块只产出静态库（以及必要的运行时 DLL 插件），不产出
  demo/test/tool 可执行文件。
- **模块仓库 = 独立模式**：保留自己的 demo/test/tool，供单独开发与模块 CI 使用；
  这些目标不进入引擎依赖图。
- 引擎引入模块时先关闭其选项，再用 `EXCLUDE_FROM_ALL`：

```cmake
set(INSYS_BUILD_TESTS OFF)
set(INSYS_BUILD_DEMO OFF)
set(INSYS_BUILD_TOOLS OFF)
add_subdirectory("${HBN_INPUT_ROOT}" "${CMAKE_BINARY_DIR}/modules/input" EXCLUDE_FROM_ALL)
```

- 引擎只允许链接模块库 target；禁止链接模块可执行文件，或把它们放进
  `add_custom_command`/`add_custom_target`。
- 构建期工具（shaderc、IDL 生成、导入器）使用预生成产物，或由显式的
  `HBN_BUILD_HOST_TOOLS=ON` 单独构建。
- 验收：引擎构建输出目录不出现模块可执行文件；`hbn_min` 只链接库。
- 完整选项矩阵与需加固的模块见 `docs/18-preflight-checklist.md` 第 6 节。

## 3. 模块清单（beta）

| 模块 | Target | 依赖 | 提供服务 | 关键系统 |
|---|---|---|---|---|
| core | `hbn_core` | 无 | 日志/断言/时间/线程/ID/math 别名/Job 系统（`jobs::parallelFor`）/`profile::FrameProfiler` | - |
| platform | `hbn_platform` | core | `PlatformService`、`processMemoryStats` | - |
| world | `hbn_world` | core | `World`、调度、命令缓冲 | - |
| plugin | `hbn_plugin` | core, platform, world | `PluginHost`、`PluginManager`、`PluginLibraryCache`、`ForeignComponentStore`、`SandboxHostController`、`SandboxAssetBridge`、`SandboxPluginRuntime` | 插件加载/系统/POD 组件/热重载；V3 host/child、资产命令桥和 game/editor sandbox runtime |
| reflection | `hbn_reflection` | core | `ComponentBinder`、meta 注册 | - |
| diagnostics | `hbn_diagnostics` | core, platform | `DiagnosticsService`、`CvarRegistry`、`ConsoleService`、`debug_cvars` | 统计、崩溃、Tracy、运行时 CVar/Console 与首批调试 CVar 注册 |
| l10n | `hbn_l10n` | core | `LocalizationService`、`Catalog`、`TranslationTable` | 平铺文案表、catalog、fallback、占位符校验 |
| input | `hbn_input` | core, platform | `InputService`（insys） | InputSystem |
| asset | `hbn_asset` | core, platform | `AssetService`（Parcel） | Streaming |
| render | `hbn_render` | core, platform, world | `EcsBridge`、`RenderDevice`（Capability/截图/GPU capture/GPU markers）、`RenderSubmitSystem`、`DebugDraw` | TransformSystem/Extraction/EcsBatchBuilder/ForwardRenderer |
| scene | `hbn_scene` | world, asset, animation, camera, platform, render(private) | 场景/设置/存档/Prefab、SceneResolve、相机/灯同步、动画播放 | SceneLoader/SceneSettingsLoader/SceneWriter/Prefab/SceneResolveSystem/CameraSyncSystem/LightSyncSystem/AnimatorSystem |
| physics | `hbn_physics` | core, world, scene; Jolt(private) | `PhysicsWorld` | Jolt 刚体/碰撞、height field、SoftBody 创建/销毁/顶点/法线、角色/射线 layer mask、ECS Transform 同步 |
| physics2d | `hbn_physics2d` | core, world, scene; Box2D(private, optional) | `Physics2DWorld` | Box2D 2D 刚体/碰撞、sprite 形状、层掩码、sensor、raycast、2D joint、ECS Transform 同步 |
| animation | `hbn_animation` | core; AnimancerCpp(private, optional) | `AnimationClip`/`Skeleton`/`Pose` 采样 | - |
| secondary | `hbn_secondary` | core, world, scene, animation, asset; physics(private), Parcel JSON(private, optional) | `ModuleInfo`/`Capabilities`；SpringBone 组件、scene metadata v6、Verlet/碰撞/限角求解器与 Update 系统已落地；SoftBody PhysicsWorld API、`.hbncloth` 解析/hash/设置缓存、`SoftBodySystem`/SkinVertices/状态提取、session DynamicMeshSink、SoftBody 场景/Prefab metadata 与 packager 校验已落地 | P2，默认 `HBN_ENABLE_SECONDARY=ON`，不进入 `hbn_min` |
| destruction | `hbn_destruction` | core, world, scene, asset; physics(private), Parcel JSON(private, optional) | `ModuleInfo`/`Capabilities`、`FractureProvider` POD 接口、`PrebakedFractureProvider`、`FractureRequest`/`FractureChunkDesc`/`FractureMeshUpdate`、`Destructible`/`DestructibleState`、`FractureAsset`/`FractureAssetCache`、`DestructionSystem`、`DebrisTag`/`DebrisChunk`/`RigidBodyImpulse` | 预碎片/运行时 Voronoi 共用 provider；`.hbnfracture` v1 解析/校验/缓存、掩体流程/碎块刚体/凸包回退/首步冲量、角色 Ragdoll/可拆卸部件、scene metadata v6/Prefab/deferred/cell、packager `.hbnfracture` 校验已落地；destruction render golden 待外部渲染器恢复 | P2，默认 `HBN_ENABLE_DESTRUCTION=ON`，不进入 `hbn_min` |
| camera | `hbn_camera` | world | `CameraService` | CameraRigSystem |
| timeline | `hbn_timeline` | world, asset, scene; anim(private) | `TimelineService` | TimelineSystem |
| vfx | `hbn_vfx` | core, world, asset, scene, render(private) | `VfxSystem`、`VfxEmitter`、`VfxSimulation`、`VfxCaps`（统一 API；A CPU 粒子，B1 hdrp `.vfxb` GPU） | CPU 粒子共享 billboard sprite 批处理、曲线/排序、scene-depth 软粒子与 unlit；便携 `.vfx.json` effect asset；hdrp `assetPath` 走实例 handle，支持动态生命周期/播放控制/属性；ecs 走便携降级或缺失资产回退；场景/Prefab/编辑器/C# 已接 |
| audio | `hbn_audio` | core, asset | `AudioService` | AudioSystem |
| ui | `hbn_ui` | core, input, render（l10n 可选） | `UiService`（RmlUi 文档/输入捕获/本地化 attach/setLocalizedText） | UiLayout/RmlUi render pass |
| script_csharp | `hbn_script_csharp` | core、world、scene；FlatBuffers private；组件桥 manifest 生成 | `ScriptService`、`ScriptUpdateSystem`、`ScriptCompiler`、`ScriptHotReloadController` | hostfxr/ALC + FlatBuffers PropertyBag + ECS Script + managed Entity/Transform 生命周期 + manifest 生成的组件 Get/Set/Has（LocalTransform/Layer/Camera）+ Physics/Character host callback + dotnet build 触发 |
| session | `hbn_session` | core、world、platform、asset、scene、render、physics、camera、animation、script_csharp（physics2d 可选）；app public | `RuntimeSession`、`RuntimeSystems`（场景、变换、物理/2D、脚本、动画、相机、渲染、截图） | 持有/组合单 World 的运行时阶段，供 CLI run、game 默认 scene 路径/PIE 共用；可选 physics2d/audio/timeline/UI/VFX/nav/AI/streaming 已接入并按 target/选项降级；`attachWithScripts` 复用编辑器 ScriptService |
| editor | `hbn_editor` | script_csharp、scene、world、asset、platform、core、diagnostics；session（可选） | `EditorConsole`、`EditorConsoleCommands`、`EditorConsoleBatch`、`ScriptBuildPanel`、`EditorPackPanel`、`EditorAssetBrowser`、`EditorAssetDrop`、`EditorHierarchy`、`EditorInspector`、`EditorCommandStack`、`EditorEntityOps`、`EditorViewportCamera`、`EditorPieSession`、`EditorSceneSnapshot`、`EditorProfilerModel`、`CSharpEditorUiHost` | `hobi_editor` ImGui 脚本编译/热重载/可点击与过滤/上下排序/拖拽改父级/Shift/Ctrl 多选/Ctrl+A 全选/多选中心 gizmo/可编辑变换/Transform 增删与 Name/Layer/Disabled/Script 检查器/脚本类型列表/编辑快照 Undo/Redo/相机轨道缩放聚焦/PIE 独立 World 快照 + play World 脚本 tick/场景快照保存加载/Package 面板调用 hbn_packager/Parcel manifest 资产列表过滤选择/MeshAsset 插入场景/Console 命令输入、历史、补全、过滤、Dry run、JSONL Run batch 与写命令 Undo 桥接；LocalTransform 实体立方体预览/地面网格/统计/选中高亮/鼠标轨道缩放/GPU 场景点选（CPU 回退）/X/Y/Z 移动/旋转/缩放 gizmo/世界本地坐标/Shift 吸附/递归删实体/浅拷贝；通用 MeshRenderer 桥接、GPU 场景点选与 ImGui 编辑器壳、主菜单/Viewport/Panels/Inspector 停靠、C# 声明式工具面板（含 collectible ALC 热重载、实体可选列表、Name/Disabled/Transform/MeshRenderer/SpriteRenderer/Camera/Light/AudioSource/RigidBody/Collider/RigidBody2D/Collider2D/Joint2D/Joint/CharacterController/WheeledVehicle/Ragdoll/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/Morph/Animation/BlendTree/IK/CompoundCollider/VideoPlayer/Script/SpriteMask/NavAgent/NavMeshVolume/BehaviorTree/VfxEmitter 编辑与组件增删）已接入 |
| game | `hobi_new_game` | 全部 | 可执行 | - |

`hobi_cli`、`hobi.ps1` 与 `hbn_packager` 是应用/宿主工具；`hobi_editor` 是 `hbn_editor`
模块的可执行壳，不新增独立模块。`hobi_cli` 只链接 `hbn_editor`/`hbn_session` 等公共库，
不进入 `hbn_min`，也不跨插件 ABI。CLI 的 `project doctor`/`--audit-log`/toolchain 校验
只调用公共接口，不直接访问模块私有头。

M0-13 的 `hbn_full` 是接口聚合 target：`hbn_min` + `hbn_plugin` + `hbg_app`/`ecs_core`/
`ecs_gpu` + Parcel 五个库、insys 后端、anim、timeline、cinerig。M1 另加 `hbn_input`
（insys action 快照）与 `hbn_app`（平台/时间/帧循环）；M2 加入 `hbn_asset`
（Parcel AssetSystem/ResourcePackage 封装与 RenderAssetRegistry→hbg RenderScene
材质化）；M3 加入 `hbn_scene`（SceneLoader、SceneWriter、Prefab、组件词汇、SceneAsset 与场景设置加载）；
M4 起加入 `hbn_render`（TransformSystem、RenderWorld 提取、EcsBatchBuilder、
`RenderDevice`/`RenderSubmitSystem` 与 `hbn::components` 别名）；`hbn_scene` 增加
`SceneResolveSystem`，将 `MeshRenderer` 的资产 GUID 解析为渲染组件。`hobi_new_game`
链接这些 target。
真正的服务模块在 M1/M4 逐步替换这些底层 target。

后置模块：`hbn_streaming`（世界分区/流式/HLOD）、`hbn_terrain`、`hbn_water`、
`hbn_vegetation`、`hbn_video`、`hbn_net`、`hbn_nav`、`hbn_ai`、`hbn_asset_import`、
`hbn_script_lua`、`hbn_script_python`。`hbn_asset_import` 是离线/编辑器侧 source
扫描/状态、导入、规则、依赖图和 pack facade；不进入 `hbn_min`，Parcel 缺失时以
stub 编译，任务见
`docs/44-asset-pipeline.md`。`hbn_terrain` 已落地 `.hbnterrain` schema、R16/R32
heightfield、RGBA8 splat 解码、descriptor+payload 装配置、4 级 LOD/skirt 网格、
CPU 高度采样/LOD 滞回、程序化 mesh 注册、chunk cache 预算、MeshRenderer 实体与
heightfield 碰撞接线；文件与 `AssetService` 包内 payload 加载、程序化 mesh
延迟移除队列、自动 LOD 接缝裙边、splat atlas/标准材质已完成，atlas 已按
固定槽位自动接入 chunk cache；Tier 1 atlas 初始上传与 `imageRevisions` 驱动的
槽位重传已由双端 render smoke 验证，双端接缝渲染后续。
`hbn_vegetation` 已以 `HBN_ENABLE_VEGETATION` 落地 `.hbnveg` schema 1、
R8/RGBA8 密度图解码、确定性 jittered-grid 散布、坡度/高度过滤、32 m chunk
分桶，以及 `VegetationChunkRenderSystem` 的 prototype 合并、material 分组、
距离 LOD/滞回、`Disabled` 剔除、程序化 mesh/MeshRenderer 接线与已注册 species GUID 的
CPU prototype 解码，并提供内存/文件/AssetService 包内同步加载、
`VegetationAsyncLoader` 异步 request/poll、`VegetationPrototypeLoader` species mesh/material
异步解析、最近优先 100k 实例预算与 cell 重载稳定 key，接 `StreamingService` 生命周期的
`VegetationCellContentProvider`，以及自动生成 placement/chunk 的
`VegetationCellRenderer`；session/game/editor PIE 已由 `VegetationRuntime` 组合，
双端 D3D11 golden 与 gameplay 静态碰撞已接，编辑器基础密度面板已接。
`hbn_water` 已以 `HBN_ENABLE_WATER`（默认 ON）落地 `.hbnwater` schema 1、本地/
AssetService 包内加载、地形裁剪水面网格、浅深色/岸边 alpha 纹理与程序化透明材质，
`WaterCellContentProvider`/`WaterRuntime` 接 `StreamingService` cell 生命周期；
双端 golden、世界 WaterSettings 引用和 viewport 绘制/代理预览后续；基础
`EditorWaterPanel` sidecar/volume 编辑已接。`hbn_vfx` 已进入
A(P1) + B1 阶段（CPU 便携后端批处理/曲线/场景编辑/C# + hdrp `.vfxb` GPU），ecs GPU 仍后置；
`hbn_streaming` 已有 cell 槽位、`WorldPartition`、`CellState`、`StreamingPlan`、
`.hbnworld` 解析、同步/异步 `StreamingService` 与 `AssetCellSceneSource`；
异步 Ready 文档经 `SceneLoader::instantiateDeferred` 在 EndFrame 提交；
cell 生命周期事件经 `World::events()` 派发，`ICellContentProvider` 可注入
sidecar 内容，`.hbnworld` 支持 `registerWorldMigration` 迁移链；
`bakeWorldPartition` 提供确定性 cell 切分核心，`hbn_world_bake --partition`
输出 cell `.hbns` 与 `.hbnworld`，`--package` 额外输出 Parcel SceneAsset 包与
`sceneMetadata` sidecar，`--manifest-cache` 输出二进制 `.hbnworldc`；
跨 cell 组件引用默认保留并标记两侧 cell 为 `alwaysLoaded`；
`WorldPartitionPanel` 提供编辑器 cell 列表/状态数据模型；
`WorldPartitionCellEditor` 支持 `.hbns` cell 的独立 World 打开/保存；
`LocalCellSceneSource` 为编辑器 PIE 读取本地 cell；
`StreamingService` 支持 pin、一次性 force load/unload 与调试统计/最后错误。
`HBN_ENABLE_STREAMING` 默认 OFF。
大世界模块规划见 `docs/23-large-world.md`。
AI 与导航模块（`hbn_nav`、`hbn_ai`）规划见 `docs/25-ai-navigation.md`；
`hbn_nav` 已以 `HBN_ENABLE_NAV`（默认 OFF）落地单 tile 构建/查询与
`NavAgentSystem`；`hbn_ai` 已以 `HBN_ENABLE_AI`（默认 OFF）落地
BehaviorTree.CPP XML/JSON、内置节点与黑板/输出队列，测试待复跑。
视频模块（`hbn_video`）按 D038 规划：FFmpeg(vcpkg 默认动态库) + VP9/Opus/WebM，
双后端 GPU YUV，运行时 codec 白名单；模块边界、阶段与验收见 `docs/27-video.md`。
V0 骨架、V1 VP9 解码、V2 Opus/PCM/A-V、V3a fullscreen GPU YUV、V3b
ecs/hdrp surface pass、V4a 字幕/UI overlay 与 V4b Timeline `HBN.VideoTrack`
已落地，默认 `HBN_ENABLE_VIDEO=OFF`；golden 已覆盖双后端 surface/fullscreen。

## 4. 服务接口（跨模块唯一通道）

```cpp
struct RenderService {
    virtual RenderWorld& renderWorld() = 0;
    virtual render::RenderScene& scene() = 0;
    virtual void requestView(const ViewRequest&) = 0;
    virtual void submitFrame() = 0;
};

struct AssetService {
    virtual AssetHandle load(AssetGuid, LoadPriority) = 0;
    virtual bool ready(AssetHandle) const = 0;
    virtual std::span<const std::byte> bytes(AssetHandle) const = 0;
    virtual void release(AssetHandle) = 0;
};

struct AudioService { /* play/stop/bus/listener */ };
struct UiService { /* document/load/focus */ };
struct InputService { /* action/axis/snapshot/haptic */ };
struct PlatformService { /* window/file/dialog/clipboard/ime */ };
struct DiagnosticsService { /* log/metrics/tracy markers */ };
```

服务在 `attach` 时写入 `registry.ctx()`；缺失服务由 `Null*` 实现替代。

## 5. 动态插件 ABI

### 5.1 导出

```c
#define HBN_PLUGIN_ABI_VERSION 1u
#define HBN_HOST_API_VERSION   1u

typedef uint64_t HbnEntity;
typedef uint64_t HbnAsset;

typedef struct HbnComponentDesc {
    uint32_t struct_size;
    const char* name;
    uint64_t type_id;
    uint32_t size;
    uint32_t alignment;
    uint32_t version;
    uint32_t flags;
} HbnComponentDesc;

typedef struct HbnAssetTypeDesc {
    uint32_t struct_size;
    const char* name;
    const char* extension;
} HbnAssetTypeDesc;

typedef struct HbnSystemDesc {
    uint32_t struct_size;
    const char* name;
    int32_t phase;                 // FramePhase 序号
    int32_t priority;
    void (*update)(void* user_data, float dt);
    void* user_data;
} HbnSystemDesc;

typedef struct HbnPluginDescV1 {
    uint32_t struct_size;
    uint32_t api_version;
    const char* name;
    const char* version;
    const char* const* dependencies;
    int32_t (*attach)(void* host, const HbnHostApiV1* api);
    void    (*detach)(void* host);
} HbnPluginDescV1;

const HbnPluginDescV1* hbn_plugin_desc_v1(void);
```

插件 DLL 由 CMake `WINDOWS_EXPORT_ALL_SYMBOLS`/默认可见性导出该符号，不依赖平台宏。

### 5.2 宿主 API（只追加，不修改旧字段）

```c
typedef struct HbnHostApiV1 {
    uint32_t struct_size;
    uint32_t abi_version;

    uint64_t (*register_component_type)(void* w, const HbnComponentDesc* desc);
    HbnEntity (*create_entity)(void* w);
    void (*destroy_entity)(void* w, HbnEntity);
    void* (*get_component)(void* w, HbnEntity, uint64_t type_id);
    int32_t (*add_component)(void* w, HbnEntity, uint64_t type_id, const void* data);
    void (*remove_component)(void* w, HbnEntity, uint64_t type_id);

    void (*register_system)(void* w, const HbnSystemDesc* desc);
    void (*log)(int32_t level, const char* category, const char* msg);
    HbnAsset (*load_asset)(void* w, const char* guid);
    void (*release_asset)(void* w, HbnAsset);

    // V1 追加字段：资产类型注册
    uint64_t (*register_asset_type)(void* w, const HbnAssetTypeDesc* desc);
} HbnHostApiV1;
```

规则：

- 只允许 C 类型：指针 + 长度、`int32_t` 错误码、`uint64_t` 句柄。
- 插件描述符与宿主 API 都带 `struct_size`；版本不匹配或结构过小时加载失败。
- `attach` 收到的 `HbnHostApiV1*` 在宿主生命周期内稳定；插件可缓存。
- 插件系统以「实体快照 + 回调」方式迭代，不暴露 entt view。
- 插件不得注册渲染 pass；需要绘制时通过宿主 API 提交自定义 draw（后置）。

### 5.3 稳定组件 ID

`type_id = FNV1a64("plugin.<namespace>.<Type>")`。引擎维护全局表，冲突即加载失败。
POD 组件存储于 `ForeignComponentStore`（类型擦除池，按 ID 索引，按实体键索引），
由引擎负责生命周期；插件退出时连同实体销毁。

M0-09 已落地 `hbn_plugin`：`PluginHost` 加载前校验 `struct_size`/ABI 版本；
`ForeignComponentStore` 负责 POD 类型注册、对齐分配、实体键索引与卸载清理。

M0-10 已落地 `hbn_diagnostics`：默认日志目录 `%LOCALAPPDATA%/hobi_new/logs`，
旋转文件 sink、多 sink 订阅、Windows minidump（`crashes/`）、Tracy 初始化、
`CvarRegistry`、`ConsoleService` 与 `debug_cvars`（首批 12 个调试 CVar，含
`r.pso.cache`/`r.pso.warmup`，以及 `cvar.list/get/set/reset`、`time.scale`、
`time.paused` 命令）；`hbn_min` 已聚合 core/platform/world/diagnostics。

### 5.4 加载/卸载

| 场景 | 行为 |
|---|---|
| 启动 | 读取 `modules.json`，校验 API 版本、依赖拓扑，调用 attach |
| PIE 重启 | 先 detach 全部插件系统，释放插件资产，再重载脚本域；不 FreeLibrary |
| 退出 | detach -> 卸载资产 -> FreeLibrary |
| 崩溃隔离 | 插件异常被宿主捕获并禁用该插件；记录日志 |

当前代码已落地 V1 单插件 `PluginHost` 清理与 `PluginManager` 多插件、帧边界
quiesce、热重载、PIE suspend 与基础状态/统计；V2 第一阶段已加入主线程校验、
异常/SEH 包裹、资源配额、看门狗与组件字节统计，长时 soak/详细泄漏报告待补；
进程外沙箱属 V3。规划与验收见 `docs/28-plugin-lifecycle.md`。

## 6. 模块清单文件

```json
{
  "schema": 1,
  "modules": [
    { "name": "render", "enabled": true },
    { "name": "audio",  "enabled": true },
    { "name": "video",  "enabled": false }
  ],
  "plugins": [
    { "path": "plugins/hello.dll", "enabled": true }
  ]
}
```

构建期开关与运行期清单取交集；运行期不允许启用未编译的静态模块。

## 7. 验收用例

1. `hbn_min`（core+platform+world+diagnostics）构建并运行 headless smoke。
2. 任意非核心模块关闭后构建、启动、降级运行（缺服务用 Null 实现）。
3. `plugins/hello`：注册 POD 组件 + 系统 + 资产类型；启动加载、PIE 重载、退出干净卸载。
4. 契约测试：attach/detach 幂等、依赖缺失时报错清晰、API 版本不匹配时报错。
5. `tools/new_module.py` 生成的新模块可直接编译并通过契约测试。
