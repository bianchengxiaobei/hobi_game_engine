# 38 C# 输入、场景与运行时服务

## 0. 状态与范围

- 状态：实施中（2026-12-04）；TIME-001、Input 2.0 原生运行时/CLI、C# 动作/原始输入/
  捕获查询（ABI v12）以及 Scene 请求/状态、session 与编辑器 PIE 替换/卸载（scene 字段
  ABI v13，当前 host ABI v20）已完成；Input/Scene 运行时绑定契约与 CLI 文档已落地，
  RT-001b 已补齐编辑器 PIE 的 nav 脚本绑定。
- 目标：让 C# 脚本具备通用游戏循环所需输入、场景切换、时间控制和运行时服务绑定。
- 非目标：网络同步、输入回放/录像、复杂 UI 文本输入、完整存档系统（存档见 `docs/41`）。

## 1. 现状

- `InputService` 保留 `InputSnapshot`（`move/jump/fire`/`frame`），并已提供动作资产、
  任意动作/原始鼠标键盘手柄、UI 捕获与焦点查询（`include/hbn/input/input.hpp`）。
- C# `Input` 同时保留 legacy 快照并提供 `TryGetAction`/`GetAxis*`/`GetButton*`、
  鼠标/键盘/手柄和 UI 捕获查询（`managed/Hobi.Scripting/Input.cs`，host ABI v12）。
- `Time` 已有 `DeltaTime/UnscaledDeltaTime/Elapsed/Frame`（`managed/Hobi.Scripting/Time.cs`），
  并已提供脚本可见的 `TimeScale`/`Paused`；引擎全局暂停接线后置。
- `Scene` 托管 API 已提供 `Load/Reload/Unload`、`CurrentPath/IsLoaded/IsLoading/LastError`；
  普通 `hobi_new_game --scene`、`--scene-runtime`、`hobi_cli run` 走 session 请求队列，
  编辑器 PIE 走 `EditorPieSession` 的请求队列；两者均在帧边界替换/卸载。
- `hbn_session` 维护单场景请求队列；`RuntimeSystems::replaceScene/unloadScene` 在脚本帧后
  执行，失败保留旧场景并写入 `Scene.LastError`。直接 `RuntimeSession::loadScene` 仍保留
  初始加载的一次性语义。编辑器 PIE 从 `EditorPieConfig.scene` 初始化 `CurrentPath`，
  并在 `stop()` 时清空外部 `ScriptService` 的场景回调。
- UI 捕获状态由 `InputService`/`UiService` 读取，C# 已暴露 `UiCaptures*`/
  `PointerOverUi`/`Focused`。

## 2. 输入 API

实现状态（2026-12-04）：`InputService` 的原生动作资产、手柄/原始输入、注入、重绑定、
持久化和 CLI/会话接线已完成（见 `docs/42`）；C# 已保留 legacy `InputSnapshot` 并通过
host ABI v12 `inputQuery` 提供通用动作/原始输入/UI 捕获（IN2-032/033）。

### 2.1 保留现有 API

```csharp
public static class Input
{
    public static bool Available { get; }
    public static ulong Frame { get; }
    public static Vector2 Move { get; }
    public static bool JumpPressed { get; }
    public static bool JumpHeld { get; }
    public static bool JumpReleased { get; }
    public static bool FirePressed { get; }
    public static bool FireHeld { get; }
    public static bool FireReleased { get; }
}
```

现有语义不变，避免破坏已有脚本；新 API 只追加。

### 2.2 动作 API

```csharp
public readonly struct InputActionState
{
    public bool Pressed { get; }
    public bool Held { get; }
    public bool Released { get; }
    public float Value { get; }      // 按钮为 0/1；轴为 -1..1
    public Vector2 Axis { get; }     // 2D 动作
}

public static class Input
{
    public static bool TryGetAction(string action, out InputActionState state);
    public static float GetAxis(string action);
    public static Vector2 GetAxis2D(string action);
    public static bool GetButton(string action);
    public static bool GetButtonDown(string action);
    public static bool GetButtonUp(string action);
}
```

- P2 默认动作：

