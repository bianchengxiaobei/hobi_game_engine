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
| core | `hbn_core` | 无 | 日志/断言/时间/线程/ID/math 别名 | - |
| platform | `hbn_platform` | core | `PlatformService` | - |
| world | `hbn_world` | core | `World`、调度、命令缓冲 | - |
| plugin | `hbn_plugin` | core, platform, world | `PluginHost`、`ForeignComponentStore` | 插件加载/系统/POD 组件 |
| reflection | `hbn_reflection` | core | `ComponentBinder`、meta 注册 | - |
| diagnostics | `hbn_diagnostics` | core, platform | `DiagnosticsService` | 统计、崩溃、Tracy |
| input | `hbn_input` | core, platform | `InputService`（insys） | InputSystem |
| asset | `hbn_asset` | core, platform | `AssetService`（Parcel） | Streaming |
| render | `hbn_render` | core, platform, world | `EcsBridge`、`RenderDevice`（Capability/截图）、`RenderSubmitSystem` | TransformSystem/Extraction/EcsBatchBuilder/ForwardRenderer |
| scene | `hbn_scene` | world, asset, animation, camera, platform, render(private) | 场景/设置/存档/Prefab、SceneResolve、相机/灯同步、动画播放 | SceneLoader/SceneSettingsLoader/SceneWriter/Prefab/SceneResolveSystem/CameraSyncSystem/LightSyncSystem/AnimatorSystem |
| animation | `hbn_animation` | core; AnimancerCpp(private, optional) | `AnimationClip`/`Skeleton`/`Pose` 采样 | - |
| camera | `hbn_camera` | world | `CameraService` | CameraRigSystem |
| timeline | `hbn_timeline` | world, asset, scene; anim(private) | `TimelineService` | TimelineSystem |
| audio | `hbn_audio` | core, asset | `AudioService` | AudioSystem |
| ui | `hbn_ui` | core, render, input | `UiService` | UiLayout/Render |
| script_csharp | `hbn_script_csharp` | world, reflection, asset | `ScriptService` | ScriptUpdate/Late |
| editor | `hbn_editor` | 全部（可选） | 编辑器 | 编辑期系统 |
| game | `hobi_new_game` | 全部 | 可执行 | - |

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

后置模块：`hbn_vfx`、`hbn_video`、`hbn_terrain`、`hbn_water`、`hbn_vegetation`、
`hbn_net`、`hbn_ai`、`hbn_script_lua`、`hbn_script_python`。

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
旋转文件 sink、Windows minidump（`crashes/`）、Tracy 初始化；`hbn_min` 已聚合
core/platform/world/diagnostics。

### 5.4 加载/卸载

| 场景 | 行为 |
|---|---|
| 启动 | 读取 `modules.json`，校验 API 版本、依赖拓扑，调用 attach |
| PIE 重启 | 先 detach 全部插件系统，释放插件资产，再重载脚本域；不 FreeLibrary |
| 退出 | detach -> 卸载资产 -> FreeLibrary |
| 崩溃隔离 | 插件异常被宿主捕获并禁用该插件；记录日志 |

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
