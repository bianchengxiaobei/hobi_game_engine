# 46 破坏系统（Destruction v1：预碎片 + Ragdoll 角色）

> 状态：实施中（DES-010..100 已落地，DES-110 CPU 测试/基准已接入；渲染 golden
> 待外部渲染器恢复，2026-12-04）
> 关联：`docs/00`、`docs/01`、`docs/13`、`docs/16`、`docs/17`、`docs/18`、
> `docs/45-secondary-motion.md`
> 结论：v1 做预碎片掩体破坏与角色 Ragdoll + 独立可拆卸部件；不存档；不做运行时
> 切割，但通过 `FractureProvider` 预留后续 Voronoi；碎片渲染复用动态网格/静态网格
> 两条路径；双后端 D3D11 + Vulkan 验收。

## 0. 结论与阅读方式

本文定义 P2 破坏系统的 v1 需求、数据格式、运行时流程、任务拆解与验收。后续按
`DES-*` 任务逐项实现。布料/软体的渲染与 session 接线见 `docs/45-secondary-motion.md`；
本文不重复 Jolt SoftBody 细节。

固定原则：

- **v1 预碎片**：`.hbnfracture` 离线烘焙，不在运行时做 Voronoi/切割。
- **接口预留**：`FractureProvider` 是消费者唯一入口；预碎片只是
  `PrebakedFractureProvider`，后续 `RuntimeVoronoiFractureProvider` 不改变
  `DestructionSystem`、碎块刚体、动态网格和回收逻辑。
- **角色破坏**：Ragdoll + 预定义独立、非蒙皮可拆卸部件；保留角色蒙皮身体跟随
  Ragdoll；不做角色网格切碎。
- **不存档**：破坏状态 runtime-only；场景重新加载恢复完整。
- **无调试入口**：v1 不做 Editor/Console/C# 调参；只有原生 API、stats 和测试。

## 1. 目标、非目标与成功标准

### 1.1 目标

1. 可破坏掩体/静态道具：受击达到阈值后替换为预碎片刚体，支持寿命和预算回收。
2. 角色破坏：死亡时切换到 Ragdoll，保留蒙皮身体，按预定义部件拆卸武器/护甲/饰品。
3. `FractureProvider` 抽象稳定，未来 Voronoi 直接替换 provider。
4. 破坏状态不写入场景/Prefab；重载恢复完整。
5. 双后端 D3D11 + Vulkan 均有掩体/角色破坏截图。
6. 关闭 `HBN_ENABLE_DESTRUCTION` 时引擎可构建，`hbn_min` 不链接。

### 1.2 非目标

- 运行时网格切割/Voronoi（v1）。
- 角色蒙皮网格切碎、断肢蒙皮重映射。
- 结构支撑、连锁坍塌、建筑整体稳定求解。
- 破坏状态存档/网络同步。
- 破坏编辑器和 C# API。
- 通用可破坏地形/大世界破坏。

### 1.3 成功标准

| 项目 | 标准 |
|---|---|
| 掩体破坏 | 阈值触发；16-32 碎块；刚体碰撞；寿命/预算回收 |
| 角色破坏 | Ragdoll 激活；身体蒙皮跟随；4 个可拆卸部件正确脱附 |
| 扩展性 | 用 mock provider 验证运行时替换，不依赖 `.hbnfracture` |
| 场景 | Scene/Prefab/`instantiateDeferred` 往返；重载恢复完整 |
| 渲染 | 掩体/角色各双后端 D3D11 + Vulkan golden |
| 降级 | 缺 `.hbnfracture`/坏 hash/缺部件时告警回退，不崩溃 |
| 模块 | `hbn_min` 不链接；关闭选项契约通过 |

## 2. 现状核实

