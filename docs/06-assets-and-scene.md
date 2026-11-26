# 06 资产与场景

## 1. Parcel 使用范围

| Parcel target | 引擎用途 | 链接方 |
|---|---|---|
| `parcel_core` | Guid/Result/Error/ThreadPool/OperationScheduler/Path | hbn_asset |
| `parcel_serialize` | 资产文件、bundle、manifest 读取 | hbn_asset |
| `parcel_scene` | `SceneData`、组件编解码 `ComponentCodec<T>` | hbn_scene |
| `parcel_assets` | Mesh/Texture/Material/Scene/Settings 资产 | hbn_asset |
| `parcel_runtime` | AssetSystem / ResourcePackage / AssetHandle / 下载 / 流式 | hbn_asset |
| `parcel_import`、`parcel_pack`、`parcel_remote` | 仅离线工具与编辑器打包 | `tools/`、编辑器 |
| `parcel_hbg` | **不使用**：源码按旧渲染器 API 编写，对 fork 编译失败（D025） | - |
| `parcel_entt` | **不使用**（仅 Parcel 内部测试与旧 loader） | - |
| `parcel_hbg::SceneRenderBridge` | 不使用（组件词汇冲突 + API 漂移） | - |

约束：全工程唯一 EnTT（`E:\Learn\entt` 3.13），`PARCEL_ENTT_ROOT` 指向它；不链接
`parcel_entt`/`parcel_hbg`；Parcel 必须从其根目录 `add_subdirectory`，以引入
`third_party` 的 lz4/zstd/FlatBuffers target。

## 2. 运行时架构

```
ResourcePackage(manifest/bundles)
        |  LoadAssetAsync / LoadSubAssetsAsync
        v
parcel::runtime::AssetHandle  --->  hbn::asset::AssetHandle (guid + generation + package)
        |  LoadingLock
        v
AssetService (主线程 Update 预算 2-4ms)
        |
        +--> Mesh/Texture/Material -> hbn::asset::Materializer -> hbg_asset 注册
        +--> SceneAsset -> hbn::scene::SceneLoader (主线程实例化)
        +--> Audio/Video/其它 -> 对应服务
```

- `AssetSystemOptions.frame_budget` 默认 4ms；`AssetSystem::Update()` 在 BeginFrame 之后调用。
- 句柄持有期间 bundle 不卸载；`auto_unload_bundle_when_unused` 保持 false，由引擎显式管理。
- 退出时读取 `AssetSystem::Leaks()` 并作为测试失败条件。

实现状态（2026-11-24）：`hbn_asset::AssetService` 已封装 Parcel 初始化、package
创建、异步 load、优先级、帧预算、manifest 查询、句柄 generation/slot、RawFile
字节读取、损坏 bundle 失败路径与泄漏报告；无 Parcel 时提供 stub。

`hbn::asset::RenderAssetRegistry` 已实现 Parcel Mesh/Texture/Material 到
`hbg::render::RenderScene` 的注册：TextureAsset（base mip）→ ImageAsset，
MaterialAsset → Material（纹理 GUID 重映射为 scene image index），MeshAsset →
Mesh（submesh、morph、skin weights → boneWeight/skinInfluence），并维护 GUID 到
scene index/stable id 的映射和 assetRevision。缺少 hbg 时接口返回错误；提供占位
image/material/mesh。

`addMaterialAsync` 会通过 `AssetService::findByGuid` 查询 manifest，异步加载材质引用的
全部纹理，由 `RenderAssetRegistry::update` 在纹理就绪后完成 texture/material 注册并释放
临时依赖句柄；`AssetService` 必须长于 registry 的 pending 生命周期。packed 示例场景的
主线程资产更新实测约 `0.435ms`，低于 `2ms` 预算。

