# 40 C# 动画脚本接口

## 0. 状态与范围

- 状态：P4.1/P4.2 完成（ANIM-001~009）。
- 目标：让 C# 脚本控制已有的 `AnimationPlayer`：播放/暂停/时间/速度/层/事件，
  并明确根运动、混合树、IK、Morph 的首版边界。
- 非目标：运行时创建动画 Clip、运行时编辑骨骼/蒙皮、替换 AnimatorSystem、
  在 C# 里实现动画采样器。

## 1. 现状

- 原生 `AnimationPlayer` 是非 POD（`std::vector<AssetGuid> clips`、
  `std::vector<AnimationLayer> layers`、函数指针 `fadeCurve`），见
  `include/hbn/scene/components.hpp:549`。
- `AnimatorSystem` 已支持 Clip 播放、过渡、层、状态机、混合树、事件、根运动、
  IK、Morph、LOD（见 `docs/07`、`docs/24`）。
- 动画事件已入队 `entt::dispatcher`（`include/hbn/scene/animator.hpp:22`），
  但 C# 没有读取/接收。
- C# 生成组件清单没有 `AnimationPlayer`/`AnimationBlendTree`/`AnimationRig`/
  `MorphWeights`；`Entity.Get<T>` 不支持它们。
- 编辑器 C# Tools 能编辑动画字段，但那是编辑器桥，不是游戏脚本 API。

## 2. 设计原则

1. **不把非 POD 塞进生成器**：动画用专用 `Animator` API + 固定布局 POD 快照。
2. **Clip 由场景/Prefab 授权**：脚本只选择已有 Clip/层/状态，不在运行时插入资产；
   需要动态换装/换 Clip 时，后续用专用 `SetClips` 或 Prefab 变体。
3. **事件在帧边界派发**：AnimatorSystem 产出事件 → 运行时队列 → 脚本 `OnAnimationEvent`，
   不在采样栈内直接调用用户代码。
4. **根运动由 AnimatorSystem 应用**：C# 只开关 `applyRootMotion`；逐帧 delta 读取后置。
5. **固定上限**：层/事件/Clip 列表都不跨 ABI 传原生容器；层用索引 + 固定字段。

## 3. C# API

### 3.1 状态与 Clip

```csharp
public readonly struct AnimatorState
{
    public bool Valid { get; }
    public int ClipIndex { get; }
    public float Time { get; }
    public float NormalizedTime { get; }
    public float Speed { get; }
    public bool Playing { get; }
    public bool ApplyRootMotion { get; }
    public int LayerCount { get; }
    public int StateMachineState { get; }
    public bool StateMachineEnabled { get; }
    public bool BlendTreeEnabled { get; }
    public float BlendTreeX { get; }
    public float BlendTreeY { get; }
}

public static class Animator
{
    public static bool Has(Entity entity);
    public static bool TryGetState(Entity entity, out AnimatorState state);

    public static int GetClipCount(Entity entity);
    public static bool TryGetClip(Entity entity, int index, out Guid128 clip);
    public static bool TryGetClipIndex(Entity entity, Guid128 clip, out int index);

    public static bool Play(Entity entity, int clipIndex, float fadeDuration = 0.0f);
    public static bool Play(Entity entity, Guid128 clip, float fadeDuration = 0.0f);
    public static bool Play(Entity entity, string clipAddress, float fadeDuration = 0.0f);
    public static bool CrossFade(Entity entity, int clipIndex, float fadeDuration);
    public static bool Stop(Entity entity);
    public static bool Pause(Entity entity);
    public static bool Resume(Entity entity);
    public static bool SetTime(Entity entity, float seconds);
    public static bool SetSpeed(Entity entity, float speed);
    public static bool SetPlaying(Entity entity, bool playing);
    public static bool SetApplyRootMotion(Entity entity, bool apply);
}
```

约束：

- `Play` 只接受 `AnimationPlayer.clips` 中已有的 Clip；`clipAddress` 通过
  `AssetService::find(address)` 解析为 GUID，再匹配索引，找不到返回 false。
- `Play` 设置 `clipIndex`、重置 `time`/`playing`，按 `fadeDuration` 设置过渡；
  `CrossFade` 保留当前时间为过渡起点。
- `SetTime` 单位为秒，clamp 到 `[0, duration]`；duration 由 Clip 决定，脚本可用
  `GetClipDuration` 读取（见下）。
- `speed` 允许负数（倒放）；0 等同暂停推进但仍保留 `playing` 状态。
- `Animator` 不提供运行时添加/删除 Clip 的 API；Clip 列表由场景/Prefab/资产流程提供。

补充：

```csharp
public static bool TryGetClipDuration(Entity entity, int index, out float seconds);
public static bool TryGetClipDuration(Entity entity, Guid128 clip, out float seconds);
```