| 项 | 结论 | 证据 |
|---|---|---|
| Ragdoll | ECS `Ragdoll` 已自动同步 Jolt；`active=false` 会移除物理组件 | `src/physics/physics.cpp:2396-2510` |
| Ragdoll 数据 | `RagdollBone` 含 entity/parent/anchor/radius/halfHeight/mass | `include/hbn/scene/components.hpp` |
| 场景 Ragdoll | 已接 SceneLoader/SceneWriter/Prefab/编辑器 | `src/scene/scene_loader.cpp`、`scene_writer.cpp` |
| 物理接触 | `PhysicsContact` 有 point/normal/penetration/sensor，无冲量 | `include/hbn/physics/physics.hpp` |
| 物理施力 | `addImpulse`/`addForce`/velocity 已支持 | `PhysicsWorld` |
| 场景 metadata | 当前 v6 容器；SpringBone/SoftBody/Destructible section 均已实现 | `src/scene/scene_format.cpp` |
| 动态网格 | 由 `docs/45` 的 `DynamicMeshSink` 提供；v1 破坏可复用 | `docs/45` |
| 破坏组件 | `Destructible`/`DestructibleState`/`DamageEvent`/`FractureProvider` 已实现 | `include/hbn/scene/components.hpp`、`include/hbn/destruction/destruction.hpp` |
| 动画停止 | `AnimationPlayer.playing=false` 仍会采样写 pose；角色死亡需移除组件 | `src/scene/animator.cpp` |

`AnimationPlayer.playing=false` 不能阻止 Animator 写 joint；角色破坏必须通过
CommandBuffer 移除 `AnimationPlayer`（以及 `CharacterController`），否则会与
Ragdoll 物理写回互相覆盖。

## 3. 决策

全局决策见 `docs/01-decisions.md` D056。本文实现约束：

| 编号 | 决策 |
|---|---|
| DES-D1 | `Destructible` + `DestructionSystem` 在 `hbn_destruction`；不依赖渲染器 |
| DES-D2 | `FractureProvider` 输出 `FractureChunkDesc`；预碎片/运行时切割共用 |
| DES-D3 | 角色破坏走 Ragdoll + 独立非蒙皮部件；v1 不做角色网格切割 |
| DES-D4 | 破坏状态不存档；`Destructible` 配置走 metadata v6 |
| DES-D5 | 碎片渲染：预碎片可用 MeshAsset；运行时 provider 用 `FractureMeshSink`（session 转发到 `DynamicMeshSink`） |
| DES-D6 | 触发以显式伤害/相对速度阈值为主，不依赖 Jolt 接触冲量 |

## 4. 模块与数据流

### 4.1 模块

```text
hbn_destruction
  DEPS hbn_core hbn_world hbn_scene hbn_asset
  PRIVATE_DEPS hbn_physics
```

- 不在 `hbn_min`；`HBN_ENABLE_DESTRUCTION` 控制。
- 不直接依赖 `hbn_render`；运行时碎块的 CPU 网格通过 session 注入的 POD 回调
  （`FractureMeshSink`，与 `docs/45` 的 `SecondaryMeshSink` 同构）提交。
- 公共头不暴露 Jolt/entt 内部类型；CPU lane 测试不链接渲染器。

### 4.2 破坏流程

```text
DamageEvent / 速度阈值
  -> DestructionSystem 扣血 / 判定阈值
  -> FractureProvider::fracture(request, chunks)
  -> CommandBuffer:
       隐藏/移除完整渲染/碰撞
       生成碎块实体（RigidBody + Collider + MeshRenderer/动态网格）
       施加冲量
  -> EndFrame flush
  -> 下一 FixedUpdate 物理接管
```

角色：

```text
角色 DamageEvent / health <= 0
  -> 激活 Ragdoll（active=true）
  -> 移除 AnimationPlayer / CharacterController
  -> detachableParts:
       从骨骼层级摘下到世界
       添加 RigidBody/Collider
       施加冲量
  -> 保留 SkinBinding；身体跟随 Ragdoll
```

### 4.3 帧阶段

- `DestructionSystem` 放 `FramePhase::Update` priority 30（SpringBone 之后），
  或由玩法系统显式调用；结构变更只经 `CommandBuffer`。
- 物理 step 在 `FixedUpdate`；碎块在下一物理步生效。
- 渲染读取上一帧/当前帧状态；v1 不做碎块插值（刚体已有插值）。
- 清理（寿命/预算）可在 `Update` 末尾排队销毁，EndFrame 生效。

