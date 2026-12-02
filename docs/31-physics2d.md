# 31 独立 2D 物理

## 1. 范围与状态

S4B 采用独立的 Box2D 3.1.1 模块，而不是继续扩展 Jolt 的 planar `MeshShape`。
本切片已落地：

- `HBN_ENABLE_PHYSICS2D`（默认 ON）与 `hbn_physics2d` 模块；关闭时引擎不链接
  Box2D，保留原 Jolt planar 路径作为兼容 fallback。
- `RigidBody2D`、`Collider2D`、`Joint2D` 组件；Parcel 场景组件类型 29/30/31。
- 场景/Prefab 往返和 `Joint2D.connected` 重映射。
- Box2D 固定步长、Transform 写回、层掩码、sensor 接触、射线查询和
  Distance/Revolute/Prismatic/Weld/Wheel 关节。
- `Collider2DShape::Sprite` 与“只有 RigidBody2D + SpriteRenderer”的自动
  sprite 碰撞烘焙；烘焙结果复用运行时 `MeshCollision`。
- 编辑器 Inspector 的 `RigidBody2D`/`Collider2D`/`Joint2D` 读写、增删和 ImGui
  字段；按 polygon points 文本编辑，Undo/Apply 走现有快照路径。
- C# `Physics2D` 的 raycast、force/impulse/linear velocity 读写、运行时
  Distance/Revolute/Prismatic/Weld/Wheel joint、持续 contact 和 Begin/Stay/End 事件；
  `Character2D` capsule mover 和运动平台携带；game 与 editor PIE 都接线到独立
  Box2D world。

首版未包含：完整车辆装配、单向平台和完整层碰撞矩阵、连续碰撞调参面板、
2D 关节编辑器可视化、离线 sprite 凹凸分解工具。它们不影响现有的 3D Jolt 路径。

## 2. 依赖、单位与构建

- 依赖：vcpkg `box2d` 3.1.1（MIT），仅在 `HBN_ENABLE_PHYSICS2D=ON` 时由
  `src/physics2d` 私有链接 `box2d::box2d`。
- 单位：1 个 Hobi 世界单位 = 1 米；重力默认 `(0, -9.81)`；Box2D 只使用
  `LocalTransform` 的 XY 平面和绕 Z 轴旋转。
- 固定步长：由 `game` 的 `FixedUpdate` 系统调用 `Physics2DWorld::step`，
  默认 `subSteps=4`，单帧时间上限 0.1s。
- 关闭模块：`HBN_ENABLE_PHYSICS2D=OFF` 时不产生 `hbn_physics2d` target，
  `hbn_full` 不链接 Box2D；原 3D Jolt 的 planar sprite 碰撞仍可用。

## 3. 组件

```cpp
struct RigidBody2D {
    MotionType motionType;   // Static/Kinematic/Dynamic
    float mass;
    float gravityScale;
    float linearDamping;
    float angularDamping;
    bool fixedRotation;
    bool enabled;
};

struct Collider2D {
    Collider2DShape shape;   // Box/Circle/Capsule/Polygon/Edge/Sprite
    Vec2 size;
    float radius;
    Vec2 offset;
    std::vector<Vec2> points;
    bool trigger;
    bool enabled;
    float friction;
    float restitution;
    std::uint32_t layer;
    std::uint32_t mask;
};

struct Joint2D {
    PersistentId connected;
    Joint2DKind kind;        // Distance/Revolute/Prismatic/Weld/Wheel
    Vec2 anchorA, anchorB, axis;
    float length;
    bool enableLimit;
    float minLimit, maxLimit;
    bool enableMotor;
    float motorSpeed;
    float maxMotorForce;
    float frequency;
    float damping;
    bool collideConnected;
    bool enabled;
};
```

没有 `RigidBody2D` 的 `Collider2D` 默认是 Static。`enabled=false` 或实体带
`Disabled` 时不创建/保留 body。同一实体不应同时配置 2D 与 3D 物理 body；
两套系统都不负责猜测另一套的意图。

