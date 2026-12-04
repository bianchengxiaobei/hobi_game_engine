# 21 C# 脚本 API

面向玩法脚本作者。实现细节和生成器约束见 `docs/09-scripting.md`；本文件只列
beta 可用接口与最小工作流。实体/组件/Prefab 的 host 回调、`EndFrame` 语义和
缺失服务降级见 `docs/37-csharp-entity-prefab-api.md`。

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
- `Entities.Find(id)`：只返回已 flush 且存活的实体；无效/未知 id 返回 `Entity(0)`。
  默认句柄（`Id == 0`）的读写、Destroy、Transform、父子、组件和脚本操作直接返回
  默认值/`false`，不进入原生 registry。
- `Entities.Create(name?, parent, position, rotation, scale?)`：入队创建
  `PersistentId + Name(可选) + LocalTransform`；返回句柄在 `EndFrame` flush 前
  `Exists()` 为 false。`Entities.Destroy(entity)` 与 `Entity.Destroy()` 等价。
- `Entity.Add<T>(value)` / `Entity.Remove<T>()`：仅支持生成清单中的 POD 组件；
  同帧调用在 `EndFrame` flush 后可见，`Collider2D`/`WheeledVehicle2D` 等 bridge
  组件返回 `false` 并每个类型记录一次 warning；未注册类型抛
  `NotSupportedException`。
- `Entities.Count<T>()`、`Entities.FindAll<T>(Entity[])`：按组件查询已 flush 的实体；
  `FindAll` 只填调用方缓冲区并返回总数，容量不足时需按返回值扩容。
- `Entities.TryFindByName(name, out Entity)`：按 `Name` 精确查找，找不到返回 `false`。
- `Entity.Name`：读写 `Name`；不存在时返回空串，写入空串会移除。
- `Entity.Parent`、`SetParent(parent, keepWorld = false)`、`GetChildren(Entity[])`：
  `SetParent` 经 `CommandBuffer` 维护父子两侧，拒绝自引用/环；`GetChildren` 返回总数，
  容量不足时只填前 N 个。
- `Scripts.Attach(entity, className)`、`Detach(entity)`、`Has(entity)`：经
  `CommandBuffer` 增删 `Script` 组件；同帧 Attach/Detach 在 `EndFrame` 后生效，
  `Has` 只读当前 flush 状态。