### 3.2 层

```csharp
public readonly struct AnimatorLayerState
{
    public bool Valid { get; }
    public int ClipIndex { get; }
    public float Time { get; }
    public float Speed { get; }
    public float Weight { get; }
    public float TargetWeight { get; }
    public bool Additive { get; }
}

public static class Animator
{
    public static int GetLayerCount(Entity entity);
    public static bool TryGetLayer(Entity entity, int layer, out AnimatorLayerState state);
    public static bool SetLayerWeight(Entity entity, int layer, float weight);
    public static bool SetLayerTargetWeight(Entity entity, int layer, float weight);
    public static bool SetLayerSpeed(Entity entity, int layer, float speed);
    public static bool SetLayerClip(Entity entity, int layer, int clipIndex);
    public static bool SetLayerTime(Entity entity, int layer, float seconds);
}
```

- 层索引越界返回 false；不新增/删除层。
- `boneMask` 是 `std::vector<float>`，P4 不暴露；需要遮罩时在场景/Prefab 配置。
- 层 0 为基础层；`additive` 由场景配置，C# 只读。

### 3.3 事件

```csharp
public enum AnimationEventKind : byte { Marker = 0, End = 1 }

public readonly struct AnimationEvent
{
    public Entity Entity { get; }
    public Guid128 Clip { get; }
    public ulong NameHash { get; }
    public float NormalizedTime { get; }
    public float Time { get; }
    public AnimationEventKind Kind { get; }
}

public abstract class ScriptBehaviour
{
    public virtual void OnAnimationEvent(AnimationEvent animationEvent) { }
}

public static class Animator
{
    public static ulong HashName(string name);
    public static bool TryGetEventName(ulong hash, out string name); // 可选：资产事件表
}
```

- `HashName` 与动画/编辑器使用同一 `hashString`，用于比较 marker 名称。
- AnimatorSystem 产生的事件按实体匹配脚本实例；没有脚本实例的事件丢弃。
- 事件在 `OnUpdate` 前派发；同一帧多个事件按采样顺序派发。
- `End` 事件在 Clip 结束/循环边界按现有规则只触发一次。
- 脚本异常按现有连续异常隔离处理。

### 3.4 状态机、混合树、IK、Morph（P4 边界）

首版（P4.1）只做：

- 基础播放/过渡/时间/速度/层/事件/根运动开关；
- `StateMachineState`/`BlendTree` 只读快照；
- Morph 只读权重数量/值（可选）。

二期（P4.2，另开任务）做：

```csharp
public static bool SetStateMachineState(Entity entity, int state);
public static bool SetStateMachineEnabled(Entity entity, bool enabled);
public static bool SetBlendTreeEnabled(Entity entity, bool enabled);
public static bool SetBlendTreeParameter(Entity entity, float x, float y);
public static bool SetFootIK(Entity entity, in FootIKSettings settings);
public static bool SetHandIK(Entity entity, in HandIKSettings settings);
public static bool SetLookAtIK(Entity entity, in LookAtIKSettings settings);
public static bool SetMorphWeight(Entity entity, int index, float weight);
```

这些结构需要固定布局和上限，不能在首版混入基础 API。

## 4. 原生与 ABI 设计

### 4.1 POD 快照

```cpp
struct HbnAnimatorStateV1 {
    std::int32_t clipIndex;
    float time;
    float normalizedTime;
    float speed;
    std::uint8_t playing;
    std::uint8_t applyRootMotion;
    std::int32_t layerCount;
    std::int32_t stateMachineState;
    std::uint8_t stateMachineEnabled;
    std::uint8_t blendTreeEnabled;
    float blendTreeX;
    float blendTreeY;
};

struct HbnAnimatorLayerV1 {
    std::int32_t clipIndex;
    float time;
    float speed;
    float weight;
    float targetWeight;
    std::uint8_t additive;
};

struct HbnAnimationEventV1 {
    std::uint64_t entity;
    std::uint8_t clip[16];
    std::uint64_t nameHash;
    float normalizedTime;
    float time;
    std::uint8_t kind;
};
```

### 4.2 host 回调

```cpp
using AnimatorGetStateFn = int (*)(std::uint64_t entity, HbnAnimatorStateV1* out);
using AnimatorGetLayerFn = int (*)(std::uint64_t entity, int layer,
    HbnAnimatorLayerV1* out);
using AnimatorOpFn = int (*)(std::uint64_t entity, std::uint32_t op,
    float a, float b, std::uint64_t c, const std::uint8_t* text, int textLength);
using AnimatorClipCountFn = int (*)(std::uint64_t entity);
using AnimatorGetClipFn = int (*)(std::uint64_t entity, int index,
    std::uint8_t* outGuid);
using AnimationEventCountFn = int (*)();
using AnimationEventAtFn = int (*)(int index, HbnAnimationEventV1* out);
```

