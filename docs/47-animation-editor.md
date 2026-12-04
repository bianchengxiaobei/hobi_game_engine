# 47 动画图与 Clip 编辑器（需求与实施规划）

> 状态：需求冻结（2026-12-03）；D061/D062/D064 已登记；AE-000/AE-160 进行中；AE-010–AE-150 已完成。
> 关联：`docs/01-decisions.md`、`docs/02-architecture.md`、`docs/03-modules-and-plugins.md`、
> `docs/07-animation-camera-timeline.md`、`docs/10-editor.md`、`docs/17-testing-and-perf.md`、
> `docs/22-editor-manual.md`、`docs/24-animation-advanced.md`、`docs/40-csharp-animation-api.md`、
> `docs/49-animation-timeline-workplan.md`。
> 结论：动画编辑器不是“给 Inspector 加几个字段”，而是 **运行时动画图 + Clip 作者数据 + 场景序列化 + 编辑器 + C#/CLI** 的完整改造。后续按本文 `AE-*` 任务逐项实现、逐项更新状态与证据。

## 0. 阅读方式

1. 先看第 1 节现状，确认哪些能力已经存在、哪些只是运行时数据。
2. 第 2 节冻结范围与成功标准；不得在实现中擅自扩展或砍掉。
3. 第 3–6 节是实现契约；任何字段/语义变更先改本文与 `docs/01-decisions.md`。
4. 第 10 节是唯一任务清单；任务完成必须同时更新状态、测试命令与证据。

## 1. 现状与问题（2026-12-03 核实）

| 能力 | 当前实现 | 缺口 |
|---|---|---|
| Clip 播放/过渡/层/状态机/事件/根运动 | `AnimatorSystem` 已支持；见 `src/scene/animator.cpp`、`include/hbn/scene/components.hpp` | 状态机只按 Clip 索引跳转；层是运行时覆盖层；无参数、无 exit time、无打断 |
| 混合树 | `AnimationBlendTree` 已支持 1D/2D，场景 metadata/Prefab/Inspector 已接 | 只作用于基础层，且与 `AnimationStateMachine` 互斥 |
| 层 | `AnimationLayer` 运行时支持 clipIndex/weight/fade/additive/boneMask | 未序列化；没有每层状态图/参数/过渡 |
| Clip 列表 | `AnimationPlayer.clips` 运行时存在；CLI 可写 | Inspector 不能增删/排序/选择 Clip |
| Clip 作者数据 | `AnimationClip` 能解码 `.ab/.abh`、采样、读事件 hash | 没有可编辑 POD、没有写回、`.ab` 只有 marker hash、没有属性/morph 名称 |
| Humanoid | AnimancerCpp 有 HumanoidClip/Avatar 能力 | `hbn_animation` 采样直接拒绝 Humanoid；无 Avatar 资产/组件 |
| AvatarMask | `AnimationLayer.boneMask` 运行时存在；TimelineCpp 支持 `avatarMask` | 无 `.hbnmask` 资产；Timeline Host `avatarMask()` 返回 nullptr |
| Timeline 中的动画 | `TimelineService` 可加载 `.ab` | 没有自动加载、clip 路径解析、mask 解析 |
| 编辑器 | Inspector 只有 clipIndex/speed/time/fade/sequence；BlendTree samples 为文本 | 无状态图、无 Clip 曲线、无 Mask、无 Controller 资产 |

关键约束：

- D057：继续使用 `AnimationPlayer` + `AnimatorSystem`，不引入 `HobiAnimator`/`PlayableGraph`。
- D058：新配置走 scene envelope metadata，不修改 Parcel 组件 schema。
- D060：动画图不暴露 `PlayableGraph`，只做引擎自有节点/过渡。
- 旧 `AnimationStateMachine`/`AnimationBlendTree`/`AnimationLayer` 是 legacy 路径；新 Graph 模式可在同一实体上覆盖它们，但不得破坏旧场景行为。

## 2. 范围

### 2.1 目标

1. **多层动画图**：每层有独立状态、时间、过渡、每状态 Clip 或 BlendTree。
2. **参数化状态机**：bool/float/trigger，any-state、exit time、normalized sync。
3. **可打断过渡**：任意过渡可被下一次过渡打断，保持当前混合姿态。
4. **Controller 资产**：`.animator.json` 可运行时引用、编译、热重载；同时支持 Apply/Bake 成组件。
5. **Clip 全类型编辑**：BoneLocal TRS、Property、Morph、Humanoid、事件。
6. **Humanoid 双路径**：运行时 Avatar 采样 + 离线 Bake 为 BoneLocal。
7. **AvatarMask 资产**：Animator 层与 Timeline 轨共用。
8. **C#/CLI 参数驱动**：SetBool/SetFloat/SetTrigger/ResetTrigger/状态查询。
9. **编辑器**：Animator Editor、Clip Editor、AvatarMask Editor、预览、Undo/Redo、保存重开。
10. **序列化闭环**：场景、Prefab、deferred、cell、PIE、游戏一致。