- `Prefab.Exists(address)`、`Prefab.Instantiate(address[, parent, position, rotation,
  scale])`：运行时组合层需注入 `AssetService`；实例化经 `CommandBuffer`，返回根
  `Entity`，同帧 `Exists()` 仍为 false。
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
| `Time.DeltaTime` / `Time.UnscaledDeltaTime` / `Time.Elapsed` / `Time.Frame` | 帧时间与帧号 |
| `Time.TimeScale` / `Time.Paused` | 脚本可见时间缩放/暂停；`DeltaTime` 缩放，`UnscaledDeltaTime` 不受影响 |
| `Input.Move` / `JumpPressed` / `FireHeld` / `Input.Frame` | 原生输入快照；`TryGetAction`/原始设备/捕获 API 见下 |
| `Input.TryGetAction` / `GetAxis*` / `GetButton*` | 任意动作状态（未知动作返回 false/0） |
| `Input.MousePosition` / `MouseDelta` / `MouseWheel` / `GetMouseButton*` | 鼠标原始状态；无设备返回 0/false |
| `Input.GetKey*` / `GetGamepadAxis` / `GetGamepadButton*` | 键盘/手柄原始状态；设备缺失安全降级 |
| `Input.UiCaptures*` / `PointerOverUi` / `Focused` | 当前 UI 捕获、指针悬停与窗口焦点 |
| `Scene.Load/Reload/Unload` | 请求宿主加载/重载/卸载场景，返回是否接受 |
| `Scene.CurrentPath` / `IsLoaded` / `IsLoading` / `LastError` | 读取宿主场景状态与失败原因 |
| `Assets.Exists(address)` | 查询 Parcel 资产地址 |
| `Assets.SetVariant(logicalGuid, variant)` / `SetVariant(Guid128, variant)` | 切换单个逻辑资产变体；GUID 为 32 位 hex，异步加载 |
| `Assets.SetGroupVariant(group, variant)` | 按 catalog group 顺序批量切换成员变体 |
| `Assets.ActiveVariant(logicalGuid)` / `TryGetVariantStatus` | 读取当前变体或加载状态（Idle/Loading/Ready/Failed） |
| `Audio.Play(clip, loop)` | 播放宿主注册的音频 clip |
| `Video.Add/Remove/Has/TryGet/Set` | 增删/读取/写入 `VideoPlayer`（路径、字幕、渲染模式、音量/速度、sorting） |
| `Video.Play/Pause/Stop/Restart/Seek` | 控制视频播放；Seek 以秒为单位 |
| `Video.TryGetStatus` / `Video.Time` / `Video.Duration` | 读取运行时 time/duration/playing/paused/ended |
| `Ui.SetText(id, text)` / `Ui.SetVisible(id, visible)` | 旧接口，作用于最近存活的 UI 文档 |
| `Ui.LoadDocument/LoadDocumentFromMemory/FindDocument/UnloadDocument` | 返回 `UiDocument` 句柄；文档按加载顺序枚举 |
| `Ui.DocumentCount` / `Ui.GetDocument(index)` | 枚举存活文档；句柄在卸载前稳定 |
| `UiDocument.IsValid/IsVisible/SetVisible/Exists` | 文档状态与元素存在性 |
| `UiDocument.SetText/GetText/SetValue/GetValue/SetStyle` | 按文档+元素 id 读写文本、表单值和内联样式 |
| `UiDocument.OnClick/OnClickDelegated/OnValueChanged` | 订阅点击、动态行点击、表单值变化；实例销毁自动退订 |
| `Ui.RebindAll()` | UI 文档 reload 后重新注册事件订阅 |
| `Ui.BindData/SetData/GetData` / `Ui.Captures*` / `Ui.PointerOverUi` | 字符串数据模型与 UI 捕获状态；`BindData` 必须在文档加载前 |
| `Animator.Has/TryGetState` | 读取 `AnimationPlayer` 状态、层数、状态机/混合树快照 |
| `Animator.GetClipCount/TryGetClip/TryGetClipIndex` | 枚举已有 Clip GUID 与索引 |
| `Animator.Play/CrossFade/Stop/Pause/Resume/SetTime/SetSpeed/SetPlaying` | 控制已有 Clip 的播放/过渡/时间/速度 |
| `Animator.SetApplyRootMotion` | 切换 AnimatorSystem 根运动应用 |
| `Animator.GetLayerCount/TryGetLayer/SetLayer*` | 层状态与权重/速度/Clip/时间；层 0 为基层 |
| `ScriptBehaviour.OnAnimationEvent(AnimationEvent)` | marker/end 事件在 `OnUpdate` 前派发 |
| `Animator.SetStateMachineState/SetBlendTree*/Morph*/SetIKTarget` | P4.2 状态机、混合树、Morph、IK 写入 |
| `Audio.Play/Stop/SetVolume/SetBusGain/SetListener` | voice 与总线控制 |
| `Assets.Preload/TryGetGuid/GetState` | Prefab/Scene/AudioClip 资产预载与 GUID 解析 |
| `L10n.Locale/SetLocale/Translate` | 本地化查询与切换（切换刷新 UI） |
| `Scene.Save(path)` | 场景写回；Script State 不写入 |
| `Animator.HashName(name)` | 与 Animator 相同的 UTF-8 FNV-1a 名称哈希 |
| `Physics.Raycast(...)` | 查询宿主物理 World，返回 `Entity`/point/normal/distance |
| `Physics.AddForce/AddImpulse/SetLinearVelocity` | 对动态 body 施力/冲量或设置速度 |
| `Physics2D.Raycast(...)` / `RaycastAll(...)` | 查询 Box2D World，返回最近或按距离排序的 2D `Entity`/point/normal/distance |
| `Physics2D.OverlapCircle(...)` | 查询圆形范围内的 2D body，写入调用方数组 |
| `Physics2D.AddForce/AddImpulse/SetLinearVelocity` | 对 2D 动态 body 施加 XY 力/冲量；`SetLinearVelocity` 也支持 Kinematic 平台 |
| `Physics2D.AddForceAtPosition/AddImpulseAtPosition` | 在 world point 施加偏心 2D 力/冲量 |
| `Physics2D.AddTorque/AddAngularImpulse/SetAngularVelocity` | 对 2D 动态 body 施加角力矩/角冲量或设置角速度 |
| `Physics2D.TryGetLinearVelocity(...)` / `TryGetAngularVelocity(...)` | 读取 2D 线速度/角速度 |
| `Physics2D.SetLayerCollision/GetLayerCollision` | 读写 2D 32×32 层碰撞矩阵 |
| `Physics2D.SetContinuousCollision/ContinuousCollision` | 读写 Box2D 全局连续碰撞开关 |
| `Physics2D.SetGravity(Vector2)` | 运行时设置 Box2D 全局重力 |
| `Physics2D.CreateVehicle/SetVehicleMotor/HasVehicle/DestroyVehicle` | 用 chassis + wheel 列表装配/驱动/销毁 2D 车辆 |
| `Physics2D.CreateJoint/DestroyJoint/HasJoint` | 创建/销毁/查询运行时 Distance/Revolute/Prismatic/Weld/Wheel 2D 约束 |
| `Physics2D.SetJointMotor/SetJointLimits` | 运行时设置 2D joint 的 motor 和 limit |
| `Physics2D.ContactCount` / `Physics2D.TryGetContact(...)` | 读取当前持续 2D 接触 |
| `Physics.CreateJoint/DestroyJoint/HasJoint` | 创建/销毁/查询 Fixed/Hinge/Distance 约束；joint `Entity` 作为稳定句柄 |
| `Physics.CreateRagdoll/DestroyRagdoll` | 在既有骨骼实体上创建/清理 Dynamic 胶囊与 Distance 约束；场景 `Ragdoll` 组件由引擎自动同步 |
| `Physics.CreateVehicle/DestroyVehicle/HasVehicle/SetVehicleInput` | 在 Dynamic 底盘实体上创建/控制 Jolt WheeledVehicle；`CreateVehicle` 支持每轮转向/刹车/悬挂/轮胎与引擎曲线、差速器分配、防倾杆 |
| `Character.Create/Move/TryGetState/Teleport/Destroy` | 创建并驱动 Jolt CharacterVirtual；`Entity` 作为稳定句柄 |
| `Debug.Log(...)` | 写入引擎日志 |
| `Debug.Line(from, to, color, duration = 0, depthTest = true)` | 向当前 World 的 DebugDraw 队列写入世界空间线段 |
| `Debug.Sphere(center, radius, color, segments = 16, duration = 0, depthTest = true)` | 向当前 World 的 DebugDraw 队列写入世界空间线框球 |