| 动作 | 类型 | 默认绑定 |
|---|---|---|
| `Move` | 2D 轴 | WASD / 左摇杆 |
| `Jump` | 按钮 | Space / 南键 |
| `Fire` | 按钮 | 鼠标左键 / 右扳机 |
| `Cancel` | 按钮 | Escape / 东键 |
| `Pause` | 按钮 | Escape / Start |
| `Submit` | 按钮 | Enter / 南键 |

- 动作名大小写敏感；未知动作返回 false/0，不抛异常。
- 动作映射后续可从项目配置加载（P5），P2 先用内建表；C# 不直接改映射。
- 动作查询基于当前帧快照；同一帧多次调用结果一致。

### 2.3 原始输入

```csharp
public enum KeyCode { ... }          // 与 UiKey/insys 映射一致的稳定枚举
public enum MouseButton { Left, Right, Middle, X1, X2 }
public enum GamepadAxis { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger }
public enum GamepadButton { South, East, West, North, LeftBumper, RightBumper,
    Back, Start, LeftStick, RightStick, DPadUp, DPadDown, DPadLeft, DPadRight }

public static class Input
{
    public static Vector2 MousePosition { get; }
    public static Vector2 MouseDelta { get; }
    public static float MouseWheel { get; }
    public static bool GetMouseButton(MouseButton button);
    public static bool GetMouseButtonDown(MouseButton button);
    public static bool GetMouseButtonUp(MouseButton button);
    public static bool GetKey(KeyCode key);
    public static bool GetKeyDown(KeyCode key);
    public static bool GetKeyUp(KeyCode key);
    public static float GetGamepadAxis(GamepadAxis axis);
    public static bool GetGamepadButton(GamepadButton button);
    public static bool GetGamepadButtonDown(GamepadButton button);
    public static bool GetGamepadButtonUp(GamepadButton button);
    public static bool UiCapturesPointer { get; }
    public static bool UiCapturesKeyboard { get; }
    public static bool UiCapturesText { get; }
    public static bool PointerOverUi { get; }
    public static bool Focused { get; }
}
```

- `KeyCode` 枚举值是稳定整数，新增值只能追加；文档注明与 `UiKey` 的映射。
- `MouseWheel` 是当帧滚轮增量；无鼠标设备时为 0。
- 手柄不存在时所有手柄查询返回 0/false；不报错。
- `UiCaptures*`/`PointerOverUi`/`Focused` 直接读 `InputService`/`UiService` 的当前状态，
  供脚本决定是否处理游戏输入；输入服务本身已在 UI 捕获时清空 Move/Jump/Fire。
- 文本输入不通过 `Input` 暴露；由 UI 表单/RmlUi 处理。

### 2.4 输入采样与 FixedUpdate

- 输入在 `BeginFrame` 采样一次；`Update`/`LateUpdate` 使用同一快照。
- 物理固定步在 `FixedUpdate` 使用当帧快照；脚本 API 不额外提供 `FixedUpdate`，
  避免与现有 `ScriptBehaviour` 生命周期冲突；P2 仅在文档说明。
- 测试注入沿用 `InputService::injectKey`，并新增原生测试辅助：
  `injectMouse`/`injectAction`（仅测试/CLI，不暴露给脚本）。

## 3. 场景 API

```csharp
public static class Scene
{
    public static string? CurrentPath { get; }
    public static bool IsLoaded { get; }
    public static bool IsLoading { get; }
    public static string LastError { get; }
    public static bool Load(string path);
    public static bool Reload();
    public static bool Unload();
}
```

语义：

- `Load(path)` 请求把当前场景替换为 `path`；返回 `true` 表示请求已接受，不表示已完成。
  实际加载在脚本帧结束后、`EndFrame` 前的主线程安全点执行。
- `IsLoading` 在请求接受到加载完成之间为 true；同一时间只允许一个请求。
- 加载失败：`IsLoaded` 保持旧场景，`LastError` 写入原因；不崩溃、不销毁旧场景。
- 加载成功：旧场景实体销毁（脚本 `OnDestroy` 调用），新场景实例化并 flush。
- `Reload()` 重载 `CurrentPath`；`Unload()` 清空场景并保持空 World。
- 场景路径走项目/资产根解析，不使用绝对路径；绝对路径拒绝并报错。
- 脚本在 `OnUpdate` 中调用 `Load` 后，不应在本帧继续访问即将销毁的实体；
  `Exists()` 在加载完成前仍为 true，加载完成后变 false。

