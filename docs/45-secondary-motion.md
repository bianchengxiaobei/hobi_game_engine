# 45 次级运动与布料/软体（SpringBone + Jolt SoftBody）

> 状态：v1 基础路径完成并收尾（2026-12-04）；材质/shadow/MV 为后续
> 关联：`docs/00`、`docs/01`、`docs/05`、`docs/07`、`docs/13`、`docs/16`、
> `docs/17`、`docs/18`、`docs/44`、`docs/46`
> 结论：v1 用独立 `hbn_secondary` 模块实现 SpringBone 与 Jolt SoftBody 布料/软体；
> 布料保留场景刚体碰撞、暂不做自碰撞；渲染新增双后端动态网格路径；不做 Editor/C#
> 调试入口；双后端各跑 D3D11 + Vulkan 四组 golden。

## 0. 结论与阅读方式

本文是 P2 次级运动/布料/软体的实施文档；SEC-000..140 已收尾，后续增强见
各节“留后续”项与 `docs/16`。
`docs/46-destruction.md` 负责破坏；两者共享 scene metadata v6、动态网格和打包
约定，但模块与测试独立。

实现顺序固定为：

```text
SEC-000 文档/决策
  -> SEC-010 模块骨架
  -> SEC-020..040 SpringBone
  -> SEC-050..070 Jolt SoftBody
  -> SEC-080..090 双后端动态网格
  -> SEC-100..120 场景/Prefab/打包
  -> SEC-130..140 测试/性能/收尾
```

SM0（渲染/软体 spike）是 go/no-go 门禁：如果双后端动态顶点路径在预算内不可行，
先砍 HDRP 或把布料缩为旗帜，不进入 SM2 全量实现。

## 1. 目标、非目标与成功标准

### 1.1 目标

1. 角色发饰、尾巴、耳饰、武器挂件等可用 SpringBone 做可碰撞的次级运动。
2. 旗帜、披风等可用 Jolt SoftBody 模拟；支持固定点与骨骼跟随。
3. 布料与场景刚体碰撞；v1 不做自碰撞，但保留后续开关和接口。
4. 双后端（ecs-graphics、hdrp-bgfx）D3D11 + Vulkan 均有可复现截图。
5. 场景/Prefab/打包链路完整；破坏不存档的约束由 `docs/46` 处理。
6. 关闭 `HBN_ENABLE_SECONDARY` 时引擎仍可构建，`hbn_min` 不链接该模块。

### 1.2 非目标

- 布料自碰撞、撕裂、塑性变形。
- 角色蒙皮网格切割/软体角色。
- 运行时 Voronoi 布料重建。
- Editor Inspector、C# API、Console/Debug UI。
- 布料破坏状态存档。
- 布料网络同步/确定性回放。
- 用布料替代现有 GPU skin/morph 路径。

### 1.3 成功标准

| 项目 | 标准 |
|---|---|
| SpringBone | 100 角色 × 4 链 × 8 骨，默认预算内；现有动画 golden 0-diff |
| 旗帜 | 8 × 1024 顶点，刚体碰撞、固定点有效 |
| 披风 | 4 × 512 顶点，骨骼跟随、无明显穿插地面 |
| 渲染 | 4 组 golden 通过；同帧含蒙皮角色不破坏现有 skin/morph |
| 场景 | Scene/Prefab/`instantiateDeferred` 往返一致 |
| 降级 | 缺 `.hbncloth`/后端不可用时回退静态网格并告警，不崩溃 |
| 模块 | `hbn_min` 不链接；关闭选项时契约测试通过 |

## 2. 现状核实

| 项 | 结论 | 证据 |
|---|---|---|
| Jolt 版本 | 5.6.0，vcpkg 已安装 | `build/vcpkg_installed/vcpkg/status` |
| Jolt SoftBody | 头文件与 `Jolt.cmake` 源文件存在；官方仍标注 development | `Jolt/Physics/SoftBody/SoftBodyCreationSettings.h` |
| Jolt 软体能力 | `CreateAndAddSoftBody`、`SoftBodyMotionProperties::SkinVertices`、`SoftBodySharedSettings` | `Jolt/Physics/Body/BodyInterface.h`、`SoftBodyMotionProperties.h` |
| 引擎物理 | `PhysicsWorld::step` 已同步 RigidBody/Collider/Joint/Vehicle/Ragdoll | `src/physics/physics.cpp` |
| 动画求值 | Animator 在 Update；joint 写回后 PreTransform 计算 `LocalToWorld` | `src/session/runtime.cpp`、`src/scene/animator.cpp` |
| 场景 metadata | 当前 v6（v5 + SpringBone；SoftBody 记录后续追加） | `src/scene/scene_format.cpp` |
| ECS 变形路径 | 有 CPU/GPU deformation，但 `frame.cpuSkinning` 为整帧全局开关 | `src/render/ecs_bridge.cpp` |
| HDRP 动态顶点 | `MaterialSystem` 已有 skin/morph 用的动态顶点缓冲 | `hdrp-bgfx/src/render/material/material_system.*` |
| 新模块 | 当前无 `hbn_secondary` | `src/CMakeLists.txt` |

## 3. 决策

全局决策见 `docs/01-decisions.md` D052-D055。本文的实施约束：