## 5. 数据与 API

### 5.1 `Destructible`

```cpp
enum class DestructionKind : std::uint8_t {
    Fracture,   // 掩体/静态道具
    Character,  // Ragdoll + 可拆卸部件
};

struct Destructible {
    DestructionKind kind = DestructionKind::Fracture;
    asset::AssetGuid fracture{};     // .hbnfracture；运行时 provider 可忽略
    float health = 100.0f;
    float impactThreshold = 10.0f;
    float debrisLifetime = 5.0f;
    std::uint32_t maxChunks = 32;
    std::vector<PersistentId> detachableParts; // Character 模式
    bool enabled = true;
};
```

- `health`/`impactThreshold` 由玩法/伤害事件扣减；`<=0` 触发。
- `maxChunks` 用于 provider 输出上限和场景预算。
- `detachableParts` 必须是独立、非蒙皮实体；带 `SkinBinding` 的直接拒绝并告警。
- 组件挂在完整对象实体；碎块是运行时实体，不写回场景。

### 5.2 运行时状态

```cpp
struct DestructibleState {
    float health = 100.0f;
    bool destroyed = false;
    std::uint32_t chunkCount = 0;
    std::uint64_t revision = 0;
};
```

- runtime-only；不参与 SceneWriter/Prefab。
- 场景重载后重新从 `Destructible.health` 开始。

### 5.3 伤害事件

```cpp
struct DamageEvent {
    PersistentId target{};
    float amount = 0.0f;
    Vec3 point{};
    Vec3 normal{};
    float impulse = 0.0f;
    PersistentId source{};
};
```

- 由玩法/脚本/测试写入 `entt::dispatcher` 或 `DestructionSystem::applyDamage`。
- v1 不依赖 Jolt contact impulse；可选按相对速度/质量估算阈值。
- 同一帧多次伤害合并；避免重复触发。

### 5.4 `FractureProvider`

```cpp
struct FractureRequest {
    asset::AssetGuid mesh{};
    Mat4 world = Mat4::identity();
    Vec3 impactPoint{};
    Vec3 impactNormal{};
    float energy = 0.0f;
    std::uint32_t seed = 0;
};

struct FractureChunkDesc {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::vector<std::uint32_t> indices;
    std::vector<Vec3> convexHull;
    Mat4 localTransform = Mat4::identity();
    float mass = 1.0f;
    asset::AssetGuid material{};
    asset::AssetGuid meshAsset{}; // 可选；预碎片优先直接用 MeshAsset
};

class FractureProvider {
  public:
    virtual ~FractureProvider() = default;
    virtual bool fracture(const FractureRequest& request,
                          std::vector<FractureChunkDesc>& chunks,
                          std::string* error) = 0;
};
```

- provider 只负责产生几何/质量/材质，不创建实体、不访问 registry。
- `chunks` 超过 `Destructible.maxChunks` 时由系统截断并统计。
- 预碎片 provider 可返回 `meshAsset` 使用现有 MeshRenderer；运行时 provider
  返回 CPU 顶点/索引，由 `FractureMeshSink` 提交。
- v1 用一个 mock provider 单测证明运行时替换路径。
- `PrebakedFractureProvider` 通过 `AssetService::findByGuid` 查找 `Destructible.fracture`
  对应 RawFile，并用 `FractureAssetCache` 解析/缓存；未注册/缺文件/坏 JSON 返回
  provider 错误，不崩溃。测试 `hbn.destruction.prebaked...` 覆盖无资产服务回退。

运行时碎块渲染不直接依赖 `hbn_render`；`hbn_destruction` 定义 POD 更新记录，
`hbn_session` 适配到 `DynamicMeshSink`：

```cpp
struct FractureMeshUpdate {
    std::uint64_t handle = 0;
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const std::uint32_t> indices;
    Bounds bounds;
    asset::AssetGuid material{};
    bool doubleSided = true;
    bool castShadows = true;
};

using FractureMeshSink = std::function<bool(const FractureMeshUpdate&,
                                            std::string*)>;
```