### 2.2 非目标

- 不暴露 `anim::PlayableGraph`、`HobiAnimator` 或 Animancer 类型到公共头。
- 不做运行时任意图编辑；编辑器只编辑资产/组件。
- 不做 Unity `.controller`/`.anim`/`.avatar` 格式兼容。
- 不修改 AnimancerCpp `.ab` 二进制格式；引擎侧只增加 `.abh` 容器和 sidecar。
- 不把动画图求值移到 worker；仍是主线程。
- 不把 `AnimationPlayer` 加入通用 `Entity.Get<T>` 的 C# 生成组件；参数走专用 `Animator` API。
- 不做任意 C# 字段零注册反射；属性曲线走 `AnimatablePropertyRegistry`（见 D064）。

### 2.3 成功标准

| 编号 | 标准 | 证据 |
|---|---|---|
| AE-S1 | 3 层角色：base + upper override + additive；每层独立状态图/过渡 | `hbn.animator.graph_layers` |
| AE-S2 | bool/float/trigger、any-state、exit time、sync、任意打断 | `hbn.animator.graph_params` / `graph_interrupt` |
| AE-S3 | 每状态 BlendTree，含参数绑定与 phase 同步 | `hbn.animator.graph_blendtree` |
| AE-S4 | `.animator.json` 运行时引用、热重载、状态按名称保留 | `hbn.animator.controller_asset` |
| AE-S5 | `.ab/.abh` 编辑往返，事件/property/morph 曲线不丢 | `hbn.animation.authoring_all` |
| AE-S6 | Humanoid 有 Avatar 可播放，也可 Bake 为 BoneLocal | `hbn.animation.humanoid` |
| AE-S7 | AvatarMask 只影响指定骨骼，Animator/Timeline 一致 | `hbn.editor.avatar_mask` / `hbn.timeline.avatar_mask` |
| AE-S8 | C#/CLI 参数驱动，事件带 layerIndex | `script.animator.*` / `hbn.cli.animator` |
| AE-S9 | 场景/Prefab/deferred/cell 保存重开一致 | `hbn.scene.animator_roundtrip` |
| AE-S10 | 1000 实体 × 3 层 × BlendTree 仍在 2ms 动画预算内 | `hbn.animator.bench_layers` |

## 3. 架构与模块边界

```text
C# / CLI / Editor
  -> hbn::AnimationGraph API / params
hbn_scene
  -> AnimatorSystem（多层 evaluator）
  -> AnimationGraph / AnimatorController / AnimationLayer（组件/metadata）
  -> AnimatablePropertyRegistry
hbn_animation
  -> AnimationClip 解码/采样
  -> authoring POD（BoneLocal/Property/Morph/Humanoid）
  -> HumanoidAvatar 内部采样
hbn_asset
  -> Controller/Clip/RawFile 加载
hbn_editor
  -> Animator/Clip/Mask 窗口、预览、Undo
```

边界：

- `hbn_animation` 公共头只暴露 `hbn::` POD，不出现 `anim::` 类型。
- `hbn_scene` 不依赖 `hbn_editor`、`hbn_timeline`。
- `hbn_editor` 不直接读写 entt registry 结构；结构变更经 `CommandBuffer`，编辑经 `EditorInspector`/文档模型。
- Controller 资产属于动画配置；不放 `hbn_timeline`。

## 4. 数据模型

### 4.1 AnimationGraph

```cpp
enum class AnimationParameterType : std::uint8_t { Bool, Float, Trigger };

struct AnimationParameter {
    std::string name;
    AnimationParameterType type = AnimationParameterType::Float;
    float defaultValue = 0.0f;
    bool defaultBool = false;
};

struct AnimationGraphState {
    std::string name;
    std::int32_t clipIndex = -1;
    bool useBlendTree = false;
    AnimationBlendMode blendMode = AnimationBlendMode::Linear1D;
    std::int32_t blendParameterX = -1;  // 参数索引
    std::int32_t blendParameterY = -1;
    bool synchronizePhase = true;
    std::vector<AnimationBlendSample> samples;
    float speed = 1.0f;
    bool loop = true;
};

enum class AnimationConditionOp : std::uint8_t {
    Greater, Less, Equals, NotEquals, True, False, Trigger
};

struct AnimationTransitionCondition {
    std::int32_t parameter = -1;
    AnimationConditionOp op = AnimationConditionOp::Greater;
    float threshold = 0.0f;
};

struct AnimationGraphTransition {
    std::int32_t fromState = -1;  // -1 = any state
    std::int32_t toState = 0;
    AnimationStateTrigger trigger = AnimationStateTrigger::End;  // End/Marker
    std::uint64_t marker = 0;
    bool hasExitTime = false;
    float exitTime = 1.0f;
    bool synchronizePhase = false;
    float fadeDuration = 0.0f;
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedDuration;
    std::vector<AnimationTransitionCondition> conditions;
};

struct AnimationGraphLayer {
    std::string name;
    bool additive = false;
    float weight = 1.0f;
    float targetWeight = 1.0f;
    float fadeSpeed = 0.0f;
    std::vector<float> boneMask;

    std::vector<AnimationGraphState> states;
    std::vector<AnimationGraphTransition> transitions;
    std::int32_t defaultState = 0;

    // 运行时字段，不写入场景
    std::int32_t currentState = 0;
    float time = 0.0f;
    // transition 缓存放在 AnimatorSystem 的 SkeletonCache
};

struct AnimationGraph {
    bool enabled = false;
    std::vector<AnimationParameter> parameters;  // 全层共享
    std::vector<AnimationGraphLayer> layers;

    // 运行时字段，不写入场景
    std::vector<float> parameterValues;
    std::vector<std::uint8_t> parameterFlags;
};
```