| 编号 | 决策 |
|---|---|
| SEC-D1 | SpringBone 放在 `hbn_secondary`，用独立 Update 系统，不改 Animator 求值 |
| SEC-D2 | SoftBody 由 `hbn_physics` 暴露，Jolt 细节不进入公共头 |
| SEC-D3 | 布料 v1 无自碰撞；与刚体碰撞保留 |
| SEC-D4 | 动态网格经 `hbn_render` 的后端无关 sink；session 负责接线，模块不成环 |
| SEC-D5 | `.hbncloth` 为 sidecar；scene metadata v6；v1 不改 Parcel schema |
| SEC-D6 | 编辑器/C# 后置；v1 只有原生组件、场景/Prefab 和测试 |

## 4. 模块边界与数据流

### 4.1 模块

```text
hbn_secondary
  DEPS hbn_core hbn_world hbn_scene hbn_animation hbn_asset
  PRIVATE_DEPS hbn_physics
```

- 不在 `hbn_min`。
- `HBN_ENABLE_SECONDARY` 关闭时不生成 target；`hbn_full` 和 session 用条件链接。
- 公共头 `include/hbn/secondary/` 不暴露 Jolt、entt 容器或渲染器类型。
- `SpringBone` 组件放在 `hbn_scene/components.hpp`（与 AnimationLOD 同层），
  `hbn_secondary` 系统消费，避免 `scene -> secondary` 反向依赖。
- 渲染通过 `hbn_session` 注入的 POD mesh 更新回调；`hbn_secondary` 不直接依赖
  `hbn_render`，CPU lane 单测不链接渲染器。

### 4.2 帧顺序

```text
FixedUpdate:
  hbn.session.physics (priority 0)
    -> PhysicsWorld::step: 同步/推进 SoftBody
    -> SoftBodySystem (priority 10): 提取顶点/法线/bounds，写 SoftBodyState

Update:
  hbn.session.animation (priority 10)
  hbn.session.springbone (priority 20)
    -> 写 LocalTransform

PreTransform:
  updateLocalToWorld

PostTransform:
  scene resolve / camera / light sync

Render:
  hbn_session 把 SoftBodyState 提交到 DynamicMeshSink
```

SpringBone 在 Animator 后写 `LocalTransform`，PreTransform 负责传播，因此不需要
改 Animator 的 pose 求值顺序。SoftBody 在 FixedUpdate 内完成，渲染使用最近一次
提取结果；可选在 `SoftBodyState` 中保存上一帧顶点做插值。SEC-040 先提供
`hbn.secondary.springbone` 模块系统；SEC-100 在 session 中按上图以
`hbn.session.springbone` 接线。

### 4.3 线程

- SpringBone 与 SoftBody 提取都在主线程；v1 不引入 worker。
- Jolt 自身 worker 线程由 `PhysicsWorld` 管理；SoftBody 约束构建不在物理 step 内
  做重活，`.hbncloth` 解析和 shared settings 缓存放在加载/首次创建阶段。
- 主线程禁止 Jolt 类型跨模块；公共头只出现 `hbn` 数学类型。

## 5. SpringBone

### 5.1 组件

```cpp
struct SpringBoneJointSettings {
    float stiffness = 0.5f;
    float drag = 0.2f;
    float gravityPower = 1.0f;
    Vec3 gravityDir{0.0f, -1.0f, 0.0f};
    float radius = 0.02f;
    float maxAngleDegrees = 45.0f;
};

struct SpringBoneCollider {
    PersistentId entity{};
    Vec3 offset{};
    float radius = 0.05f;
    float height = 0.0f; // >0 时为胶囊，沿实体本地 Y
};

struct SpringBone {
    bool enabled = true;
    std::vector<PersistentId> joints;              // root -> tip
    std::vector<SpringBoneJointSettings> settings; // 不足时重复最后一项
    std::vector<SpringBoneCollider> colliders;
    std::uint8_t updateStride = 1;
};
```

- `joints` 必须是同一实体层级中的连续节点；每个节点需要 `LocalTransform`。
- 根节点的父实体提供世界驱动；根节点自身也应带 `LocalTransform`。
- `settings` 为空时使用默认值；长度不足时最后一项重复。
- `colliders` 为空表示不做碰撞；v1 不支持自动收集全场 `Collider`。
- 组件挂在角色/饰品根实体；多个链可在同一实体上配置多个 `SpringBone` 吗？
  v1 一个实体一个 `SpringBone`，多链用多个子实体承载。

### 5.2 求解

每帧对每条链：

1. 用父节点当前世界变换与链节点 `LocalTransform` 计算目标世界位置/旋转。
2. Verlet 积分：
   - 惯性项来自上一帧世界位置；
   - `gravityDir * gravityPower * g * dt²`；
   - `stiffness` 拉回目标方向，`drag` 衰减速度；
   - `maxAngleDegrees` 限制相对父节点的锥角。
3. 球/胶囊碰撞：把链节点推出碰撞体表面，保留切向速度。
4. 把世界位置/旋转转回父空间，写回 `LocalTransform`。
5. 首次运行、传送、父节点瞬移或层级重建时重新初始化上一帧状态，避免爆炸。

建议使用固定子步：`dt` 较大时按 `ceil(dt / (1/60))` 切分，单帧最多 4 子步；
`updateStride` 用于远处 LOD，累计 `dt` 后一次推进。

