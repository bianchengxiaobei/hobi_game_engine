# 31 独立 2D 物理

## 1. 范围与状态

S4B 采用独立的 Box2D 3.1.1 模块，而不是继续扩展 Jolt 的 planar `MeshShape`。
本切片已落地：

- `HBN_ENABLE_PHYSICS2D`（默认 ON）与 `hbn_physics2d` 模块；关闭时引擎不链接
  Box2D，保留原 Jolt planar 路径作为兼容 fallback。
- `RigidBody2D`、`Collider2D`、`Joint2D`、`WheeledVehicle2D` 组件；Parcel
  场景组件类型 29/30/31/32。
- 场景/Prefab 往返和 `Joint2D.connected` 重映射。
- Box2D 固定步长、Transform 写回、层掩码、sensor 接触、射线查询和
  Distance/Revolute/Prismatic/Weld/Wheel 关节。
- `Collider2DShape::Sprite` 与“只有 RigidBody2D + SpriteRenderer”的自动
  sprite 碰撞烘焙；烘焙结果复用运行时 `MeshCollision`。
- 编辑器 Inspector 的 `RigidBody2D`/`Collider2D`/`Joint2D`/`WheeledVehicle2D`
  读写、增删和 ImGui
  字段；按 polygon points 文本编辑，Undo/Apply 走现有快照路径。
- C# `Physics2D` 的 raycast、force/impulse/torque/angular velocity 与 linear velocity 读写、运行时
  Distance/Revolute/Prismatic/Weld/Wheel joint、持续 contact 和 Begin/Stay/End 事件；
  `Character2D` capsule mover 和运动平台携带；game 与 editor PIE 都接线到独立
  Box2D world。
- 动态刚体的单向平台：`Collider2D.oneWay` 只允许从局部 +Y 侧进入，动态刚体
  从下方或侧面穿过；静态/运动平台均可使用，旋转平台按局部 Y 轴判定。
- 2D 角运动：`addTorque`/`addAngularImpulse`/`setAngularVelocity`/
  `tryAngularVelocity` 直接操作 Box2D body 的绕 Z 轴角速度；`addTorque` 和
  `addAngularImpulse` 会唤醒 body。`applyForce`/`applyLinearImpulse` 增加带
  world point 的重载，用于偏心力/冲量。
- 运行时 32×32 层碰撞矩阵：`setLayerCollision`/`layerCollision` 维护对称的
  layer 关系，和组件 `mask` 叠加后写入 Box2D filter；修改后原地更新受影响
  shape 的 filter，旧项目默认全层互通。
- 运行时 2D 车辆装配：`createVehicle` 把 chassis + wheel 列表装配为 Wheel
  joints，`setVehicleMotor` 控制驱动轮电机，`hasVehicle`/`destroyVehicle`
  管理句柄；`WheeledVehicle2D` 场景/Prefab 组件在 step 时自动装配，编辑器
  Inspector 可编辑 wheel 引用/锚点/悬挂/限位/电机参数；编辑器视口绘制 wheel
  连接线和悬挂轴。
- 2D joint 调试快照：`Physics2DWorld::joints()` 返回运行时/组件 joint 的
  world anchor、world axis、kind 和 length；编辑器 viewport 绘制 `Joint2D`
  anchor 连线、anchor 手柄和选中高亮，PIE 下绘制 runtime joint（红色），
  并可通过 View → 2D physics gizmos 开关。
- 2D collider 调试快照：`Physics2DWorld::debugShapes()` 返回运行时 fixture 的
  世界空间 geometry（circle/capsule/segment/polygon）、sensor 标志和所属实体；
  PIE 在 2D physics gizmos 开启时绘制 collider 轮廓。编辑模式也按
  `Collider2D` 组件绘制 Box/Circle/Capsule/Polygon/Edge 轮廓，编辑 shape 时
  无需进入 PIE。