示例工程 `hobi_new_game` 已接入 `AssetScene`：通过 `--assets-root`/`--package` 加载
Parcel 示例包，异步取得 Mesh/Material/Texture，注册到 `RenderScene`，在 BeginFrame
系统内持续更新并在退出时释放句柄；`hbn.integration.game_assets` 验证场景计数与零泄漏。

## 3. 资产句柄

```cpp
struct hbn::asset::AssetHandle {
    parcel::core::AssetGuid guid{};
    uint32_t generation = 0;
    uint32_t packageSlot = 0;
    bool valid() const;
};
```

规则：

- 引擎内部只传 `AssetHandle`，不传路径；路径只在加载入口使用。
- `AssetHandle` 引用计数由 `AssetService` 管理；`release` 必须成对。
- 缺失资产返回 invalid handle + 一次性错误日志；渲染用占位资源，不崩溃。

## 4. 场景加载（D023）

**不使用** `parcel_entt::EnttSceneLoader`：它会硬编码写入 `parcel::scene::TransformComponent`
与 `parcel_entt::SceneEntityComponent`，且 `Instantiate` 在调用线程直接创建实体。
引擎改为：

```
ResourcePackage::LoadAssetAsync<parcel::assets::SceneAsset>
        |
        v  (worker 解码)
AssetReady 事件
        |
        v  (主线程，加载窗口内允许结构变更)
hbn::scene::SceneLoader::instantiate(const parcel::scene::SceneData&, World&)
        |
        +-- 实体/名称/层级/变换 -> hbn::PersistentId/Name/Parent/LocalTransform
        +-- ComponentChunk -> ComponentBridge -> 引擎组件
        +-- 场景设置 GUID -> RenderService/PostProcess/Shadow/Fog
        +-- 资产引用 -> AssetService 异步加载 -> SceneResolveSystem 回填
```

- 实例化在主线程执行；大批量场景允许分帧（每次最多 N 个实体）并显示进度。
- 加载期间 `CommandBuffer` 可直通（`LoadingScope`），但仍不允许在系统遍历中执行。
- 失败回滚：记录已创建实体并在失败时全部销毁。
- M4 已落地 `SceneResolveSystem`：Mesh/Material GUID 经 `RenderAssetRegistry` 解析为
  `MaterialMeshInfo`，并写入 `RenderBounds`/`RenderFilterSettings`；未注册资产跳过。
  `resolveMeshView` 按 entity 的 submesh 材质列表缓存多 submesh mesh view，
  opaque/transparent draw source 直接按 view 的每个 submesh 输出绘制项。

实现状态（2026-11-24）：`hbn::scene::SceneLoader` 已落地，15 类标准组件全部映射到
`hbn_scene/components.hpp` 的引擎组件。场景实体使用 Parcel `SceneEntityId` 作为
`PersistentId`；加载后推进 `CommandBuffer` 的 ID 分配器，避免运行时实体冲突。父节点、
子节点、名称、变换、层与 Disabled 标志均已验证。`SceneData` 使用 pimpl 隔离 Parcel；
`SceneLoader::decode` 接收 Parcel 场景二进制，`SceneLoader::load` 接收
`AssetService::AssetKind::Scene` 句柄，均不向公共头泄漏 Parcel。损坏组件解码、
缺失父节点、重复 ID、层级环均触发整体回滚。场景设置资产已由 `SceneSettingsLoader` 接入；存档写回已由 `SceneWriter` 接入；基础 Prefab 已接入。

## 5. Parcel 组件 -> 引擎组件映射

Parcel 类型 ID 见 `parcel/scene/components.hpp`。

