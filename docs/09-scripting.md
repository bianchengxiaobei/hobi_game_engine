# 09 脚本系统

## 0. 当前实现状态

- 已实现原生 `hbn_script_csharp` hostfxr/nethost 启动、collectible ALC 加载、
  `Hobi.Scripting` managed bootstrap、类型发现、实例创建/销毁、Update/LateUpdate、
  连续异常禁用与热重载失败回滚。
- 已实现托管 `ScriptBehaviour`/`Entity` 基础 API、`State` 字典；`Entity` 支持
  `Exists`、`Destroy`、`Position`/`Rotation`/`Scale`、`TryGetTransform`/
  `SetTransform`，`Debug.Log` 走 host log callback。热重载按 `PersistentId + 类型名`
  保留基础 State，1000 实例 OnUpdate 基准本机中位约 0.05ms（预算 1.5ms）；
  托管 `Time` 已提供 DeltaTime/UnscaledDeltaTime/Elapsed/Frame，按帧去重推进；
  `TimeScale` 只缩放 DeltaTime，`Paused` 时 DeltaTime 为 0（脚本可见；引擎全局暂停后置）；
  C# `Input` 提供 Available/Move/Jump*/Fire*/Frame 的 native snapshot，
  以及 `TryGetAction`/`GetAxis*`/`GetButton*`、鼠标/键盘/手柄原始查询与 UI 捕获/焦点；
  Input 2.0 原生动作资产、手柄/原始输入、重绑定、持久化、CLI/会话接线已落地
  （见 `docs/42`），C# 查询经 host ABI v12 的 `inputQuery` 转发；
  `Scene.Load/Reload/Unload` 通过 `ScriptService::setSceneRequestCallback` 和
  `setSceneStatusCallback` 委托宿主场景服务；旧 `setSceneLoadCallback` 保留兼容；
  `Assets.Exists(address)`、`Assets.SetVariant/SetGroupVariant/ActiveVariant/TryGetVariantStatus`
  （逻辑 GUID 十六进制；变体回调未注入时返回 false/空状态）、`Audio.Play(clip, loop)`、
  `Ui.SetText/SetVisible`（session）、
  `Physics.Raycast`/force/impulse/velocity、`Physics.CreateJoint/DestroyJoint/HasJoint`、
  `Physics.CreateRagdoll/DestroyRagdoll`、`Physics.CreateVehicle/DestroyVehicle/HasVehicle/SetVehicleInput`、
  `Physics2D.Raycast`/force/impulse/linear velocity/runtime joint/contact/
  contact event 及 `OnCollision*/OnTrigger*` 2D 回调、`Character2D.Move/Teleport`、
  `Character.Create/Move/TryGetState`
  通过对应 host callback 委托服务。场景/Prefab 中的
  `Ragdoll`/`WheeledVehicle` ECS 组件由 `PhysicsWorld::step` 自动同步，脚本无需手动调用
  对应 C# 运行时 API。`Vfx` 新增托管 VFX API：`Has/TryGet/Set/Add/Remove` 与
  `Play/Pause/Restart/Step/SetPlayRate`，通过固定布局 `HbnVfxEmitterV1` 桥接
  `VfxEmitter`（字符串截断、曲线端点、排序键、GPU 选项与 softDistance；结构版本 2）。`Add/Remove` 经
  `CommandBuffer` 延迟结构变更。`Video` API 使用固定布局 `HbnVideoPlayerV1`
  桥接 `VideoPlayer`，支持 `Add/Remove/Has/TryGet/Set` 与
  `Play/Pause/Stop/Restart/Seek`；路径/字幕/渲染模式/音量/速度/sorting 均跨 ABI。
  `TryGetStatus`/`Time`/`Duration` 经 `ScriptVideoStatusCallback` 读取；
  game runtime 与 editor PIE 已接到各自的 `VideoSystem`。
`Nav` helper 通过 `NavAgent` 的 runtime
  `Destination/DestinationSet` 驱动导航，并提供 ABI v7 引入、v9 保留的
  `SamplePosition`/`IsPathPending`/`Warp`；`BehaviorTree` helper 通过
  `behaviorTreeSet/Get/Control/Enabled/Status` 读写黑板、重启/停止/启停树，
  无服务回调时回退到 `BehaviorTreeAgent` 组件黑板。Host callback 表已升级到
  ABI v20；native 与 `Hobi.Scripting` 必须一起重建，旧托管 DLL 会被拒绝。
