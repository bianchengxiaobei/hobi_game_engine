# 06 资产与场景

> 后 Beta 资产管线（导入设置/依赖图/运行时变体/`.hbnmaterial` 材质源/自动 LOD）的
> 需求、schema、任务与验收见 `docs/44-asset-pipeline.md`（D050/D051）。
> P2 渲染现代化新增 `.hbnvt`（VT 页表/页 blob）、`.hbnrt`（RenderTarget）与
> `CameraOutput`（scene metadata v9）；需求与 schema 见
> `docs/50-rendering-modernization.md`，落地时补入本文。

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
2026-12-03 增加 `AssetConfig.playMode = EditorSimulate`（`simulateRoot`/`simulateManifest`）
与 `AssetService::reloadManifest()`：EditorSimulate reload 先重扫 loose cooked GUID 索引，
新增 `.prca` + manifest 条目可直接加载；Package 模式保持仅 reload manifest。
`RenderAssetRegistry::reloadTexture/Material/Sprite` 可用新 handle 覆盖已注册数据，保持
image/material index 与 stable id，递增 revision；失败保留旧数据。

`hbn::asset::RenderAssetRegistry` 已实现 Parcel Mesh/Texture/Material 到
`hbg::render::RenderScene` 的注册：TextureAsset 的完整 mip chain 物化后交给
`TextureResidencyService`，`RenderScene::ImageAsset` 只保存当前驻留 mip；程序化
RGBA8 图自动生成 box-filter mip chain。MaterialAsset → Material（纹理 GUID 重映射为
scene image index），MeshAsset → Mesh（submesh、morph、skin weights →
boneWeight/skinInfluence），并维护 GUID 到 scene index/stable id 的映射和
assetRevision。`update()` 末尾应用 mip 驻留预算并递增 image revision。缺少 hbg 时
接口返回错误；提供占位 image/material/mesh。

`addMaterialAsync` 会通过 `AssetService::findByGuid` 查询 manifest，异步加载材质引用的
全部纹理，由 `RenderAssetRegistry::update` 在纹理就绪后完成 texture/material 注册并释放
临时依赖句柄；`AssetService` 必须长于 registry 的 pending 生命周期。packed 示例场景的
主线程资产更新实测约 `0.435ms`，低于 `2ms` 预算。

程序化 mesh 支持 `removeProceduralMesh` 立即移除未引用项，或
`queueProceduralMeshRemoval` 延迟到后续 `update()` 再检查；重新
`addProceduralMesh` 同一 GUID 会取消待移除请求。移除时压缩 scene mesh 索引并递增
`assetRevision`，GPU buffer 由双端渲染器在下一次 asset update 按 mesh id 对比后销毁
（HDRP 同时重新同步材质/decal 与 bindless 资源，`patches/0009`）。程序化材质支持
lit/unlit、透明、baseColor/normal 贴图、metallic/roughness/normalScale；贴图须先经
`addProceduralImage` 注册。`updateProceduralImage` 替换同 GUID 图像并递增
`RenderScene::imageRevisions`；两个渲染器检测 revision 后释放旧缓存并重建
材质/贴图句柄，供地形 atlas 槽位复用。初始上传与槽位更新均由双端地形
render smoke 验证（ECS D3D11/Vulkan、HDRP D3D11）。

Sprite 支持（2026-12-01）：Parcel `SpriteAsset`（type 15，`.sprite`/`.spr` 导入）
描述纹理内矩形、pivot、pixels-per-unit 与 9-slice border；`RenderAssetRegistry::addSpriteAsync`
把 sprite 纹理注册为 scene image 并生成 `SpriteView`。运行时 `hbn::scene::SpriteResolveSystem`
按 `SpriteRenderer` 读取 world matrix，通过共享的 `hbn::scene::buildSpriteGeometry` 生成
Simple/Sliced/Tiled 几何：`size` 指定目标尺寸，Sliced 使用 9 宫格（border 按源矩形和目标
尺寸成比例 clamp），Tiled 的 Continuous 保留源块尺寸并裁切最后一块、Adaptive 均分整数块。
生成的多边形以普通 `hbg::render::Sprite` quad 写入 `RenderScene::sprites`；`sortPoint`
通过 `customSortPosition/sortPosition` 传给两个后端。ECS 与 HDRP 共用同一 builder，因此
几何、UV 和 tile 数量一致。两个渲染后端都在 opaque 之后、transparent 之前录制专用 `Sprites`
pass（depth LEQUAL、不写 depth、alpha blend），按 sorting layer/order、renderer priority、
距离排序并合批连续同纹理 sprite。

