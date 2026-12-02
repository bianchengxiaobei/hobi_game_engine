# 04 ECS 世界

## 1. 组件表

### 1.1 身份与层级（hbn_world / hbn_scene）

| 组件 | 字段 | 说明 |
|---|---|---|
| `hbn::PersistentId` | `uint64_t value` | 跨帧稳定 ID；场景实体沿用 Parcel `SceneEntityId` |
| `hbn::Name` | `std::string value` | 编辑器显示名；不参与渲染 |
| `hbn::Parent` | `entt::entity value` | 父实体；根为空 |
| `hbn::Children` | `std::vector<entt::entity>` | 子实体列表；由层级系统维护 |
| `hbn::Disabled` | tag | 不参与更新与渲染 |
| `hbn::PrefabSource` | `AssetGuid guid; PersistentId sourceId; bool root` | Prefab 实例来源与模板实体 ID；不参与序列化 |
| `hbn::Layer` | `uint32_t value` | 逻辑层，用于过滤/编辑器 |
| `hbn::LocalTransform` | `Vec3 position; Quat rotation; Vec3 scale` | 局部 TRS |
| `hbn::DirtyTransform` | tag | 层级传播标记 |

### 1.2 渲染（`hbn::components` 别名导出 `hbg::ecs`）

| 组件 | 来源 | 说明 |
|---|---|---|
| `LocalToWorld` / `PreviousLocalToWorld` | `hbg::ecs` | 世界矩阵；由 Transform/Motion 系统写 |
| `RenderBounds` / `WorldRenderBounds` | `hbg::ecs` | 本地/世界包围盒 |
| `MaterialMeshInfo` | `hbg::ecs` | 网格/材质索引（场景解析后写入） |
| `RenderFilterSettings` | `hbg::ecs` | 层/阴影/运动矢量过滤 |
| `MeshLODGroupComponent` / `LODRange` / `RootLODRange` | `hbg::ecs` | LOD |
| `SkinAssetHandle` / `SkinMatrixBufferIndex` / `DeformedMeshIndex` | `hbg::ecs` | 蒙皮 |
| `BlendShapeWeights` / `BlendWeightBufferIndex` | `hbg::ecs` | BlendShape |
| `StaticTag` / `DepthSortedTag` / `DisableRendering` 等 | `hbg::ecs` | 行为标签 |

别名规则：`include/hbn/components/render.hpp` 只做 `using` 导出，禁止二次定义；该头允许
直接 include `<ecs/components.h>`（layering 白名单），不新增引擎组件定义。
渲染器升级时只改这一层。

### 1.3 场景桥组件（文件 DTO -> 运行时）

