# 21 C# 脚本 API

面向玩法脚本作者。实现细节和生成器约束见 `docs/09-scripting.md`；本文件只列
beta 可用接口与最小工作流。

## 1. 脚本项目

脚本项目引用 `Hobi.Scripting`：

```xml
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net8.0</TargetFramework>
    <ImplicitUsings>enable</ImplicitUsings>
    <Nullable>enable</Nullable>
  </PropertyGroup>
  <ItemGroup>
    <ProjectReference Include="path/to/Hobi.Scripting/Hobi.Scripting.csproj" />
  </ItemGroup>
</Project>
```

构建：

```powershell
dotnet build MyGame.Scripts.csproj -c Release -o out/scripts
```

引擎运行时需要同版本的 `Hobi.Scripting.dll`、`Hobi.Scripting.runtimeconfig.json`
和脚本程序集。

## 2. 生命周期

```csharp
using System.Numerics;
using Hobi.Scripting;

public sealed class SpinScript : ScriptBehaviour
{
    [ScriptField] public float Speed = 1.2F;

    public override void OnCreate() { }
    public override void OnUpdate(float deltaSeconds) { }
    public override void OnLateUpdate(float deltaSeconds) { }
    public override void OnDestroy() { }
}
```

- `OnCreate`：实例创建时调用一次。
- `OnUpdate`：每帧调用；`deltaSeconds` 已按引擎时间缩放。
- `OnLateUpdate`：Update 之后调用。
- `OnDestroy`：实体移除、组件禁用或服务关闭时调用。
- 连续抛异常会让实例被隔离/禁用；修复后重载项目会重试。

## 3. 字段与 State

```csharp
[ScriptField] public bool Enabled;
[ScriptField] public int Count;
[ScriptField] public float Speed;
[ScriptField] public string Label = string.Empty;
[ScriptField] public Vector2 Uv;
[ScriptField] public Vector3 Target;
[ScriptField] public Vector4 Tint;
[ScriptField] public Entity TargetEntity;
```

`[ScriptField]` 暴露给编辑器检查器和场景 `ScriptProperty`；OnCreate 前场景属性会写入
`State`。运行期临时数据放 `State`：

```csharp
var angle = State.TryGetValue("angle", out var value) ? Convert.ToSingle(value) : 0.0F;
angle += Speed * Time.DeltaTime;
State["angle"] = angle;
```

State 支持 bool/int/float/string/Vector2/Vector3/Vector4/Entity；热重载与 PIE
重启通过 FlatBuffers `ScriptState.blob` 保留。

## 4. Entity 与组件

```csharp
if (!Entity.TryGetTransform(out var position, out var rotation, out var scale))
    return;

Entity.SetTransform(position, rotation, scale);
// 或
var transform = Entity.Get<LocalTransform>();
transform.Position = new Vector3(0.0F, 1.0F, 0.0F);
_ = Entity.Set(transform);
```

可用：

- `Entity.IsValid`、`Entity.Exists()`、`Entity.Destroy()`。
- `Entities.Create(name?, parent, position, rotation, scale?)`：入队创建
  `PersistentId + Name(可选) + LocalTransform`；返回句柄在 `EndFrame` flush 前
  `Exists()` 为 false。`Entities.Destroy(entity)` 与 `Entity.Destroy()` 等价。
- `Entity.Add<T>(value)` / `Entity.Remove<T>()`：仅支持生成清单中的 POD 组件；
  同帧调用在 `EndFrame` flush 后可见，`Collider2D`/`WheeledVehicle2D` 等 bridge
  组件返回 `false`。
- `Entities.Count<T>()`、`Entities.FindAll<T>(Entity[])`：按组件查询已 flush 的实体；
  `FindAll` 只填调用方缓冲区并返回总数，容量不足时需按返回值扩容。
- `Entities.TryFindByName(name, out Entity)`：按 `Name` 精确查找，找不到返回 `false`。
- `Entity.Name`：读写 `Name`；不存在时返回空串，写入空串会移除。
- `Entity.Parent`、`SetParent(parent, keepWorld = false)`、`GetChildren(Entity[])`：
  `SetParent` 经 `CommandBuffer` 维护父子两侧，拒绝自引用/环；`GetChildren` 返回总数，
  容量不足时只填前 N 个。