- Sprite 自动碰撞形状：`inspectSpritePhysicsShape` 报告规范化点数量、三角形
  数量、合并后的凸部分数量（`convexPartCount`）、凹凸状态和建议上限；运行时
  先合并相邻三角形为凸 polygon fixture，再按剩余三角形/凸块生成 Box2D shape。Sprite Editor 显示 `凸部分/上限/建议` 和凹凸警告；点上限
  4096，建议不超过 256。编辑器可从 `SpriteRenderer` rect 内的 alpha 通道生成
  physics shape：默认 alpha 阈值 128、简化容差 0.5 px、最多 256 点；
  4 连通 alpha 分量按像素数排序，`componentIndex=0` 取最大分量，可切换其他
  分量并保留其外轮廓（洞仍忽略）；Sprite Editor 的 “Generate all physics
  components” 可一次把所有 alpha 分量的轮廓写入 `physicsShapes`（最多 64 条），
  “Simplify physics” 用同一 point-to-segment 容差清理重复/共线点并压到点数上限，
  生成结果进入现有 Undo/Apply 路径。离线检查/分解可用
  `py -3 tools/sprite_shape_decomposer.py --input=shape.json`，支持单个
  `physicsShape`/`points`、`physicsShapes` 多轮廓以及 `sprites` 中按
  `--sprite-id` 选择；单轮廓输出每个凸部分（相邻凸三角形会合并，优先选择
  周长增量最小的合并）、`triangleCount`、`partCount` 和警告，多轮廓额外输出
  `shapeCount`、逐轮廓 `shapes[]` 明细以及检测到的跨轮廓重叠对
  `overlaps: [[indexA, indexB], ...]`；重叠会在 `warning` 中列出，便于在烘焙
  前修正重复或相交的轮廓。
- 蒙皮 sprite 碰撞：`SpriteResolveSystem` 对命中 `SkinBinding` 的
  `SpriteRenderer` 使用与渲染相同的 CPU skin lattice 变形 rest collision
  contour，写回 `MeshCollision`；顶点 hash 同时写入 revision，`Physics2DWorld`
  的 shape hash 检测到顶点变化后原地重建 fixture 并保留动态刚体速度，Jolt
  planar fallback 也能看到 revision 变化。无 skin 或 joint 未命中时回退
  rest 形状。

连续碰撞按 per-body bullet 标志接入 Inspector/C#；全局 `enableContinuous`
由 `Physics2DConfig` 初始化，并可通过 `Physics2DWorld::setContinuousCollision`
在运行时切换，编辑器 View 菜单提供 “2D continuous collision” 开关。2D 关节
编辑器可视化已落地。它们不影响现有的 3D Jolt 路径。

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
    bool continuous;         // Box2D bullet / 高速连续碰撞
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
    bool oneWay;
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
- Polygon：`points` 为局部坐标；简单多边形先做耳切三角化，再把相邻三角形
  合并为最多 8 顶点的凸块，支持凹形和超过 8 个点；无效/退化或不足 3 点回退
  到凸包/Box。
- Edge：按 `points` 顺序创建静态折线，每对相邻点生成一个线段 fixture；
  不自动闭合；无质量。
- Sprite：优先使用 `MeshCollision` 的三角形列表（由
  `SpriteResolveSystem` 从 `SpriteView::physicsShapes` 烘焙；缺失时回退
  `physicsShape`，再缺失回退整张 rect）。每条轮廓独立三角化并以独立顶点写入
  同一 `MeshCollision`，运行时相邻三角形合并为最多 8 顶点的凸多边形 fixture；
  不共享索引的断开轮廓不会跨轮廓合并，从而保持多个 collider/fixture。
- 只有 `RigidBody2D`、没有 `Collider2D` 的 SpriteRenderer 会自动触发
  同一 `MeshCollision` 烘焙；有显式 `Collider2D` 时以显式形状为准。

`SpriteResolveSystem` 的烘焙条件为：实体同时有 SpriteRenderer 且没有
MeshRenderer/CompoundCollider，并且满足以下之一：