- C# 自定义行为树节点：XML `<ScriptAction script="NodeName"/>` 调用实体脚本的
  `OnBehaviorTreeNode`，返回 `BehaviorTreeStatus`；无脚本实例时节点失败。
- AI 脚本快速开始/示例：`docs/35-ai-scripting.md`、`examples/ai-scripts/`。
- 已实现原生 `PropertyBag` + FlatBuffers schema
  （int/float/bool/string/vec2/vec3/vec4/entity/asset），以及 `ScriptUpdateSystem`：
  消费场景 `hbn::Script` 的
  language/className/enabled，按实体维护运行时 binding，逐实例 Update/LateUpdate、
  禁用跳过、组件/实体移除时销毁句柄；synthetic `HBN.AudioMetadata` 与非 C# 脚本
  被过滤，缺失 class 记录 failed；项目 load/reload 后自动清空 failed 重试；
  `ScriptService::types()/typeId()/typeNameForId()` 提供稳定 FNV1a type id 与标注字段元数据。场景 `ScriptProperty`（bool/int/float/string/vec2/vec3/vec4/guid）在 OnCreate 前写入 managed `State`；`attachScriptSystems` 可挂到
  `World::scheduler()`。
- `hobi_new_game` 支持 `--script-assembly`、`--script-runtime-config`、
  `--script-bootstrap`、`--script-class`、`--script-expect-instances`，可启动
  ScriptService、加载程序集、创建场景 `hbn::Script` 并挂接 Update/LateUpdate 系统；
  `hbn.script.game_runtime` 已覆盖进程级冒烟。
- 编译触发：`ScriptCompiler` 采集 `dotnet build` 的 stdout/stderr 和退出码；
  `hobi_new_game --script-compile --script-project=... --script-output-dir=...`
  可在进程内编译并 reload，`hbn.script.compile_runtime` 覆盖成功链路。
- 文件监听：`ScriptFileWatcher` 轮询 `.cs/.csproj/.props` 变更，
  `ScriptHotReloadController` 编译并调用 `reloadProject`；
  `hobi_new_game --script-watch` 已把 watcher 挂到 BeginFrame，失败日志/输出保留在 status。
- 编辑器核心：`hbn_editor` 的 `EditorConsole`/`ScriptBuildPanel` 已封装编译按钮
  模型、watch 和 build output/error 路由；M10 仍需 ImGui 面板渲染/交互。组件访问
  已由 manifest 生成器覆盖 `LocalTransform`/`Layer`/`Camera` 和实体生命周期。

## 1. 目标与顺序

- beta 只实现 **C#**，Lua/Python 只保留接口与空后端。
- 热重载是一等需求：改脚本到生效 < 3s，实体状态不丢，失败可回滚到旧程序集。
- 脚本只在主线程执行；不承诺脚本内并行。

## 2. 宿主方案

| 项 | 决定 |
|---|---|
| 运行时 | .NET 8（CoreCLR），`hostfxr` + `nethost` |
| 加载 | 每项目一个 collectible `AssemblyLoadContext` |
| 程序集来源 | 从 Parcel bundle 读入 `byte[]` 后加载，避免文件锁 |
| 目标框架 | `net8.0`（本机 SDK 9 可编译） |
| 边界 | 只通过 C ABI 函数指针 + FlatBuffers 消息；不跨边界传 C++ 对象 |

启动流程：

```
Engine
  -> nethost: get_hostfxr_path
  -> hostfxr_initialize_for_runtime_config(Hobi.Scripting.runtimeconfig.json)
  -> get_function_pointer("Hobi.Scripting.Bootstrap, Initialize")
  -> Bootstrap.Initialize(hostApiPtr)         // 托管侧保存函数表
  -> Bootstrap.LoadProject(assemblyBytes)     // collectible ALC
  -> 反射发现 ScriptBehaviour 子类，注册类型
```

## 3. 托管 API