规则：

- 一个实体最多一个 `AnimationGraph`；`enabled=false` 时走 legacy。
- layer 0 为 base；layer 1..N 为 override/additive。
- 参数全层共享；trigger 被任意层过渡消费后全局消费。
- 每个 layer 的时间、当前状态、过渡独立；`AnimationPlayer.clipIndex/time` 只镜像 layer 0。
- `AnimationEvent` 增加 `std::uint8_t layerIndex`；旧 C# 事件字段保持尾部追加。

### 4.2 Controller 与优先级

```cpp
struct AnimatorController {
    asset::AssetGuid controller{};
    bool enabled = true;
};
```

优先级：

1. `AnimatorController.enabled && controller.valid()`：资产引用生效；
2. 否则实体上的 `AnimationGraph.enabled`（baked）生效；
3. 否则 legacy `AnimationStateMachine` / `AnimationBlendTree` / `AnimationPlayer.layers`。

Controller 加载：

- 按 GUID 从 `AssetService` RawFile 读取；
- 解析 `.animator.json`，解析 Clip GUID/mask/参数/层/状态；
- 编译缓存键 `(guid, assetGeneration)`；
- 失败保留上次编译结果并输出 error；
- 热重载按 state name + layer name 恢复 currentState/time；结构变化时重建并 warning。

### 4.3 求值顺序

```text
参数/条件评估
  -> 每层选择 current state / 触发过渡
  -> 每层求值当前状态：Clip 或 BlendTree
  -> 过渡 crossfade（source/target 继续推进；打断时 source=混合姿态快照）
  -> layer 0 pose
  -> layer 1..N override/additive + boneMask + weight
  -> 根运动（仅 layer 0 当前状态主导 Clip）
  -> IK
  -> 写 joint
  -> morph（按层权重/additive）
  -> 事件（按 layer、按时间稳定排序）
```

### 4.4 过渡与打断语义

- 每帧先评估 any-state 过渡，再评估当前状态过渡；同优先级按数组顺序第一条满足者。
- 所有条件 AND。
- `hasExitTime=true` 时，只有 source normalizedTime >= exitTime 才允许。
- `synchronizePhase=true` 时，目标时间 = source normalizedTime × target duration；BlendTree 使用归一化相位。
- 任意过渡可打断当前过渡：
  - 冻结当前混合 Pose 为 `sourcePose`；
  - 新目标从当前归一化时间开始（若 syncPhase）；
  - 旧过渡的 source 事件不再继续；
  - 根运动只应用一次；
  - trigger 在选中时消费；
  - 打断后的继续状态仍可再次被打断。
- 过渡完成或被打断时必须清理 source 缓存，避免下帧重复采样。
- 每层独立 Interrupt 状态；层间不互相打断。

### 4.5 根运动、事件、morph、IK

- 根运动：layer 0 当前状态的主导 Clip/BlendTree sample；override/additive 层不产生根运动。
- 事件：每层各自的 current/source 事件；`AnimationEvent.layerIndex` 区分；同一帧按 `(layer, time)` 稳定排序。
- Marker 转场：只看当前层当前状态的 marker；打断后旧目标 marker 不再触发。
- Morph：每层按 weight/additive 混合；已有 legacy layer morph 逻辑迁移到 GraphLayer。
- IK：所有层合成后执行一次；IK 不写回 raw pose/根运动。

## 5. 资产格式

### 5.1 `.animator.json`

```json
{
  "version": 1,
  "name": "PlayerController",
  "clips": [
    { "id": "idle", "asset": "guid:0123456789abcdef0123456789abcdef" },
    { "id": "run", "asset": "guid:fedcba9876543210fedcba9876543210" }
  ],
  "parameters": [
    { "name": "speed", "type": "float", "default": 0.0 },
    { "name": "grounded", "type": "bool", "default": true },
    { "name": "jump", "type": "trigger" }
  ],
  "layers": [
    {
      "name": "Base",
      "additive": false,
      "weight": 1.0,
      "states": [
        {
          "name": "locomotion",
          "blendTree": {
            "mode": "Linear1D",
            "parameterX": "speed",
            "synchronizePhase": true,
            "samples": [
              { "clip": "idle", "x": 0.0 },
              { "clip": "run", "x": 1.0 }
            ]
          }
        }
      ],
      "transitions": [],
      "defaultState": "locomotion"
    }
  ]
}
```