实现位于 `include/hbn/secondary/spring_bone.hpp` + `src/secondary/spring_bone.cpp`：
公共头只暴露 POD 的 `SpringBoneSolveInput`/`SpringBoneSolverState`，不暴露 entt；
`solveSpringBone` 负责目标世界变换、Verlet、约束、碰撞和写回；SEC-040 负责把
ECS 链/碰撞体映射成该输入并注册系统。

`SpringBoneSystem`（`include/hbn/secondary/spring_bone_system.hpp`）按实体缓存
`SpringBoneSolverState`，每帧解析 joint/父节点/碰撞体世界变换；链空、节点缺失、
不连续、环/重复节点只告警一次并跳过。`registerSpringBoneSystem` 以
`hbn.secondary.springbone` 在 Update priority 20 注册；`updateStride` 用累计 dt
降低更新频率，组件移除后缓存随最后一次可见帧清理。session 级接线留在 SEC-100。

### 5.3 顺序与边界

- 系统在 `FramePhase::Update` priority 20；Animator priority 10。
- 只写链节点的 `LocalTransform`，不改 owner/根运动/CharacterController。
- 不处理结构变化；层级/组件增删必须经 CommandBuffer，在 EndFrame 生效。
- 链节点缺失、父节点无效、环、空链：记录一次诊断，跳过该实体。
- 组件移除后清理缓存；场景切换/World 销毁时清空缓存。

### 5.4 场景/Prefab

- `SpringBone` 属于引擎组件，但在 v1 通过 scene metadata v6 序列化，避免改 Parcel
  schema；`PersistentId` 列表在 Prefab 实例化、`instantiateDeferred`、流式 cell
  重映射时同步重映射。
- SceneWriter 收集 `SpringBone` 记录；SceneLoader 在实体/层级解析后应用。
- Prefab copy/count/remap 与现有 AnimationLOD/IK 记录保持一致。
- 编辑器/C# 后置；v1 不增加 Inspector 字段。

### 5.5 测试

- 静止链保持 rest pose。
- 重力/风下摆动；stiffness/drag 改变收敛速度。
- 球/胶囊碰撞推出；极端速度不穿地。
- 传送/父节点瞬移重置。
- `updateStride` 累计 dt 后结果连续。
- 空链/缺失节点/环诊断。
- Scene/Prefab/`instantiateDeferred` 往返与 ID 重映射。

## 6. Jolt SoftBody

### 6.1 PhysicsWorld API

公共头新增（`include/hbn/physics/physics.hpp`）：

```cpp
struct SoftBodySkinWeight {
    std::string bone;
    float weight = 0.0f;
    std::uint32_t joint = 0;
    Mat4 inverseBind = Mat4::identity();
};

struct SoftBodySkinBinding {
    std::uint32_t vertex = 0;
    std::array<SoftBodySkinWeight, 4> weights{}; // 空 bone 表示结束
    std::uint8_t count = 0;
    float maxDistance = 0.25f;
    float backStopDistance = 1.0e30f;
    float backStopRadius = 40.0f;
};

struct SoftBodySettingsKey {
    std::uint64_t assetHash = 0;
    std::uint64_t topologyHash = 0;
    bool valid() const noexcept { return assetHash != 0; }
};

struct SoftBodyConfig {
    std::vector<Vec3> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint32_t> pinnedVertices;
    std::vector<SoftBodySkinBinding> skinned;
    float pressure = 0.0f;
    float friction = 0.2f;
    float restitution = 0.0f;
    float vertexRadius = 0.01f;
    std::uint32_t iterations = 5;
    float gravityFactor = 1.0f;
    bool doubleSided = true;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    SoftBodySettingsKey settingsKey{};
    Vec3 position{};
    Quat rotation{};
};

bool createSoftBody(PersistentId target, const SoftBodyConfig& config,
                    std::string* error = nullptr);
bool destroySoftBody(PersistentId target);
bool hasSoftBody(PersistentId target) const;
bool softBodyVertices(PersistentId target, std::vector<Vec3>& out) const;
bool softBodyNormals(PersistentId target, std::vector<Vec3>& out) const;
```

- `SoftBodySkinBinding` 只存骨骼名/索引、权重、`InverseBind`，不暴露 Jolt 类型。
- `PhysicsWorld::stats()` 增加 softBodies、softBodyVertices、softBodyFaces、
  softBodySharedSettings、softBodySettingsHits。
- 失败路径：非法顶点/索引、非流形面、退化三角形、顶点数为 0、超上限、Jolt 拒绝；
  返回明确 error，不崩溃。

SEC-050 已实现 `createSoftBody`/`destroySoftBody`/`hasSoftBody`/`softBodyVertices`/
`softBodyNormals` 与 `PhysicsStats` 的 soft body 计数；顶点/索引/面/固定点/skin
输入在调用 Jolt 前校验。SEC-070 的 `SoftBodySystem` 使用局部顶点 + `position`/
`rotation` 创建 body，并把实体世界变换写入 `SoftBodyState`。共享 settings 缓存
已由 SEC-060 接入，SkinVertices 由 SEC-070 实现。

### 6.2 Jolt 实现

- `SoftBodySharedSettings` 按 `(.hbncloth hash, topology revision)` 缓存；同一资产
  多实例共享，避免每实例重建边/弯曲/LRA。SEC-060 已由 `SoftBodySettingsKey`
  接入 `PhysicsWorld` 内部缓存。