## 4. 形状映射

- Box：`size` 为全尺寸，Box2D half extents；支持 `offset`。
- Circle：`radius`；支持 `offset`。
- Capsule：沿局部 Y 轴，`radius` 为半径，`size.y` 控制两圆心的距离。
- Polygon：`points` 为局部坐标，先用 `b2ComputeHull` 取凸包；有效顶点上限
  由 Box2D 固定为 8；退化或不足 3 点回退为 Box。
- Edge：取前两个 `points` 作为静态线段；无质量。
- Sprite：优先使用 `MeshCollision` 的三角形列表（由
  `SpriteResolveSystem` 从 `SpriteView::physicsShape` 烘焙），每个三角形
  生成一个凸多边形 fixture；缺失时回退整张 rect。
- 只有 `RigidBody2D`、没有 `Collider2D` 的 SpriteRenderer 会自动触发
  同一 `MeshCollision` 烘焙；有显式 `Collider2D` 时以显式形状为准。

`SpriteResolveSystem` 的烘焙条件为：实体同时有 SpriteRenderer 且没有
MeshRenderer/CompoundCollider，并且满足以下之一：

1. 有 `Collider2D` 且其 shape 为 `Sprite`；或
2. 有 `RigidBody2D`、没有 `Collider`/`Collider2D`。

`buildSpriteCollisionMesh` 继续处理 pivot、PPU、flip 和归一化 physicsShape，
因此碰撞轮廓与渲染几何一致。

## 5. 运行时同步

每个 `Physics2DWorld::step`：

1. 扫描 `LocalTransform + (RigidBody2D | Collider2D)`。
2. 以组件配置、polygon 点和 `MeshCollision` revision/vertices/indices 计算
   hash；配置变化时销毁并重建 body/fixture。
3. 新建 body 时写入用户 data（实体 `PersistentId.value`），创建全部 fixture；
   Dynamic body 按 `RigidBody2D.mass` 重标定总质量。
4. 外部修改 `LocalTransform` 时通过 `b2Body_SetTransform` 同步；Dynamic 模拟
   后把 XY 位置和 Z 轴旋转写回 `LocalTransform`，保留 Z 位置与 scale。
5. 同步 `Joint2D`，最后执行 `b2World_Step`，收集 contact/sensor begin 事件。
6. 移除已删除组件/实体对应的 body 和 joint。

`Collider2D.layer` 映射到 Box2D 64-bit category 的低位（`1 << (layer & 63)`），
`mask` 映射到 32-bit mask；查询使用 `layerMask` 作为查询 mask。sensor 仍可
产生 `Physics2DContact.sensor=true`，但不产生实体碰撞响应。

### 5.1 C# API

`Hobi.Scripting.Physics2D` 暴露 `Raycast`、`AddForce`、`AddImpulse`、
`SetLinearVelocity`、`TryGetLinearVelocity`、`CreateJoint`/`DestroyJoint`/
`HasJoint` 和 `ContactCount`/`TryGetContact`。C# 组件桥还支持
`RigidBody2D`、`Collider2D`、`Joint2D` 的 `Entity.Get/TryGet/Set/Has`；
`Collider2D` 通过固定 256 点的 `PointCount` + `GetPoint/SetPoint` 访问 polygon
点；`Joint2D.Connected` 是 `PersistentId`（`ulong`）。
- `Character2D.Move` 使用 Box2D capsule mover 查询，处理重力、地面法线、陡坡和
  `b2World_CastMover` 防穿透；站在运动平台上时把平台速度叠加到角色位移。
  `Character2D.Teleport` 清除角色速度缓存。角色实体需要有 `LocalTransform`，
  调用前应先完成至少一次 `Physics2DWorld::step` 以同步静态/动态 body。
- 运动平台使用 Kinematic `RigidBody2D`，用 `Physics2D.SetLinearVelocity` 驱动；
  每个 step 后 Kinematic body 的 `LocalTransform` 也会写回，角色通过
  `Character2DState.GroundVelocity` 读取平台速度。