- `TryGetTransform`、`SetTransform`、`Position`、`Rotation`、`Scale`。
- `Get<T>()`、`TryGet<T>()`、`Set<T>()`、`Has<T>()`。
- 当前生成组件：`LocalTransform`、`Layer`、`Camera`、`SpriteRenderer`、`NavAgent`、
  `NavMeshVolume`、`SpriteMask`、`RigidBody2D`、`Collider2D`、`Joint2D`、
  `WheeledVehicle2D`（`Hobi.Scripting.Components`）。
- `Add/Remove` 只接受 POD；查询可覆盖 POD 与 bridge 组件。

```csharp
var marker = Entities.Create("Marker", default, new Vector3(0.0F, 1.0F, 0.0F),
    Quaternion.Identity);
if (marker.IsValid)
{
    // Create 已入队；同一帧内 Exists() 仍为 false，EndFrame 后可见。
    marker.Add(new Layer { Value = 1 });
    Debug.Log($"spawned {marker.Id}");
}

var found = new Entity[4];
var total = Entities.FindAll<Layer>(found);
Debug.Log($"layer entities: {total}, capacity valid: {found[0].Exists()}");
if (Entities.TryFindByName("Marker", out var markerByName))
{
    Debug.Log($"found marker {markerByName.Id}");
}
```

## 5. 服务

| API | 说明 |
|---|---|
| `Time.DeltaTime` / `Time.Elapsed` / `Time.Frame` | 帧时间与帧号 |
| `Input.Move` / `JumpPressed` / `FireHeld` / `Input.Frame` | 原生输入快照 |
| `Scene.Load(path)` | 请求宿主加载场景，返回是否接受 |
| `Assets.Exists(address)` | 查询 Parcel 资产地址 |
| `Audio.Play(clip, loop)` | 播放宿主注册的音频 clip |
| `Video.Add/Remove/Has/TryGet/Set` | 增删/读取/写入 `VideoPlayer`（路径、字幕、渲染模式、音量/速度、sorting） |
| `Video.Play/Pause/Stop/Restart/Seek` | 控制视频播放；Seek 以秒为单位 |
| `Video.TryGetStatus` / `Video.Time` / `Video.Duration` | 读取运行时 time/duration/playing/paused/ended |
| `Ui.SetText(id, text)` / `Ui.SetVisible(id, visible)` | 委托宿主 UI 文档（仅 `hbn_session` 已接） |
| `Physics.Raycast(...)` | 查询宿主物理 World，返回 `Entity`/point/normal/distance |
| `Physics.AddForce/AddImpulse/SetLinearVelocity` | 对动态 body 施力/冲量或设置速度 |
| `Physics2D.Raycast(...)` | 查询 Box2D World，返回 2D `Entity`/point/normal/distance |
| `Physics2D.AddForce/AddImpulse/SetLinearVelocity` | 对 2D 动态 body 施加 XY 力/冲量；`SetLinearVelocity` 也支持 Kinematic 平台 |
| `Physics2D.TryGetLinearVelocity(...)` | 读取 2D 线速度 |
| `Physics2D.SetLayerCollision/GetLayerCollision` | 读写 2D 32×32 层碰撞矩阵 |
| `Physics2D.CreateVehicle/SetVehicleMotor/HasVehicle/DestroyVehicle` | 用 chassis + wheel 列表装配/驱动/销毁 2D 车辆 |
| `Physics2D.CreateJoint/DestroyJoint/HasJoint` | 创建/销毁/查询运行时 Distance/Revolute/Prismatic/Weld/Wheel 2D 约束 |
| `Physics2D.ContactCount` / `Physics2D.TryGetContact(...)` | 读取当前持续 2D 接触 |
| `Physics.CreateJoint/DestroyJoint/HasJoint` | 创建/销毁/查询 Fixed/Hinge/Distance 约束；joint `Entity` 作为稳定句柄 |
| `Physics.CreateRagdoll/DestroyRagdoll` | 在既有骨骼实体上创建/清理 Dynamic 胶囊与 Distance 约束；场景 `Ragdoll` 组件由引擎自动同步 |
| `Physics.CreateVehicle/DestroyVehicle/HasVehicle/SetVehicleInput` | 在 Dynamic 底盘实体上创建/控制 Jolt WheeledVehicle；`CreateVehicle` 支持每轮转向/刹车/悬挂/轮胎与引擎曲线、差速器分配、防倾杆 |
| `Character.Create/Move/TryGetState/Teleport/Destroy` | 创建并驱动 Jolt CharacterVirtual；`Entity` 作为稳定句柄 |
| `Debug.Log(...)` | 写入引擎日志 |