- `CreateConstraints` 当前使用默认 compliance/bend；sidecar 扩展参数和固定点
  `mInvMass=0` 已支持，LRA 参数留给后续资产版本。
- 披风骨骼跟随：
  - 从 `SkinBinding.joints` 按骨名解析 joint；
  - 用当前 joint world 计算 `SkinVertices` 的矩阵；
  - Jolt `Skinned` 约束使用 `SoftBodySkinBinding` 的 maxDistance/backstop 默认值，
    sidecar 扩展后可直接覆盖；
  - `SoftBodySystem` 在 FixedUpdate priority 10 刷新 skin state，接受 1 帧动画滞后
    （session 可后续拆前置 skin 系统）。
- 碰撞：Jolt softbody 与刚体/角色碰撞默认开启；layer/mask 由 `SoftBody` 组件同步。
- 自碰撞：v1 不启用；`SoftBody.selfCollision` 字段保留，加载时若为 true 记录一次
  “v1 不支持”警告并继续无自碰撞。
- 提取：step 后从 `SoftBodyMotionProperties::GetVertices()` 读世界位置；
  法线由面法线累计后归一化；同时写 bounds。

SEC-070 已落地 `SoftBodySystem`：按实体配置、源网格 provider、`SoftBodyState`、
刚体碰撞层/掩码、骨骼 joint 矩阵、`SkinVertices` 调用和顶点/法线/bounds 提取。
源网格由 session/asset 层注入 `SoftBodySourceProvider`，CPU lane 不链接 renderer。

### 6.3 组件与运行时状态

```cpp
struct SoftBody {
    asset::AssetGuid cloth{};
    bool enabled = true;
    float gravityFactor = 1.0f;
    float pressure = 0.0f;
    float friction = 0.2f;
    float restitution = 0.0f;
    std::uint32_t iterations = 5;
    float vertexRadius = 0.01f;
    bool doubleSided = true;
    std::uint32_t layer = 0;
    std::uint32_t mask = 0xffffffffU;
    bool selfCollision = false; // v1 不支持
};
```

`SoftBodyState` 是 runtime-only 组件（由 `hbn_secondary` 定义并注册）：

```cpp
struct Bounds {
    Vec3 min{};
    Vec3 max{};
};

struct SoftBodyState {
    std::vector<Vec3> positions;
    std::vector<Vec3> previousPositions;
    std::vector<Vec3> normals;
    std::vector<std::uint32_t> indices; // 静态拓扑，供 session 提交动态网格
    Bounds bounds;
    bool valid = false;
    std::uint32_t revision = 0;
};
```

- 不参与 SceneWriter/Prefab；场景重载重建。
- 位置/法线/上一帧位置用连续 vector，热路径不逐帧分配；容量按顶点数预留。
- `SoftBodySystem` 公开 `SoftBodySource`/`SoftBodySourceProvider`、`setPhysics`、
  `setSourceProvider`、`stats`；注册名为 `hbn.secondary.softbody`，FramePhase::FixedUpdate
  priority 10。`SoftBodyState` 由系统在实体上创建/更新，组件移除后随缓存清理。

### 6.4 `.hbncloth` sidecar

建议 JSON v1（与 Parcel RawFile 一起打包）：

```json
{
  "version": 1,
  "sourceMesh": "guid",
  "sourceHash": "fnv1a-or-sha256",
  "pinnedVertices": [0, 1, 2],
  "skin": [
    {"bone": "Hips", "vertex": 12, "weight": 1.0},
    {"bone": "Spine", "vertex": 13, "weight": 0.5}
  ],
  "jolt": {
    "pressure": 0.0,
    "friction": 0.2,
    "restitution": 0.0,
    "iterations": 5,
    "vertexRadius": 0.01,
    "doubleSided": true
  },
  "collision": {"layer": 0, "mask": 4294967295},
  "selfCollision": false
}
```

约束：

- `sourceMesh` 必须解析为 MeshAsset；顶点数/索引必须与源 Mesh 一致。
- 固定点/蒙皮顶点索引必须在范围内；重复固定点去重。
- 同一 `vertex` 可有多条 `skin` 记录，权重归一化，最多 4 个非零权重。
- 骨骼名必须在 `SkinBinding` 中找到；缺失骨骼按权重 0 处理并统计。
- `sourceHash` 不匹配时拒绝加载并告警，回退静态网格。
- 缺 sidecar：完整网格静态渲染；`SoftBody` 禁用，不崩溃。
- v1 不把布料数据写进 Parcel MeshAsset；后续若需要 DCC 编辑再评估 Parcel schema。

SEC-060 已落地 `ClothAsset`/`parseClothAsset`/`loadClothAsset`：JSON v1、GUID、
固定点去重、skin 归一化与最多 4 权重、jolt/collision 字段、FNV-1a content/topology
hash、Parcel RawFile 读取与缺资产错误；`SoftBodySettingsKey` 使用
(`contentHash`, `topologyHash`) 缓存 shared settings。源 Mesh 存在性、顶点范围与
packager 校验留给 SEC-120。

### 6.5 固定步与插值

- 物理固定 60Hz；渲染可变帧率。
- `SoftBodyState` 保存当前/上一帧顶点；session 在提交动态网格前用
  `TimeService::fixedAlpha` 等价的 `fixedAlpha(time)` 插值，减少抖动。