`Debug.Line/Sphere` 写入脚本运行 World 的 `DebugDraw`；game 与 editor PIE 已接入，
没有活动渲染或未安装 `DebugDraw` 时调用安全但不会显示。`depthTest=false` 的线段绘制在
场景之上，`duration=0` 只保留当前帧。

`Ui` 文档 API 与旧 `Ui.SetText/SetVisible` 在 `hbn_session`、普通 `hobi_new_game --scene`、
`--scene-runtime`、`hobi_cli run` 和编辑器 PIE 已接真实 `UiService`。默认 game 的 legacy
技术演示路径尚未创建 UI 服务，调用返回 `false`。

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

`Time.TimeScale` 影响 `DeltaTime`，不影响 `UnscaledDeltaTime`/`Elapsed`/`Frame`；
范围 `[0, 100]`，非法值 clamp 并记录一次 warning。`Time.Paused` 时脚本仍收到
`OnUpdate`，但 `DeltaTime` 为 0；脚本可见暂停不自动暂停物理/动画。

`Input` 的通用查询基于当前帧快照：动作名大小写敏感，未知动作返回 `false`/`0`；
鼠标/键盘/手柄不存在或输入服务未接线时返回 `0`/`false`，不抛异常。`KeyCode` 数值
与原生 `InputKey` 一致，新增枚举值只能追加。UI 捕获时原生 gameplay 动作已清零，
脚本仍可读取 `UiCaptures*`/`PointerOverUi` 决定是否处理输入。

`Scene.Load/Reload/Unload` 返回 `true` 只表示请求已接受；实际替换/卸载在脚本帧后
由运行时执行。`IsLoading` 为 true 期间不应继续访问即将销毁的实体；失败时旧场景保留，
原因通过 `LastError` 读取。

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
- `Entity.Add/Remove<T>` 只支持 POD 生成组件；bridge 组件返回 `false` 并记录一次
  warning，未注册类型抛 `NotSupportedException`。