| Parcel 组件（type id） | 引擎产物 |
|---|---|
| SceneEntityRecord（非 chunk） | `PersistentId`、`Name`、`Parent`/`Children`、`LocalTransform`、`Layer`、`Disabled(flags)` |
| `TransformComponent`(1) | 覆盖 `LocalTransform`（若 chunk 存在） |
| `CameraComponent`(2) | `hbn::Camera` |
| `LightComponent`(3) | `hbn::Light` |
| `MeshRendererComponent`(4) | `hbn::MeshRenderer`（mesh/materials/submeshMaterials） |
| `DecalComponent`(5) | `hbn::Decal` |
| `ReflectionProbeComponent`(6) | `hbn::ReflectionProbe` |
| `LocalFogVolumeComponent`(7) | `hbn::LocalFogVolume` |
| `AudioSourceComponent`(8) | `hbn::AudioSource` |
| `AudioListenerComponent`(9) | `hbn::AudioListener` |
| `RigidBodyComponent`(10) | `hbn::RigidBody`（占位，不模拟） |
| `ColliderComponent`(11) | `hbn::Collider`（占位） |
| `ScriptComponent`(12) | `hbn::Script` |
| `AnimationPlayerComponent`(13) | `hbn::AnimationPlayer`（运行时 time/clipIndex 不保存） |
| `SkinComponent`(14) | 蒙皮资产引用（解析到动态 `asset::Skin`） |
| `MorphComponent`(15) | `hbn::MorphWeights` 初值；SceneResolve 补 target 名，缺失/不匹配时导入 mesh glTF 默认 morph weights，并同步 `hbg::ecs::BlendShapeWeights` |

解码方式：`parcel::scene::ComponentCodec<T>::Decode(payload)`。当前 Parcel `DecodeScene`
对未知类型返回 `Unsupported` 并中止；`SceneLoader` 对已解析数据中的未知 chunk 保留
防御性警告跳过。版本不匹配走迁移表，迁移失败则报错并中止加载。

## 5.5 Parcel→hbg 适配层（D025）

`parcel_hbg` **不可用**。2026-11-23 以 `PARCEL_HBG_ROOT=E:/Learn/ecs-graphics/renderer`
实测编译失败：

- `hbg::asset` 缺 `TextureWrap/TextureFilter/TextureMipFilter/TextureSampler/SkinVertex`；
- `Mesh` 缺 `skinVertices`，`Skin` 缺 `name/joints`；
- `PipelineSettings` 缺 `supportLitVariants/supportLitVariantTiles`；
- `ShadowSettings` 缺 `directionalLightAngle/directionalMaxDepthBias/imsKernelSize/cachedDirectionalShadows`；
- `RenderScene` 缺 `nodes/animations/skins`，`RenderObject` 缺 `nodeIndex/skinIndex/morphWeights`。

因此只链接 Parcel 运行时，适配层由引擎实现：

- `hbn::asset::Materializer`：`MeshAsset/MaterialAsset/TextureAsset` -> `hbg::asset::*`。
- `hbn::render::SettingsMapper`：Parcel settings -> fork `PipelineSettings/FrameSettings/ShadowSettings/...`。
- `hbn::asset::ShaderPackBuilder`：`ShaderLibraryAsset` 落盘到缓存目录，再交给
  `hbg::shader::ShaderLibrary`。

构建：显式禁用 Parcel 的 hbg 适配器。当前 Parcel 没有开关，可把 `PARCEL_HBG_ROOT`
指向一个不含 `src/render/scene/render_scene.h` 的目录；M0-01 给它加 `PARCEL_BUILD_HBG=OFF`。

Parcel 必须从根目录 `add_subdirectory`，其 `third_party/` 才定义 `parcel_lz4`、
`parcel_zstd`、`parcel_flatbuffers`；只加 `cpp/` 会缺 `lz4.h`。

## 6. 场景设置

`SceneData` 携带 pipeline/frame/post_process/shadow/volumetric_fog 的资产 GUID：

1. 场景加载后由 `SceneSettingsLoader` 异步加载；
2. 结果写入 `hbn::scene::SceneSettings`（M4 再映射到 `RenderService`）；
3. 缺省时使用引擎内置默认值（后续对齐 `config/engine_defaults.json`）。