- 第一帧 `previousPositions == positions`，避免动画起始跳变。
- 传送/重置时清空 previous，下一帧硬切。
- SEC-100 已实现 `interpolateSoftBodyState()`；session 只在 `present` 时分配/更新
  插值缓冲，热路径按顶点容量复用。

## 7. 渲染动态网格

### 7.1 DynamicMeshSink

在 `hbn_render` 增加后端无关接口（公共头不暴露 bgfx 类型）。`hbn_secondary` 不直接
include 该头；SEC-100 采用 `SoftBodyState` 扫描方案，由 `hbn_session` 在 `present`
中构造 `DynamicMeshDesc` 并提交，这样 CPU lane 测试仍不链接 renderer。早期设计中的
`SecondaryMeshUpdate`/`SecondaryMeshSink` POD 回调未落地，保留为后续可选优化。

```cpp
// hbn_render：后端实现接口；session 适配 SoftBodyState
struct DynamicMeshDesc {
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const Vec3> previousPositions;
    std::span<const std::uint32_t> indices;
    Bounds bounds;
    asset::AssetGuid material{};
    bool doubleSided = true;
    bool castShadows = true;
    bool receiveShadows = true;
};

class DynamicMeshSink {
  public:
    virtual ~DynamicMeshSink() = default;
    virtual bool create(std::uint64_t handle, const DynamicMeshDesc& desc,
                        std::string* error) = 0;
    virtual bool update(std::uint64_t handle, const DynamicMeshDesc& desc,
                        std::string* error) = 0;
    virtual void destroy(std::uint64_t handle) = 0;
};
```

- `hbn_session` 在 `present` 中扫描 `SoftBodyState`，插值当前/上一帧顶点，
  再用 `DynamicMeshDesc` 提交到 `DynamicMeshSink`；`hbn_secondary` 仍不 include
  renderer，只提供 `SoftBodyState`/`SoftBodySourceProvider`。
- 句柄由 `PersistentId` 派生，避免跨模块 entt 类型。
- 提交位置/法线/上一帧位置/indices；法线缺失时后端可用面法线回退。
- 实现补充：`validateDynamicMeshDesc()` 校验 triangle/index 范围/辅助 span；
  `DynamicMeshStats` 暴露 live/created/updated/destroyed/drawCalls；
  `RenderDevice::dynamicMeshSink()` 返回设备持有的 sink。当前 ECS 与
  hdrp-bgfx 路径都使用 normal-derived 颜色；材质绑定和 shadow/MV 留 SEC-130。
- SEC-100：session 自动注册 `SoftBodySystem`（physics 存在时），默认从
  `AssetService` 读取 `.hbncloth` 与源 Mesh，`RuntimeStats` 暴露 soft body
  与动态网格统计；`hbn.secondary.session_smoke` 验证真实 renderer 下
  `meshes=1 draws>0`。

### 7.2 ecs-graphics

- 新增独立动态网格绘制路径；不复用 `frame.cpuSkinning` 全局开关。
- 动态网格有自己的顶点/索引缓冲、bounds 和 draw item；支持 shadow/depth/motion vector。
- 保留现有 skin/morph 代码路径不变；同帧蒙皮角色 + 布料必须正确。
- 渲染器补丁记录到 `patches/`，并在 `docs/05` 同步；不得扩散到无关功能。

SEC-080 已落地基础路径（2026-12-04）：`hbn_render::DynamicMeshSink`、ECS
`External Dynamic Mesh` pass、dynamic VBO/IBO、`RenderDevice::dynamicMeshSink()`；
`hbn.render.dynamic_mesh_*` API 测试与 D3D11/Vulkan smoke 通过；SEC-130 已补
flag/cape golden。材质/shadow/MV 仍待后续。补丁见
`patches/0013-ecs-dynamic-mesh-pass.md`。

### 7.3 hdrp-bgfx

SEC-090 已落地基础路径（2026-12-04）：hdrp-bgfx 的 `ForwardRenderer` 增加同构
`External Dynamic Mesh` pass 与回调；`dynamic_mesh_sink.cpp` 在
`HBN_HAS_HDRP` 下复用同一 dynamic VBO/IBO 与提交逻辑；`RenderDevice` 两个 GPU
后端都持有 sink。`hbn_hdrp_render_smoke --dynamic-mesh` 的 D3D11/Vulkan
2/2 通过，报告 `dynamicLive=1 dynamicDraws=2`。补丁见
`patches/0014-hdrp-dynamic-mesh-pass.md`。

当前仍使用 debug shader 和 normal-derived 颜色；材质沿用 `DynamicMeshDesc.material`
的绑定、阴影/透明/motion vector 仍待后续；基础 flag/cape golden 已在 7.4。

### 7.4 四组 golden

| 场景 | 后端 | API |
|---|---|---|
| 旗帜 | ecs-graphics | D3D11 |
| 旗帜 | ecs-graphics | Vulkan |
| 旗帜 | hdrp-bgfx | D3D11 |
| 旗帜 | hdrp-bgfx | Vulkan |
| 披风 + 蒙皮角色 | ecs-graphics | D3D11/Vulkan |
| 披风 + 蒙皮角色 | hdrp-bgfx | D3D11/Vulkan |
| 真实 Jolt 布料（单点固定、落地碰撞） | ecs-graphics | D3D11 |
| 真实 Jolt 布料（单点固定、落地碰撞） | hdrp-bgfx | D3D11/Vulkan |