- 无 World 或无 Prefab/Asset callback 时，实体创建、组件操作与 Prefab 实例化返回
  `0`/`false`，不崩溃。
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
  `RaycastAll` 重复以最近命中为 ignore，直到填满结果数组或没有命中。
- `AddForce`/`AddImpulse` 只作用于 XY 平面且只对 Dynamic body 有效；
  `AddForceAtPosition`/`AddImpulseAtPosition` 额外接收 world point，用于产生
  扭矩；`SetLinearVelocity` 支持 Dynamic 和 Kinematic body，
  `TryGetLinearVelocity` 返回 XY。`AddTorque`/`AddAngularImpulse` 使用标量，
  `SetAngularVelocity`/`TryGetAngularVelocity` 读写绕 Z 轴角速度；运动平台可用
  Kinematic body + `SetLinearVelocity` 驱动，角色会通过 `GroundVelocity` 跟随。
- `CreateJoint`/`DestroyJoint`/`HasJoint` 使用独立 joint `Entity` 作为运行时
  句柄；`SetJointMotor`/`SetJointLimits` 原地更新 motor/limit 并唤醒两端 body。
  body 必须先由 `Physics2DWorld::step` 同步。运行时 joint 不写入场景，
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
  最终与 `Collider2D.Mask` 叠加。`SetContinuousCollision(enabled)` 和
  `ContinuousCollision` 通过现有 apply 回调切换/查询 Box2D 全局连续求解；
  `SetGravity` 设置全局重力并更新现有 Box2D world。
- `Physics2D.CreateVehicle(vehicle, chassis, wheels, motorSpeed)` 把最多 64 个
  `Vehicle2DWheelSettings` 装配为 Wheel joints；`SetVehicleMotor` 控制驱动轮，
  `HasVehicle`/`DestroyVehicle` 管理运行时句柄。
- `Entity.Get/TryGet/Set/Has` 已支持 `RigidBody2D`、`Collider2D`、`Joint2D`、
  `WheeledVehicle2D`；`RigidBody2D.Continuous` 开启 Box2D bullet 连续碰撞；
  `Collider2D` 用 `PointCount` + `GetPoint/SetPoint` 访问
  最多 256 个 polygon 点，`OneWay=1` 开启单向平台；`WheeledVehicle2D` 用
  `WheelCount` + `GetWheel/SetWheel` 访问最多 32 个 wheel，字段为
  `WheeledVehicle2DWheel`；
  `Joint2D.Connected` 是 `PersistentId`，可用 `new Entity(connected)` 转成句柄。
- host ABI 当前为 v20，native 与 `Hobi.Scripting` 必须同版本；2D/车辆字段位于
  `abiVersion` 之后，实体/Prefab/脚本/输入/场景/Animator/UI 回调位于结构尾部（v8 加入实体/Prefab，
  v9 加入 `hasScript` 与 2D apply/角速度，v10 加入调试线/球，v11 加入 2D overlap，v12
  加入 `inputQuery`，v13 加入 `sceneRequest`/`sceneStatus`，v14/v15 加入 Animator 参数/层状态，
  v16 加入 UI 文档/元素/数据绑定/订阅/捕获，v17 加入资产变体并接入 UI 事件派发，v18 加入 Animator 状态/操作/Clip 列表，v19 接入动画事件，v20 加入 P4.2/P5 服务回调），
  也随结构大小一起校验。旧 C# 程序集（v19 及以下）会被拒绝，不能只替换 DLL；版本策略见
  `docs/09-scripting.md` §3.1。

## 8. AI 与导航

- `NavAgent`/`NavMeshVolume`：C# 组件，`Entity.Get/TryGet/Set/Has`。
- `Nav.SetDestination/Stop/TryGetDestination`：通过组件 runtime 目的地驱动
  `NavAgentSystem`。
- `Nav.SamplePosition/IsPathPending/Warp`：host ABI v7 引入、v9 保留的回调；`Warp` 在无导航
  服务时只改 `LocalTransform`。
- `BehaviorTree`：`Set/Get` Bool/Int/Float/String/Vec3 黑板，
  `Restart/Halt/SetEnabled/IsEnabled/GetStatus`。
- 自定义节点：XML `<ScriptAction script="NodeName"/>` 调用脚本的
  `OnBehaviorTreeNode(string)`，返回 `BehaviorTreeStatus`。
- 完整快速开始与可编译示例：`docs/35-ai-scripting.md`、`examples/ai-scripts/`。