| 组件 | 字段（摘要） | 解析产物 |
|---|---|---|
| `hbn::MeshRenderer` | `AssetGuid mesh; std::vector<AssetGuid> materials; std::vector<int32_t> submeshMaterials` | `MaterialMeshInfo`、`RenderBounds`、`RenderFilterSettings` |
| `hbn::SpriteRenderer` | sprite GUID / color/flip/alpha clip/cutoff / sorting / size / draw mode / tile mode / sort point / maskInteraction | `SpriteResolveSystem` 生成 `RenderScene::sprites`；S4A mask interaction |
| `hbn::SpriteMask` | sprite GUID / alpha cutoff / front-back range / enabled | `SpriteResolveSystem` 生成不显示的 mask source，并计算 sprite stencil depth |
| `hbn::Light` | 类型/颜色/强度/范围/阴影/层/Ies/Cookie | `render::RenderScene` 灯光项 |
| `hbn::Camera` | 投影/视场/裁剪/优先级/清除色 | 相机服务 + `ViewRequest` |
| `hbn::Decal` | 材质/尺寸/淡出 | `RenderScene` decal |
| `hbn::ReflectionProbe` | 盒体/分辨率/混合 | `RenderScene` probe |
| `hbn::LocalFogVolume` | 盒体/密度/颜色 | `RenderScene` fog volume |
| `hbn::AudioSource` | clip GUID/音量/循环/空间化/总线/优先级 | 音频服务实例 |
| `hbn::AudioListener` | tag | 音频监听器 |
| `hbn::AudioReverbZone` | half extents/preset/priority/transition/enabled | 音频 environment zone |
| `hbn::RigidBody` | motionType/mass/drag/gravity/constraints/interpolation；constraints bit0-2 冻结平移 X/Y/Z，bit3-5 冻结旋转 X/Y/Z | `PhysicsWorld` 刚体、施力/冲量与速度读写 |
| `hbn::Collider` | box/sphere/capsule/mesh/convex hull、center/trigger/friction/restitution/layer/mask（Jolt group/mask 8-bit）；Mesh/ConvexHull 由 SceneResolve 烘焙 `MeshCollision`，退化/缺失时回退 box；SpriteRenderer + Mesh 时 `SpriteResolveSystem` 从 `SpriteView::physicsShape` 烘焙局部 XY 平面、双面 `MeshCollision`（Jolt 无独立 2D shape，使用 planar MeshShape） | Jolt body + 射线查询；凸包 fallback 计入 `PhysicsStats::convexHullFallbacks` |
| `hbn::CompoundCollider` | parts（Box/Sphere/Capsule/ConvexHull、局部 center/rotation/size、hull vertices）、revision、trigger/friction/restitution/layer/mask；与单形状 `Collider` 二选一，同时存在时物理侧优先使用复合形状 | Jolt StaticCompoundShapeSettings（每个 part 为 RotatedTranslatedShape） |
| `hbn::CharacterController` | radius/height/mass/maxStrength/maxSlopeAngle/velocity/rootMotion*/mask/useGravity | Jolt CharacterVirtual；step 自动创建、移动并写回 `LocalTransform`，消费动画根运动暂存 |
| `hbn::Joint` | connected/kind/anchorA/anchorB/axis/limits | `PhysicsWorld` Fixed/Hinge/Distance 约束；step 自动同步 |
| `hbn::RigidBody2D` | motionType/mass/gravityScale/linearDamping/angularDamping/fixedRotation/enabled | `Physics2DWorld` Box2D 刚体；FixedUpdate 写回 Dynamic Transform |
| `hbn::Collider2D` | Box/Circle/Capsule/Polygon/Edge/Sprite、size/radius/offset/points/trigger/friction/restitution/layer/mask/enabled | Box2D fixture；Sprite 使用 `MeshCollision` 的三角形（sprite physicsShape 烘焙），缺失回退 rect |
| `hbn::Joint2D` | connected/kind/anchorA/anchorB/axis/length/limits/motor/frequency/damping/collideConnected/enabled | `Physics2DWorld` Distance/Revolute/Prismatic/Weld 约束；Scene/Prefab 重映射 connected |
| `hbn::Ragdoll` | bones(entity/parent/anchor/radius/halfHeight/mass)/layer/mask/useGravity/active | `PhysicsWorld` 自动创建/更新/移除 Dynamic 胶囊骨骼与 Distance 约束；场景/Prefab/编辑器持久化，Prefab 重映射骨骼引用 |
| `hbn::Script` | language/script GUID/className/moduleName/enabled/properties（场景授权组件） | `ScriptUpdateSystem` 运行时 binding map |
| `hbn::NavAgent` | agentType/radius/height/speed/acceleration/angularSpeed/stoppingDistance/areaMask/avoidance/enabled；destination/destinationSet 为运行时字段 | 后 Beta `hbn_nav::NavAgentSystem` |
| `hbn::NavMeshVolume` | center/extents/agentType/area/includeLayers/excludeLayers/source/enabled | 后 Beta `hbn_world_bake --navmesh` + `hbn_nav` |
| `hbn::BehaviorTreeAgent` | `.hbnbt` asset GUID/tickInterval/enabled/blackboard 初值 | 后 Beta `hbn_ai::BehaviorTreeService` |
| `hbn::Animator` | `uint32_t slot; AssetGuid controller` | 动画服务实例 |
| `hbn::CameraRig` | `uint64_t virtualCameraId` | CineRig 虚拟相机 |
| `hbn::TimelinePlayer` | `uint32_t slot; AssetGuid timeline` | Timeline 播放器 |