### 5.5 `DestructionSystem`

- `applyDamage(DamageEvent)` 只入队；`update(World&, dt)` 合并同帧事件并扣血。
- `impulse > 0` 且小于 `Destructible.impactThreshold` 的冲击忽略；显式伤害
  （`impulse=0`）仍按 `amount` 扣血。`health <= 0` 时调用 provider。
- 输出按 `Destructible.maxChunks`、全局预算和每帧上限截断；未生成的 chunk
  保留在系统内下一帧继续生成，避免单帧尖峰。
- 每个碎块实体经 `CommandBuffer::create` 生成，包含 `LocalTransform`、
  `hbn::destruction::DebrisTag`、`hbn::destruction::DebrisChunk`；有
  `meshAsset` 时额外创建 `MeshRenderer`。`RigidBody` 固定为 Dynamic，质量取 chunk.mass。
- 有效凸包（≥4 顶点、非共面、≤256 顶点）用 `CompoundCollider` 单个 ConvexHull part；
  否则按 chunk 顶点 bounds 回退 `Collider` Box。
- `RigidBodyImpulse` 记录沿 `impactNormal + 0.5 * radial` 的冲量，物理同步创建 body 后的
  首个 step 消费并移除；冲量强度为 `max(event.impulse, 1)`。
- 完整对象只移除 `MeshRenderer`/`MeshCollision`/`Collider`/`CompoundCollider`/`RigidBody`，保留实体与
  `PersistentId`；`DestructibleState` 记录 destroyed/chunkCount/revision。
- `DebrisTag.lifetime=0` 不自动回收；寿命到期或全局预算超限时经 CommandBuffer
  销毁。`registerDestructionSystem(..., priority=30)` 注册到 `FramePhase::Update`。
- `DestructionSystemStats` 额外暴露 `activatedRagdolls`、`detachedParts`、
  `failedCharacters`、`skippedParts`，便于玩法/测试区分掩体与角色破坏。


## 6. `.hbnfracture` 格式

建议 JSON v1，与 Parcel RawFile 一起打包：

```json
{
  "version": 1,
  "sourceMesh": "guid",
  "sourceHash": "fnv1a-or-sha256",
  "intactMesh": "guid",
  "health": 100.0,
  "impactThreshold": 10.0,
  "debrisLifetime": 5.0,
  "maxChunks": 32,
  "chunks": [
    {
      "mesh": "guid",
      "material": "guid",
      "mass": 1.0,
      "localTransform": [16 floats],
      "convexHull": [x, y, z, x, y, z]
    }
  ]
}
```

约束：

- `sourceMesh` 必须解析；`sourceHash` 不匹配拒绝加载。
- `chunks` 非空；每个 chunk 至少有 mesh 或 CPU 顶点/索引。
- `convexHull` 顶点数 ≥ 4 且非退化；不足时回退 Box。
- `maxChunks` 不能超过全局硬上限。
- 缺 sidecar/坏 JSON/坏 hash：`Destructible` 保留但禁用，完整对象照常渲染，
  记录一次告警；不崩溃。
- 预碎片资产可引用独立 MeshAsset；也可内嵌 CPU 数据供测试/动态 provider 对拍。

## 7. 掩体破坏流程

1. 受击扣血；`health <= 0` 且未 destroyed。
2. 调 `FractureProvider::fracture`；失败则只禁用/隐藏完整对象，不生成碎块。
3. 对每个 chunk：
   - 生成实体（`CommandBuffer::create`）；
   - `LocalTransform` = 源对象世界 * chunk.localTransform；
   - `RigidBody` = Dynamic，质量来自 chunk；
   - `Collider` = ConvexHull（chunk.convexHull）或 Box（bounds 回退）；
   - `MeshRenderer`（`meshAsset`）或动态网格（CPU 数据）；
   - 施加沿 `impactNormal` + 径向的冲量；
   - 写入 `DebrisTag{owner, spawnedFrame, lifetime}`。