约束：

- `version` 当前为 1；新增字段尾部追加，未知字段编辑器保留。
- Clip 使用 GUID；地址可作为编辑器显示，不写入运行时唯一键。
- 参数名在 Controller 内唯一；状态名在层内唯一；层名在 Controller 内唯一。
- 状态引用 Clip 或 BlendTree 二选一；BlendTree sample 的 clip 必须在 `clips` 中存在。
- 过渡的 from/to 使用状态名；编译时转索引。
- 节点位置在 `editor.layout` 下，不参与运行时编译。

### 5.2 `.hbnmask`

```json
{
  "version": 1,
  "name": "UpperBody",
  "boneWeights": [1.0, 1.0, 0.0],
  "bones": [
    { "name": "Hips", "weight": 1.0 },
    { "name": "Spine", "weight": 1.0 },
    { "name": "LeftArm", "weight": 0.0 }
  ]
}
```

- `boneWeights` 用于 `anim::AvatarMask` 直接构造；`bones` 用于编辑器显示/重映射。
- P1 按同一骨架顺序；多角色不同骨架需 per-character mask。

### 5.3 `.avatar.json`

```json
{
  "version": 1,
  "skeleton": "guid:...",
  "hipsHeight": 1.0,
  "bones": [
    { "role": "Hips", "bone": "Hips" },
    { "role": "Head", "bone": "Head" }
  ]
}
```

- 由 `hbn_scene`/`hbn_asset` 解析为 POD，`hbn_animation` 内部构造 `anim::HumanoidAvatar`。
- 缺失映射骨时 Humanoid 采样失败并输出明确错误；编辑器提供 Bake 回退。

### 5.4 Clip sidecar

- `<clip>.events.json`：`{version, events:[{normalizedTime, name}]}`。
- `<clip>.properties.json`：`{version, channels:[{path, attribute, pathName, attributeName}]}`。
- 运行时不依赖 sidecar；编辑器用其显示名称；保存时同步写 `.ab` markers/property hash。

### 5.5 `.ab/.abh` 保存

- `.ab`：直接 `anim::encodeClip`。
- `.abh`：解码 header/payload，编辑后重新构造容器；P1 先写合法未削减容器，后续提供 `Compress` 按钮调用 `hbn_anim_compress_core`。
- 保存前验证：长度、key 时间排序、值有限、四元数归一化、事件时间 [0,1]、boneIndex 有效。
- 原子写入：临时文件 + rename；失败保留原文件。

## 6. Clip Authoring API

新增 `include/hbn/animation/authoring.hpp`（POD，不暴露 anim 类型）：

```cpp
enum class AuthoringWrapMode : std::uint8_t {
    Default, Once, Loop, PingPong, ClampForever
};

struct AuthoringKeyframe {
    float time = 0.0f;
    float value = 0.0f;
    float inSlope = 0.0f;
    float outSlope = 0.0f;
    float inWeight = 1.0f / 3.0f;
    float outWeight = 1.0f / 3.0f;
    std::uint8_t tangentMode = 0;
    std::uint8_t weightedMode = 0;
    bool constant = false;
};

struct AuthoringCurve {
    AuthoringWrapMode preWrap = AuthoringWrapMode::ClampForever;
    AuthoringWrapMode postWrap = AuthoringWrapMode::ClampForever;
    std::vector<AuthoringKeyframe> keys;
};

struct AuthoringBoneChannel {
    std::int32_t boneIndex = -1;
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;
    AuthoringCurve position[3];
    AuthoringCurve rotation[4];
    AuthoringCurve scale[3];
};

struct AuthoringPropertyChannel {
    std::uint64_t path = 0;
    std::uint64_t attribute = 0;
    AuthoringCurve curve;
};

struct AuthoringMorphChannel {
    std::uint32_t morphIndex = 0;
    AuthoringCurve curve;
};

struct AuthoringEvent {
    float normalizedTime = 0.0f;
    std::uint64_t nameHash = 0;
};

struct AuthoringHumanoid {
    std::vector<AuthoringCurve> muscles;   // index = stable MuscleId (95)
    AuthoringCurve rootT[3];
    AuthoringCurve rootQ[4];
    AuthoringCurve leftFootT[3];
    AuthoringCurve rightFootT[3];
    AuthoringCurve leftFootQ[4];
    AuthoringCurve rightFootQ[4];
    AuthoringCurve leftHandT[3];
    AuthoringCurve rightHandT[3];
    AuthoringCurve leftHandQ[4];
    AuthoringCurve rightHandQ[4];
    bool hasRootT = false;
    bool hasRootQ = false;
    bool hasFootT = false;
    bool hasFootQ = false;
    bool hasHandT = false;
    bool hasHandQ = false;
};

struct AuthoringClip {
    bool humanoid = false;
    float length = 0.0f;
    bool looping = false;
    float averageSpeed = 0.0f;
    std::vector<AuthoringBoneChannel> bones;
    std::vector<AuthoringPropertyChannel> properties;
    std::vector<AuthoringMorphChannel> morphs;
    std::vector<AuthoringEvent> events;
    AuthoringHumanoid humanoidData;
};

bool decodeAuthoringClip(std::span<const std::byte> bytes, AuthoringClip& out,
                         bool* wasCompressed = nullptr, std::string* error = nullptr);
bool encodeAuthoringClip(const AuthoringClip& clip, bool compressed,
                         std::vector<std::byte>& out, std::string* error = nullptr);
```