实现要点：

- `ScriptService` 提供 `setSceneRequestCallback`/`setSceneStatusCallback`；`Load` 只入队，
  `hbn_session` 在脚本帧后执行替换/卸载并回填状态。旧 `setSceneLoadCallback` 保留给
  直接宿主/兼容测试。
- `hbn_session::RuntimeSystems` 提供 `replaceScene`/`unloadScene`；`RuntimeSession`
  维护单请求队列与 `currentPath/loaded/loading/lastError`。
- `EditorPieSession` 在 `attachWithScripts` 后向外部 `ScriptService` 安装同一对
  request/status 回调；`initializeScripts`/`step` 在脚本执行后处理队列，调用
  `RuntimeSystems::replaceScene/unloadScene`，`stop()` 清空回调防止悬垂。宿主/测试也可用
  `requestSceneLoad/Reload/Unload` 与 `sceneLoaded()` 访问同一队列。
- 场景替换在帧边界执行；失败保留旧场景并写入 `Scene.LastError`。

## 4. 时间 API

```csharp
public static class Time
{
    public static float DeltaTime { get; }
    public static float UnscaledDeltaTime { get; }
    public static double Elapsed { get; }
    public static ulong Frame { get; }
    public static float TimeScale { get; set; }
    public static bool Paused { get; set; }
}
```

- `TimeScale` 影响 `DeltaTime`，不影响 `UnscaledDeltaTime`/`Elapsed`/`Frame`。
- `Paused` 时脚本 `OnUpdate` 仍被调用，但 `DeltaTime` 为 0；物理/动画是否暂停由各自
  system 读取同一时间源决定。P2 先只提供脚本可见值，引擎全局暂停接线在 P2 末期。
- `TimeScale` 范围 `[0, 100]`；非法值 clamp 并 warning。

## 5. 运行时绑定矩阵

P0/BASE-001 要求所有入口一致：

| 服务 | hobi_new_game | hobi_cli run / hbn_session | editor PIE | 无模块时 |
|---|---|---|---|---|
| Scene Load/Reload/Unload | 必须 | 必须 | 必须 | 返回 false |
| Input 动作/原始输入 | 必须 | 有窗口时 | 必须 | 返回 false/0 |
| UI capture 状态 | 有 UI 时 | 有 UI 时 | 有 UI 时 | false |
| Nav/BehaviorTree | 有模块时 | 有模块时 | 有模块时 | 组件回退 |
| Physics/2D/Character | 已有 | 需要补齐 | 已有 | false |

`ScriptRuntimeBindings`（BASE-001）负责注册；每个运行时只传自己的服务指针，
不把 `AudioService`、`UiService` 等类型塞进 `hbn_script_csharp` 的公共头。

## 6. 测试计划

| 测试 | 类型 | 内容 |
|---|---|---|
| `script.input.query` | 单测（已完成） | 动作 Pressed/Held/Released、鼠标/键盘/手柄、未知动作降级 |
| `script.input.snapshot` | 单测（已完成） | legacy Move/Jump/Fire 快照兼容 |
| `script.input.ui_capture` | 单测（已完成） | UI 捕获/焦点/指针悬停状态可读 |
| `script.scene.request` | 单测（已完成） | Load/Reload/Unload 请求转发、状态读取、旧回调兼容 |
| `script.scene.session` | 集成（已完成） | session 请求在帧后执行、失败保留旧场景；11 断言 |
| `script.runtime_bindings` | 集成（已完成） | 输入查询与场景 request/status 安装/清空、Debug Draw、宿主回调保留；50 断言 |
| `script.scene.editor_pie` | 集成（已完成） | PIE 帧后请求、CurrentPath、失败保留旧场景、Unload；16 断言 |
| `script.scene.replace` | 集成（待补） | 旧场景销毁、新场景实例化、脚本 OnDestroy |
| `script.time.scale` | 单测（已完成） | TimeScale/Paused 对 DeltaTime/UnscaledDeltaTime 的影响 |
| `hbn.integration.game_loop` | 集成 | 3 帧 headless 不回归 |
| `game_scene_runtime` | 集成 | 场景运行时 + 脚本 + 截图/报告 |