截图必须包含：固定点有效、布料落地/碰撞、阴影、透明/双面、无蒙皮污染。

SEC-130 已落地合成网格 golden：`hbn.secondary.flag_ecs_d3d11/_vulkan`、
`hbn.secondary.cape_ecs_d3d11/_vulkan`、`hbn.secondary.flag_hdrp_d3d11/_vulkan`、
`hbn.secondary.cape_hdrp_d3d11/_vulkan`，分别比较对应
`tests/golden/hbn_secondary_*.png`。基础网格是确定性波浪/披风形状，验证动态
网格提交、法线颜色、双面与双后端。`hbn.secondary.cloth_d3d11` 在 session 内用
真实 Jolt SoftBody（单点固定、重力下落并落地碰撞、动态网格提交）生成 ECS
D3D11 golden；`hbn.secondary.cloth_hdrp_d3d11/_vulkan` 用同一布料在 HDRP dynamic
pass 生成双后端 golden。材质绑定、shadow/motion vector 仍留后续。

## 8. 场景、Prefab 与打包

- scene metadata v6 容器已建立：SpringBone 与 SoftBody section 已落地；Destructible
  section 预留，后续填充不升版本。`SceneSoftBodyRecord` 为 `entity + SoftBody`（asset
  GUID、参数、layer/mask），section 使用 v6 预留的 size 字段，不新增 header 版本。
- `SceneLoader`：实体/层级解析后应用 `SoftBody`；组件保留，缺 `.hbncloth` 时由
  `SoftBodySystem` source provider 失败重试并把错误暴露到 stats；packager 的缺资产
  校验与警告留 SEC-120。
- `SceneWriter`：收集 `SoftBody`；`SoftBodyState` 不写。
- `Prefab`：copy/count/remap；`SoftBody.cloth` 是资产 GUID，不重映射；实体引用在
  SpringBone 中重映射。Prefab subset、encode/decode、即时与 deferred 实例化均保留
  SpringBone/SoftBody。
- `instantiateDeferred`/流式 cell：同 SceneLoader 路径；SoftBody 通过 transfer mask
  传递，SpringBone 在 deferred 队列中重映射。
- `hbn_packager`：扫描并校验 `.hbncloth` v1 JSON、sourceMesh/sourceHash、pinned/skin
  索引编码、jolt/collision 范围和布尔字段；有 `asset_catalog.json` 时校验 sourceMesh
  GUID 存在，并原样复制 RawFile。缺少 catalog 时只做语义校验并告警；运行时 provider
  仍按真实源 Mesh 校验索引上限，失败回退静态网格。测试：`hbn.packager.secondary_assets`。
- v1 不增加 Editor Inspector/C# API；后续按 `SEC-140` 评估。

后续增强状态（2026-12-04）：session 的 SoftBody 提交现在从源实体
`MeshRenderer` 复制首个材质 GUID、`castShadows` 和 `receiveShadows` 到
`DynamicMeshDesc`；`material` 由 Sink 保存并可供后端绑定。当前 ECS/HDRP
dynamic pass 仍使用 debug shader/normal-derived 颜色，因此真正的材质着色、
dynamic shadow 与 motion vector 仍待渲染器实现；软体自碰撞由 Jolt 后端能力
限制，v1 仍以告警跳过。`SecondaryMeshSink` 继续作为可选优化保留，不作为
session 必需路径。

## 9. 性能预算

参考机：`docs/00` 的 1080p / RTX 2060 级。

| 项目 | 默认目标 | 硬上限 | 说明 |
|---|---|---|---|
| SpringBone | 100 角色 × 4 链 × 8 骨 | 100 × 8 × 16 | ≤1.0ms median；超限自动降 stride |
| 旗帜 | 8 × 1024 顶点 | 16 × 2048 | Jolt step ≤2.0ms |
| 披风 | 4 × 512 顶点 | 8 × 1024 | 含骨骼跟随 |
| SoftBody 提取/法线 | ≤1.0ms | ≤2.0ms | step 后一次 |
| 动态网格上传 | ≤0.5ms | ≤1.0ms | ≤16k 顶点/帧 |
| 单帧分配 | 0 次热路径分配 | — | 容量预留 |

CTest 门限可放宽到预算的 2 倍以容忍共享宿主；参考机预算仍按表中值。
`hbn.secondary.bench_springbone` 以 400 链/3200 骨测量 median，Release 门限
2.0ms（预算 1.0ms 的 2 倍）；动态网格上传与 Jolt step 的专项 bench 仍待后续。

## 10. 测试与命令

### 10.1 单元/集成

- `hbn.secondary.springbone.*`：rest、重力、stiffness/drag、碰撞、传送、LOD、坏链。
- `hbn.secondary.softbody.*`：创建/销毁、固定点、刚体碰撞、骨骼跟随、缺资产回退、
  顶点/法线/indices 提取、bounds、插值、Prefab/场景往返。
- 场景/资产：metadata v6、Prefab、`instantiateDeferred`；`hbn.scene.soft body metadata`、
  `hbn.scene.spring bone metadata`、`hbn.packager.secondary_assets`。