约束：桥组件只存资产引用与配置，不存运行时指针；解析由系统完成并可重入（热重载/重新导入）。物理 query/施力接口作用于已由 `PhysicsWorld::step` 同步的 body；同帧新建的 `Collider` 需先完成一次 step。`CharacterController` 的配置已随 Parcel 场景/Prefab 持久化，`velocity` 与 `rootMotion*` 是运行时状态不保存；带该组件时 `AnimatorSystem` 的根运动暂存到 `rootMotionTranslation/rootMotionRotation`，由下一次 `PhysicsWorld::step` 消费。`Joint` 的配置已随 Parcel 场景/Prefab 持久化，Prefab 实例化/Apply/Revert 会重映射 `connected` 实体引用；编辑器 Inspector 支持 Joint 属性增删与编辑。`Ragdoll` 的配置已随 Parcel 场景/Prefab 持久化，Prefab 实例化/Apply/Revert 会重映射每个 bone 的 `entity`/`parent` 引用；`PhysicsWorld::step` 首次遇到活动组件时调用 `createRagdoll`，配置变化时先 destroy 再在下一帧 create，组件移除或 `active=false` 时自动清理，`PhysicsStats::ragdolls` 报告活动数量。底层 `hbn::physics::createRagdoll` 仍可通过 `RagdollConfig` 在既有骨骼实体上排队添加 Dynamic `RigidBody`/Capsule `Collider` 和 Distance `Joint`，`destroyRagdoll` 按同一配置清理；调用方需在下一次 `World::endFrame` 后 step 物理。`ColliderShape::Mesh` 不直接序列化顶点：`SceneResolveSystem` 从 `MeshRenderer.mesh` 对应的渲染网格生成运行时 `MeshCollision`，并携带持久化的 `MeshCollisionSettings`（`doubleSided`、预留 `convex`/`walkable`）；物理侧使用 Jolt `MeshShape`（无烘焙数据时回退 Box），`doubleSided` 通过复制反向绕序三角形实现两侧实体碰撞，射线查询统一使用 `CollideWithBackFaces`。`CompoundCollider` 由多个局部 Box/Sphere/Capsule/ConvexHull part 组成，物理侧生成一个 Jolt `StaticCompoundShape`，每个 part 使用 `RotatedTranslatedShape` 包装局部 center/rotation；存在 `CompoundCollider` 时忽略同实体的单形状 `Collider`，避免重复创建 body。`ColliderShape::ConvexHull` 从 `MeshCollision.vertices` 构建 Jolt `ConvexHullShape`，对少于 4 点、共面/退化或缺失烘焙数据回退 Box 并累加 `convexHullFallbacks`；`CompoundPartShape::ConvexHull` 使用 part 自带 local vertices。离线凸分解通过 `hbn_convex_decomposer` 生成 `.hbnconvex` sidecar，运行时由 `applyConvexDecompositionSidecar` 在加载阶段校验 source hash/settings 后写入 `CompoundCollider`，物理 step 不做分解。`PhysicsWorld::createVehicle` 以已有 Dynamic 底盘 body 创建 Jolt `WheeledVehicle`，`setVehicleInput` 驱动油门/转向/刹车，`destroyVehicle` 清理约束和 step listener；车身仍由常规 ECS `RigidBody`/`Collider` 同步。`WheeledVehicle` 组件随 Parcel 场景/Prefab 持久化，Prefab 重映射 `chassis`，`PhysicsWorld::step` 自动创建/更新/移除车辆约束；配置包含每轮最大转向角（度）、刹车/手刹扭矩、悬挂频率/阻尼、轮胎摩擦，以及引擎扭矩曲线/怠速/最高转速、左右差速器扭矩分配和按轮对自动生成的防倾杆；编辑器 Inspector 可编辑底盘、朝向、引擎/传动/轮组参数。

2D 物理由独立 `Physics2DWorld` 同步：没有 `RigidBody2D` 的 `Collider2D` 视为 Static；
`Collider2DShape::Sprite`（或只有 `RigidBody2D` 的 SpriteRenderer）复用
`SpriteResolveSystem` 从 `SpriteView::physicsShape` 烘焙的 `MeshCollision`，每个
三角形生成一个 Box2D fixture，缺失时回退 rect。同一实体不应同时创建 Jolt 与
Box2D body；2D 层 category 使用 Box2D 64-bit 低位，mask 保留 32-bit。

M4 已落地 `SceneResolveSystem`：通过 `RenderAssetRegistry` 的 GUID→索引查询写入
`MaterialMeshInfo`、`RenderBounds` 和 `RenderFilterSettings`，资产未就绪时跳过；
每个 `MeshRenderer` 的全部 submesh 均解析材质并由 `resolveMeshView` 缓存为多 submesh
视图，draw source 再按 submesh 输出 DrawItem。`MaterialMeshInfo` 仍记录首个材质与
视图索引，供批处理键使用。

## 2. 系统表

`Access` 为声明式集合，debug 下校验同一阶段内写-写/读-写冲突。