实现状态（2026-11-24）：`SceneSettingsLoader::request` 从 `SceneData::settings()` 取得
pipeline/frame/postprocess/shadow/volumetric fog 的 5 个 `AssetGuid`，通过 `AssetService`
按 GUID 查地址并异步加载；`poll` 全部就绪后一次性映射到引擎无关的 `SceneSettings`。
字段与合法性检查对齐 Parcel `cpp/src/hbg/settings_bridge.cpp`，枚举值对齐
`hdrp-bgfx` 的 `pipeline/frame/shadow/postprocess` 设置。没有设置引用时直接返回默认
profile；引用存在但资产缺失、类型不匹配或映射校验失败时返回错误。`hbn_render` 尚未
落地，因此本阶段只保存设置快照，不写入渲染器。

## 7. 存档

- 写入：遍历 registry -> `SceneEntityRecord` + `ComponentChunk`（引擎组件用 `entt::meta` 或专用 codec 编码）。
- 实体 ID：写 `PersistentId` 为 `SceneEntityId`；运行时实体先分配并固化。
- 资产引用：写 `AssetGuid`（16 字节），不写路径。
- 版本：头部写引擎场景版本；加载时执行迁移函数链。
- 原子性：先写临时文件再 rename；失败保留旧档。

实现状态（2026-11-24）：`SceneWriter::write` 从 World 按 `PersistentId` 生成
`SceneEntityRecord` 与组件 chunk，转换 14 类引擎组件（Transform 写入实体记录）并
保留 layer/flags/层级/资产 GUID；`SceneWriter::encode` 用 Parcel `EncodeScene` 编码后
包上 `HBNS` 版本头。`SceneLoader::decode` 同时接受原始 Parcel 场景和 `HBNS` 封装。
当前版本为 1，`registerSceneMigration` 提供逐级字节迁移链。`SceneWriter::save` 先写
`<path>.tmp`，成功后经 `IFileSystem::replaceFile` 原子替换目标；写入或替换失败时清理
临时文件并保留旧档。`IFileSystem` 同时提供 `removeFile` 供保存失败清理。

## 8. Prefab

- `PrefabAsset` 后置为新资产类型；beta 先用「场景子集 + 模板实体」实现。
- 实例化在独立加载窗口进行：克隆组件 -> 重新分配 `PersistentId` -> 记录 `PrefabSource`。
- 整体替换；属性覆盖与嵌套 Prefab 后置。

实现状态（2026-11-24）：`Prefab::create` 从 `SceneData` 提取指定根及全部后代（跳过
根的外父级，Transform 组件值合入实体记录），在独立 staging `World` 中实例化校验；
`Prefab::instantiate` 将实体图克隆到目标 World，重新分配 `PersistentId`、重映射
`Parent`/`Children`/Skin 关节，保留名称/变换/全部场景组件，并写入
`PrefabSource{guid, sourceId, root}`。目标父节点与根局部变换由调用方指定；100 个实例
的稳定性和 ID 唯一性已测试。属性覆盖、嵌套 Prefab、Prefab 编辑与 `PrefabSource`
序列化后置。

## 9. 错误处理

| 情况 | 行为 |
|---|---|
| bundle 缺失/校验失败 | 加载失败，示例工程给可读错误页 |
| 资产类型不支持 | 跳过 + 警告 + 占位 |
| 组件解码失败 | 中止当前场景加载并回滚 |
| 资产循环依赖 | 加载器检测并报错 |
| 磁盘 IO 失败 | 重试 1 次后失败，记录路径 |

## 10. 验收

1. 示例工程冷启动加载 < 5s，主线程单帧阻塞 < 2ms。
2. 场景往返（加载 -> 保存 -> 再加载）实体数、名称、层级、变换一致。
3. 缺失资产、损坏 bundle、非法组件三种故障路径均有测试。
4. 退出时 `AssetSystem::Leaks()` 为空。