4. 隐藏/移除完整对象渲染与碰撞；保留实体用于状态/ID。
5. 记录 `DestructibleState.destroyed/chunkCount`。
6. 寿命到期或场景活跃碎块超预算：CommandBuffer 销毁最老/最远碎块。

预算：

- 每对象 chunk ≤32；全局活跃 chunk ≤64（硬上限 128）。
- 单次破碎生成 ≤2.0ms；超过 16 个 chunk 分两帧生成。
- 碎片默认寿命 5s；可被 `debrisLifetime=0` 解释为不自动回收（受全局上限约束）。

## 8. 角色破坏流程

### 8.1 前置

- 角色实体预置 `Ragdoll`，`active=false`（编辑器/场景前置）。
- `Ragdoll.bones` 必须覆盖需要的骨骼；编辑器已有 Generate from hierarchy。
- `Destructible.kind=Character`；`detachableParts` 为独立、非蒙皮实体。
- 角色身体保留 `SkinBinding`；`AnimationPlayer` 在死亡时移除。

### 8.2 死亡步骤

1. `health <= 0` 且未触发：
   - 设置 `Ragdoll.active=true`；
   - `CommandBuffer::removeComponent<AnimationPlayer>(owner)`；
   - `CommandBuffer::removeComponent<CharacterController>(owner)`；
   - 保留 `SkinBinding`、`MeshRenderer`、`Ragdoll`。
2. 对每个 `detachablePart`：
   - 校验实体有效、无 `SkinBinding`、当前父级在骨骼层级内；
   - 从父级摘下（更新 `Parent`/`Children`），保留世界变换；
   - 若无 `RigidBody`，加 Dynamic；若无 `Collider`，按 bounds 加 Box；
   - 施加冲量；
   - 可选添加 `DebrisTag` 但不自动销毁（角色部件默认保留）。
   - 若部件原本是角色网格的一部分或带蒙皮，拒绝并告警。
3. `DestructibleState.destroyed=true`；停止后续伤害。
4. 下一物理步 Ragdoll 自动创建/激活；Animator 不再覆盖骨骼。
5. 身体蒙皮由 `SkinBinding` 的 joint 世界矩阵驱动，跟随 Ragdoll。

实现说明（DES-070/080）：激活前先验证 `Ragdoll.bones` 及引用实体；失败时
不排队激活/移除，`DestructibleState.destroyed` 保持 false。部件最多处理 8 个；
`SkinBinding`、骨骼实体、父级链不在角色/骨骼层级内的部件跳过并计入
`skippedParts`。世界变换在 `CommandBuffer` flush 时写入 `LocalTransform` 并清除
`Parent`，同时从旧父级 `Children` 移除。无既有碰撞体时按 `MeshCollision` bounds
生成 Box，缺失 bounds 用 0.5 立方体回退；角色部件不添加自动回收 `DebrisTag`。

### 8.3 限制

- v1 不做角色蒙皮网格切割；不做断肢蒙皮重映射。
- 可拆卸部件必须有独立 `MeshRenderer`/材质；否则仅逻辑脱附不渲染。
- Ragdoll 创建失败：回滚 `active=false` 并告警；角色保持完整/不崩溃。
- 角色死亡不生成碎片，除非部件本身是预碎片对象（后续扩展）。

## 9. 运行时 Voronoi 扩展设计（后续，不在 v1 实现）

目标：在冲击点对静态/掩体网格做 Voronoi/平面切分，输出与预碎片相同的
`FractureChunkDesc`。

步骤：

1. `RuntimeVoronoiFractureProvider` 读取 MeshAsset CPU 顶点/索引。
2. 在 `impactPoint` 周围按 seed 生成 Voronoi 站点/切割平面。
3. 对每个三角形做平面裁剪，保留属于该 cell 的片段。
4. 重建局部索引/法线/UV；对每个 cell 计算凸包（或退化回退 Box）。
5. 按体积/密度算质量，填充 `FractureChunkDesc`。
6. `DestructionSystem` 不变：创建实体、刚体、动态网格、预算回收。

约束：