SpriteSheet（2026-12-01）：Parcel `.spritesheet` importer 一次 cook 多个 `SpriteAsset`，
每个 entry 使用稳定 `id` 派生 GUID，manifest 地址为 `source#id`。运行时仍逐个按
`SpriteAsset` 加载/解析，因此同一 sheet 的子 Sprite 可独立挂到 `SpriteRenderer`；
资产浏览器按 source 分组，编辑器模型由 `hbn::editor::SpriteSheetDocument` 提供。
`EditorSpriteEditor` + `hobi_editor` 的 Sprite Editor 窗口可对 4×4（任意尺寸）纹理做
Grid By Cell Size/Count 切片、编辑 rect/pivot/alignment/border、Undo/Redo，并保存为
Parcel 可直接导入的 `.spritesheet` JSON；保存/重开保持 entry 字段一致。

Sprite Polygon / Physics Shape（2026-12-01）：`.spritesheet` v2 增加
`outline` 与 `physicsShape`，均为 sprite 局部归一化坐标（`[0,1]`，左上原点，
x 向右、y 向下），末点自动连回首点。Sprite Editor 提供 Outline/Physics polygon
工具，可点击添加、拖拽移动、右键或面板删除顶点，并随 Undo/Redo 保存。Parcel
`SpriteAsset` serializer v2 保存同样两个数组；v1 cook 资产仍可解码为空形状。

Secondary Textures（2026-12-01）：`.spritesheet` v3 增加文档级
`secondaryTextures` 数组，最多 8 项，每项为 shader property 名与项目内纹理路径；
`_MainTex` 保留，`_AlphaTex` 为内置 alpha mask，名字必须唯一。Parcel `SpriteAsset` v6 把同样条目
cook 为 `{name, texture GUID}` 并纳入依赖；`RenderAssetRegistry` 将纹理注册为
scene image，`SpriteView::secondaryTextures` 暴露 name/GUID/imageIndex/slot/valid。
内置 unlit sprite pass 已绑定 8 个 slot：`_AlphaTex` 固定 slot 0，其 R 通道在
alpha clip 前乘到主纹理 alpha；其他名称保留给自定义 sprite 材质/shader。

Sprite Bones（2026-12-01）：`.spritesheet` v4 为每个 sprite 增加 `bones` 数组，
最多 256 根骨骼；每根包含稳定 `id`、唯一 `name`、可空 `parent`、`position`、
`rotation` 和 `length`。`position`/`length` 使用 sprite 像素单位：根骨骼相对
sprite rect 左上角，子骨骼相对父骨骼 head 并随父旋转；`rotation` 是相对父级的
顺时针角度。加载/保存会校验重复 id/name、缺失父级、父子环和非正 length。
`computeSpriteBonePoses` 将局部骨骼解析为 sprite-local head/tail 姿态；Sprite Editor
提供 Bones 面板、画布骨骼绘制、拖拽 head、右键删除叶节点和 Undo/Redo。
`SpriteBoneDataProvider`（id `bones`）按 sprite id 读写骨骼。Parcel importer v6
把 bones、skin 和 physicsShapes 一起 cook 到 `SpriteAsset` v6；v1-v8 `.spritesheet` 仍可读取，
缺少 `bones`/`skin` 时按空数组/静态 sprite 处理。

Sprite Skin（2026-12-02）：`.spritesheet` v7 为每个 sprite 增加可选 `skin`；v8 再增加 `physicsShapes`：
`columns`/`rows`（各 1-16 cell）和 `(columns+1)*(rows+1)` 个控制点，控制点按
top-left 行主序，每点 1-4 个 `{bone, weight}`，权重和为 1。Parcel `SpriteAsset`
v6 保存 bones、skin 和 physics_shapes；Hobi `SpriteView` 暴露 `bones`/`skin`/`physicsShapes`，
`SpriteResolveSystem` 用 `SkinBinding.joints` 的 Name 优先匹配 bone name/id，
以 asset rest bones 作为 bind pose 在 CPU 上变形最终 quad。无 skin、无匹配
joint 或权重无效时保持静态 sprite；物理仍使用 rest 物理轮廓。编辑器
Skin 面板提供 columns/rows、Auto weight 和 Clear，并随 Undo/Apply/Revert 保存。