要求：

- `decode/encode` 覆盖 BoneLocal/Humanoid；
- Humanoid 字段使用稳定 muscle 索引；UI 名称由 `MuscleTable` 派生；
- `AnimatorSystem` 仍只消费运行时 `AnimationClip`；authoring 只在编辑器/工具使用；
- 预览用 `sampleAuthoringClip` 或临时 encode/decode；预览姿态不得写回场景。

## 7. 编辑器

### 7.1 Animator Editor

- 层标签页：Base/Upper/Additive；每层独立图。
- 状态图：节点拖动、框选、复制、删除、连线、缩放/平移。
- 节点：Clip/BlendTree/当前预览状态；显示错误标记。
- 参数面板：name/type/default，运行时预览值/trigger 按钮。
- 过渡 Inspector：from/to、End/Marker、any-state、exit time、syncPhase、conditions、duration、fadeMode。
- BlendTree 面板：mode、参数选择、samples 表格、1D 线/2D 散点。
- 层 Inspector：mask、weight、targetWeight、fadeSpeed、additive。
- 工具栏：New/Open/Save/Save As/Revert/Undo/Redo/Validate/Apply/Bake/Reapply。
- 校验：缺失 Clip、空 BlendTree、重复名字、非法参数、不可达状态、非法过渡、缺失 mask。
- Apply/Bake：`AnimatorController` 引用优先；Bake 生成 `AnimationGraph` 快照；Reapply 更新快照。

### 7.2 Clip Editor

- 左：Bones/Properties/Morph/Humanoid/Events 通道树。
- 中：曲线画布；时间 X、值 Y、key、切线、constant。
- 右：key Inspector（time/value/in/out/tangentMode/constant）。
- 底：事件轨；normalizedTime、name、增删拖拽。
- 工具栏：Open/Save/Save As/Revert/Undo/Redo/Preview/Compress。
- 骨骼名：优先选中实体 `SkinBinding.joints`；其次 `.skeleton.json`；否则 `Bone N`。
- Humanoid：Muscle 分组、Avatar 选择、Bake 按钮。
- 预览：选中实体必须有 `SkinBinding`；采样后临时写 joint，关闭恢复；不写场景。
- Undo：key/channel 级命令，不每步复制整个 Clip。

### 7.3 AvatarMask Editor

- 骨骼树、勾选、权重滑条、搜索、Upper/Lower/Left/Right 预设。
- 保存 `.hbnmask`；Apply to Animator Layer / Timeline Track。
- 缺失骨骼 warning；不阻塞保存。

### 7.4 资产浏览器与窗口

- 扫描 `.animator.json`、`.ab`、`.abh`、`.hbnmask`、`.avatar.json`、`.skeleton.json`。
- 双击/右键打开 Animator/Clip/Mask Editor。
- View 菜单/Dock 增加 Animator、Clip、Mask 窗口，布局保存到 `editor-layout.ini`。
- 所有 UI 文案进入 `editor/l10n/zh-Hans.json`。

## 8. C# / CLI

C#：

```csharp
public static class Animator
{
    public static bool SetFloat(Entity entity, string name, float value);
    public static bool SetBool(Entity entity, string name, bool value);
    public static bool SetTrigger(Entity entity, string name);
    public static bool ResetTrigger(Entity entity, string name);
    public static bool TryGetFloat(Entity entity, string name, out float value);
    public static bool TryGetState(Entity entity, int layer, out AnimatorLayerState state);
}
```

- HostApi 尾部追加字段；ABI 版本递增，旧 managed DLL 拒绝加载。
- `AnimationEvent` 增加 `layerIndex`；C# `OnAnimationEvent` 可过滤。
- CLI：`hobi_cli animator set-float/set-bool/trigger/state`，输出 JSON。
- 参数名通过 hash 查找；无实体/无 Graph/无参数返回 false。

## 9. 序列化

scene metadata v8 新增（v7 已被 `TimelinePlayerConfig` 占用；v8 继续兼容读取 v1–v7）：

- `AnimationGraphRecord`：参数、层、每层 states/transitions、每状态 BlendTree、default。
- `AnimatorControllerRecord`：controller GUID、enabled。
- `AnimationLayerRecord`：legacy 层（P1 后续）。
- `AnimationStateMachineRecord`：legacy 状态机（P1 后续）。
- 运行时字段（currentState/time/parameterValues/transition）不写入。