- v1 只保证接口；运行时 provider 不在本次排期。
- 角色蒙皮网格切分需要蒙皮权重切分/骨骼重映射，不在 Voronoi v1 范围。
- 运行时 chunk 渲染走 `FractureMeshSink` → `DynamicMeshSink`；需要 `docs/45` 的
  动态网格路径已落地。
- 运行时 provider 需要 CPU Mesh 数据；若资产只保留 GPU 数据，需先补 CPU readback
  或离线缓存。
- 结果确定性与 seed 绑定；同 seed/冲击点可复现。

## 10. 场景、Prefab 与打包

- scene metadata v6 预留 `SceneDestructibleRecord` section：
  `entity + Destructible`；`detachableParts` 存 `PersistentId`。section 使用 v6
  预留的 size 字段，不新增 header 版本；记录版本 1，编码 kind/enabled、fracture、
  health/impactThreshold/debrisLifetime/maxChunks 和 detachableParts。
- `SceneLoader`：实体/层级解析后应用；`detachableParts` 在 Prefab/流式 cell
  重映射。
- `SceneWriter`：收集 `Destructible`；`DestructibleState` 不写。
- `Prefab`：copy/count/remap；`fracture` 是资产 GUID，不重映射。
- `instantiateDeferred`/流式 cell：同 SceneLoader。
- `hbn_packager`：扫描 `.hbnfracture` 并校验版本、sourceMesh/sourceHash、
  maxChunks、chunk mesh/material、CPU geometry 与索引范围；存在
  `asset_catalog.json` 时拒绝缺失的 mesh/material GUID。无 catalog 时只做语义
  校验并告警；运行时 provider 失败返回错误，DestructionSystem 不崩溃。
- v1 不增加 Editor Inspector/C# API；破坏状态不存档。

## 11. 性能预算

参考机同 `docs/00` 1080p / RTX 2060 级。

| 项目 | 默认目标 | 硬上限 | 说明 |
|---|---|---|---|
| 掩体碎块/对象 | ≤32 | 64 | provider 输出上限 |
| 全局活跃碎块 | 64 | 128 | 超限回收最老/最远 |
| 单次破碎生成 | ≤2.0ms | 4.0ms | >16 块分帧 |
| 角色 Ragdoll | 20 骨 | 32 骨 | 复用现有 Jolt Ragdoll |
| 可拆卸部件 | 4 | 8 | 独立非蒙皮 |
| 碎片寿命 | 5s | 10s | 0 表示不自动回收 |
| 热路径分配 | 0 次/帧 | — | 复用 scratch |

## 12. 测试与命令

### 12.1 单元/集成

- `hbn.destruction.threshold`：health/伤害/阈值/重复触发。
- `hbn.destruction.damage events`：同帧伤害合并与重复触发抑制。
- `hbn.destruction.degenerate hull`：凸包无效时 Box 回退。
- `hbn.destruction.provider`：预碎片 provider、mock runtime provider、超 maxChunks。
- `hbn.destruction.cover`：spawn 数量、每帧/全局预算、寿命回收。
- `hbn.destruction.max chunks`：provider 输出按 maxChunks 截断。
- `hbn.destruction.system`：`registerDestructionSystem` 优先级 30。
- `hbn.destruction.character`：Ragdoll 激活、AnimationPlayer 移除、身体跟随、
  4 个部件脱附、带 SkinBinding 部件拒绝。
- `hbn.scene.scene and prefab round-trip destructibles`：metadata v6、
  Scene/Prefab/deferred 往返与 detachableParts 重映射；`DestructibleState` 不写。
- `hbn.packager.secondary_assets`：`.hbnfracture` 合法资产、缺源 Mesh、空 hash、
  坏索引。
- `hbn.destruction.bench_fracture`：32 chunk 生成中位耗时预算。
- `hbn.destruction.prebaked`：`PrebakedFractureProvider` 缺资产服务/缺文件回退不崩溃。
- 模块矩阵：`HBN_ENABLE_DESTRUCTION=OFF`、`hbn_min`。

### 12.2 渲染