- 通过 `AnimationPlayer*` 直接读写 POD 字段；不做结构性 vector 变更。
- `AnimatorOp` 的 `op`：Play/CrossFade/Stop/Pause/Resume/SetTime/SetSpeed/
  SetApplyRootMotion/SetLayerWeight/SetLayerSpeed/SetLayerClip/SetLayerTime。
- `Play` 的 Clip 解析在 native 完成；`text` 只在 `PlayByAddress` 使用。
- `AnimationEventAt` 从运行时事件队列读取；`ScriptService` 在帧边界调用 managed
  `Bootstrap.DispatchAnimationEvent`，再路由到实例。

### 4.3 运行时接线

- game、`hbn_session`、editor PIE 必须：
  1. 在 `AnimatorSystem::update` 后 drain `entt::dispatcher` 中的动画事件；
  2. 在脚本 `OnUpdate` 前调用 `ScriptService::dispatchAnimationEvents()`；
  3. 无 AnimatorSystem 时事件队列为空，API 返回 false。
- 现有 `docs/07` 的事件派发顺序保持不变；本册只补「到 C#」这一段。

## 5. 测试计划

| 测试 | 类型 | 内容 |
|---|---|---|
| `script.animator.state` | 单测 | 读 AnimationPlayer 快照、无效实体 |
| `script.animator.play` | 单测 | clipIndex/GUID/address 播放、时间重置 |
| `script.animator.control` | 单测 | pause/resume/speed/time/root motion 开关 |
| `script.animator.layers` | 单测 | 层权重/速度/Clip/时间，越界 |
| `script.animator.events` | 单测 | marker/end 事件派发到 OnAnimationEvent（24 断言） |
| `script.animator.hotreload` | 单测 | 热重载后动画事件仍工作（17 断言） |
| `hbn.animator.*` | 现有 | 不回归采样/事件/根运动/层/IK |
| `hbn.script.game_runtime` | 集成 | 真实 AnimatorSystem + 脚本播放 |

测试可用最小 Clip/Skeleton fixture；事件测试可直接构造 `AnimationEvent` 队列，
不必依赖渲染。涉及根运动时验证 `CharacterController`/`LocalTransform` 的现有行为。

### 4.4 AE-140 当前实现

- `HostApiV1` 当前 ABI v20/1120，尾部已有 `AnimatorParameterFn`、`AnimatorLayerStateFn` 和
  P4 的 `AnimatorGetStateFn`/`AnimatorOpFn`/Clip 列表回调。
- 原生 `AnimatorSystem`：`setParameterFloat/SetBool/SetTrigger/ResetTrigger/
  TryGetParameterFloat/TryGetBool`、`tryGetLayerState`；controller graph 优先，
  baked graph 回退。
- managed `Hobi.Scripting.Animator`：`SetFloat/SetBool/SetTrigger/ResetTrigger/
  TryGetFloat/TryGetBool/TryGetState`；`AnimatorLayerState` 暴露 Clip/时间/速度/
  权重。
- session bindings 已把 `AnimatorSystem` 接入 `ScriptService`。
- CLI：`hobi_cli animator set-float/set-bool/trigger/state`；`hbn.cli.animator`
  覆盖 float/bool/trigger/state 与错误路径，`hobi_cli` 已完整链接。
- 已实现：Play/CrossFade/Stop/Pause/Resume/SetTime/SetSpeed/SetPlaying、Clip 列表、
  状态/层权重/速度/Clip/时间；`AnimatorSystem::drainEvents` + managed `OnAnimationEvent`
  marker/end 派发；session animator 单测 51 断言、script 动画事件 24 断言、
  animator 事件回归 50 断言。
- 已实现 P4.2：状态机读取/强制切换/启用、独立 BlendTree X/Y、Morph 读写、根运动快照、Foot/Hand/LookAt IK 目标写入；`tryGetLayerState` 在无 graph 时回退 `AnimationPlayer` 层。

## 6. 任务清单