```csharp
public abstract class ScriptBehaviour {
    protected Entity Entity { get; }
    public virtual void OnCreate();
    public virtual void OnUpdate(float dt);
    public virtual void OnLateUpdate(float dt);
    public virtual void OnDestroy();
}

public readonly struct Entity {
    public bool IsValid();
    public T Get<T>() where T : unmanaged;
    public bool TryGet<T>(out T value) where T : unmanaged;
    public bool Set<T>(in T value) where T : unmanaged;
    public bool Has<T>() where T : unmanaged;
    public void Destroy();
}
```

- 组件访问由 `tools/gen_csharp.py` 从 `tools/scripting_components.json` 生成原生
  `ComponentType` 桥和 C# `[StructLayout]` 结构；当前覆盖 `LocalTransform`、`Layer`、
  `Camera`、`SpriteRenderer`、`NavAgent`、`NavMeshVolume`、`SpriteMask`、
  `RigidBody2D`、`Collider2D`、`Joint2D`、`WheeledVehicle2D`、`PlanarLight`、
  `PlanarShadowCaster`、`PlanarLightSettings`。`Entity.Get<T>/TryGet<T>/Set<T>/Has<T>`
  只访问已存在的组件，不通过脚本做结构性增删；未注册类型抛
  `NotSupportedException`。
- 生成命令：`py -3 tools/gen_csharp.py`；提交前用
  `py -3 tools/gen_csharp.py --check` 验证生成物未过期。普通组件要求
  trivially copyable/standard-layout；`Collider2D.points` 由固定 256 点 bridge
  转换，C# `Collider2D` 使用 `PointCount` + `GetPoint/SetPoint`，不直接暴露原生
  `std::vector`。`PlanarLight`/`PlanarShadowCaster` 的 shapePath 和 target sorting
  layers 使用固定数组 bridge，C# 通过 `ShapePointCount`/`GetShapePathPoint` 与
  `TargetSortingLayerCount`/`GetTargetSortingLayer` 访问；`PlanarLightSettings` 将
  4 个 style 展平为 `Style0…Style3` 字段。`Joint2D` 因原生 `PersistentId` 对齐要求使用 `Pack = 8`，其余
  组件使用 `Pack = 4`，字段布局必须与 C++ 一致。示例：
  `using Hobi.Scripting.Components; var transform = Entity.Get<LocalTransform>();`
  `transform.Position.X += 1; Entity.Set(transform);`
- 当前已接线 `Entities.Create/Destroy`、`Entity.Add/Remove`（仅 POD）、
  `Entities.Count/FindAll/TryFindByName`、`Entity.Name`、`Entity.Parent`、
  `Entity.SetParent`、`Entity.GetChildren`、`Scripts.Attach/Detach/Has`、
  `Prefab.Exists/Instantiate`、`Entity.Exists`、`Entity.Destroy`、
  `TryGetTransform`/`SetTransform` 与
  `Position`/`Rotation`/`Scale`（`LocalTransform`）；`Debug.Log` 走 host log callback。
  实体的创建/销毁、POD 组件、查询、父子、脚本 attach 与 Prefab 实例化均经
  `CommandBuffer`，`EndFrame` 后可见；完整签名和缺失服务降级见 `docs/37`/`docs/21`。
  非 POD 组件使用专用 API：`Vfx.Add(entity)` 后下一帧 `Vfx.Set(entity, settings)`，
  `Vfx.TryGet` 读取，`Vfx.Play/Pause/Restart/Step/SetPlayRate` 控制播放。
- `Entity` 内部是 `PersistentId`（u64），每次访问经宿主 API 解析，天然兼容热重载。
- `Time`、`Input`、`Scene.Load/Reload/Unload`、`Assets.Exists`、`Audio.Play`、`Physics.Raycast`/force/impulse/velocity、`Physics2D.Raycast`/force/impulse（含位置版本）/torque/linear+angular velocity/runtime joint/contact、`Character` 已接；`Ui.SetText/SetVisible` 在 `hbn_session`/普通 `hobi_new_game --scene`/CLI 接真实 `UiService`，legacy 技术演示路径与编辑器 PIE 未接；`Debug.Log` 已接。
- `Input` 通用动作/原始设备查询经单一 `inputQuery` ABI：动作名来自当前 Input 资产，
  未知动作返回 `false`/`0`；无鼠标/键盘/手柄时返回 `0`/`false`；`UiCaptures*`/
  `PointerOverUi`/`Focused` 读当前 `InputService`/`UiService` 状态。