- `hbn.destruction.cover_ecs_d3d11/_vulkan`
- `hbn.destruction.cover_hdrp_d3d11/_vulkan`
- `hbn.destruction.character_ragdoll_ecs_d3d11/_vulkan`
- `hbn.destruction.character_ragdoll_hdrp_d3d11/_vulkan`
- 完整对象与破碎后同场景；阴影/透明/双面按材质。

当前外部 `ecs-graphics` 在 `hbn_render` 的 PSO cache API 不匹配，render lane
无法完整构建/生成 golden；上述 4 组测试在渲染器恢复后补入 `tests/golden/`。

### 12.3 命令

```powershell
.\tools\run-tests.ps1 -Mode secondary -Agent <name> -Ninja
.\tools\run-tests.ps1 -Mode render -Filter "^hbn\.destruction\."
.\tools\run-tests.ps1 -Mode full
```

`secondary` 模式已包含 `hbn.destruction.*` 单测、场景/打包用例和
`hbn.destruction.bench_fracture` 并共用 `docs/45` 的 CPU/GPU 构建链；
DES-010..100 同时随 `quick`/`full` 运行。4 组 destruction golden 的
`-Mode render` 命令保留，待外部渲染器恢复后生成并启用。

## 13. 任务清单

| ID | 任务 | 依赖 | 验收 |
|---|---|---|---|
| DES-000 | 本文、D056、docs/00/13/16/18 更新 | — | 文档评审通过 |
| DES-010 | `hbn_destruction` 模块骨架、CMake 选项、contract | DES-000 | 完成（2026-12-04）：`HBN_ENABLE_DESTRUCTION`、optional 模块、`hbn.contract.destruction_matrix` 与模块 contract 通过；`hbn_min` 不链接 |
| DES-020 | `Destructible`/`DestructibleState`/`DamageEvent` 组件 | DES-010 | 完成（2026-12-04）：scene components 默认值；`DamageEvent` POD；`hbn.destruction.*` 组件测试通过 |
| DES-030 | `FractureProvider` 接口 + mock provider | DES-020 | 完成（2026-12-04）：POD `FractureRequest`/`FractureChunkDesc`/`FractureMeshUpdate` 与 provider 接口；mock provider 单测通过 |
| DES-040 | `.hbnfracture` 解析/校验/缓存 | DES-030 | 完成（2026-12-04）：`FractureAsset` v1 JSON、GUID/transform/hull/CPU geometry、chunk 上限、`FractureAssetCache`；坏 JSON/版本/超限/越界/退化 hull 与缓存测试通过 |
| DES-050 | `DestructionSystem` 掩体流程、CommandBuffer 生成 | DES-040 | 完成（2026-12-04）：伤害合并/阈值、provider 调用、maxChunks/预算/每帧上限、`DebrisTag`/`DebrisChunk` 生成、完整对象隐藏与寿命回收测试通过 |
| DES-060 | 碎块刚体、凸包/Box 回退、冲量 | DES-050 | 完成（2026-12-04）：Dynamic `RigidBody`、有效凸包 `CompoundCollider`/Box 回退、`RigidBodyImpulse` 首步消费与方向测试通过 |
| DES-070 | 角色 Ragdoll 激活、移除 Animation/CharacterController | DES-050 | 完成（2026-12-04）：Character 分支校验 Ragdoll、激活并移除 AnimationPlayer/CharacterController，保留 SkinBinding/MeshRenderer；无效 Ragdoll 不破坏控制组件 |
| DES-080 | 可拆卸部件脱附、校验、刚体化 | DES-070 | 完成（2026-12-04）：世界变换保持、Parent/Children 摘除、Dynamic RigidBody + Box Collider + RigidBodyImpulse；拒绝 SkinBinding/层级外部/骨骼实体，最多 8 部件 |
| DES-090 | Scene/Prefab/deferred/metadata v6 | DES-020/040 | 完成（2026-12-04）：`SceneDestructibleRecord` 使用 v6 预留 section；Scene/Prefab/deferred/cell 往返并重映射 detachableParts；DestructibleState 不入场景 |
| DES-100 | packager 校验、缺资产回退 | DES-090 | 完成（2026-12-04）：扫描 `.hbnfracture` v1、sourceMesh/sourceHash/maxChunks/chunk mesh/material/CPU geometry/索引范围；catalog 存在时校验 GUID；`hbn.packager.secondary_assets` 覆盖合法/缺源 Mesh/空 hash/坏索引 |
| DES-110 | 单测、4 组 golden、性能基准 | DES-060/080/100 | CPU 单测与 `hbn.destruction.bench_fracture` 完成；4 组 destruction golden 因外部 `ecs-graphics`/渲染 lane 不可用未生成，待恢复后补 |
| DES-120 | 文档收尾、Voronoi provider 接口复核、发布说明 | DES-110 | 完成（2026-12-04）：`FractureProvider` POD 接口维持通用 chunk 描述，Voronoi 不需改 DestructionSystem；文档/变更记录同步 |