- 回调表字段追加在 host `abiVersion` 之后，旧 C# 程序集仍可加载新宿主；
`HBN_ENABLE_PHYSICS2D=OFF` 或服务未接线时返回 false。

运行时 joint 使用独立 `Entity` 句柄，body 必须先完成一次 step；它不写入场景，
场景/Prefab 关节仍由 `Joint2D` 组件驱动。`contacts()` 保存当前持续接触；
`contactEvents()` 每次 step 输出 `Begin/Stay/End`，C# 自动派发
`OnCollisionEnter2D/Stay2D/Exit2D` 和 `OnTriggerEnter2D/Stay2D/Exit2D`。
solid contact 的 `normalImpulse` 是当前 step manifold 各接触点
`totalNormalImpulse` 之和；sensor contact 为 0，Begin 事件的冲量在 solver
完成后由同一 step 的 contact data 补齐。

## 6. 数据与兼容

- Hobi/Parcel 组件类型：
  - 29 `RigidBody2DComponent`
  - 30 `Collider2DComponent`
  - 31 `Joint2DComponent`
- `SpriteRendererComponent` 的 S4A extension v2 不受影响。
- `Collider2DComponent.points` 上限 256；编码时校验，解码时检查 payload
  长度和上限。
- 场景/Prefab 的 `Joint2D.connected` 通过 `PersistentId` 重映射；旧场景没有
  这些类型时行为不变。

## 7. 测试

- Parcel：`2d physics components roundtrip` 覆盖组件 codec 和 registry。
- Hobi `hbn.physics2d.*`：
  - 动态 Box 落到静态地面、统计、layer raycast、solid Begin/Stay 和法线冲量；
  - layer mask 穿透、sensor 接触及 Begin/Stay/End 事件；
  - Polygon 碰撞、Distance 关节；
  - 无 `Collider2D` 时使用烘焙 `MeshCollision`。
- Hobi scene：`scene/prefab round-trips 2d physics components` 覆盖场景与
  Prefab 往返、字段和 `connected` 重映射。
- Hobi editor：`editor inspector round-trips 2d physics components` 覆盖 2D
  Inspector 读写、polygon 点校验与组件增删。
- Hobi script：`script physics2d api delegates raycast and body operations`
  覆盖 C# `Physics2D` raycast、force/impulse/velocity、runtime joint、
  contact/contact event 和 host callback 参数；
  `managed entity APIs read/write transforms and queue destruction` 覆盖
  `RigidBody2D`/`Collider2D`/`Joint2D`
  组件桥和 `Collider2D` 固定点读写。
- Hobi `physics2d runtime joint api creates queries and destroys` 覆盖原生
  runtime joint 的创建、查询、重复创建拒绝、step 保留和销毁。
- Hobi `physics2d wheel joint drives a dynamic wheel` 覆盖 Wheel 关节创建、
  垂直悬挂轴、motor 驱动、旋转写回和销毁。
- Hobi `physics2d kinematic character moves and lands` 覆盖 capsule mover
  水平移动、重力落地、ground normal、jump 离开地面和 `Character2D` state。
- Hobi `physics2d kinematic platform carries character` 覆盖 Kinematic 平台
  transform 写回、角色地面速度携带和 `GroundVelocity` state。
- `game --headless --frames=3 --no-audio` 验证 `game.physics2d` FixedUpdate
  初始化与退出。
- `hobi_editor --pie --frames=2` 验证 PIE 的 3D/2D physics world 初始化、step
  和退出。

本切片不跑 render/VFX/UI 全量 smoke；仅用 `hobi_editor --frames=1` 和
`--pie --frames=2` 验证编辑器壳/PIE 生命周期。2D 物理不修改渲染器。

## 8. 后续

1. 车辆装配、单向平台和更完整的层碰撞矩阵。
2. 2D joint 可视化。
3. 为 sprite 自动形状增加凹凸分解的显式限制提示和离线工具。