- [x] ANIM-001 定义 POD 快照/事件结构 + ABI 追加（`HbnAnimatorStateV1`，ABI v18）。
- [x] ANIM-002 native `Animator` 读写：状态、Clip 列表、播放/暂停/时间/速度。
- [x] ANIM-003 层 API：数量/权重/速度/Clip/时间；层 0 基层权重写入暂不支持。
- [x] ANIM-004 事件队列 drain + `ScriptBehaviour.OnAnimationEvent` 派发；`AnimatorSystem::drainEvents` 接入 ScriptService。
- [x] ANIM-005 托管 `Animator` API + Clip GUID/索引 + 无效句柄降级。
- [x] ANIM-006 game/session/editor PIE Animator 服务与动画事件接线。
- [x] ANIM-007 状态/播放/控制/层单测（session 51 断言）、动画事件单测（24 断言）与热重载事件单测（17 断言）。
- [x] ANIM-008 更新 `docs/09`、`docs/21`、`docs/40`；`docs/07`/`docs/24` 后续同步。
- [x] ANIM-009 P4.2 状态机/混合树/Morph/根运动/IK API 实现；ABI v20。

## 7. 验收标准

- C# 能播放/暂停/恢复/停止已有 Clip，设置时间/速度/层权重，读取状态。
- marker/end 事件能回调到脚本，事件顺序稳定，无脚本时安全丢弃。
- 脚本开关根运动后，AnimatorSystem 的现有根运动行为不变。
- 热重载后 Animator 状态（ECS 组件）保持，新脚本实例继续控制。
- 无动画资产/无 AnimatorSystem/无效实体都返回 false，不崩溃。
- 现有 `hbn.animator.*` 和动画基准不回归。

## 8. 限制与后续

- P4.1 不运行时添加/删除 Clip 或层；不暴露 `boneMask`。
- 根运动逐帧 delta 读取、混合树参数/IK/Morph 写入放到 P4.2。
- 状态机转移仍由场景/Prefab 配置，脚本只读/置 state；不做运行时图编辑。
- 不把 `AnimationPlayer` 加进通用 `Entity.Get<T>`；避免非 POD 跨 ABI。

## 9. P4.2 评估（ANIM-009）

### 9.1 现有能力

- 状态机：`AnimationStateMachine`（简单状态/过渡）与 `AnimationGraph`（参数/层/状态/条件/过渡）
  已由 AnimatorSystem 执行；脚本可设置参数/触发器，但不能读取当前 state，也不能强制切换。
- 混合树：`AnimationBlendTree` 有 `parameterX/parameterY`；graph state 有 `blendParameterX/Y`
  与 `synchronizePhase`。graph 参数已可由脚本设置，独立场景 BlendTree 参数未暴露。
- IK：`AnimationFootIK`/`AnimationHandIK`/`AnimationLookAtIK` 与 `AnimationIKTarget`
  已由 AnimatorSystem 解算，支持 entity/世界空间、权重、ground query 和链预算；脚本无写入接口。
- Morph：`MorphWeights` 有 weights/targetNames，AnimatorSystem 已从 Clip 属性写权重并支持层增量；
  脚本只能间接设置，无法按索引/名称读写。
- 根运动：`applyRootMotion` 可开关；累计结果写入 `CharacterController.rootMotionTranslation/rotation`，
  没有逐帧 delta 读取或消费接口。

### 9.2 建议 API 与优先级

| 批次 | API | 原因 |
|---|---|---|
| P4.2-A | `MorphCount/GetMorphWeight/SetMorphWeight`、`GetRootMotionDelta` | 只读写既有组件/缓存，跨系统依赖最小 |
| P4.2-B | `GetStateMachineState/SetStateMachineState/SetStateMachineEnabled`、独立 BlendTree `SetParameterX/Y` | 复用 `animatorOp` 或少量新回调；状态强制切换需定义缓存/过渡重置 |
| P4.2-C | `SetFootIK/SetHandIK/SetLookAtIK` 目标与权重、读取 `lastIKIssue` | 需要 PersistentId/空间/权重完整校验，且依赖 ground query 与骨骼绑定 |
| 后置 | Morph 覆盖语义、运行时 graph 编辑、增删 Clip/层、`boneMask` 暴露 | 会改变资产/状态机权威边界，不进入 P4.2 |

### 9.3 实现状态与约束

- 强制状态切换只允许已有 state index；越界/无状态机返回 false；切换后清理当前过渡、重置层时间和
  `firedMarkers`，不绕过 `OnAnimationEvent`。
- Morph 写入定义为基值覆盖，AnimatorSystem 下一帧以该值为 base 重新叠加 Clip/层增量；不改变现有
  Clip 采样顺序。
- 根运动 delta 为只读快照，读取不清零；若提供 consume，必须显式 API，避免与 CharacterController
  现有累计重复应用。
- IK 写入走现有组件字段，不新增跨 World 目标解析；缺失 entity/ground query 时返回 false 并记录
  `lastIKIssue`。
- 已新增 `script.animator.state`、`script.animator.blendtree`、`script.animator.morph`、
  `script.animator.rootmotion`、`script.animator.ik` 的托管/绑定覆盖；继续跑现有
  `hbn.animator.*` 回归，不跑 render smoke。