## 14. 里程碑

| 里程碑 | 内容 | 周期 | 门禁 |
|---|---|---|---|
| SM3a | DES-020..060 掩体破坏 | 2-3 周 | 32 碎块、预算、单测 |
| SM3b | DES-070..080 角色破坏 | 1-2 周 | Ragdoll + 4 部件 |
| SM3c | DES-090..110 场景/打包/渲染 | 1-2 周 | Scene/Prefab、4 组 golden |
| SM4 | DES-120 与 docs/45 SM4 合并 | 1 周 | 全量、模块矩阵、文档 |

## 15. 风险与砍线

| 风险 | 影响 | 缓解 |
|---|---|---|
| Jolt 接触无冲量 | 阈值不准 | v1 用显式伤害 + 相对速度；后续补碰撞能量 |
| Ragdoll 与 Animator 冲突 | 骨骼抖动/覆盖 | 死亡移除 AnimationPlayer/CharacterController；单测 |
| 可拆卸部件带蒙皮 | 脱附错误 | 严格校验并拒绝；文档约束 |
| 预碎片资产制作链路缺失 | 无内容 | v1 手写/脚本生成 + mock；后续烘焙工具 |
| 运行时 Voronoi 后续接入 | 接口不匹配 | v1 用 mock provider 证明；chunk 描述保持通用 |
| 碎块数量/性能 | 帧时间上升 | 预算、分帧生成、回收 |
| 不存档导致状态丢失 | 玩法需重载 | 明确约定；场景重载恢复完整 |

砍线顺序：

1. 角色可拆卸部件缩为仅 Ragdoll。
2. 掩体碎块上限/寿命降低，回收更激进。
3. 角色破坏截图缩为单后端；不砍 D3D11/Vulkan 总覆盖要求。
4. 运行时 Voronoi 继续后置，不进入本轮。

## 16. 实现前仍需核对

1. `DamageEvent` 由谁派发：玩法/C#/测试；v1 先提供原生 `applyDamage`；dispatcher 适配后续接入。
2. 角色 Ragdoll 激活后 `AnimationPlayer` 移除是否影响其他依赖动画的组件（需要回归）。
3. 可拆卸部件的碰撞体默认 Box 还是 ConvexHull；v1 先 Box，凸包后续。
4. 碎块材质/阴影是否复用源对象；v1 复用。
5. 掩体触发是否允许仅按相对速度自动触发；v1 默认关闭，需显式开启。
6. 运行时 Voronoi 是否需要 CPU Mesh 缓存；在实现 provider 时单独评估。

## 17. 文档与补丁

实现时同步：

- `docs/00`：破坏从非目标移入 P2。
- `docs/01`：D056。
- `docs/13`：P2 里程碑。
- `docs/16`：backlog 状态。
- `docs/17`：`secondary` 测试模式与破坏预算。
- `docs/18`：P2 preflight 事实。
- `docs/45`：共享动态网格/metadata v6。
- `patches/`：破坏相关渲染补丁（仅运行时碎片动态网格需要）。
- `docs/44`：`.hbnfracture` 打包/校验（实现时补）。