- `Scene.Load/Reload/Unload` 经 `sceneRequest` 请求模型，`Scene.CurrentPath/IsLoaded/
  IsLoading/LastError` 经 `sceneStatus` 读取；`hbn_session` 与编辑器 PIE 均在脚本帧后
  执行替换/卸载，失败保留旧场景并记录错误。
- 运行时组合层通过 `hbn::session::ScriptRuntimeBindings` 统一下发回调；`hbn_session`
  已接入 asset/audio、UI 文档映射（session）、Input query、Scene request/status、Nav 与
  BehaviorTree。编辑器 PIE 使用 `applyInputAndScene` 共享输入/场景回调，并通过
  `ScriptRuntimeBindings::apply` 安装 debug/video/physics 等宿主回调，并通过
  `applyServices` 安装 audio/animator/UI；nav 仍由编辑器独立系统管理。
- 禁止：原生指针、线程、文件系统直接访问（只能走 Assets/Platform 服务）。

### 3.1 Host ABI v20 回调表与版本策略

`HostApiV1` 是 native → managed 的 C 函数表；当前 `kScriptHostAbiVersion = 20`。
Windows x64 下 `sizeof(HostApiV1) = 1120`，`abiVersion` 偏移 432；`abiVersion` 之后
的 2D/车辆回调属于 v7 布局，v8 实体/Prefab 回调追加在 `abiVersion` 之后，v9 追加
`hasScript`、2D 角速度读取回调 `physics2DAngularVelocity` 和带位置的 2D apply 回调
`physics2DApplyV2`，v10 追加调试线/球回调，v11 追加 `physics2DOverlap`，v12 追加
`inputQuery`（动作/指针/键盘/手柄/UI 捕获统一查询），v13 追加 `sceneRequest`/
`sceneStatus`；v14/v15 追加 Animator 参数与层状态回调；v16 追加 UI 文档/元素/数据绑定/订阅/捕获回调，v17 追加资产变体回调并接入 UI 事件派发，v18 追加 Animator 状态/操作/Clip 列表回调，v19 接入动画事件派发，v20 追加 Morph/IK、音频 voice、资产预载、L10n 与 Scene.Save（当前 ABI v20）。