Sprite Atlas（2026-12-01）：`.spritesheet` v6 增加 `atlas.mode`（`none`/
`single`/`multi`）并保留 `maxSize`/`padding`，`buildSpriteAtlasLayout` 用按高度
排序的 shelf 算法把当前 sheet 的 sprite rect 确定性排入一页或多页，输出每页
尺寸和 sprite 的 page-pixel rect。Sprite Editor 提供 Atlas 模式、Pack 和分页
rect 预览；`SpriteAtlasDataProvider`（id `atlas`）暴露 settings/layout 并支持重算。
Parcel importer v6 在 `none` 时保持原 sheet texture；在 `single`/`multi` 时生成
RGBA8 page `TextureAsset`，把每个 `SpriteAsset.texture/rect` 指向 page 和
page-pixel rect，并写 `source_texture/source_rect/atlas_page`。page texture 作为
sheet 子资产进入依赖，原 sheet texture 不再作为运行时依赖；Hobi 的 UV 仍由
`SpriteView.rect`/page 尺寸计算，因此 ECS/HDRP 共用同一 sprite 几何路径。

`.spritesheet` 完整字段、坐标约定、Sprite Editor 操作、draw mode 和当前限制见
`docs/26-sprite-pipeline.md`。

默认 Sprite 源资产（2026-12-01）：编辑器 `Create Sprite` 菜单在 `--source-root`
下生成 128×128 未压缩 TGA 与同名 `.spritesheet` v8。Square/Circle/Capsule/
Hexagon Flat-Top 使用对应的归一化 outline/physicsShape；9-Sliced 使用 16px
四边 border；Static/Dynamic Sprite 分别复用矩形/圆形数据模板；Sprite Mask 使用
圆形遮罩纹理且不写 physics shape。文件名冲突时追加数字后缀，已有资产不被覆盖。
这些条目是源资产，cook 后仍走 P0/P3 的 `.spritesheet` importer；Static/Dynamic
Sprite 的 2D 物理组件和 Sprite Mask 运行时遮罩已由后续 S4A/S4B 接入。

物理接入（2026-12-01）：Jolt 5.6 没有独立 2D collider，因此采用“平面 MeshShape”
方案。实体同时具有 `SpriteRenderer` 和 `ColliderShape::Mesh` 时，
`SpriteResolveSystem` 用共享 `hbn::scene::buildSpriteCollisionMesh` 将
`SpriteView::physicsShapes`（缺失时回退 `physicsShape`，再回退整张 sprite 矩形）三角化为局部 XY
平面、`z=0` 的 `MeshCollision`，`doubleSided=true`；顶点按 pivot、目标 `size` 和
flipX/flipY 对齐渲染 quad。物理侧继续使用 Jolt `MeshShape`，从而让多边形碰撞体
与 Sprite 渲染几何共享同一套局部坐标和 Transform。该方案是 planar collision；
S4B 已提供独立 Box2D 后端，`Collider2DShape::Sprite` 复用同一烘焙结果。