1. 有 `Collider2D` 且其 shape 为 `Sprite`；或
2. 有 `RigidBody2D`、没有 `Collider`/`Collider2D`。

`buildSpriteCollisionMesh` 继续处理 pivot、PPU、flip 和归一化轮廓，并支持
`physicsShapes` 的多条断开轮廓；每条轮廓至少 3 点，最多 64 条/每条 4096 点，
因此碰撞轮廓与渲染几何一致。`simplifySpritePhysicsShape` 复用 alpha 轮廓的
point-to-segment 简化器，供编辑器清理已作者化多边形；输出仍会重新三角化校验。

## 5. 运行时同步

每个 `Physics2DWorld::step`：

1. 扫描 `LocalTransform + (RigidBody2D | Collider2D)`。
2. 分别计算 body 配置 hash 和 collider shape/mesh hash；`enabled` 变化时
   销毁或重建 body，shape（尺寸、points、材料、mask、`MeshCollision` 等）
   变化时在同一 body 上重建 fixture；motionType 用 `b2Body_SetType` 原地切换，
   mass/gravityScale/damping/fixedRotation/continuous 直接更新现有 Box2D body
   （continuous 使用 `b2Body_SetBullet`）。上述
   shape/settings/type 更新都会唤醒 body，保留动态刚体的线速度/角速度。
3. 新建 body 时写入用户 data（实体 `PersistentId.value`），创建全部 fixture；
   Dynamic body 按 `RigidBody2D.mass` 重标定总质量。
4. 外部修改 `LocalTransform` 时通过 `b2Body_SetTransform` 同步；Dynamic 模拟
   后把 XY 位置和 Z 轴旋转写回 `LocalTransform`，保留 Z 位置与 scale。
5. 同步 `Joint2D` 和 `WheeledVehicle2D` 组件；`Joint2D` 的 topology 不变时
   原地更新 length/limit/motor/spring 并唤醒两端 body，topology 或车辆 wheel
   列表、锚点、spring/limit/motor、`motorSpeed` 变化时重新装配，最后执行
   `b2World_Step`，收集 contact/sensor begin 事件。
6. 移除已删除组件/实体对应的 body 和 joint。

`Collider2D.layer` 映射到 Box2D 64-bit category 的低位（`1 << (layer & 63)`），
`mask` 映射到 32-bit mask；查询使用 `layerMask` 作为查询 mask。世界级
`setLayerCollision`/`layerCollision` 维护对称 32×32 矩阵，最终 shape mask 为
`collider.mask & layerMasks[collider.layer]`；矩阵变更时原地调用
`b2Shape_SetFilter` 更新受影响 body 的 shape，不销毁 body/joint。sensor 仍可
产生 `Physics2DContact.sensor=true`，但不产生实体碰撞响应。`createVehicle`
要求 chassis/wheel body 已完成一次 step，wheel 配置的本地锚点、悬挂轴、
spring/limit/motor 和 `drive` 会生成独立 Wheel joints；`WheeledVehicle2D`
组件在热更新时按配置 hash 重新装配，使运行时修改的 `motorSpeed`、悬挂和
limit/motor 参数生效。`setVehicleMotor` 只更新 `drive` 轮，且不会被未变化的
组件覆盖；`destroyVehicle` 删除全部装配 joint。

### 5.1 C# API

`Hobi.Scripting.Physics2D` 暴露 `Raycast`/`RaycastAll`/`OverlapCircle`、`AddForce`、`AddForceAtPosition`、
`AddImpulse`、`AddImpulseAtPosition`、`AddTorque`、`AddAngularImpulse`、
`SetLinearVelocity`、`SetAngularVelocity`、
`TryGetLinearVelocity`、`TryGetAngularVelocity`、`SetLayerCollision`/
`GetLayerCollision`、`SetContinuousCollision`/`ContinuousCollision`、
`SetGravity`、`CreateVehicle`/`SetVehicleMotor`/`HasVehicle`/
`DestroyVehicle`、`CreateJoint`/`DestroyJoint`/`HasJoint`/
`SetJointMotor`/`SetJointLimits` 和 `ContactCount`/`TryGetContact`。角速度操作使用 float，写入时打包在 apply 回调的
X 分量，读取走追加的 `physics2DAngularVelocity` host callback；带位置的力/冲量
  走追加的 `physics2DApplyV2` callback。C# 组件桥还支持