Timeline-only 文件仍可编码为 v7；当场景同时含动画图/Controller 时升级为 v8。

同步：

- `scene_format.*`、`scene_loader.cpp`、`scene_writer.cpp`、`prefab.cpp`；
- `instantiateDeferred`、cell write、`EditorSceneSnapshot`；
- `EditorInspector`、`EditorCommandService`；
- v1–v6 读取兼容；
- Prefab copy/count/remap 包含 Graph/Controller 层数据。

## 10. 任务清单

| 任务 | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| AE-000 | in-progress | 冻结本文契约、示例 JSON、失败 fixture | — | 构建通过 + 文档评审 |
| AE-010 | done | `AnimationGraph`/Layer/Parameter/Transition/Controller 类型 | AE-000 | 头文件契约测试 |
| AE-020 | done | metadata v8 Graph/Layer/Controller + scene/prefab/deferred/cell（Inspector 归 AE-110） | AE-010 | `hbn.scene.animator_roundtrip` |
| AE-030 | done | 多层 graph evaluator；layer 时间/状态/权重/mask | AE-010 | `hbn.animator.graph_layers` |
| AE-040 | done | 参数/条件/any-state/exit time/syncPhase | AE-030 | `hbn.animator.graph_params` |
| AE-050 | done | 每状态 Clip/BlendTree；参数绑定/phase | AE-030 | `hbn.animator.graph_blendtree` |
| AE-060 | done | 可打断过渡、sourcePose、事件/根运动去重 | AE-040/AE-050 | `hbn.animator.graph_interrupt` |
| AE-070 | done | Controller 加载/编译缓存/热重载/优先级 | AE-020/AE-030 | `hbn.animator.controller_asset` |
| AE-080 | done | Clip authoring BoneLocal/Property/Morph；`.ab/.abh` | AE-010 | `hbn.animation.authoring_all` |
| AE-090 | done | Humanoid Avatar/采样/Bake | AE-080 | `hbn.animation.humanoid` |
| AE-100 | done | AnimatablePropertyRegistry（与 Timeline 共用） | AE-010 | `hbn.scene.animatable_properties` |
| AE-110 | done | Animator Editor：图/参数/BlendTree/层/Apply/Bake | AE-030–070 | `hbn.editor.animator_*` |
| AE-120 | done | Clip Editor：曲线/key/事件/Humanoid/预览 | AE-080/090 | `hbn.editor.clip_*` |
| AE-130 | done | AvatarMask Editor + Animator 层 mask | AE-010/AE-100 | `hbn.editor.avatar_mask` |
| AE-140 | done | C#/CLI Animator API、事件 layer ABI | AE-040/AE-070 | `script.animator.*` / CLI |
| AE-150 | done | 预览/资产浏览器/菜单/Dock/l10n | AE-110–130 | UI smoke |
| AE-160 | in-progress | 性能/回归/文档/DoD | 全部 | 门禁通过 |

状态约定：`todo` -> `in-progress` -> `done`；只在实现、测试和证据齐全后改为 `done`。

实现进度（2026-12-03）：

- AE-000：`in-progress`。示例与失败 fixture 位于 `tests/fixtures/animation/`；7 个 JSON
  已做语法校验；文档评审待完成。
- AE-010：`done`。图/参数/过渡/Controller 类型落在
  `include/hbn/scene/components.hpp`；`AnimationEvent.layerIndex` 追加在
  `include/hbn/scene/animator.hpp`；authoring POD 骨架位于
  `include/hbn/animation/authoring.hpp`。契约测试：
  `hbn.animation.authoring clip contract has stable defaults`、
  `hbn.animator.animation graph contract has stable defaults`；命令
  `.\tools\run-tests.ps1 -Agent ae010-anim -Mode anim -Ninja`，66/66 通过。
- AE-020：`done`。scene metadata v8 编码 Graph/Controller；场景、Prefab、deferred、
  cell 与 `SceneLoader::applyMetadata` 均覆盖；Inspector 字段编辑留到 AE-110。测试：
  `scene and prefab round-trip animation graphs and controllers`、
  `scene writer saves one cell with local ids`；CPU lane 全量
  `hbn_scene_tests` 62/62、231264 断言通过。
- AE-030：`done`。`src/scene/animator.cpp` 增加 graph 分支：每层独立
  currentState/time，支持 state loop/speed、layer weight fade、override/additive 与
  boneMask；layer 0 镜像 `AnimationPlayer.clipIndex/time`；启用 graph 时屏蔽 legacy
  state machine/blend tree。测试
  `animator evaluates graph layers with independent time weight and masks`。
- AE-040：`done`。参数默认值初始化；bool/float/trigger 条件 AND；先 any-state 后
  current-state、数组顺序首条命中；hasExitTime、synchronizePhase、trigger 消费；
  transition 后同帧采样目标状态。marker 转场与 crossfade 留给 AE-060。测试
  `animator evaluates graph parameters any state exit time and phase sync`。