| 组 | 字段 |
|---|---|
| 基础/生命周期 | `size`、`log`、`user`、`getTransform`、`setTransform`、`entityAlive`、`destroyEntity` |
| 属性/State/组件 | `propertyCount`、`propertyName`、`propertyType`、`propertyBool`、`propertyInt`、`propertyFloat`、`propertyString`、`propertyVec4`、`stateBegin`、`stateSetInt`、`stateSetFloat`、`stateSetBool`、`stateSetString`、`stateSetVec3`、`stateSetVec2`、`stateSetVec4`、`stateSetEntity`、`stateEnd`、`componentHas`、`componentGet`、`componentSet` |
| 场景/输入/资产/音频/UI | `getInput`、`loadScene`、`assetExists`、`audioPlay`、`uiSetText`、`uiSetVisible` |
| 物理 | `physicsRaycast`、`physicsApply`、`physicsVelocity`、`joint`、`character`、`ragdoll`、`vehicle` |
| VFX/Video | `vfxGet`、`vfxSet`、`vfxAdd`、`vfxRemove`、`vfxOp`、`videoGet`、`videoSet`、`videoAdd`、`videoRemove`、`videoOp`、`videoStatus` |
| BehaviorTree | `behaviorTreeSet`、`behaviorTreeGet`、`behaviorTreeControl`、`behaviorTreeEnabled`、`behaviorTreeStatus` |
| Nav（v7 新增） | `navSamplePosition`、`navPathPending`、`navWarp` |
| 版本 | `abiVersion`（偏移 432） |
| Physics2D/车辆（`abiVersion` 之后） | `physics2DRaycast`、`physics2DApply`、`physics2DVelocity`、`physics2DJoint`、`physics2DContactCount`、`physics2DContact`、`physics2DContactEventCount`、`physics2DContactEvent`、`physics2DCharacter`、`physics2DContactV2`、`physics2DContactEventV2`、`physics2DLayerCollision`、`physics2DLayerCollisionQuery`、`physics2DVehicle` |
| 实体/组件/Prefab（v8 新增） | `createEntity`、`addComponent`、`removeComponent`、`getEntityName`、`setEntityName`、`findEntityByName`、`componentCount`、`queryComponent`、`getParent`、`setParent`、`getChildren`、`attachScript`、`detachScript`、`prefabExists`、`prefabInstantiate` |
| 脚本存在性（v9 新增） | `hasScript` |
| 2D 角速度（v9 追加） | `physics2DAngularVelocity` |
| 2D 带位置 apply（v9 追加） | `physics2DApplyV2` |
| 调试线/球（v10 追加） | `debugLine`、`debugSphere` |
| 2D overlap（v11 追加） | `physics2DOverlap` |
| 输入查询（v12 追加） | `inputQuery`（动作状态、鼠标/键盘/手柄、UI 捕获/焦点） |
| 场景请求/状态（v13 追加） | `sceneRequest`（Load/Reload/Unload）、`sceneStatus`（path/loaded/loading/error） |
| Animator（v14/v15 追加） | `animatorParameter`（float/bool/trigger/get）、`animatorLayerState` |
| UI 文档（v16 追加） | `uiLoadDocument`、`uiLoadDocumentFromMemory`、`uiUnloadDocument`、`uiFindDocument`、`uiDocumentCount`、`uiDocumentAt`、`uiElementExists`、`uiGetText`、`uiSetValue`、`uiGetValue`、`uiSetStyle` |
| UI 数据/订阅/捕获（v16 追加） | `uiBindData`、`uiSetData`、`uiGetData`、`uiSubscribe`、`uiUnsubscribe`、`uiCaptureState` |
| UI 文档级操作（v16 追加） | `uiDocumentValid`、`uiDocumentVisible`、`uiDocumentSetText`、`uiDocumentSetVisible` |
| 资产变体（v17 追加） | `assetVariantSet`、`assetVariantSetGroup`、`assetVariantActive`、`assetVariantStatus` |
| UI 事件（v17 接入） | managed `DispatchUiEvent` 在 `ScriptService::update` 前派发；不新增 HostApiV1 字段 |
| Animator P4（v18 追加） | `animatorGetState`、`animatorOp`、`animatorClipCount`、`animatorGetClip`、`animatorClipDuration` |
| 动画事件（v19 接入） | managed `DispatchAnimationEvent` 在 `ScriptService::update` 前派发；事件来自 `AnimatorSystem::drainEvents` |
| P4.2/P5（v20 追加） | `animatorMorph`、`animatorIK`、`audioPlayEx`/voice/bus/listener、`assetOp`、`l10nOp`、`sceneSave` |

版本策略：

- native 与 `Hobi.Scripting` 必须使用同一 ABI 版本；native 只接受
  `GetAbiVersion() == kScriptHostAbiVersion`，旧托管 DLL（v19 及以下）直接拒绝初始化。
- managed 只接受 `api->Size == sizeof(HostApiV1)`；结构大小不匹配同样拒绝，避免
  同一版本内的布局漂移。错误信息为
  `managed script ABI version does not match native host` 或
  `managed script bootstrap initialization failed`。
- 修改字段类型、顺序、语义或新增回调时必须同时 bump native/C# ABI 版本并更新
  `docs/09`、`docs/21` 与 ABI 契约测试；未 bump 版本时禁止改变布局。
- 发布包必须把同版本的 `Hobi.Scripting.dll`、runtimeconfig 与 native 一起打包，
  不支持只替换其中一侧。

## 4. 原生侧

| 组件 | 字段 |
|---|---|
| `hbn::Script` | `language; script GUID; className; moduleName; enabled; properties`（场景授权组件） |
| `hbn::LocalTransform` / `Layer` / `Camera` | 脚本可读写（仅已存在组件，生成器导出） |
| `hbn::vfx::VfxEmitter` | 非 POD；通过专用 `Vfx` API 读写 effect 端点/曲线、assetPath、排序与播放字段；`Add/Remove` 走 CommandBuffer |
| `hbn::script::ScriptState` | `std::vector<std::byte> blob`（FlatBuffers，managed State 快照） |