`Ui.SetText/SetVisible` 目前只在 `hbn_session` 路径绑定真实 `UiService`；普通
`hobi_new_game --scene`、`--scene-runtime` 和 `hobi_cli run` 已接入。编辑器 PIE 仍使用
编辑器自己的 UI 服务/回调，默认 game 的 legacy 技术演示路径尚未创建 UI 服务，调用返回
`false`。

`Video` 的 status 回调已由 game runtime 与 editor PIE 接到各自的 `VideoSystem`；
实体无 `VideoPlayer` 或 PIE 未运行时 `TryGetStatus` 返回 `false`。

```csharp
Video.Add(Entity);
Video.Set(Entity, new VideoPlayerSettings
{
    AssetPath = "video/intro.webm",
    SubtitlePath = "video/intro.vtt",
    RenderMode = VideoRenderMode.Surface,
    AspectMode = VideoAspectMode.Fit,
    Volume = 0.8F,
    PlaybackSpeed = 1.0F
});
Video.Play(Entity);
Video.Seek(Entity, 12.5F);

if (Physics.Raycast(Entity.Position, -Vector3.UnitY, out var hit, 100.0F))
{
    Debug.Log($"hit {hit.Entity.Id} at {hit.Point}");
}

if (Physics.TryGetLinearVelocity(Entity, out var velocity))
{
    Physics.AddImpulse(Entity, new Vector3(0.0F, 5.0F, 0.0F));
}

var origin2D = new Vector2(Entity.Position.X, Entity.Position.Y);
if (Physics2D.Raycast(origin2D, -Vector2.UnitY, out var hit2D, 100.0F))
{
    Debug.Log($"2d hit {hit2D.Entity.Id} at {hit2D.Point}");
}

Physics2D.AddImpulse(Entity, new Vector2(0.0F, 5.0F));
if (Physics2D.TryGetLinearVelocity(Entity, out var velocity2D))
{
    Debug.Log($"2d velocity {velocity2D}");
}

var joint2D = new Entity(100);
var jointSettings2D = new Joint2DSettings(Joint2DType.Revolute,
    new Vector2(0.0F, 1.0F), new Vector2(0.0F, 0.0F), length: 2.0F,
    enableLimit: true, minLimit: -1.0F, maxLimit: 1.0F);
Physics2D.CreateJoint(joint2D, Entity, otherEntity, jointSettings2D);
if (Physics2D.ContactCount > 0 && Physics2D.TryGetContact(0, out var contact2D))
{
    Debug.Log($"2d contact {contact2D.First.Id} -> {contact2D.Second.Id}");
}

if (Character.Move(Entity, new Vector3(0.0F, 0.0F, 2.0F), Time.DeltaTime, out var character))
{
    Entity.Position = character.Position;
}

var joint = new Entity(100);
var settings = new JointSettings(JointType.Hinge, new Vector3(0.0F, 1.0F, 0.0F),
    new Vector3(0.0F, 0.0F, 1.0F), Vector3.UnitY, -1.0F, 1.0F);
Physics.CreateJoint(joint, Entity, otherEntity, settings);

var ragdoll = new[]
{
    new RagdollBoneSettings(rootBone),
    new RagdollBoneSettings(childBone, rootBone, anchor, 0.1F, 0.25F, 3.0F)
};
Physics.CreateRagdoll(ragdoll);

var vehicle = new Entity(200);
var wheels = new[]
{
    new VehicleWheelSettings(new Vector3(-0.8F, 0.0F, 1.0F), 0.3F, 0.2F, 0.15F, 0.45F,
        true, 30.0F, 1200.0F, 3000.0F, 2.0F, 0.6F, 1.4F),
    new VehicleWheelSettings(new Vector3(0.8F, 0.0F, 1.0F), 0.3F, 0.2F, 0.15F, 0.45F, true)
};
Physics.CreateVehicle(vehicle, chassisEntity, wheels, engineIdleRPM: 900.0F,
    engineMaxRPM: 7000.0F,
    engineTorqueCurve:
    [
        new VehicleTorquePoint(900.0F, 0.7F),
        new VehicleTorquePoint(4200.0F, 1.0F),
        new VehicleTorquePoint(7000.0F, 0.55F)
    ], differentialTorqueSplit: 0.45F, antiRollBarStiffness: 1800.0F);
Physics.SetVehicleInput(vehicle, 0.5F, 0.2F, 0.0F);
```