示例工程 `hobi_new_game` 已接入 `AssetScene`：通过 `--assets-root`/`--package` 加载
Parcel 示例包，异步取得 Mesh/Material/Texture，注册到 `RenderScene`，在 BeginFrame
系统内持续更新并在退出时释放句柄；`hbn.integration.game_assets` 验证场景计数与零泄漏。
`--scene` 可用 `SceneLoader` 从资产根实例化 `.hbnscene` 的 Camera、
`MeshRenderer` 与 `VfxEmitter`，由 `SceneResolveSystem` 生成 RenderObject，
让场景数据同时驱动游戏 Mesh 和 VFX；示例包 fixture 会生成
`scenes/minimal.hbnscene`。游戏 VFX world 的相机经 `CameraPipeline` 同步到
RenderScene，固定 rig → frame → scene 顺序。渲染时 `AssetScene` 会把
`RenderDevice` 传给 `VfxSystem`；HDRP 与 ECS 的 `.vfxb` emitter 都走 GPU
实例路径（共用 `VfxGpuBackend`），`--vfx-expect-gpu` 用于验证实例创建。
便携 `.vfx.json` 可声明可选 `gpuAsset`（或 `gpuAssetPath`）指向 `.vfxb`：
CPU 仍使用 JSON 内联/曲线字段，GPU 先按 JSON 所在目录、再按 asset root 解析该
companion，两条路径共用同一个 `VfxEmitter.assetPath` 和生命周期；
`hbn.vfx.ecs_gpu_json_d3d11` / `hdrp_gpu_json_d3d11` 与游戏
`game_gpu_json` 覆盖该组合。`serializeVfxEffectAsset` / `saveVfxEffectAssetFile`
可把完整 effect（含曲线和 `gpuAsset`）写回 `.vfx.json`，并用
`parseVfxEffectAsset` 往返校验；`validateVfxEffectAsset` 在保存前检查范围、
正值和曲线 key 排序限制。内联场景 VFX 仍直接用 `.vfxb`。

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

实现状态（2026-12-01）：`hbn::scene::SceneLoader` 已落地，27 类标准组件全部映射到
`hbn_scene/components.hpp` 的引擎组件。场景实体使用 Parcel `SceneEntityId` 作为
`PersistentId`；加载后推进 `CommandBuffer` 的 ID 分配器，避免运行时实体冲突。父节点、
子节点、名称、变换、层与 Disabled 标志均已验证。`SceneData` 使用 pimpl 隔离 Parcel；
`SceneLoader::decode` 接收 Parcel 场景二进制，`SceneLoader::load` 接收
`AssetService::AssetKind::Scene` 句柄，均不向公共头泄漏 Parcel。损坏组件解码、
缺失父节点、重复 ID、层级环均触发整体回滚。场景设置资产已由 `SceneSettingsLoader` 接入；存档写回已由 `SceneWriter` 接入；基础 Prefab 已接入。