- 模块矩阵：`HBN_ENABLE_SECONDARY=OFF`、`hbn_min`。

### 10.2 渲染

- `hbn.secondary.flag_ecs_d3d11/_vulkan`
- `hbn.secondary.flag_hdrp_d3d11/_vulkan`
- `hbn.secondary.cape_ecs_d3d11/_vulkan`
- `hbn.secondary.cape_hdrp_d3d11/_vulkan`
- `hbn.secondary.session_smoke`：真实 renderer 下 session 提交 `SoftBodyState`。
- `hbn.secondary.cloth_d3d11`：session 内真实 Jolt SoftBody 固定点/落地碰撞，ECS
  D3D11 golden。
- `hbn.secondary.cloth_hdrp_d3d11/_vulkan`：HDRP dynamic pass 上同一真实 Jolt 布料
  的双后端 golden。
- 上述 8 个 flag/cape golden 测试逐字节比较各自后端截图；cloth golden 同样逐字节比较。
- `hbn.secondary.bench_springbone`：400 链/3200 骨 SpringBone 性能门禁。
- 同帧 `hbn.render.animated_*` 现有 golden 必须 0-diff。

### 10.3 命令

```powershell
.\tools\run-tests.ps1 -Mode secondary -Agent <name> -Ninja
.\tools\run-tests.ps1 -Mode render -Filter "^hbn\.secondary\."
.\tools\run-tests.ps1 -Mode full
```

`secondary` 模式已接入 `tools/run-tests.ps1` 与 `docs/17`；纯文档改动不执行。

## 11. 任务清单

| ID | 任务 | 依赖 | 验收 |
|---|---|---|---|
| SEC-000 | 本文、D052-D055、docs/00/13/16/18 更新 | — | 文档评审通过 |
| SEC-010 | `hbn_secondary` 模块骨架、CMake 选项、contract | SEC-000 | 完成（2026-12-03）：ON/OFF matrix、`hbn_min` 不链接；`hbn_secondary_tests` 契约通过 |
| SEC-020 | `SpringBone` 组件、scene metadata v6 记录 | SEC-010 | 完成（2026-12-03）：组件/元数据往返、即时与 deferred 实例化通过；Prefab 留给 SEC-110 |
| SEC-030 | SpringBone Verlet/碰撞/限角/重置 | SEC-020 | 完成（2026-12-03）：独立求解器、固定子步、球/胶囊碰撞、锥角限制、父节点传送重置；`hbn.secondary.springbone.*` 通过 |
| SEC-040 | SpringBone 系统接线、Update 顺序、LOD | SEC-030 | 完成（2026-12-03）：`SpringBoneSystem` ECS 映射/诊断/缓存、Update priority 20、`updateStride` 累计；100×4×8（400 链/3200 骨）系统测试通过 |
| SEC-050 | `PhysicsWorld` SoftBody API + Jolt 创建/销毁 | SEC-010 | 完成（2026-12-03）：`SoftBodyConfig`/创建/销毁/查询/顶点/法线/统计、输入校验；`hbn.physics.*soft body*` 落地/固定点/销毁通过 |
| SEC-060 | `.hbncloth` 解析、hash、shared settings 缓存 | SEC-050 | 完成（2026-12-03）：`ClothAsset` JSON v1/校验/FNV-1a、Parcel RawFile 缺资产路径、`SoftBodySettingsKey` 设置缓存；`hbn.secondary.cloth asset.*` 与缓存测试通过 |
| SEC-070 | `SoftBodySystem`、SkinVertices、顶点/法线提取 | SEC-050/060 | 完成（2026-12-03）：`SoftBody`/`SoftBodyState`、源网格 provider、`SkinVertices`、bounds/法线提取与刚体碰撞；`hbn.secondary.soft body system.*` 通过 |
| SEC-080 | ecs-graphics DynamicMeshSink | SEC-010 | 完成（基础路径，2026-12-04）：API + ECS dynamic pass/VBO/IBO + D3D11/Vulkan smoke；flag/cape golden 2/2；材质/shadow/MV 留后续 |
| SEC-090 | hdrp-bgfx DynamicMeshSink | SEC-010 | 完成（基础路径，2026-12-04）：HDRP external dynamic pass + 共享 sink + D3D11/Vulkan smoke；flag/cape golden 2/2；材质/shadow/MV 留后续 |
| SEC-100 | session/game 接线、插值、stats | SEC-040/070/080/090 | 完成（基础路径，2026-12-04）：自动注册 SoftBodySystem、资产源 provider、fixedAlpha 插值、状态提交到 DynamicMeshSink、RuntimeStats；`hbn.secondary.session_smoke` 通过 |
| SEC-110 | Prefab 往返/ID 重映射、SoftBody 场景 section | SEC-020/060 | 完成（2026-12-04）：SoftBody metadata v6 section、Scene/Prefab/即时/deferred/cell 往返；SpringBone Prefab copy/remap；`hbn.scene.soft body metadata` 与 `hbn.scene.spring bone metadata` 通过 |
| SEC-120 | packager 校验 `.hbncloth`、失败回退 | SEC-110 | 完成（基础校验，2026-12-04）：`.hbncloth` v1/sourceMesh/sourceHash/pinned/skin/jolt/collision 校验、asset_catalog sourceMesh 存在性、原样打包；`hbn.packager.secondary_assets` 覆盖缺源 Mesh/空 hash/非法顶点；运行时 provider 继续做源 Mesh 索引上限与回退 |
| SEC-130 | 单测、4 组 golden、性能基准 | SEC-100/120 | 完成（基础，2026-12-04）：flag/cape × ECS/HDRP × D3D11/Vulkan 共 8 个 golden 测试通过；`hbn.secondary.bench_springbone` 400 链/3200 骨 median 通过；新增真实 Jolt SoftBody 固定点/落地碰撞的 ECS `hbn.secondary.cloth_d3d11` 与 HDRP `hbn.secondary.cloth_hdrp_d3d11/_vulkan` golden；材质/shadow/MV 留后续 |
| SEC-140 | 文档收尾、Editor/C# 评估、发布说明 | SEC-130 | 完成（2026-12-04）：`docs/45`/`docs/17`/`docs/13`/`docs/16` 与 `CHANGELOG` 已同步；Editor/C#/Console 评估结论为 v1 不新增，保持原生组件、场景/Prefab、packager 路径；材质/shadow/MV 与破坏系统列为后续 |