`RigidBody2D`、`Collider2D`、`Joint2D`、`WheeledVehicle2D` 的
`Entity.Get/TryGet/Set/Has`；`RigidBody2D.Continuous` 控制 Box2D bullet；
`Collider2D` 通过固定 256 点的 `PointCount` +
`GetPoint/SetPoint` 访问 polygon 点；`WheeledVehicle2D` 通过 `WheelCount` +
`GetWheel/SetWheel` 访问最多 32 个 wheel；`Joint2D.Connected` 是
`PersistentId`（`ulong`）。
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
  - 32 `WheeledVehicle2DComponent`
- `SpriteRendererComponent` 的 S4A extension v2 不受影响。
- `Collider2DComponent.points` 上限 256；编码时校验，解码时检查 payload
  长度和上限。
- `Collider2DComponent.one_way` 和 `RigidBody2DComponent.continuous` 追加在
  组件 payload 末尾；解码旧 payload 时缺省为 false，因此旧场景/Prefab 不需要迁移。
- 场景/Prefab 的 `Joint2D.connected` 和 `WheeledVehicle2D.wheels[].wheel`
  通过 `PersistentId` 重映射；旧场景没有这些类型时行为不变。

## 7. 测试

- Parcel：`2d physics components roundtrip` 覆盖组件 codec 和 registry。
- Hobi `hbn.physics2d.*`：
  - 动态 Box 落到静态地面、统计、layer raycast、solid Begin/Stay 和法线冲量；
  - layer mask 穿透、sensor 接触及 Begin/Stay/End 事件；
  - 单向平台从上方阻挡、从下方穿过；
  - 层碰撞矩阵关闭/开启后的穿透、filter 更新与默认全互通；
  - Polygon 碰撞、Distance 关节；凹 L 形 Polygon 分解为 2 个凸块且不填充缺口，
    10 顶点凸多边形分解为多个不超过 8 顶点的 fixture；7 顶点凹多边形按最小
    周长增量合并为 2 个凸块；Edge 折线按相邻点创建多个 segment fixture。
  - 无 `Collider2D` 时使用烘焙 `MeshCollision`；正方形两个三角形合并为单个
    fixture，凹 L 形保持 2 个凸块而不合并非凸并集；多轮廓 sprite 的两条断开
    轮廓保持独立三角形组；mesh revision/顶点变化或
    Collider2D shape 参数变化时保留 body 速度并重建 fixture。
- Hobi scene：`scene/prefab round-trips 2d physics components` 覆盖场景与
  Prefab 往返、字段、wheel 引用和 `connected` 重映射；
  `sprite physics shape reports convex parts and point limits` 覆盖三角形/凸部分
  数量、凹形警告、空形状 fallback、4096 点上限和归一化校验；
  `sprite physics shape ignores duplicate contour points` 覆盖闭合/重复点清理后
  的三角化索引与 MeshCollision 顶点一致性；
  `sprite alpha contour ...` 覆盖最大/指定分量、凹形轮廓、点预算和空 alpha 错误。
- Hobi editor：`editor inspector round-trips 2d physics components` 覆盖 2D
  Inspector 读写、polygon 点校验与组件增删；
  `sprite editor generates a physics shape from alpha` 覆盖编辑器从纹理像素生成
  physics shape、全部 alpha 分量的多轮廓、简化物理轮廓及 Undo；
  `sprite physics shape simplification removes redundant points` 覆盖共线点清理、
  容差/点数校验。