输入测试优先用 `InputService::injectKey`/`dispatchInputFrame`，不依赖真实窗口；
场景测试用临时 `.hbnscene` 或内存 `SceneData`。

## 7. 任务清单

> `INP-001..INP-004` 的输入资产、手柄/原始输入、重绑定、CLI 与编辑器范围统一由
> `docs/42-input-system-v2.md` 管理；本节保留 C# API 侧验收与编号映射。

- [x] INP-001 扩展 `InputSnapshot`/`InputService`：原始输入、动作状态、UI 捕获状态
  （Input 2.0 原生部分已完成）。
- [x] INP-002 扩展 host ABI 输入回调：v12 追加 `inputQuery`（动作/鼠标/键盘/手柄/捕获）。
- [x] INP-003 托管 `Input` API + `KeyCode`/`MouseButton`/`Gamepad*` 枚举。
- [x] INP-004 输入查询单测：`hbn.script.script input query api exposes actions and raw devices`。
- [x] SCENE-001 `ScriptService` 场景请求/状态回调（`sceneRequest`/`sceneStatus`，旧
  `setSceneLoadCallback` 保持兼容）。
- [x] SCENE-002 `hbn_session` 实现 Load/Reload/Unload 帧边界队列与替换/卸载；
  `script.scene.request` 26 断言、session 失败保留旧场景 11 断言通过。
- [x] SCENE-003 game/editor PIE 接入同一场景服务；`EditorPieSession` 使用
  `RuntimeSystems::replaceScene/unloadScene` 与帧后请求队列；PIE 场景定向测试 16 断言通过。
- [x] SCENE-004 `Scene` 托管 API（CurrentPath/IsLoaded/IsLoading/LastError/
  Load/Reload/Unload）。
- [x] TIME-001 `TimeScale/Paused` 托管属性（脚本可见时间缩放；`script.time.scale` 已通过；
  引擎全局暂停接线后置）。
- [x] RT-001 BASE-001 绑定矩阵落地 + 契约测试。
  当前状态：`ScriptRuntimeBindings` 已包含 `inputQuery`/`sceneRequest`/`sceneStatus`，
  `makeScriptRuntimeBindings` 统一构造，`hbn_session` 与编辑器 PIE 共用
  `applyInputAndScene`；契约测试 50 断言覆盖安装/清空、输入动作、场景请求、Debug Draw 与宿主回调保留。
- [x] RT-001b 编辑器 PIE 完整宿主服务迁移到 `ScriptRuntimeBindings`（audio、physics、
  nav、UI、video 等），保留现有 PIE 生命周期语义。debug/video/physics/physics2D/joint/
  ragdoll/vehicle/character 已由编辑器 host bindings 安装；audio/animator/UI 由
  `applyServices` 安装并在 stop 清理；nav 由 EditorPieConfig 传入并安装到脚本绑定。
- [x] RT-002 更新 `docs/09`、`docs/21`、`docs/32`（CLI 运行时）；补充 Input/Scene/Time
  运行时语义、失败保留旧场景与定向测试状态。

## 8. 验收标准

- C# 能读取 `Move` 动作、鼠标位置、WASD/空格、手柄（有设备时）；未知动作/设备返回安全值。
- UI 捕获时游戏输入被阻断，脚本可读取捕获状态。
- C# 能在脚本中请求场景切换；旧场景销毁、新场景加载、失败保留旧场景。
- `TimeScale`/`Paused` 对 `DeltaTime` 生效，`UnscaledDeltaTime` 不受影响。
- game/session/editor PIE 使用同一绑定实现，行为一致。
- 无 Input/UI/Nav 模块的构建仍能编译，服务缺失返回 false。

## 9. 后续

- 项目级输入动作资产（JSON/`.insys.json` + `.insysb`）、重绑定、原始输入、CLI 与编辑器
  由 `docs/42-input-system-v2.md`（Input 2.0）统一规划并提前实施，取代本条原 P5 范围；
  本文的动作查询/原始输入 C# API 仍按该文档的 ABI/测试契约落地。
- 输入回放/录像、网络输入同步：非本规划目标。
- 分帧场景加载/进度条、Addressables 式异步资产：大世界阶段再做。