物理施力接口只对已经由 `PhysicsWorld::step` 同步的 `Collider` 生效；同帧新建的
`Collider` 需要先完成一次 step。`Character` 是独立于刚体/`Collider` 的 Jolt
`CharacterVirtual` 句柄，不会自动同步 `LocalTransform`；脚本应在 `Move` 后读取
`CharacterState.Position` 并自行写回。原生 ECS 的 `CharacterController` 组件由
`PhysicsWorld::step` 自动同步，二者互不替代。`JointSettings` 的 `Axis` 未指定时默认为
`(0,1,0)`；joint 句柄是独立 `Entity`，不能与 body 句柄混用。`RagdollBoneSettings.Parent`
必须也是同一 ragdoll 中的骨骼；`Anchor` 是父骨骼连接点的世界坐标。场景/Prefab 中的
`Ragdoll` ECS 组件由 `PhysicsWorld::step` 自动创建/更新/清理，C# API 适合运行时临时
布娃娃；两者都要求骨骼实体已有 `LocalTransform`。`WheeledVehicle` 的 `MaxSteerAngle`
使用度，`EngineTorqueCurve` 的 RPM 按 `RPM / EngineMaxRPM` 归一化后写入 Jolt；
`DifferentialTorqueSplit` 为左右轮分配（0=左，0.5=中，1=右），
`AntiRollBarStiffness` 按轮对自动生成防倾杆（0 禁用）。服务未接线时返回 false，
不会跨过宿主边界直接访问内部对象。

## 6. 场景中的脚本组件

原生侧使用 `hbn::Script`：

```cpp
hbn::Script script;
script.className = "SpinScript";
world.registry().emplace<hbn::Script>(entity, script);
```

`ScriptUpdateSystem` 按实体维护实例；`className` 为空、非 C# 或 synthetic 类会被过滤。
编辑器/PIE 可在检查器中编辑 `ScriptProperty` 并热重载。

## 7. hello-cube 例子

`examples/hello-cube/scripts/SpinScript.cs` 是完整可运行示例：用 `State` 累积角度，
通过 `Entity.SetTransform` 旋转立方体。运行：

```powershell
.\build\render-smoke\examples\hello-cube\Release\hbn_example_hello_cube.exe --frames=3
```

## 8. 限制

- 仅支持 C#（net8.0）；Lua/Python 仍是空后端。
- 脚本在主线程同步执行，不应阻塞。
- `Entity.Add/Remove<T>` 只支持 POD 生成组件；bridge 组件和未知类型返回 `false`。
  `Entities.Create` 可创建带 Name/LocalTransform 的实体，`Entity.Destroy()`/
  `Entities.Destroy()` 经 `CommandBuffer` 延迟销毁。查询/父子读取只反映已 flush 状态；
  `FindAll`/`GetChildren` 容量不足时只填前 N 个，返回值仍为总数；`SetParent` 的
  `keepWorld` 在非均匀缩放下为近似值。
- 热重载失败会保留旧程序集；坏程序集会回滚。


## 9. 2D 物理 API

`Physics2D` 委托宿主的 Box2D `Physics2DWorld`，游戏与编辑器 PIE 都通过
`ScriptService` 接线。`HBN_ENABLE_PHYSICS2D=OFF`、服务未接线或目标实体尚未
由 `Physics2DWorld::step` 同步时，方法返回 false。

- `Physics2D.Raycast(origin, direction, out hit, maxDistance, layerMask, ignore)`
  返回 2D 命中点/法线/距离和稳定 `Entity`；方向按 Box2D 语义归一化。