- AE-050：`done`。graph state 支持单 Clip 或 BlendTree；`blendParameterX/Y` 绑定
  graph 参数，Linear1D/Directional2D/Cartesian2D 复用既有权重算法；树相位按
  state 时长推进并同步采样；transition 目标为 BlendTree 时按目标树时长 syncPhase。
  测试 `animator evaluates graph state blend trees with parameters`。
- AE-060：`done`。graph 层独立 fade sourcePose，可被新 transition 打断；marker
  transition 与 clip 事件按 `layerIndex` 派发；layer 0 clip 根运动每帧只提取一次并
  剥离 root joint。测试 `animator crossfades and interrupts graph transitions`、
  `animator graph marker transitions report layer events`、
  `animator extracts graph layer zero root motion once`。
- AE-070：`done`。新增 `include/hbn/scene/animator_controller.hpp` 与
  `src/scene/animator_controller.cpp` 解析 `.animator.json`（clips/参数/层/状态/
  BlendTree/过渡/条件）；AnimatorSystem 按 GUID 从 AssetService RawFile 加载，
  bytes hash 热重载，按 entity 复制运行时 graph；Controller 编译成功时优先于 baked
  graph，失败回退 baked。测试
  `animator controller JSON compiles clips parameters layers and transitions`；
  `hbn_animator_tests` 52/52 通过。
- AE-080：`done`。`decodeAuthoringClip`/`encodeAuthoringClip` 实现 BoneLocal TRS、
  Property、Morph（内部保留 path）与事件；支持普通 `.ab` 和 `HBAH` `.abh` 容器；
  Humanoid 曲线留到 AE-090。测试
  `authoring clip round-trips bones properties morphs and events`。
- AE-100：`done`。`include/hbn/scene/animatable_properties.hpp` 与
  `src/scene/animatable_properties.cpp` 已由 Timeline 流实现并被两者共用；测试
  `animatable property registry writes builtins and script values` 通过。
- AE-090：`done`。新增 `hbn::animation::HumanoidAvatar` / `HumanoidAvatarDesc`、
  `.avatar.json` 解析（`hbn.scene.avatar_asset`）、AnimationClip humanoid 采样，
  以及 `bakeHumanoidClip` 稠密 BoneLocal 烘焙；AnimatorSystem 从 `AnimationRig`
  构造 avatar 并传入 sampler。测试
  `humanoid clip samples through an avatar and bakes to bone local`、
  `authoring humanoid clip round-trips root and muscle curves`、
  `animator samples a humanoid clip through an animation rig avatar`、
  `humanoid avatar asset parses mappings and rejects malformed documents` 通过。
  `hbn_animation_tests` 10/10、`hbn_animator_tests` 53/53；`-Mode anim`
  77/77 通过。
- AE-110：`done`。新增 `EditorAnimatorDocument`（参数/层/状态/BlendTree/过渡编辑、
  校验、撤销重做、Apply/Bake）与 `animator_controller` canonical JSON 序列化；
  新增原生 `AnimatorEditorWindow`（参数/层/状态/BlendTree/过渡 Inspector、
  工具栏、Validation），Dock/资产浏览器入口留到 AE-150。测试
  `animator_editor edits validates saves and bakes a graph`、
  `animator_editor rejects dangling references and keeps at least one layer` 通过；
  Controller JSON 往返测试通过。headless 文档测试目标为
  `hbn_editor_animator_document_tests`（CPU lane 可构建，避开 renderer 依赖）。
- AE-120：`done`。新增 `ClipDocument`（Bone/Property/Morph/Humanoid/Event 编辑、
  曲线 key 校验、Undo/Redo、`.ab/.abh` 读写、离线 `previewPose`）与
  `ClipEditorWindow`（通道树、key 表、事件轨、Humanoid/Validation）。测试
  `clip_editor edits validates saves and reloads channels and events`、
  `clip_editor rejects invalid keys and supports humanoid authoring` 通过；
  preview 采样在单元测试中验证。
- AE-130：`done`。新增 `AvatarMaskDocument`（`.hbnmask` 读写、boneWeights/bones
  双写、权重编辑、Upper/Lower/Left/Right 预设、Undo/Redo、校验）与
  `AvatarMaskEditorWindow`（蒙版表、预设、Apply to Animator Layer）。测试
  `avatar_mask_editor edits presets saves and reloads weights`、
  `avatar_mask_editor rejects invalid weights and duplicate names` 通过；编辑器
  headless 测试合计 6/6、132 断言。
- AE-140：`done`。已完成原生 `AnimatorSystem` 参数 API：
  `setParameterFloat/SetBool/SetTrigger/ResetTrigger/TryGetFloat/TryGetBool`，
  controller graph 优先、baked graph 回退；名称查找/类型校验/有限值校验；
  `tryGetLayerState` 返回层 Clip/时间/速度/权重。