## 12. 里程碑

| 里程碑 | 内容 | 周期 | 门禁 |
|---|---|---|---|
| SM0 | SEC-050 + SEC-080/090 最小 spike | 3 周 | 4 组出图；混合 skin/cloth；go/no-go |
| SM1 | SEC-020..040 | 2-3 周 | SpringBone 预算；动画 golden 0-diff |
| SM2 | SEC-060/070 + SEC-080..120 | 5-6 周 | 8 旗 + 4 披风；4 组 golden |
| SM3 | 与 docs/46 的 DES-* 并行/顺序 | 见 docs/46 | 掩体/角色破坏 |
| SM4 | SEC-130/140 + docs/46 收尾 | 2-3 周 | 全量、模块矩阵、文档 |

## 13. 风险与砍线

| 风险 | 影响 | 缓解 |
|---|---|---|
| Jolt SoftBody 仍是 development | 行为/性能不稳定 | SM0 先验证；预算/降级；自碰撞后置 |
| 双后端动态网格工作量大 | 阻塞布料 | SM0 go/no-go；失败先砍 HDRP 或只做旗帜 |
| 布料与 skin/morph 混合 | 变形路径冲突 | 独立 DynamicMeshSink；不改全局 cpuSkinning |
| 骨骼跟随 1 帧滞后 | 披风顶边轻微延迟 | 文档记录；后续优化固定步 skin |
| `.hbncloth` 作者链路缺失 | 无法量产 | v1 先手写/脚本生成；缺失回退 |
| 性能超预算 | 帧时间上升 | 默认上限、LOD、超限禁用/降级 |

砍线顺序：

1. 披风骨骼跟随后置，只做旗帜。
2. HDRP 布料后置（保留 SpringBone 双后端）。
3. 降低软体顶点/实例上限。
4. 不砍 D3D11/Vulkan 四组覆盖要求；如果硬件不可用，先补 CI 设备。

## 14. 实现前仍需核对

1. `DynamicMeshSink` 最终 API 是否与 hdrp-bgfx `MaterialSystem` 生命周期匹配。
2. Jolt `SkinVertices` 在 FixedUpdate 前使用上一帧 joint world 的视觉延迟是否可接受。
3. SoftBody 上限（顶点/实例/面数）需要 SM0 实测后写入常量。
4. `hbn_secondary` 是否需要在 `hbn_session` 之外提供 game 侧独立入口；v1 先只接
   `RuntimeSystems` 与 `hobi_new_game` 的共享路径。
5. 布料材质是否复用现有 `MeshRenderer` 材质和 shadow settings；v1 当前仍用
   normal-derived debug 颜色，材质绑定、shadow/motion vector 列为后续。

## 15. 文档与补丁

实现时同步：

- `docs/00`：范围从非目标移入 P2。
- `docs/01`：D052-D055。
- `docs/05`：动态网格/软体渲染路径。
- `docs/07`：SpringBone 顺序与不修改 Animator 的约束。
- `docs/13`：P2 里程碑。
- `docs/16`：backlog 状态。
- `docs/17`：`secondary` 测试模式与预算。
- `docs/18`：P2 preflight 事实。
- `patches/`：ecs-graphics/hdrp-bgfx 动态网格补丁。
- `docs/44`：`.hbncloth` 打包/资产校验（实现时补）。

## 16. SEC-140 收尾结论

- Editor/C#/Console：v1 不新增入口；继续使用原生组件、Scene/Prefab、packager
  与 C++ session 路径。Editor Inspector 与 C# API 等量产工具链需要另行设计，
  不阻塞本阶段验收。
- 发布说明：`CHANGELOG` 已记录 `hbn_secondary`、`.hbncloth`、动态网格、golden
  与 v1 边界；`docs/13`/`docs/16`/`docs/17` 状态已同步。
- 已覆盖：SpringBone、SoftBody API/system、场景/Prefab/deferred/cell、packager、
  session 插值、ECS/HDRP DynamicMeshSink、flag/cape 与真实 Jolt cloth golden、
  SpringBone 性能门禁。
- 后续：材质绑定、dynamic shadow/motion vector；破坏系统按 `docs/46` 的
  `DES-*` 任务继续。