- `AddForce`/`AddImpulse` 只作用于 XY 平面且只对 Dynamic body 有效；
  `SetLinearVelocity` 支持 Dynamic 和 Kinematic body，`TryGetLinearVelocity`
  返回 XY。运动平台可用 Kinematic body + `SetLinearVelocity` 驱动，角色会通过
  `GroundVelocity` 跟随。
- `CreateJoint`/`DestroyJoint`/`HasJoint` 使用独立 joint `Entity` 作为运行时
  句柄；body 必须先由 `Physics2DWorld::step` 同步。运行时 joint 不写入场景，
  场景/Prefab 仍使用 `Joint2D` 组件。
- `ContactCount`/`TryGetContact` 读取当前持续接触；`ContactEventCount`/
  `TryGetContactEvent` 读取最近一次 step 的 Begin/Stay/End 事件。
  `Contact2D.NormalImpulse` 是当前 step 的法线冲量总和，sensor contact 为 0。
- `ScriptBehaviour` 自动接收 `OnCollisionEnter2D/Stay2D/Exit2D` 和
  `OnTriggerEnter2D/Stay2D/Exit2D`；回调在 `OnUpdate` 前、按事件匹配实体派发。
- `Character2D.Move(entity, desiredVelocity, deltaSeconds, settings, out state)`
  使用 capsule mover 处理移动、重力、地面/陡坡和碰撞滑动；站在运动平台上时
  叠加 `GroundVelocity`，`Character2D.Teleport` 更新位置并清除角色速度缓存。
- `RaycastHit2D.Point`/`Normal`、`Contact2D.Point`/`Normal` 是 `Vector2`；
  `Contact2D.Sensor` 标识 sensor 接触。
- `Physics2D.SetLayerCollision(layerA, layerB, enabled)` 和
  `GetLayerCollision` 读写运行时层碰撞矩阵；layer 范围为 0..31，矩阵对称，
  最终与 `Collider2D.Mask` 叠加。
- `Physics2D.CreateVehicle(vehicle, chassis, wheels, motorSpeed)` 把最多 64 个
  `Vehicle2DWheelSettings` 装配为 Wheel joints；`SetVehicleMotor` 控制驱动轮，
  `HasVehicle`/`DestroyVehicle` 管理运行时句柄。
- `Entity.Get/TryGet/Set/Has` 已支持 `RigidBody2D`、`Collider2D`、`Joint2D`、
  `WheeledVehicle2D`；`Collider2D` 用 `PointCount` + `GetPoint/SetPoint` 访问
  最多 256 个 polygon 点，`OneWay=1` 开启单向平台；`WheeledVehicle2D` 用
  `WheelCount` + `GetWheel/SetWheel` 访问最多 32 个 wheel，字段为
  `WheeledVehicle2DWheel`；
  `Joint2D.Connected` 是 `PersistentId`，可用 `new Entity(connected)` 转成句柄。
- host ABI 当前为 v8，native 与 `Hobi.Scripting` 必须同版本；2D/车辆字段位于
  `abiVersion` 之后，实体/Prefab 回调为后续 ENT API 预留在 v8 结构尾部，也随结构
  大小一起校验。旧 C# 程序集（v7 及以下）会被拒绝，不能只替换 DLL；版本策略见
  `docs/09-scripting.md` §3.1。

## 8. AI 与导航

- `NavAgent`/`NavMeshVolume`：C# 组件，`Entity.Get/TryGet/Set/Has`。
- `Nav.SetDestination/Stop/TryGetDestination`：通过组件 runtime 目的地驱动
  `NavAgentSystem`。
- `Nav.SamplePosition/IsPathPending/Warp`：host ABI v7 引入、v8 保留的回调；`Warp` 在无导航
  服务时只改 `LocalTransform`。
- `BehaviorTree`：`Set/Get` Bool/Int/Float/String/Vec3 黑板，
  `Restart/Halt/SetEnabled/IsEnabled/GetStatus`。
- 自定义节点：XML `<ScriptAction script="NodeName"/>` 调用脚本的
  `OnBehaviorTreeNode(string)`，返回 `BehaviorTreeStatus`。
- 完整快速开始与可编译示例：`docs/35-ai-scripting.md`、`examples/ai-scripts/`。