- Hobi native：`physics2d angular velocity and torque drive dynamic bodies`
  覆盖角速度 set/read、角冲量、torque、无效 body 和非有限值；
  `physics2d force and impulse at world point create torque` 覆盖偏心力和冲量；
  `physics2d body settings update in place preserves velocity` 覆盖 mass/
  gravityScale/fixedRotation/continuous 原地更新和速度保持；
  `physics2d motion type update reuses body` 覆盖 Dynamic/Kinematic/Static
  原地切换及速度保持；`physics2d keeps disconnected sprite mesh contours
  separate` 覆盖多轮廓生成独立 fixture；`sprite collision mesh builds
  disconnected physics contours` 覆盖多轮廓顶点/索引不跨轮廓；
  `physics2d polygon collision and distance joint` 同时
  覆盖运行时长度的原地更新和唤醒；`physics2d overlap circle queries bodies with filters`
  覆盖圆形 overlap、ignore、layer mask 和结果上限。
- Hobi script：`script physics2d api delegates raycast and body operations`
  覆盖 C# `Physics2D` raycast、force/impulse（含 world point）、torque/angular
  velocity、`RaycastAll`/`OverlapCircle`、runtime joint
  create/has/set-motor/set-limits/destroy、contact/contact event 和 host callback
  参数；
  `managed entity APIs read/write transforms and queue destruction` 覆盖
  `RigidBody2D`/`Collider2D`/`Joint2D`/`WheeledVehicle2D` 组件桥、
  `Collider2D` 固定点读写和 `WheeledVehicle2D` wheel 数组读写；C# 层矩阵调用
  覆盖设置/查询/越界拒绝，C# 车辆调用覆盖 wheel 参数、Create/Has/SetMotor/
  Destroy 操作。
- Hobi `physics2d runtime joint api creates queries and destroys` 额外覆盖
  `Physics2DWorld::joints()` 的 world anchor/kind/runtime 快照；editor viewport
  在 `syncEditorScene` 中用 `Joint2D` 绘制调试连线。
- Hobi `physics2d runtime joint api creates queries and destroys` 覆盖原生
  runtime joint 的创建、查询、重复创建拒绝、step 保留和销毁，以及
  `joints()` 的 world debug 快照。
- Hobi `physics2d wheel joint drives a dynamic wheel` 覆盖 Wheel 关节创建、
  垂直悬挂轴、motor 驱动、运行时 `setJointMotor`/`setJointLimits`、旋转写回和销毁。
- Hobi `physics2d kinematic character moves and lands` 覆盖 capsule mover
  水平移动、重力落地、ground normal、jump 离开地面和 `Character2D` state。
- Hobi `physics2d kinematic platform carries character` 覆盖 Kinematic 平台
  transform 写回、角色地面速度携带和 `GroundVelocity` state。
- Hobi `physics2d one-way platform blocks from above and passes from below`
  覆盖动态刚体在单向平台上的落地和下方穿越。
- Hobi `physics2d layer matrix filters collisions and updates filters` 覆盖
  `setLayerCollision`/`layerCollision`、对称性、矩阵关闭后穿透和恢复后落地。
- Hobi `physics2d vehicle assembly drives wheel joints` 覆盖 chassis/wheel
  body 校验、Wheel joints 装配、驱动电机、joint 统计和销毁；
  `physics2d vehicle component assembles and removes wheel joints` 覆盖
  `WheeledVehicle2D` 组件自动装配、运行时 `motorSpeed` 变更后的重新装配和
  移除。
- `game --headless --frames=3 --no-audio` 验证 `game.physics2d` FixedUpdate
  初始化与退出。
- `hobi_editor --pie --frames=2` 验证 PIE 的 3D/2D physics world 初始化、step
  和退出。

本切片不跑 render/VFX/UI 全量 smoke；仅用 `hobi_editor --frames=1` 和
`--pie --frames=2` 验证编辑器壳/PIE 生命周期。2D 物理不修改渲染器。

## 8. 后续

1. 多 alpha 分量的 `physicsShapes` 和自动轮廓简化已落地；后续可评估更高质量
   的近似凸分解和跨轮廓合并策略。