- AE-140 C#：HostApi ABI 15，追加 `animatorParameter`、`animatorLayerState`；
  managed `Animator.SetFloat/SetBool/SetTrigger/ResetTrigger/TryGetFloat/TryGetBool/
  TryGetState`，session bindings 接入 `AnimatorSystem`。
  测试 `animator script parameter API sets graph float bool and triggers`、
  `animator script state API reports graph layer state` 通过；
  `hbn.script.*` ABI 契约通过。
- AE-140 CLI：新增 `hobi_cli animator set-float/set-bool/trigger/state`
  （`--entity`、`--name`、`--value`、`--layer`、`--scene`），复用场景 World +
  `AnimatorSystem`，输出 JSON；`hobi_cli` 已在 CPU/full lane 完整链接。
  新增 `hbn.cli.animator`（float/bool/trigger/state、错误路径，以及保存场景后
  经 `--project/--scene` 重新打开的 file-backed 用例），并通过 `hbn.cli.smoke` 回归。
- AE-150：`done`。编辑器壳已创建 Animator/Clip/AvatarMask 三个窗口，
  Tools 菜单入口、DockBuilder 默认布局、选中实体到 Animator 预览目标同步已接入；
  菜单文案加入 `editor/l10n/zh-Hans.json`。资产浏览器已增加 Animator/Clip/
  AvatarMask 工具栏按钮，并按 `.animator.json`/`.ab`/`.abh`/`.hbnmask` 提供
  双击与右键打开；View 菜单增加 Animator/Clip/Avatar Mask 显隐开关；选中
  `.animator.json` 时资产栏显示参数/层/Clip 数量与解析错误。
  Clip Editor 增加 Preview 开关与时间滑杆，通过 `SkinBinding`
  构建临时 skeleton，采样后直接写 joint `LocalTransform`，关闭/切实体时恢复原值，
  不写场景。新增 `scene::buildEntityAvatar`，Humanoid Clip 预览会从实体
  `AnimationRig` 构建 avatar 后采样；三个窗口的工具栏/标签/主要按钮已接入 `tr()`
  并补齐 `zh-Hans` 文案；窗口标题使用稳定 `###id` 并通过 `trId` 本地化，Dock 名称
  同步。资产浏览器已补类型缩略图（Animator/Clip/AvatarMask/Timeline/Texture/
  VFX/Prefab 色块+类型字母）；新增 `hbn.editor.animator_editor_smoke`、
  `hbn.editor.clip_editor_smoke`、`hbn.editor.avatar_mask_editor_smoke` 截图冒烟。
- AE-160：`in-progress`。已同步 `docs/40` 的 AE-140 ABI/API 实现状态；
  `-Mode anim` 80/80 通过；新增 `hbn.animator.bench_layers`（1000 实体 × 8
  骨骼 × 3 层 BlendTree，Release 10ms 回归阈值）；本机 p10 为 5.15–8.62ms，
  **AE-S10 的 2ms 目标尚未达成**，仍需优化热路径。全量回归仍待跑。

## 11. 测试与验收命令

```powershell
.\tools\run-tests.ps1 -Agent alice -Mode anim
.\tools\run-tests.ps1 -Agent alice -Mode data
.\tools\run-tests.ps1 -Agent bob -Mode editor
.\tools\run-tests.ps1 -Agent bob -Mode cli -Filter "^hbn\.cli\.animator$"
.\tools\run-tests.ps1 -Agent bob -Mode editor `
  -Filter "^hbn\.editor\.(animator|clip|avatar_mask)_editor_smoke$"
```

必须包含：

- 多层 override/additive/mask/weight；
- 参数/条件/any-state/exit time/sync；
- 打断链、sourcePose、事件/根运动去重；
- Controller 热重载/状态保留/优先级；
- `.ab/.abh`、事件/property/morph、Humanoid、Bake；
- 场景/Prefab/deferred/cell；
- AvatarMask；
- C#/CLI 参数；
- 1000 实体 ×3 层性能。

## 12. 风险与 DoD

风险：

- 多层 Graph 重写 `AnimatorSystem`，必须保留现有 44 条 animator 测试；
- 打断语义复杂，先写语义测试再写实现；
- Humanoid Avatar 是最长尾，缺 Avatar 时降级 Bake；
- Clip Undo 不能整 Clip 快照，必须 key/channel 命令；
- `.abh` 重新压缩需单独验收误差；
- Controller 与 baked 双来源必须按优先级明确，不允许隐式覆盖。

DoD：

1. 代码编译通过（Windows 至少）；
2. 新增/修改逻辑有单测或契约测试；
3. 无新增警告；相关 ctest 通过；
4. 不破坏模块禁用矩阵与 `hbn_min`；
5. 更新本文、`docs/07`、`docs/10`、`docs/22`、`docs/24`、`docs/40`；
6. 不新增未记录依赖；C# ABI 变更同步 `docs/40` 与 managed 契约测试。