大世界扩展（2026-11-30）：`SceneLoadOptions{ cellSlot }` 把实体 ID 映射为
`(cellSlot << 48) | localId`，并重映射同一场景内的 Joint/WheeledVehicle/Ragdoll/
SkinBinding 引用；跨 cell 引用暂保留 source ID，由 streaming 层解析。
`CommandBuffer::createWithId` 支持流式 cell 保留既有 ID；
`SceneLoader::instantiateDeferred` 通过 staging World 解码后把实体/组件/层级
排队到目标 `CommandBuffer`，回传创建 ID，EndFrame 后可见。streaming 的异步
Ready 文档走该路径，命令缓冲 flush 后 cell 才转 Active。
`SceneWriter::writeCell/saveCell` 按 cell 过滤实体、剥离槽位前缀并重映射同 cell
引用，跨 cell 引用返回错误；slot 0 世界实体单独保存。细节见
`docs/23-large-world.md` §4.2。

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
| `AudioSourceComponent`(8) | `hbn::AudioSource` 基础播放字段 |
| `AudioSourceMixComponent`(16) | 合并 bus/priority/occlusion 到 `hbn::AudioSource` |
| `AudioReverbZoneComponent`(17) | `hbn::AudioReverbZone` |
| `AudioListenerComponent`(9) | `hbn::AudioListener` |
| `RigidBodyComponent`(10) | `hbn::RigidBody`（Jolt 刚体） |
| `ColliderComponent`(11) | `hbn::Collider`（Jolt Box/Sphere/Capsule/Mesh/ConvexHull；Mesh/ConvexHull 由 SceneResolve 从 MeshRenderer 资产烘焙到运行时 `MeshCollision`，缺失或退化时回退 Box） |
| `MeshCollisionSettingsComponent`(22) | `hbn::MeshCollisionSettings`（`doubleSided`、预留 `convex`/`walkable`；SceneResolve 复制到运行时 `MeshCollision`，双面时物理侧复制反向绕序三角形） |
| `SpriteRendererComponent`(23) | `hbn::SpriteRenderer`（sprite GUID、color、flip、alpha clip/cutoff、sorting、rendererPriority、lightLayerMask、阴影；`size`、`drawMode` Simple/Sliced/Tiled、`tileMode` Continuous/Adaptive、`sortPoint` Center/Pivot） |
| `CompoundColliderComponent`(24) | `hbn::CompoundCollider`（parts：Box/Sphere/Capsule/ConvexHull、局部 center/rotation/size 与 hull vertices、revision；trigger/friction/restitution/layer/mask；物理侧生成单个 Jolt `StaticCompoundShape`，每个 part 使用 `RotatedTranslatedShape`） |
| `CharacterControllerComponent`(18) | `hbn::CharacterController`（配置持久化；velocity/rootMotion 为运行时状态不保存） |
| `JointComponent`(19) | `hbn::Joint`（Fixed/Hinge/Distance；`connected` 实体引用在 Prefab 实例化/Apply/Revert 时重映射） |
| `WheeledVehicleComponent`(20) | `hbn::WheeledVehicle`（底盘实体引用、轮组/悬挂/转向/轮胎摩擦、up/forward、最大俯仰横滚角、引擎扭矩/RPM/扭矩曲线、差速器分配与防倾杆；`chassis` 在 Prefab 实例化/Apply/Revert 时重映射；type 20 负载尾部可选 tuning 扩展，旧负载按默认值解码） |
| `RagdollComponent`(21) | `hbn::Ragdoll`（bones 的 entity/parent 引用、锚点、胶囊半径/半高/质量、layer/mask、重力与 active；骨骼引用在 Prefab 实例化/Apply/Revert 时重映射） |
| `NavAgentComponent`(25) | `hbn::NavAgent`（agentType、radius/height、speed、acceleration、angularSpeed、stoppingDistance、areaMask、avoidance、enabled） |
| `NavMeshVolumeComponent`(26) | `hbn::NavMeshVolume`（center/extents、agentType、area、include/exclude layers、source、enabled） |
| `BehaviorTreeComponent`(27) | `hbn::BehaviorTreeAgent`（`.hbnbt` asset GUID、tickInterval、enabled、blackboard 标量/字符串/Vec3 初值） |
| `ScriptComponent`(12) | `hbn::Script` |
| `AnimationPlayerComponent`(13) | `hbn::AnimationPlayer`（运行时 time/clipIndex 不保存） |
| `SkinComponent`(14) | 蒙皮资产引用（解析到动态 `asset::Skin`） |
| `MorphComponent`(15) | `hbn::MorphWeights` 初值；SceneResolve 补 target 名，缺失/不匹配时导入 mesh glTF 默认 morph weights，并同步 `hbg::ecs::BlendShapeWeights` |

`SpriteRendererComponent`(23) 的新字段以旧字段后的 `SPR2` magic/version 扩展块编码；
不带扩展块的旧 payload 按 `size={0,0}`、Simple、Continuous、Center 默认值解码，旧场景可直接加载。
C# 脚本结构由 `tools/gen_csharp.py` 从同一 manifest 生成，字段顺序与原生 `hbn::SpriteRenderer`
一致。

`VfxEmitter` 不占用 Parcel 组件 type id：它随场景 envelope metadata 与
`ScenePrefabSourceRecord` 一起保存在版本化 section 中，因此不修改 Parcel schema，
同时覆盖场景、Prefab、`instantiateDeferred`、`writeCell` 以及编辑器存档。旧版仅有
PrefabSource metadata 的场景按 legacy 格式解码。注意 `encodeAsset`/`SceneLoader::load`
只承载 Parcel SceneAsset payload，VFX/PrefabSource envelope metadata 需要走
`encode`/`decode` 或编辑器 `.hbnscene` 路径。

解码方式：`parcel::scene::ComponentCodec<T>::Decode(payload)`。当前 Parcel `DecodeScene`
对未知类型返回 `Unsupported` 并中止；`SceneLoader` 对已解析数据中的未知 chunk 保留
防御性警告跳过。版本不匹配走迁移表，迁移失败则报错并中止加载。