- `ScriptUpdateSystem`：遍历场景 `hbn::Script`，按 `className` 创建/复用实例并逐实例调
  托管 `OnUpdate`/`OnLateUpdate`；runtime handle 按 `entt::entity` 存在系统 binding map，
  disabled 跳过，组件或实体移除时销毁 handle。
- 每次 ECS `UpdateOne` 后，managed `State` 经 host callbacks 写入原生
  `PropertyBag`，序列化到 `ScriptState.blob`（bool/int/float/string/Vec2/Vec3/Vec4/Entity）。系统重建
  或实体再次创建脚本实例时，从 blob 恢复 managed State（在 OnCreate 之后、首次
  Update 之前）。C# `Vector2`/`Vector4`/`Entity` 已随 State 导出与恢复。
- 场景 `ScriptProperty` 在 `CreateInstance` 的 OnCreate 前按类型写入 managed
  `State`（int 为 long，Vec2/3/4 为 System.Numerics 类型，Guid 为 hex string）。
- 每次调用传入 `dt`、`frameIndex`、`entity PersistentId`。
- 异常：托管异常被捕获，输出 C# 堆栈；连续 5 次异常禁用该脚本实例并保留实体。
- `Entities.Create()` 当前支持 Name（可选）与 `LocalTransform` 初始化，返回的
  `PersistentId` 在 `EndFrame` flush 前 `Exists()` 为 false；创建/销毁都走
  `CommandBuffer`。`Entity.Add/Remove<T>` 支持生成清单中的 POD 组件（经
  `CommandBuffer` 排队），`Collider2D`/`WheeledVehicle2D`/`PlanarLight`/
  `PlanarShadowCaster`/`PlanarLightSettings` 等 bridge 组件返回 false。
  `Prefab.Exists` 只查资产，`Prefab.Instantiate` 经回调解码 Prefab 并
  `instantiateDeferred` 入队。
- `Entities.Count<T>()` 返回拥有组件 T 且带 `PersistentId` 的实体数；
  `FindAll<T>(Entity[])` 只填充调用方缓冲区并返回总数（可大于数组长度）；
  `TryFindByName(name)` 精确匹配 `Name`，重复名字返回遍历到的第一个实体。
  `Count/FindAll` 支持 POD 与 bridge 组件；名字查找要求实体已有 `Name`。
- `Entities.Find(id)` 只返回已 flush 且存活的实体；无效/未知 id 返回 `Entity(0)`。
  `Entity` 的 `Id == 0` 默认句柄在读取、写入、Destroy、Transform、父子、组件和脚本
  操作上提前返回默认值/`false`，不进入原生 registry。
- `ComponentRegistry` 对未注册类型抛 `NotSupportedException`；`Collider2D`/
  `WheeledVehicle2D`/Planar bridge 的 `Add/Remove` 返回 `false`，每个类型记录一次
  `script` warning。
  查询与 `Get/Set/Has` 仍支持 bridge 组件。
- 无 World 或无 Prefab/Asset callback 时，实体创建、组件操作与 Prefab 实例化返回
  `0`/`false`，不崩溃；SceneLoader + ScriptUpdateSystem 连续帧集成测试覆盖实体
  创建/删除与缺失 Prefab 资产。
- `Entity.Name` 走专用字符串回调，空字符串会移除 `Name`；`Parent`/`GetChildren`
  读取已 flush 的层级。`SetParent` 经 `CommandBuffer` 维护 `Parent` 与 `Children`
  两侧，拒绝自引用/环；`keepWorld` 保持世界位置/旋转（非均匀缩放近似）。
- `Scripts.Attach(entity, className)`/`Detach(entity)` 经 `CommandBuffer` 增删
  `hbn::Script`；`Has` 读取已 flush 状态。Attach 后由 `ScriptUpdateSystem` 在下一帧
  创建托管实例，Detach 后下一次更新销毁实例。
- `Prefab.Exists(address)` 只做资产地址查找；`Prefab.Instantiate` 经运行时注入的
  `AssetService` 读取 raw 字节，`Prefab::decode` 后 `instantiateDeferred` 入队，
  返回根句柄，失败返回 `Entity(0)`。`PrefabSource` 与子层级由 Prefab 实例化生成。

## 5. PropertyBag 与热重载

