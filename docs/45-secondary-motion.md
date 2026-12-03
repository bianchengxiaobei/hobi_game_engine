# 45 次级运动与布料/软体（SpringBone + Jolt SoftBody）

> 状态：需求与实施规划（2026-12-03）
> 关联：`docs/00`、`docs/01`、`docs/05`、`docs/07`、`docs/13`、`docs/16`、
> `docs/17`、`docs/18`、`docs/44`、`docs/46`
> 结论：v1 用独立 `hbn_secondary` 模块实现 SpringBone 与 Jolt SoftBody 布料/软体；
> 布料保留场景刚体碰撞、暂不做自碰撞；渲染新增双后端动态网格路径；不做 Editor/C#
> 调试入口；双后端各跑 D3D11 + Vulkan 四组 golden。

## 0. 结论与阅读方式

本文是 P2 次级运动/布料/软体的实施需求文档，后续按 `SEC-*` 任务逐项实现。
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
提取结果；可选在 `SoftBodyState` 中保存上一帧顶点做插值。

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
};

struct SoftBodySkinBinding {
    std::uint32_t vertex = 0;
    std::array<SoftBodySkinWeight, 4> weights{}; // 空 bone 表示结束
    std::uint8_t count = 0;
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
};

bool createSoftBody(PersistentId target, const SoftBodyConfig& config,
                    std::string* error = nullptr);
bool destroySoftBody(PersistentId target);
bool hasSoftBody(PersistentId target) const;
bool softBodyVertices(PersistentId target, std::vector<Vec3>& out) const;
bool softBodyNormals(PersistentId target, std::vector<Vec3>& out) const;
```

- `SoftBodySkinBinding` 只存骨骼名/索引、权重、`InverseBind`，不暴露 Jolt 类型。
- `PhysicsWorld::stat` 增加 softBodies、softBodyVertices、softBodyFaces。
- 失败路径：非法顶点/索引、非流形面、退化三角形、顶点数为 0、超上限、Jolt 拒绝；
  返回明确 error，不崩溃。

### 6.2 Jolt 实现

- `SoftBodySharedSettings` 按 `(.hbncloth hash, topology revision)` 缓存；同一资产
  多实例共享，避免每实例重建边/弯曲/LRA。
- `CreateConstraints` 使用 sidecar 的 compliance/bend/LRA 参数；固定点 `mInvMass=0`。
- 披风骨骼跟随：
  - 从 `SkinBinding.joints` 按骨名解析 joint；
  - 用当前 joint world 计算 `SkinVertices` 的矩阵；
  - Jolt `Skinned` 约束的 `mMaxDistance`/backstop 来自 sidecar；
  - 在 FixedUpdate 物理 step 前更新 skin state，接受 1 帧动画滞后。
- 碰撞：Jolt softbody 与刚体/角色碰撞默认开启；layer/mask 由 `SoftBody` 组件同步。
- 自碰撞：v1 不启用；`SoftBody.selfCollision` 字段保留，加载时若为 true 记录一次
  “v1 不支持”警告并继续无自碰撞。
- 提取：step 后从 `SoftBodyMotionProperties::GetVertices()` 读世界位置；
  法线由面法线累计后归一化；同时写 bounds。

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
struct SoftBodyState {
    std::vector<Vec3> positions;
    std::vector<Vec3> previousPositions;
    std::vector<Vec3> normals;
    Bounds bounds;
    bool valid = false;
    std::uint32_t revision = 0;
};
```

- 不参与 SceneWriter/Prefab；场景重载重建。
- 位置/法线/上一帧位置用连续 vector，热路径不逐帧分配；容量按顶点数预留。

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

### 6.5 固定步与插值

- 物理固定 60Hz；渲染可变帧率。
- `SoftBodyState` 保存当前/上一帧顶点；session 在提交动态网格前按固定步 accumulator
  插值，减少抖动。