凸分解 sidecar 使用 `hbn_convex_decomposer --input=mesh.obj [--output=mesh.hbnconvex]`
生成文本 `.hbnconvex`（source hash、分解预算/质量、每个凸块的 local vertices）。
文件作为 Parcel raw asset 随资产目录打包；运行时用
`hashConvexMesh(mesh.vertices, mesh.indices)` 得到期望 source hash；
`applyConvexDecompositionSidecar` 从实体的运行时 `MeshCollision` 计算 hash，校验
sidecar 的 source hash 与 settings 后写入 `CompoundCollider`。source 或预算变化会使
旧 sidecar 失效并拒绝装载，实时 physics step 不执行分解。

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
`SceneEntityRecord` 与组件 chunk，转换全部引擎组件（Transform 写入实体记录）并
保留 layer/flags/层级/资产 GUID；`SceneWriter::encode` 用 Parcel `EncodeScene` 编码后
包上 `HBNS` 版本头。`SceneLoader::decode` 同时接受原始 Parcel 场景和 `HBNS` 封装。
当前版本为 1，`registerSceneMigration` 提供逐级字节迁移链。`SceneWriter::save` 先写
`<path>.tmp`，成功后经 `IFileSystem::replaceFile` 原子替换目标；写入或替换失败时清理
临时文件并保留旧档。`IFileSystem` 同时提供 `removeFile` 供保存失败清理。

## 8. Prefab

- 编辑器把 `.hbnprefab` 映射为 `PrefabAsset` 视图；原生 Parcel 资产类型后置。
- 实例化在独立加载窗口进行：克隆组件 -> 重新分配 `PersistentId` -> 记录 `PrefabSource`。
- 属性/组件/子实体覆盖与嵌套模板刷新已接；嵌套实例内部结构调整后置。

实现状态（2026-11-24）：`Prefab::create` 从 `SceneData` 提取指定根及全部后代（跳过
根的外父级，Transform 组件值合入实体记录），在独立 staging `World` 中实例化校验；
`Prefab::instantiate` 将实体图克隆到目标 World，重新分配 `PersistentId`、重映射
`Parent`/`Children`/Skin 关节/Joint connected/WheeledVehicle chassis/Ragdoll bones，保留名称/变换/全部场景组件，并写入
`PrefabSource{guid, sourceId, root}`。`Prefab::encode/decode` 以 HBPF v2 头保存/恢复根 ID、GUID、场景子集和嵌套 `PrefabSource` 表；编辑器资产浏览器会扫描 assets root 下的 `.hbnprefab` 并以 `PrefabAsset` 拖入场景。`Prefab::world` 暴露 staging World 供编辑器独立 Prefab World 编辑，保存时直接编码 staging；`applyInstanceOverrides`/`revertInstanceOverrides` 对已有属性做实例到模板/模板到实例的复制（根节点摆放变换保留给实例），并同步支持组件增删与实例子实体增删 Apply 到模板；`rebuildInstance` 可从模板完整重建实例并保留父级/摆放；嵌套实例在 HBPF 保存/加载和实例化时保留来源；编辑器 `Refresh nested` 按 GUID 扫描 assets root 并重建顶层嵌套实例；`PrefabSource` 作为 HBNS 元数据随场景保存/加载，嵌套实例属性覆盖可按层级匹配 Apply/Revert；`instantiateDeferred` 通过目标 World 的 `CommandBuffer` 排队创建/组件/父子关系，调用方在 EndFrame flush；目标父节点与根局部变换由调用方指定；100 个实例
的稳定性和 ID 唯一性已测试。场景内 `PrefabSource` 已随 HBNS 元数据保存/加载；嵌套实例的属性覆盖也能 Apply/Revert 到外层模板，嵌套内部结构调整后置。

C# 侧（2026-12-04）：`Prefab.Exists(address)` 只查资产；`Prefab.Instantiate` 由
`hbn::session::ScriptRuntimeBindings` 注入的 `AssetService` 读取 raw `.hbnprefab`，
`Prefab::decode` 后调用 `instantiateDeferred`，返回根实体，子实体与 `PrefabSource`
在 `EndFrame` 后可见。未注入 `AssetService`、资产缺失或字节损坏时返回 `Entity(0)`，
不修改目标 World；C# 不维护独立 Prefab 解析器或缓存。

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