- 已实现无编辑器依赖的轮询热重载：`ScriptFileWatcher` 监听 `.cs/.csproj/.props`，
  `ScriptHotReloadController` 编译并调用 `ScriptService::reloadProject`；编译输出和
  错误保留在 `ScriptHotReloadStatus`，并记录 build/reload/total 毫秒；供后续编辑器
  控制台/错误面板和 <3s 验收使用。
- 状态模型：字段集合 = `PersistentId + className` + 字段名 + 值（基础类型 / 向量 /
  资产 GUID / 实体引用）；`ScriptTypeId = FNV1a64(assemblyQualifiedName)` 已通过 `ScriptTypeInfo` 暴露给原生侧。
  托管侧通过 `[ScriptState]` 标注或显式 `State` 字典写入；原生侧保存为 FlatBuffers blob。

热重载步骤（在主线程帧边界执行）：

1. `ScriptService::beginReload()`：暂停脚本调度。
2. 序列化所有 `ScriptState`（按 `PersistentId + className` 键）。
3. 请求卸载 ALC：`AssemblyLoadContext.Unload()`；`GC.Collect` + `WaitForPendingFinalizers` 最多 2 轮。
4. 读入新程序集字节，创建新 ALC 并加载。
5. 重新注册脚本类型（名称 -> 稳定 `ScriptTypeId = FNV1a64(assemblyQualifiedName)`）。
6. 重建实例并反序列化状态；类型缺失的实体销毁脚本组件并记录。
7. `endReload()` 恢复调度。

失败回滚：若新程序集加载/注册失败，恢复旧 ALC 继续运行，编辑器弹出错误面板。

## 6. 脚本类型注册

```cpp
enum class ScriptFieldType : uint8_t { Bool, Int, Float, String, Vec2, Vec3, Vec4, Entity };

struct ScriptFieldInfo {
    std::string name;
    ScriptFieldType type;
};

struct ScriptTypeInfo {
    uint64_t id;            // 稳定哈希
    std::string name;       // 命名空间.类名
    std::vector<ScriptFieldInfo> fields;
};
```

- `[ScriptField]` 或 `[ScriptState]` 标记的 public 实例字段在加载/重载时反射生成
  `fields`；未标记字段不暴露。字段按名称排序，支持 bool/int/long/float/double/
  string/Vector2/Vector3/Vector4/Entity，未知类型跳过。
- 脚本类必须在托管侧实现无参构造（或提供工厂）；`className` 优先匹配完整名，
  找不到时按唯一短名/后缀匹配，歧义则失败。
- 字段类型限制为可序列化基础类型；复杂对象存引用（Entity/AssetGuid）。
- 编辑器通过该表生成「添加脚本」菜单与检查器。

## 7. Lua/Python 接口（后置）

```cpp
class IScriptBackend {
public:
    virtual ~IScriptBackend() = default;
    virtual bool loadProject(std::span<const std::byte>) = 0;
    virtual void unloadProject() = 0;
    virtual void beginReload() = 0;
    virtual void endReload() = 0;
    virtual void update(float dt) = 0;
    virtual ScriptBackendStats stats() const = 0;
};
```

- `PropertyBag` 与 `ScriptTypeInfo` 与语言无关；Lua/Python 后端只需实现序列化与调度。
- 后置顺序：Lua（sol2）-> Python（nanobind，3.12 embeddable）。

## 8. 性能与限制

| 指标 | 目标 |
|---|---|
| 单次托管调用开销 | < 2us（批量更新时摊薄） |
| 1000 个脚本实例 OnUpdate | < 1.5ms |
| 热重载总耗时 | < 3s（含 GC 等待） |
| 程序集大小 | 示例工程 < 2MB |

## 9. 测试

1. 生命周期顺序正确（Create/Update/LateUpdate/Destroy 各一次）。
2. 热重载后字段值、实体引用、资产引用保持。
3. 新程序集语法错误/类型缺失时回滚成功。
4. 托管异常不导致进程崩溃，连续异常触发禁用。
5. 脚本创建/销毁实体、增删 POD 组件、SetParent、Scripts.Attach/Detach、Prefab.Instantiate 均经 CommandBuffer 生效，遍历安全；bridge 组件不走通用添加/删除；查询/父子/脚本存在性读取只反映已 flush 状态。
6. API 面（组件 get/set、输入、时间、音频播放、物理查询/施力）各有冒烟测试。