| 阶段 | 系统 | Read | Write | 说明 |
|---|---|---|---|---|
| BeginFrame | `InputSystem` | - | `InputSnapshot`(ctx) | insys 轮询、action 求值 |
| FixedUpdate | `PhysicsWorld`（game/PIE） | `LocalTransform`、`RigidBody`、`Collider`/`CompoundCollider` | `LocalTransform` | Jolt 刚体与射线；固定步长上限 8 |
| FixedUpdate | `Physics2DWorld`（game，可选） | `LocalTransform`、`RigidBody2D`、`Collider2D`、`Joint2D` | `LocalTransform` | Box2D 2D 刚体/碰撞/关节；与 Jolt body 不共用实体 |
| Update | `TimelineSystem` | `TimelinePlayer` | 动画/相机/音频指令 | 驱动轨道 |
| Update | `ScriptUpdateSystem` | `Script` | 经脚本 API | C# 主线程执行 |
| Update | `AnimatorSystem` | `AnimationPlayer`、`SkinBinding`、`MorphWeights` | `LocalTransform`、`MorphWeights`、`BlendShapeWeights`、`AnimationEvent` | Clip 采样、事件、根运动、morph |
| Update | `SceneResolveSystem` | `MeshRenderer`、`Light`、`Camera` 等 | 对应渲染组件/服务 | 异步资产结果合入 |
| Update | `AudioSystem` | `AudioSource`、`AudioListener`、`AudioReverbZone`、`LocalTransform` | 音频服务 | 逻辑提交；DSP 独立时钟 |
| PreTransform | `HierarchySystem` | `Parent`、`Children`、`DirtyTransform` | `Children`、排序缓存 | 确定传播顺序 |
| PreTransform | `TransformSystem` | `LocalTransform`、`Parent` | `LocalToWorld` | 根到叶遍历 |
| PreTransform | `MotionSystem` | `LocalToWorld` | `PreviousLocalToWorld` | 运动矢量 |
| PostTransform | `BoundsSystem` | `LocalToWorld`、`RenderBounds` | `WorldRenderBounds` | 包装 `hbg::ecs` |
| PostTransform | `LODSystem` | LOD 组件、相机位置 | `LODRange` 等 | 包装 `hbg::ecs` |
| PostTransform | `FreezeStaticSystem` | `StaticTag` | 冻结批次 | 按需调用 |
| PostTransform | `LightSyncSystem` | `Light`、`LocalToWorld` | `RenderScene::lights` | M4 全量重建 |
| PostTransform | `CameraSyncSystem` | `Camera`、`LocalToWorld`、可选 `CameraFrame` | `RenderScene::cameras` | ECS priority 排序，CineRig 帧置首 |
| LateUpdate | `ScriptLateUpdateSystem` | `Script` | 经脚本 API | 跟随/相机目标 |
| LateUpdate | `CameraRigSystem` | `CameraRig`、`LocalToWorld` | `ViewState`、相机服务 | CineRig 求解 |
| LateUpdate | `UiLayoutSystem` | `UiDocument` | UI 树 | 布局 |
| Extraction | `ExtractionSystem` | 全部渲染组件 | `RenderWorld` | `extractDirty` |
| Render | `RenderSubmitSystem` | `EcsBridge`、`RenderDevice` | bgfx 提交 | 更新 ECS 并调用 ForwardRenderer |
| EndFrame | `CommandFlushSystem` | 命令队列 | registry | 结构变更唯一入口 |

## 3. CommandBuffer

```cpp
class CommandBuffer {
public:
    PersistentId allocateId() noexcept;
    PersistentId create(PersistentId parent = PersistentId::invalid(),
                        std::function<void(entt::entity)> init = {});
    PersistentId createWithId(PersistentId id,
                              PersistentId parent = PersistentId::invalid(),
                              std::function<void(entt::entity)> init = {});

    void destroy(entt::entity);
    void destroy(PersistentId);

    template <typename T, typename... Args>
    void addComponent(entt::entity, Args&&...);
    template <typename T> void removeComponent(entt::entity);
    void withComponent(entt::entity, std::function<void(entt::entity)> fn);

    void flush(entt::registry&);
    std::size_t pending() const;
    std::uint64_t flushCount() const;
};
```

规则：