- 第一帧 `previousPositions == positions`，避免动画起始跳变。
- 传送/重置时清空 previous，下一帧硬切。

## 7. 渲染动态网格

### 7.1 DynamicMeshSink

在 `hbn_render` 增加后端无关接口（公共头不暴露 bgfx 类型）。`hbn_secondary` 不直接
include 该头；它在自己的公共头定义 POD 更新记录与回调，`hbn_session` 负责把回调
转发到 `DynamicMeshSink`，这样 CPU lane 测试不链接 renderer。

```cpp
// hbn_secondary：POD 更新记录，不依赖渲染器
struct SecondaryMeshUpdate {
    std::uint64_t handle = 0;
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const Vec3> previousPositions;
    std::span<const std::uint32_t> indices;
    Bounds bounds;
    asset::AssetGuid material{};
    bool doubleSided = true;
};

using SecondaryMeshSink = std::function<bool(const SecondaryMeshUpdate&,
                                             std::string*)>;
```

```cpp
// hbn_render：后端实现接口；session 适配 SecondaryMeshUpdate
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

- `hbn_session` 把 `SecondaryMeshSink` 回调注入 `SoftBodySystem`，并在内部转发到
  `DynamicMeshSink`；`hbn_secondary` 只依赖 POD 回调和 `hbn` 数学/资产类型。
- 句柄由 `PersistentId` 派生，避免跨模块 entt 类型。
- 提交位置/法线/上一帧位置；法线缺失时后端可用面法线回退。

### 7.2 ecs-graphics

- 新增独立动态网格绘制路径；不复用 `frame.cpuSkinning` 全局开关。
- 动态网格有自己的顶点/索引缓冲、bounds 和 draw item；支持 shadow/depth/motion vector。
- 保留现有 skin/morph 代码路径不变；同帧蒙皮角色 + 布料必须正确。
- 渲染器补丁记录到 `patches/`，并在 `docs/05` 同步；不得扩散到无关功能。

### 7.3 hdrp-bgfx

- 复用/扩展 `MaterialSystem` 的动态顶点缓冲；新增外部软体更新入口。
- 支持阴影、透明、双面、motion vector；材质沿用 MeshRenderer 材质。
- 渲染器补丁记录到 `patches/`；与 ECS 后端共享 `DynamicMeshDesc` 语义。

### 7.4 四组 golden

| 场景 | 后端 | API |
|---|---|---|
| 旗帜 | ecs-graphics | D3D11 |
| 旗帜 | ecs-graphics | Vulkan |
| 旗帜 | hdrp-bgfx | D3D11 |
| 旗帜 | hdrp-bgfx | Vulkan |
| 披风 + 蒙皮角色 | ecs-graphics | D3D11/Vulkan |
| 披风 + 蒙皮角色 | hdrp-bgfx | D3D11/Vulkan |

截图必须包含：固定点有效、布料落地/碰撞、阴影、透明/双面、无蒙皮污染。

## 8. 场景、Prefab 与打包

- scene metadata v6 容器已建立：SpringBone section 已落地；SoftBody/Destructible section
  预留，后续填充不升版本。`SceneSoftBodyRecord` 为 `entity + SoftBody`（asset GUID、
  参数、layer/mask）。
- `SceneLoader`：实体/层级解析后应用 `SoftBody`；缺 `.hbncloth` 时保留组件但标记
  禁用并告警。
- `SceneWriter`：收集 `SoftBody`；`SoftBodyState` 不写。
- `Prefab`：copy/count/remap；`SoftBody.cloth` 是资产 GUID，不重映射；实体引用在
  SpringBone 中重映射。
- `instantiateDeferred`/流式 cell：同 SceneLoader 路径。
- `hbn_packager`：校验 `.hbncloth` 存在、JSON 版本、源 Mesh/hash、顶点索引范围；
  打包 RawFile；缺失时告警并保留场景可加载。
- v1 不增加 Editor Inspector/C# API；后续按 `SEC-140` 评估。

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

## 10. 测试与命令

### 10.1 单元/集成

- `hbn.secondary.springbone.*`：rest、重力、stiffness/drag、碰撞、传送、LOD、坏链。
- `hbn.secondary.softbody.*`：创建/销毁、固定点、刚体碰撞、骨骼跟随、缺资产回退、
  顶点/法线提取、bounds、Prefab/场景往返。
- 场景/资产：metadata v6、Prefab、`instantiateDeferred`、packager。
- 模块矩阵：`HBN_ENABLE_SECONDARY=OFF`、`hbn_min`。

### 10.2 渲染

- `hbn.secondary.flag_ecs_d3d11/_vulkan`
- `hbn.secondary.flag_hdrp_d3d11/_vulkan`
- `hbn.secondary.cape_ecs_d3d11/_vulkan`
- `hbn.secondary.cape_hdrp_d3d11/_vulkan`
- 同帧 `hbn.render.animated_*` 现有 golden 必须 0-diff。

### 10.3 命令

```powershell
.\tools\run-tests.ps1 -Mode secondary -Agent <name> -Ninja
.\tools\run-tests.ps1 -Mode render -Filter "^hbn\.secondary\."
.\tools\run-tests.ps1 -Mode full
```

`secondary` 模式在实现后加入 `tools/run-tests.ps1` 与 `docs/17`；纯文档阶段不执行。

## 11. 任务清单

| ID | 任务 | 依赖 | 验收 |
|---|---|---|---|
| SEC-000 | 本文、D052-D055、docs/00/13/16/18 更新 | — | 文档评审通过 |
| SEC-010 | `hbn_secondary` 模块骨架、CMake 选项、contract | SEC-000 | 完成（2026-12-03）：ON/OFF matrix、`hbn_min` 不链接；`hbn_secondary_tests` 契约通过 |
| SEC-020 | `SpringBone` 组件、scene metadata v6 记录 | SEC-010 | 完成（2026-12-03）：组件/元数据往返、即时与 deferred 实例化通过；Prefab 留给 SEC-110 |
| SEC-030 | SpringBone Verlet/碰撞/限角/重置 | SEC-020 | 单元测试通过 |
| SEC-040 | SpringBone 系统接线、Update 顺序、LOD | SEC-030 | 100×4×8 预算 |
| SEC-050 | `PhysicsWorld` SoftBody API + Jolt 创建/销毁 | SEC-010 | Jolt 单测：落地/固定点/销毁 |
| SEC-060 | `.hbncloth` 解析、hash、shared settings 缓存 | SEC-050 | 坏资产/缺资产测试 |
| SEC-070 | `SoftBodySystem`、SkinVertices、顶点/法线提取 | SEC-050/060 | 骨骼跟随、刚体碰撞 |
| SEC-080 | ecs-graphics DynamicMeshSink | SEC-010 | D3D11/Vulkan 旗帜 |
| SEC-090 | hdrp-bgfx DynamicMeshSink | SEC-010 | D3D11/Vulkan 旗帜 |
| SEC-100 | session/game 接线、插值、stats | SEC-040/070/080/090 | 游戏/PIE 出图 |
| SEC-110 | Prefab 往返/ID 重映射（Scene 即时与 direct deferred 已在 SEC-020 验证） | SEC-020/060 | 场景/编辑器存档测试 |
| SEC-120 | packager 校验 `.hbncloth`、失败回退 | SEC-110 | 缺资产/坏 hash 用例 |
| SEC-130 | 单测、4 组 golden、性能基准 | SEC-100/120 | `-Mode secondary` + render 通过 |
| SEC-140 | 文档收尾、Editor/C# 评估、发布说明 | SEC-130 | DoD 完整 |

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
5. 布料材质是否复用现有 `MeshRenderer` 材质和 shadow settings；v1 默认复用。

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