- 系统内禁止 `registry.create/destroy/emplace/erase`；一律入队。
- `create` 立即返回 `PersistentId`；实体在 `flush` 后经 `World::lookup` 获取。
- `createWithId` 用于流式 cell 的稳定 ID；重复 ID 在当前 flush 中跳过。
- `flushCount` 用于确认此前排队的延迟实例化是否已在 EndFrame 生效。
- `flush` 按入队顺序执行；同一帧内先 create 后 add 的命令保持顺序。
- 跨帧句柄用 `PersistentId`；帧内可用 `entt::entity`。
- 编辑器/脚本同样走 CommandBuffer。
- `World::endFrame` 先跑 `EndFrame` 系统，再 flush 命令并派发 `EntityCreated`/`EntityDestroyed`。

## 4. entt 使用约定

| 场景 | 用法 |
|---|---|
| 热点遍历（变换、渲染过滤） | `entt::group`（owned） |
| 一般查询 | `view<Ts...>()` |
| 单组件存储访问 | `registry.storage<T>()` |
| 事件 | `entt::dispatcher`（`AssetReady`、`SceneLoaded`、`ScriptReloaded`、`EntityDestroyed`） |
| 反射 | `entt::meta`，按模块 attach 注册 |

禁止：

- 在遍历中增删组件/实体。
- 使用 `registry.each` 做业务遍历（用 view/group）。
- 依赖 entt 自动排序（`sort`）做跨系统语义；排序只在系统内部临时使用。

## 5. 灯与相机同步

ecs-graphics 的灯/相机在 `render::RenderScene`，不在 ECS。M4 先做可验证的全量同步：

- `LightSyncSystem` 遍历 `Light` + `LocalToWorld`，重建 `RenderScene::lights`；缺少
  `LocalToWorld` 的实体跳过并计入统计。`setAssetRegistry` 后按 cookie/IES GUID 从
  `RenderAssetRegistry` 取纹理和 IES profile，采样为 `hbg::render::Light` 的
  cookieSamples/cookieNative/iesSamples；资产缺失时关闭对应效果并计入
  `missingAssets`。
- `CameraSyncSystem` 遍历 `Camera` + `LocalToWorld`，按 `priority` 降序重建
  `RenderScene::cameras`，并以相同顺序保存 `CameraViewState`（clearColor、
  cullingMask、priority）；缺少 `LocalToWorld` 的实体跳过并计入统计。
  `activeCamera()` 即优先级最高的 view state，供 `RenderSubmitSystem` 设置层剔除
  mask。调用 `setCameraFrame()` 后，CineRig 帧作为 `scene.cameras.front()` 与
  `cameraStates()[0]` 写入，携带 active priority、clear color、culling mask；
  ECS 相机仍按 priority 排在其后。`CameraFrame.rotation` 已是 CineRig 最终朝向
  （含 Dutch），不再重复应用。
- 后续再按 `PersistentId` 建索引、脏标记增量更新；环境/天空/后处理配置仍由
  `render` 服务在场景加载时写入，不逐帧重建。

## 6. 存档与 Prefab

### 6.1 存档

1. 遍历含 `PersistentId` 的实体，写出 `SceneEntityRecord`（id/parent/name/layer/flags/transform）。
2. 按组件类型调用 `ComponentCodec<T>::Encode`（Parcel 类型）或 `entt::meta` 序列化（引擎组件）。
3. 资产引用写 `AssetGuid`，不写路径。
4. 版本号写入场景头；加载时按版本执行迁移函数链。

### 6.2 Prefab

- Prefab = 独立 `World` 实例，包含实体子集与资产引用。
- 实例化：在目标 World 中克隆实体图，生成新的 `PersistentId`，保留 `PrefabSource{guid, sourceId}`。
- 编辑模式：打开 Prefab World，保存回 Prefab asset；主场景通过引用刷新。
- 覆盖（override）机制后置，beta 只支持整体替换。

## 7. 性能预算

| 项 | 预算（RTX2060 / 1080p60） |
|---|---|
| Transform + Motion | < 1.2ms（1M 静态 + 10k 动态） |
| Extraction | < 1.0ms |
| 剔除 + 批次构建 | < 2.0ms |
| 脚本（C#） | < 1.5ms（示例工程） |
| 动画（1000 骨骼实例） | < 2.0ms（GPU skin） |
| 音频 | < 0.5ms（逻辑） |
| UI | < 0.8ms |

超预算时先查系统级拆分（Tracy zone），再优化数据布局。

## 8. 规则清单（PR 检查）

- 新增组件必须登记到 `docs/04` 并附 meta 注册。
- 新增系统必须声明阶段与读写集。
- 任何 registry 结构变更必须走 CommandBuffer。
- 任何跨帧句柄必须是 `PersistentId`。
- 任何渲染相关组件必须经 `hbn::components` 别名导出。
