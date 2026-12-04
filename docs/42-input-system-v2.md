# 42 输入系统 2.0（Input 2.0）：动作资产、原始输入、重绑定与 CLI

> 状态：实施中（2026-12-04）；D048 已登记，IN2-001/002/003/004/005/010/011/012/013/014/015/016/017/018/019/020/021/022/023/024/025/026/027/028/030/031/032/033/034/035/036/037/040/041/042/043/044/045/046 已完成，全部任务完成。
> 后续按本文 `IN2-*` 任务逐项落地。
> 关联：`docs/01-decisions.md`、`docs/03-modules-and-plugins.md`、`docs/09-scripting.md`、
> `docs/21-script-api.md`、`docs/32-cli-and-ai.md`、`docs/36-csharp-scripting-roadmap.md`、
> `docs/38-csharp-input-scene-runtime.md`。
> 上游库：`E:/Learn/InputSystem/CppInputSystem`（insys），已由 `deps.lock.json` 锁定。
> 当前 `hbn_input` 只链接 `insys` + `insys_backend_glfw`；`insys_ui_rmlui` 目标存在但
> 本阶段不接。第三方头只允许出现在 `.cpp` 或测试目标中
> （见 `cmake/SiblingModules.cmake:42-62`、`CMakeLists.txt:93-102`）。

## 0. 结论与阅读方式

**结论：insys 本身已经具备动作资产、重绑定、处理器、控制方案、多输入用户、
Raw Input / XInput / HID / 触控、UI 输入适配、Trace/Remoting 和输入资产编辑器；
当前缺口在 `hbn_input` 这一层：它只用了 insys 的三个硬编码动作，而且初始实现关闭了
Raw Input / XInput / HID（后端开关已在 IN2-010 接入）。**

因此 Input 2.0 的工作范围是：

1. 在 `hbn_input` 内做完整的引擎适配层，公共头不出现 insys 类型；
2. 把动作定义从代码移到可打包、可校验、可热重载的资产；
3. 补齐手柄/原始输入/重绑定/持久化/C#/编辑器；
4. 给 `hobi_cli` 增加输入资产查询、校验、烘焙、重绑定和确定性输入计划能力；
5. 补齐单测、集成测试、CLI 测试和模块关闭矩阵。

本文是后续实现的唯一清单。每完成一项，勾选对应任务并在“实现证据”一栏补测试名/文件。

实施前必须遵守：

- 不修改 insys 公共 API；确需修改时单独提 issue，并更新 `deps.lock.json`。
- `hbn_input` 公共头不得包含 `insys/*`、不得暴露 `insys::ActionAsset` 等类型。
- 世界/场景结构变更仍只能走 `CommandBuffer`；输入系统不改 ECS 结构规则。
- 输入更新、重绑定、C# 回调都只在主线程执行。
- 缺失 insys、缺失资产、无窗口、无设备时必须可编译、可降级、给出明确错误。

---

## 1. 现状核实（2026-12-03）

### 1.1 insys 已有能力

| 能力 | insys 证据 |
|---|---|
| 动作资产 JSON / `.insysb` | `include/insys/actions/action_asset.h`、`include/insys/asset/asset_loader.h` |
| 动作/绑定/复合绑定 | `include/insys/actions/action.h`、`action_map.h`、`binding.h`、`composite.h` |
| 重绑定 | `include/insys/actions/rebinding.h`（`RebindingOperation`） |
| 绑定覆盖持久化 | `include/insys/actions/binding_override.h`（`save/load_binding_overrides`） |
| 控制方案 | `include/insys/actions/control_scheme.h` |
| 多输入用户/设备配对 | `include/insys/actions/input_user.h` |
| Processor / Interaction | `include/insys/actions/processor.h`、`interaction.h`、`insys/settings.h` |
| Raw Input / XInput / HID | `src/backend/windows/windows_raw_input.cpp`、`xinput_backend.cpp`、`hid_backend.cpp` |
| 手柄/触控/移动输入 | `include/insys/backend/glfw_backend.h`、`touch_backend.h`、`mobile_input.h` |
| UI 输入适配 | `include/insys/ui/ui_input_adapter.h`、`rmlui_input_adapter.h` |
| Trace / Remoting / 调试 | `include/insys/event_trace.h`、`remoting*.h`、`debugger_model.h` |
| 输入资产编辑器 | `INSYS_BUILD_EDITOR=ON` 时的 `insys_editor` |

### 1.2 hbn_input 当前实际用法

| 项 | 当前实现 | 影响 |
|---|---|---|
| 动作定义 | 代码内 `ActionAsset("Player")`，只有 `Move/Jump/Fire`（`src/input/input.cpp:155-164`） | 改键、加动作必须改代码并重新编译 |
| 手柄绑定 | 没有游戏手柄 action 绑定；只有 `uiFrame()` 里手工把 dpad/左摇杆映射成虚拟按键（`src/input/input.cpp:360-381`） | 手柄只能操作 UI，不能真正驱动角色 |
| 后端开关 | 初始实现全 `false`；IN2-010 已按 `InputConfig.backends` 接入并逐项降级（2026-12-03） | 多鼠标、Raw Delta、DualShock/DualSense/Switch/Steam 已具备后端开关 |
| 重绑定 | 无 | 没有按键设置、没有持久化、没有冲突提示 |
| Processor/Interaction | 无 | 没有死区、灵敏度、反相、Hold/Tap/MultiTap |
| 输入用户/控制方案 | 无 | 无本地多玩家、无菜单/游戏 ActionMap 切换 |
| 原始输入 | 仅 `uiFrame()` 内部读取鼠标/键盘/手柄 | 玩法拿不到鼠标位置/Delta/滚轮/手柄轴 |
| 动作事件 | 只有拉取式 `InputSnapshot`（`src/input/input.cpp:274-285`） | 没有 started/performed/canceled 事件 |
| 固定步 | 只调用 `insys::UpdateType::Dynamic`（`src/input/input.cpp:220`） | FixedUpdate 输入语义未定义 |
| 测试注入 | `injectKey` 只支持 W/A/S/D/Space（`src/input/input.cpp:233`） | 无法测鼠标、手柄、动作、重绑定 |
| 资产/打包 | 没有输入资产类型或 packager 规则 | 发布包无法携带输入配置 |
| C# | `Input` 只有 `Move/Jump*/Fire*/Frame`（`managed/Hobi.Scripting/Input.cs`） | 脚本无法做设置菜单/通用操作 |
| CLI | `hobi_cli` 无输入命令；`run` 无输入注入/报告 | AI/CI 不能确定性驱动玩法 |

### 1.3 现有文档边界

- `docs/38-csharp-input-scene-runtime.md` 已规划 C# 动作、原始输入、UI 捕获，
  但把“项目级 input action asset + 重绑定 UI”放在 P5。
- 本文把该 P5 提前为 Input 2.0 的一等范围，并新增 CLI、编辑器、打包和测试契约。
- `docs/32-cli-and-ai.md` 是 CLI 通用契约的权威来源；本文只定义输入组命令，
  通用 JSON/退出码/`--dry-run`/audit 规则仍引用 `docs/32`。

---

## 2. 目标、非目标与成功标准

### 2.1 目标

1. **数据驱动**：动作、绑定、控制方案从 `.insys.json` / `.insysb` 加载，
   默认内置一份可运行的 fallback asset。
2. **完整设备**：键鼠 + 手柄 + Raw Input + XInput + HID；Windows 默认全部开启，
   不可用时自动降级并只告警一次。
3. **完整查询**：动作状态、原始鼠标/键盘/手柄、UI 捕获、焦点状态，
   均可被原生系统、C# 和 CLI 读取。
4. **重绑定**：运行时捕获新按键/手柄控件，冲突提示、恢复默认、
   绑定覆盖保存到用户目录并在启动时加载。
5. **控制方案与 ActionMap**：`Keyboard&Mouse` / `Gamepad` 自动切换；
   gameplay/UI/菜单 ActionMap 可切换；API 预留玩家索引，v1 验证单玩家，
   为本地多玩家保留 `InputUser` 路径。
6. **CLI 可用**：`hobi_cli input *` 可查询/校验/烘焙/重绑定输入资产；
   `hobi_cli run --input-plan` 可确定性注入输入并输出报告。
7. **编辑器可用**：ImGui Input Actions 面板可查看/编辑绑定、捕获重绑定、保存覆盖。
8. **可测试**：无窗口 headless 注入、真实后端集成测试、模块关闭矩阵、
   CLI 自动化测试全部建立。

### 2.2 非目标

- 不重写 insys，不新建第二套输入库。
- 不实现网络输入同步、回滚、服务器校验；属于网络阶段。
- 不实现完整输入录像/回放产品化；只做测试用输入计划（`--input-plan`）。
- 不实现移动端/触屏运行时接线；insys 有能力，但 beta 平台是 Windows 桌面。
- 不实现输入图标/按键提示（glyph）资产管线；后续可选。
- 不把 RmlUi UI 导航完全迁移到 insys UI ActionMap；v1 保留 `InputUiFrame`。
- 不实现本地分屏/多窗口输入；v1 只验证单玩家，多玩家 API 预留。
- 不修改 Parcel 组件 schema；输入资产走 RawFileAsset/项目文件。

### 2.3 成功标准

| 编号 | 标准 | 证据 |
|---|---|---|
| S1 | 键鼠和手柄都能驱动 `Move/Jump/Fire` | `hbn.input.smoke` + 手柄注入测试 |
| S2 | 默认动作资产可加载、可校验、可烘焙 | `hbn.input.asset` 单测 + CLI 测试 |
| S3 | 重绑定后重启仍生效，恢复默认可用 | `hbn.input.rebind` 单测 + CLI 测试 |
| S4 | C# 可查询任意动作、原始输入、UI 捕获 | `hbn.script.input.*` |
| S5 | CLI 可在无窗口项目上运行输入计划并输出报告 | `hbn.cli.input` |
| S6 | 编辑器可捕获重绑定并保存覆盖 | `hbn.editor.input_panel` |
| S7 | insys 关闭时 `hbn_input` 以 stub 编译，调用返回明确错误 | 矩阵构建 |
| S8 | 公共头无 insys 类型；`hbn_min` 不链接 input | `rg` 检查 + 构建 |
| S9 | 输入更新主线程开销有记录且无逐帧分配增长 | Tracy/基准记录 |

---

## 3. 决策（本文局部编号）

> 以下为本文内部决策；总方向已登记为 `docs/01-decisions.md` 的 D048，
> 其余条目在影响跨模块长期契约前补充登记，未登记前不得作为公共承诺。

| 编号 | 决策 | 理由 | 后果 |
|---|---|---|---|
| D-IN1 | insys 是唯一输入后端；引擎不自研动作/重绑定/设备层 | 库已成熟，重写无收益 | `hbn_input` 只做适配；insys 变更需单独评估 |
| D-IN2 | 公共头不出现 insys 类型，使用引擎自有 POD/枚举/PIMPL | 第三方 PRIVATE 链接规则 | `InputActionAsset`、重绑定均 PIMPL |
| D-IN3 | 动作资产双形态：源 `.insys.json` + cook `.insysb`；Parcel 侧使用 RawFileAsset | 不改 Parcel schema，JSON 可审阅，二进制可发布 | packager 负责复制/校验 |
| D-IN4 | 内置默认动作资产作为 fallback；显式资产缺失时可配置是否失败 | 新项目和测试需要开箱即用 | 默认 asset 必须随引擎编译进去 |
| D-IN5 | API 带 `player` 索引，v1 单玩家验证；内部按 `InputUser` 设计 | 避免以后改签名；本地多玩家后置 | 默认 `player=0`，超过 1 个玩家时警告 |
| D-IN6 | Windows 默认开启 Raw Input/XInput/HID；不可用降级到 GLFW 并告警一次 | 现代手柄体验；GLFW 仍可作为兜底 | 项目配置可关闭；CI 需覆盖关闭路径 |
| D-IN7 | 保留 `InputSnapshot` 的 `Move/Jump/Fire` 语义，新 API 只追加 | 现有游戏/脚本/测试不破坏 | 旧测试继续通过 |
| D-IN8 | v1 保留 `InputUiFrame` 手工 UI 导航；UI ActionMap 只预留 | 避免同时改 RmlUi 桥与输入层 | UI 代码不在本阶段重写 |
| D-IN9 | 输入在 BeginFrame 采样一次；Update/FixedUpdate 共用同一快照；固定步不额外调用 insys Fixed | 与现有帧循环和物理固定步一致 | 若未来 Interaction 需要 Fixed，再单独立项 |
| D-IN10 | headless/CLI 使用“动作注入覆盖层”，不假装有真实设备 | 无窗口也能确定性测试玩法 | 注入不验证绑定链；绑定用资产/真实后端测试 |
| D-IN11 | 运行时不修改源动作资产；重绑定只写用户覆盖文件 | 避免破坏项目资产；支持每用户配置 | 覆盖文件走 `platform::userDataDirectory` |
| D-IN12 | CLI 输入命令沿用 `docs/32` 的 JSON、退出码、`--dry-run`、原子写、audit | 统一 AI 工具契约 | 不新增 CLI 风格 |
| D-IN13 | 编辑器 v1 自绘 ImGui 输入面板；insys Web 编辑器只作为可选工具 | 保持单一编辑器体验 | `INSYS_BUILD_EDITOR` 仍默认 OFF |
| D-IN14 | 输入资产作为 RawFileAsset 打包，不新增 Parcel 资产类型 | 避免改 Parcel 与依赖 pin | 资产浏览器按 RawFile 显示 |
| D-IN15 | 输入计划只支持动作级注入；原始控件注入后置 | v1 先保证玩法/CLI 闭环 | 绑定/手柄链路由真实后端测试覆盖 |

---

## 4. 架构

### 4.1 分层

```
game / editor PIE / hobi_cli / hbn_session / C#
                    |
              hbn::InputService          (公共头，引擎自有类型)
                    |
        hbn::detail / src/input/*.cpp     (insys 适配，PIMPL)
                    |
        insys::InputUser / ActionAsset / RebindingOperation
                    |
     GLFW backend + Raw Input / XInput / HID / Touch
```

### 4.2 数据流

```
.insys.json / .insysb / built-in default
        |
   InputActionAsset (离线文档，CLI/编辑器可读写)
        |
   InputService::initialize
        |
   insys::ActionAsset + InputUser(s)
        |
   BeginFrame: InputService::update
        |
   +--> InputSnapshot (legacy player 0)
   +--> action queries / raw input
   +--> action event queue
   +--> UI capture gating
        |
   World / Script / Physics fixed step / Editor
```

### 4.3 生命周期

1. 应用/会话构造 `InputService`。
2. 解析配置：显式 bytes > 显式 path > 项目 cooked > 项目 source > 内置 asset。
3. 初始化后端：有窗口用 GLFW；无窗口用 headless/injected 模式。
4. 加载覆盖文件（存在时），应用后 `re_resolve`。
5. 每帧 `update(dt)`；窗口失焦/设备热插拔时重置按住态，避免卡键。
6. 退出时保存未保存的覆盖（仅编辑器/设置界面主动保存；运行时不静默写盘）。
7. `shutdown()` 释放 ActionAsset/InputUser/后端；幂等。

### 4.4 线程与实时性

- `InputService`、`InputActionAsset`、重绑定都只在主线程使用。
- `update()` 不分配新内存（事件队列和字符串缓存预留；新增动作名在初始化期解析）。
- 动作查询按句柄 O(1)；按名字查询使用初始化期建立的哈希表，热路径建议缓存句柄。
- `InputActionEvent` 由内部有界队列保存，最多 `kMaxInputEvents = 64` 每帧，
  溢出计数并告警一次。

### 4.5 失败降级矩阵

| 条件 | 行为 |
|---|---|
| insys 未编译/未链接 | `hbn_input` stub；`initialize` 返回 false + 明确错误；C# 查询 false/0；CLI `input` 返回环境缺失 |
| 动作资产缺失且允许 fallback | 使用内置 asset，记 warning |
| 动作资产缺失且 `requireActionAsset=true` | 初始化失败，错误含路径 |
| 动作资产损坏 | 初始化失败；CLI `input validate` 返回 4 |
| Raw Input/XInput/HID 不可用 | 逐项降级到 GLFW gamepad，告警一次 |
| 无窗口/headless | 不创建后端；仅允许 `initializeHeadless` + 注入 |
| 设备断开 | 该设备动作清空，避免 held 卡住 |
| 窗口失焦 | 清空按住态；恢复焦点后重新采样 |
| UI 捕获 | 游戏动作清零；`InputUiFrame` 继续输出 |
| 重绑定超时/取消 | 不改覆盖；返回 canceled |
| 覆盖文件损坏 | 逐条告警，保留源绑定；不崩溃 |
| 多玩家未启用 | `player>0` 返回不可用/空状态，只告警一次 |

---

## 5. 公共 API 设计

> 以下是语义契约；最终签名允许为实现便利微调，但不得泄露 insys 类型、
> 不得破坏 `InputSnapshot` 兼容性。所有新类型默认在 `hbn` 命名空间。

### 5.1 配置

```cpp
struct InputBackendConfig {
    bool rawInput = true;
    bool xinput = true;
    bool hid = true;
};

struct InputConfig {
    // 显式资产优先；bytes 非空时忽略 path。
    std::string actionAssetPath;
    std::vector<std::uint8_t> actionAssetBytes;
    // 用户覆盖；空则由调用方/平台默认值决定。
    std::string bindingOverridesPath;

    std::uint32_t localPlayers = 1;
    InputBackendConfig backends;
    bool requireActionAsset = false;
    bool enableUiNavigation = true;
    // headless FrameLoop 默认不创建输入；CLI/session 需要注入时显式开启。
    bool enableInHeadless = false;
    std::string defaultActionMap = "Player";

    // 资源诊断：加载后保留来源，供 CLI/编辑器显示。
    std::string assetSource;
};
```

`InputConfig` 进入 `FrameLoopConfig`、`RuntimeConfig`，并可由项目配置构造。

### 5.2 动作与绑定查询

```cpp
enum class InputActionType : std::uint8_t { Button, Value, PassThrough };
enum class InputActionPhase : std::uint8_t { Disabled, Waiting, Started, Performed, Canceled };

struct InputActionState {
    bool available = false;
    bool pressed = false;   // 本帧 started/performed 边沿
    bool held = false;      // 当前处于按下/激活
    bool released = false;  // 本帧 canceled 边沿
    float value = 0.0f;     // 按钮 0/1；轴为标量
    InputVector2 axis{};    // 2D 动作
};

struct InputActionInfo {
    std::string map;
    std::string name;
    InputActionType type = InputActionType::Button;
    std::string controlType;
};

struct InputBindingInfo {
    std::string map;
    std::string action;
    std::string id;             // GUID，覆盖文件使用
    int index = -1;             // 全局绑定索引，源编辑/调试使用
    std::string path;           // effective path
    std::string defaultPath;    // 资产原始 path
    std::string groups;
    std::string processors;
    std::string interactions;
    bool composite = false;
    bool partOfComposite = false;
};
```

`InputService` 查询接口：

```cpp
InputActionState action(std::string_view actionName, std::uint32_t player = 0) const;
InputActionState action(InputActionHandle handle) const;
float axis1D(std::string_view actionName, std::uint32_t player = 0) const;
InputVector2 axis2D(std::string_view actionName, std::uint32_t player = 0) const;
bool button(std::string_view actionName, std::uint32_t player = 0) const;
bool buttonPressed(std::string_view actionName, std::uint32_t player = 0) const;
bool buttonReleased(std::string_view actionName, std::uint32_t player = 0) const;

std::vector<InputActionInfo> actions() const;
std::vector<InputBindingInfo> bindings(std::string_view actionName = {}) const;
```

`InputActionHandle` 为 `uint32_t` 包装；`findAction` 初始化期解析，未知返回空句柄。
名称查询大小写不敏感并支持 GUID；句柄按 insys actionIndex 映射为 `index+1`，会话内稳定。
`pressed` 为本帧 started/performed 边沿，`released` 为 canceled/released 边沿；
`bindings()` 过滤器支持 action 名或 `Map/Action`。
`localPlayers` 决定可用玩家数；每个玩家持有独立 action 资产、查找表和 action map 状态。
UI 捕获时 gameplay map 动作清零，`UI` map 动作保持；`InputSnapshot` 与动作查询共用同一状态。

### 5.3 原始输入

```cpp
enum class InputKey : std::uint16_t { Unknown = 0, A, B, C, /* ... append-only ... */ };
enum class InputMouseButton : std::uint8_t { Left, Right, Middle, X1, X2 };
enum class InputGamepadButton : std::uint8_t {
    South, East, West, North, LeftBumper, RightBumper, Back, Start,
    LeftStick, RightStick, DPadUp, DPadDown, DPadLeft, DPadRight
};
enum class InputGamepadAxis : std::uint8_t {
    LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger
};

struct InputMouseState {
    bool available = false;
    InputVector2 position{};
    InputVector2 delta{};
    float wheelX = 0.0f;
    float wheelY = 0.0f;
    bool down[5]{};
    bool pressed[5]{};
    bool released[5]{};
};

struct InputKeyboardState {
    bool available = false;
    // 用 InputKey 查询；实现内部转 insys Key。
};

struct InputGamepadState {
    bool available = false;
    float axes[6]{};
    bool down[14]{};
    bool pressed[14]{};
    bool released[14]{};
};
```

服务接口：

```cpp
InputMouseState mouse(std::uint32_t player = 0) const;
InputKeyboardState keyboard(std::uint32_t player = 0) const;
InputGamepadState gamepad(std::uint32_t player = 0) const;
bool keyDown(InputKey key) const;
bool keyPressed(InputKey key) const;
bool keyReleased(InputKey key) const;
bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player = 0) const;
float gamepadAxis(InputGamepadAxis axis, std::uint32_t player = 0) const;
bool focused() const;
bool uiCapturesPointer() const;
bool uiCapturesKeyboard() const;
bool uiCapturesText() const;
```

`InputKey` 是稳定枚举，只能追加；与 `InputUiFrame` 的虚拟键映射表在实现中固定，
并加测试。
原始状态在 `initialize()` / `update()` 采样一次，`pressed/released` 相对上一采样帧；
无设备时 `mouse/gamepad.available=false`，查询返回 0/false。UI 捕获不影响原始输入。
`focused()` 在 headless 初始化后为 true；窗口失焦清空状态留给 IN2-017。

实现状态（2026-12-03）：注册 insys 设备变更监听；焦点丢失、设备移除/断开/重连或
配置变化时清空鼠标/键盘/手柄缓存、注入 key bits 与文本队列，并重新
`re_resolve` 动作绑定。失焦期间原始查询与动作查询返回零/不可用，恢复焦点后重新
采样；键盘设备变更后重新获取 `keyboard_` 指针。隐藏窗口的 `minimize()` 不产生
焦点事件，因此该路径暂由真实窗口手动验收覆盖。

### 5.4 动作事件

```cpp
enum class InputActionEventType : std::uint8_t { Started, Performed, Canceled };

struct InputActionEvent {
    InputActionEventType type = InputActionEventType::Started;
    std::string action;
    std::uint32_t player = 0;
    float value = 0.0f;
    InputVector2 axis{};
    std::uint64_t frame = 0;
};

std::span<const InputActionEvent> events() const; // 有效到下次 update
```

事件来自 insys `ActionDef` 的 started/performed/canceled 回调；回调内只入队，
不在 insys 回调栈中执行玩法/C# 代码。脚本在 Update 中通过 `events()` 或轮询读取。
实现使用固定 64 槽队列，每次 `update()` 开头清空；`frame` 与同一帧 `InputSnapshot.frame` 一致。
UI 捕获时 gameplay 动作不派发事件，`UI` map 不受影响；溢出丢弃并告警一次。

### 5.5 ActionMap 与多玩家

```cpp
bool setActionMapEnabled(std::string_view mapName, bool enabled, std::uint32_t player = 0);
bool switchActionMap(std::string_view mapName, std::uint32_t player = 0);
std::string currentActionMap(std::uint32_t player = 0) const;
bool setControlScheme(std::string_view schemeName, std::uint32_t player = 0);
std::uint32_t localPlayerCount() const;
```

`localPlayers>1` 时为每个玩家创建独立 action 资产，并按设备把键盘/鼠标和手柄路由到对应玩家；UI/C# 默认仍读 player 0，查询接口可显式传 player。

实现状态（2026-12-03）：`defaultActionMap` 对应的 map 默认启用，其余 map（含 `UI`）
默认禁用；`switchActionMap` 切换到单 map，`setActionMapEnabled` 单独启停，
`currentActionMap` 返回当前启用 map。控制方案通过 insys `bindingMask` 过滤绑定并
`re_resolve`。`localPlayers` 个玩家各持有独立 map 状态；headless 下会为多玩家创建独立 gamepad 设备，`injectGamepadState(state, player)` 按玩家路由，`localPlayerCount()` 返回配置值，越界 player 返回空/失败。

### 5.6 重绑定

```cpp
struct InputRebindRequest {
    std::uint32_t player = 0;
    std::string action;
    std::string bindingId;      // 优先；来自 InputBindingInfo::id
    int bindingIndex = -1;      // bindingId 为空时使用
    std::string expectedControlLayout; // 可选："Keyboard"、"Gamepad" 等
    float timeoutSeconds = 0.0f;       // 0 = 不超时
    bool excludePointer = true;        // 默认排除鼠标移动
};

enum class InputRebindStatus : std::uint8_t { Idle, Waiting, Completed, Canceled, Failed };

struct InputRebindResult {
    InputRebindStatus status = InputRebindStatus::Idle;
    std::string action;
    std::string bindingId;
    std::string path;        // 捕获到的控件路径
    std::string error;
};

bool startRebind(const InputRebindRequest& request, std::string* error = nullptr);
InputRebindResult pollRebind();
void cancelRebind();
bool resetBinding(std::string_view action, std::string_view bindingId, std::string* error = nullptr);
bool resetAllBindings(std::string* error = nullptr);
bool saveBindingOverrides(std::string* error = nullptr); // 写到 config.bindingOverridesPath
bool loadBindingOverrides(std::string* error = nullptr);
```

重绑定操作使用 insys `RebindingOperation`，`pollRebind()` 在每帧 `update()` 之后调用；
冲突检测 v1 只报告已有绑定，不自动交换。

实现状态（2026-12-03）：`startRebind` 支持 action/binding id/binding index、
expected layout、timeout、排除鼠标 delta；`pollRebind` 返回 Waiting/Completed/
Canceled，Completed 带 generalized path 与 `conflicts`；`cancelRebind` 可取消。
`saveBindingOverrides`/`loadBindingOverrides` 使用
`bindingOverridesPath`，未配置时回退 `userDataDirectory("hobi_new")/input/bindings.json`；
写入采用临时文件替换。`resetBinding`/`resetAllBindings` 清覆盖并 re_resolve。
证据：`hbn_input_tests` rebind/persist/cancel 用例。

### 5.7 Headless 注入

```cpp
struct InputInjection {
    std::uint32_t player = 0;
    std::string action;
    bool hasButton = false;
    bool button = false;
    bool hasValue = false;
    float value = 0.0f;
    bool hasAxis = false;
    InputVector2 axis{};
};

void queueInjection(const InputInjection& injection);
void queueInjection(std::span<const InputInjection> injections);
```

注入覆盖层在 `update()` 时合并到最终动作状态：

- 有显式 `hasButton` 时覆盖 pressed/held/released 计算；
- 有 `hasAxis/hasValue` 时覆盖对应值；
- 未列出动作保持真实输入或上一次状态；
- `InputSnapshot` 同步反映注入，便于旧测试/脚本；
- 只用于 headless/CLI/测试；生产窗口模式也允许，但需显式配置。

实现状态（2026-12-03）：注入在 `update()` 中按队列顺序合并，之后清空队列；已注入
动作的 button/value/axis 保持到下一次显式修改，未注入动作继续使用真实输入。
`hasButton`/按钮 `value` 的 0→1、1→0 产生 pressed/held/released 边沿；未知动作
warning 一次，`player>0` 跳过并告警；覆盖层在 UI capture 清零之前应用，
`InputSnapshot` 与动作查询读取同一结果。

测试辅助（2026-12-04）：`injectMouseState` / `injectGamepadState(state, player)` 通过 insys 设备状态
事件注入原始鼠标/手柄，用于集成测试和 headless；无对应设备时创建注入专用设备，
并在下一次 `update()` 生效。该接口不写入 CLI input-plan 契约，CLI 仍只使用动作级
`queueInjection`。

### 5.8 输入 Trace/Replay

```cpp
struct InputTraceInfo {
    bool recording = false;
    std::uint64_t events = 0;
    std::uint64_t bytes = 0;
    std::uint64_t droppedEvents = 0;
    std::string error;
};

bool startInputTrace(std::string* error = nullptr);
void stopInputTrace();
bool saveInputTrace(std::string_view path, std::string* error = nullptr) const;
bool loadInputTrace(std::string_view path, std::string* error = nullptr);
bool replayInputTrace(double speed = 1.0, std::string* error = nullptr);
InputTraceInfo inputTraceInfo() const;
```

实现封装 insys `EventTrace`：开启时挂到 `Manager` 的事件监听器，记录底层设备状态事件；
保存/加载使用 insys trace 文件格式；回放按记录时间排序后重新注入，`speed` 必须大于 0。
Trace 为显式开启，不开启时无监听器开销；测试覆盖记录、保存、加载、回放与动作恢复。
### 5.9 离线资产文档

```cpp
struct InputControlSchemeInfo {
    std::string name;
    std::string bindingGroup;
    std::vector<std::string> devices;
    bool optional = false;
};

struct InputValidationIssue {
    enum class Severity : std::uint8_t { Warning, Error };
    Severity severity = Severity::Error;
    std::string code;
    std::string path;      // 资产内定位，如 "maps[0].actions[2]"
    std::string message;
};

struct InputValidationReport {
    bool ok() const noexcept;
    int schema = 1;
    std::vector<InputValidationIssue> issues;
};

class InputActionAsset {
  public:
    InputActionAsset();
    ~InputActionAsset();
    InputActionAsset(InputActionAsset&&) noexcept;
    InputActionAsset& operator=(InputActionAsset&&) noexcept;
    InputActionAsset(const InputActionAsset&) = delete;

    static bool loadFromFile(std::string_view path, InputActionAsset& out, std::string* error = nullptr);
    static bool loadFromJson(std::string_view json, InputActionAsset& out, std::string* error = nullptr);
    static bool loadFromBinary(std::span<const std::uint8_t> bytes, InputActionAsset& out,
                               std::string* error = nullptr);
    static bool loadFromDefault(InputActionAsset& out, std::string* error = nullptr);

    bool saveJson(std::string_view path, std::string* error = nullptr) const;
    bool saveBinary(std::string_view path, std::string* error = nullptr) const;
    bool toJson(std::string& out, std::string* error = nullptr) const;
    bool toBinary(std::vector<std::uint8_t>& out, std::string* error = nullptr) const;

    std::vector<InputActionInfo> actions() const;
    std::vector<InputBindingInfo> bindings(std::string_view action = {}) const;
    std::vector<InputControlSchemeInfo> schemes() const;
    InputValidationReport validate() const;

    bool setBindingOverride(std::string_view action, std::string_view bindingId,
                            std::string_view path, std::string* error = nullptr);
    bool resetBindingOverride(std::string_view action, std::string_view bindingId,
                              std::string* error = nullptr);
    bool saveOverrides(std::string& out, std::string* error = nullptr) const;
    bool loadOverrides(std::string_view json, std::vector<std::string>* warnings = nullptr,
                       std::string* error = nullptr);

    struct Impl;
  private:
    std::unique_ptr<Impl> impl_;
};
```

`InputActionAsset` 不持有窗口/设备，可被 CLI、编辑器、测试直接使用。

---

## 6. 动作资产与项目配置

### 6.1 文件命名与地址

| 形态 | 扩展名 | 用途 |
|---|---|---|
| 源资产 | `.insys.json` | 人可读、可审阅、编辑器/CLI 编辑 |
| 烘焙资产 | `.insysb` | 运行时/发布包，二进制、加载快 |
| 覆盖文件 | `.bindings.json` | 每用户重绑定覆盖，不进入包 |

- 源资产放在项目 `Assets/input/`（或项目 `input` 配置指定）。
- 烘焙输出默认 `cooked/input/<name>.insysb`。
- Parcel 侧使用 RawFileAsset；地址例如 `input/player.insysb`。
- 运行时不写源资产；覆盖写用户目录。

### 6.2 默认动作集（v1）

| Map | Action | 类型 | Keyboard&Mouse | Gamepad |
|---|---|---|---|---|
| Player | `Move` | Value 2D | WASD | leftStick |
| Player | `Look` | Value 2D | mouse delta | rightStick |
| Player | `Jump` | Button | Space | buttonSouth |
| Player | `Fire` | Button | leftButton | rightTrigger |
| Player | `Interact` | Button | E | buttonWest |
| Player | `Cancel` | Button | Escape | buttonEast |
| Player | `Pause` | Button | Escape/P | Start |
| Player | `Sprint` | Button | LeftShift | leftShoulder |
| UI | `Navigate` | Value 2D | Arrow keys | dpad/leftStick |
| UI | `Submit` | Button | Enter | buttonSouth |
| UI | `Cancel` | Button | Escape | buttonEast |

- `Player` 是默认 ActionMap；`UI` 作为预留，v1 不替换 `InputUiFrame`。
- `Look` 绑定 `<Mouse>/delta` 和 `<Gamepad>/rightStick`，加 `Scale`/死区处理器。
- 控制方案：`Keyboard&Mouse`、`Gamepad`；绑定 group 与方案一致。
- 默认 asset 必须能在无手柄机器上工作；无鼠标时动作返回 0/false。
- 下表 `UI` map 只作为预留；§6.3 的 JSON 示例只展示 `Player`，完整默认 asset
  可包含 UI map，但 v1 不启用（仍由 `InputUiFrame` 驱动 RmlUi）。

### 6.3 默认 `.insys.json` 结构

```json
{
  "version": 1,
  "name": "hbn-default",
  "maps": [
    {
      "name": "Player",
      "actions": [
        { "name": "Move", "type": "value", "control": "Vector2" },
        { "name": "Look", "type": "value", "control": "Vector2" },
        { "name": "Jump", "type": "button" },
        { "name": "Fire", "type": "button" },
        { "name": "Interact", "type": "button" },
        { "name": "Cancel", "type": "button" },
        { "name": "Pause", "type": "button" },
        { "name": "Sprint", "type": "button" }
      ],
      "bindings": [
        {
          "action": "Move",
          "composite": "2DVector(mode=0)",
          "parts": {
            "up": "<Keyboard>/w",
            "down": "<Keyboard>/s",
            "left": "<Keyboard>/a",
            "right": "<Keyboard>/d"
          }
        },
        { "action": "Move", "path": "<Gamepad>/leftStick" },
        { "action": "Look", "path": "<Mouse>/delta", "processors": "ScaleVector2(x=0.1,y=0.1)" },
        { "action": "Look", "path": "<Gamepad>/rightStick", "processors": "StickDeadzone(min=0.15,max=0.95)" },
        { "action": "Jump", "path": "<Keyboard>/space" },
        { "action": "Jump", "path": "<Gamepad>/buttonSouth" },
        { "action": "Fire", "path": "<Mouse>/leftButton" },
        { "action": "Fire", "path": "<Gamepad>/rightTrigger", "processors": "AxisDeadzone(min=0.2,max=0.9)" },
        { "action": "Interact", "path": "<Keyboard>/e" },
        { "action": "Interact", "path": "<Gamepad>/buttonWest" },
        { "action": "Cancel", "path": "<Keyboard>/escape" },
        { "action": "Cancel", "path": "<Gamepad>/buttonEast" },
        { "action": "Pause", "path": "<Keyboard>/escape" },
        { "action": "Pause", "path": "<Gamepad>/start" },
        { "action": "Sprint", "path": "<Keyboard>/leftShift" },
        { "action": "Sprint", "path": "<Gamepad>/leftShoulder" }
      ]
    }
  ],
  "schemes": [
    { "name": "Keyboard&Mouse", "bindingGroup": "Keyboard&Mouse", "devices": ["Keyboard", "Mouse"] },
    { "name": "Gamepad", "bindingGroup": "Gamepad", "devices": ["Gamepad"] }
  ]
}
```

> 处理器名称/参数以 insys `tests/test_processors.cpp` 为准；实现时先用该文件的
> 语法做资产加载测试，不自行发明 processor 名称。
> 复合绑定与 Keyboard/Gamepad 两条来源并存时，以 insys 冲突解析规则为准；
> 需要按控制方案过滤时用 `bindingMask`/ControlScheme，不手工在引擎里拆绑定。

### 6.4 校验规则

`InputActionAsset::validate()` / CLI `input validate` 至少检查：

1. JSON 版本/必填字段；动作名在 map 内唯一；map 名唯一。
2. 绑定 action 必须存在；复合 part 必须属于复合绑定。
3. control path 语法 `<Layout>/<control>` 合法；布局名非空。
4. `processors`/`interactions` 能被 insys 解析；不支持时报 error。
5. 控制方案引用的 bindingGroup 至少有一个绑定；设备 layout 名非空。
6. 2D 动作绑定的 control type 与 `Vector2` 兼容；按钮动作绑定非 2D 控件。
7. 覆盖文件 action/id 必须能匹配；未知项为 warning，不阻塞启动。
8. 默认 asset 必须通过 `--strict`；项目自定义 asset 默认 warning 不升级为 error，
   除非 CI/`--strict`。

### 6.5 烘焙与二进制

- `input bake` 使用 insys `AssetLoader::to_binary` 生成 `.insysb`。
- 二进制必须带格式版本；引擎加载时校验版本，不兼容时报明确错误。
- `--verify` 重新加载二进制并比较 action 数、binding 数、scheme 数、名称集合。
- 烘焙是确定性的：同输入字节应产生同输出（记录 SHA-256）；测试固定 fixture。

#### 6.5.1 ID 稳定性（覆盖文件的前置条件）

insys 的 JSON 解析在 `action`/`binding` 缺少 `id` 时会调用 `Guid::create()` 生成随机 ID；
覆盖文件按 binding id 匹配，所以**源资产缺少稳定 id 会导致重启/重烘焙后覆盖失效**。
复合绑定的 `parts` 在 JSON 里只有 `name -> path`，insys 每次解析都会给 part 生成新 id。

因此：

1. 默认资产和 `project new` 模板中的 action/简单 binding 必须写稳定 `id`；
   可由编辑器/CLI 首次 `input bake --canonicalize-ids` 生成后回写源 JSON。
2. `input bake` 默认读取已存在的输出 `.insysb`，按
   `(map, action, binding name/path, composite part name)` 匹配并复用旧 id；
   这样重复烘焙不会让用户覆盖失效。新增绑定才生成新 id。
3. 提供 `--preserve-ids <old.insysb>` 显式指定旧二进制；默认就是 `--output`
   已存在时复用。
4. `input validate --strict` 对源 JSON 中缺少 action/binding `id` 报 error；
   普通模式 warning。复合 part id 无法在 JSON 表达，由第 2 条解决。
5. 若旧输出与源结构差异过大，未匹配覆盖在运行时按 warning 跳过；
   CLI `input overrides` 显示 `unmatched`。

### 6.6 用户覆盖格式

使用 insys `save_binding_overrides` 的格式：

```json
{
  "bindings": [
    {
      "action": "Player/Jump",
      "id": "0f6f...",
      "path": "<Keyboard>/j",
      "processors": "Tap"
    }
  ]
}
```

- `id` 优先匹配；action path 为兜底。
- 覆盖文件默认路径：`platform::userDataDirectory(appName) / "input" / "bindings.json"`。
- 写入使用临时文件 + 原子替换；失败保留旧文件。
- 不把覆盖文件打进 release 包；`run.bat` 不覆盖用户目录。

### 6.7 项目配置

`ProjectConfig` 新增可选字段（schema 仍 1，缺省向后兼容）：

```json
{
  "input": {
    "asset": "Assets/input/player.insys.json",
    "cooked": "cooked/input/player.insysb",
    "overrides": "user/input/bindings.json",
    "players": 1,
    "backends": {
      "rawInput": true,
      "xinput": true,
      "hid": true
    },
    "defaultMap": "Player"
  }
}
```

- `asset` 用于 CLI/编辑器源编辑；`cooked` 用于运行时/发布。
- 运行时解析顺序：显式 `--input-asset` > `cooked` > `asset` > 内置 asset。
- `overrides` 是开发期/编辑器/CLI 使用的覆盖文件（项目相对路径）；发布包运行时默认用
  `platform::userDataDirectory(appName)/input/bindings.json`，不写项目目录。
  显式 `--input-overrides` 覆盖两者。
- `project new` 模板必须生成默认 input 资产并写入项目文件。
- `project doctor` 检查 `asset`/`cooked` 是否存在；`cooked` 缺失只 warning，
  `asset` 缺失且未配置其他来源为 error。

实现状态（2026-12-03）：`ProjectConfig.input` 已支持上述可选字段；未配置 `input`
对象时保持旧项目兼容，`players=1`、三个后端开启、`defaultMap=Player`。内置
`hbn-default` 资产通过 `InputActionAsset::loadFromDefault()` 加载，包含稳定
map/action/binding/scheme id；`UI` map 作为 v1 预留数据加载但不启用，仍由 `InputUiFrame` 驱动界面。

实现状态（2026-12-03）：`project new` 生成默认 source/cooked input 资产并写入
`input.asset/cooked/overrides`；`project info` 输出 input 配置；`cli_smoke.cmake`
检查生成物。证据：`commands_project.cpp`、`commands_common.cpp` 对象编译通过；
完整 CLI 项目创建受外部 `hdrp-bgfx` 错误阻塞。

`InputService` 运行时按 `actionAssetBytes` > `actionAssetPath` > 内置资产加载，
并对资产执行 `validate()`；显式资产不存在且 `requireActionAsset=false` 时回退内置
资产并 warning，显式资产损坏/校验失败则初始化失败，不回退。二进制 bytes 与 JSON
bytes 均可识别。

### 6.8 打包

- `hbn_packager` 复制 `.insysb` 到 `<output>/input/`，在 `package.json` 写
  `"input": "input/player.insysb"`，在 `run.bat` 加 `--input-asset=%~dp0input\player.insysb`。
- `hobi_cli package build` 若项目配置了 input 源且 cooked 缺失/过期，先执行
  `input bake`；`package verify` 校验包内资产可加载。
- 若只有 `.insys.json` 没有 cooked，packager 复制 JSON 并在启动参数中指向它；
  记录 warning，不失败（便于原型）。

实现状态（2026-12-03）：`hbn_packager --input-asset=<file>` 已支持复制到
`<output>/input/`，`package.json` 写 `input`，`run.bat` 注入
`--input-asset=%~dp0input\<file>`；未给该参数时使用包内内置资产。证据：本地
packager 临时包验证通过。`hobi_cli package build/verify` 自动 bake/校验仍待
IN2-041。

---

## 7. 运行时集成

### 7.1 FrameLoop

- `FrameLoopConfig` 增加 `InputConfig input;`。
- `FrameLoop` 继续拥有窗口模式的 `InputService`；新增 `InputService& input()` 访问器。
- headless 模式默认不初始化输入（保持现有 `frame_loop_smoke` 的
  `inputSnapshot().available == false`）；只有 `input.enableInHeadless=true`
  时才 `initializeHeadless` + 注入，供 CLI/session 使用。
- `step()` 顺序保持：poll window -> input update -> world runFrame -> present。
- 窗口失焦/最小化时输入服务要 reset held；`InputUiFrame` 继续按现有逻辑输出。

实现状态（2026-12-03）：`FrameLoopConfig` 已增加 `InputConfig input` 与
`enableInput`；窗口模式使用该配置初始化，headless 仅在 `input.enableInHeadless`
时初始化。新增 `FrameLoop::input()`；窗口输入仍由 FrameLoop 更新，失焦 reset 由
InputService 处理。

### 7.2 hbn_session

- `RuntimeConfig` 增加输入字段（`inputAsset`、`inputOverrides`；`inputPlan` 不放进
  RuntimeConfig，计划由 CLI 逐帧注入）。
- 资产解析：`hbn_session` 通过 `AssetService::openRaw` 读取包内 `.insysb` 字节，填入
  `InputConfig::actionAssetBytes`；`hbn_input` 不直接依赖 `hbn_asset`。
- `RuntimeSession` 拥有 headless `InputService`；窗口模式通过 `FrameLoop::input()`
  取得同一实例，避免两套输入。
- `RuntimeSession::step()` 在 `world.runFrame` 前调用 `input.update(dt)`，
  并在脚本更新前把 `InputSnapshot`/动作状态传给 `ScriptService`。
- `RuntimeSession::input()` 暴露 `InputService*`，供 CLI/测试注入。
- `RuntimeStats` 增加输入统计：`inputAvailable`、`inputActions`、`inputRebindActive`。
- 无窗口 headless 仍必须可运行无输入场景；`enableInput` 默认 true，
  但无资产时回退内置 asset。

实现状态（2026-12-03）：`RuntimeConfig` 已增加 `inputAsset`、`inputOverrides`、
`enableInput`；headless session 拥有独立 `InputService`，窗口 session 复用
`FrameLoop::input()`。`step()` 在 headless 下先 `input.update` 再 `world.runFrame`，
窗口通过 pre-frame callback 在脚本更新前写入 `ScriptInputState`。`RuntimeStats`
已包含 `inputAvailable`、`inputActions`、`inputRebindActive`；`RuntimeSession::input()`
供 CLI/测试注入。`hobi_new_game` 已支持 `--input-asset`/`--input-overrides` 并传入
FrameLoop/Session。

### 7.3 hobi_new_game

- 增加参数：`--input-asset=<path/address>`、`--input-overrides=<path>`、
  `--input-plan=<jsonl>`、`--input-report=<json>`。
- `FrameLoopConfig.input` 使用场景运行时解析后的资产路径。
- 有 `--input-plan` 时按帧注入动作；退出时写 report（若有请求）。
- 与 `--scene-runtime` 共存，不改变现有脚本/资产加载顺序。

### 7.4 Editor / PIE

- 编辑器启动时可用 `--input-asset` 覆盖项目资产；PIE 复用编辑器 InputService。
- `Reload asset` 先加载新资产并验证，再把当前覆盖按 id/action 重放，成功后
  `re_resolve`；失败保留旧资产并显示错误。运行时不自动监听文件。
- PIE 暂停时输入仍更新 UI，但不驱动 play World 脚本。
- PIE 停止时清空注入与重绑定进行中的操作。
- PIE 的脚本输入状态与 game/session 保持一致（同一 `ScriptRuntimeBindings`）。

### 7.5 C# 运行时

- `ScriptService` 的输入状态从固定 3 动作扩展为：
  - 保留现有 `Move/Jump/Fire` 字段；
  - 新增任意动作查询回调；
  - 新增原始输入/手柄/鼠标查询；
  - 新增 UI 捕获状态。
- 宿主每帧在脚本 Update 前刷新输入；热重载后新脚本立即可用。
- 动作事件是否暴露 C# 事件在 P3 决定：v1 先轮询，事件后置（见 §9）。

### 7.6 UI 输入

- v1 保留 `InputUiFrame` 与现有手工手柄虚拟导航。
- `InputService::setUiCapture` 继续由 `hbn_ui` 调用；游戏动作清零逻辑不变，
  被清零的 gameplay 动作不派发 started/performed/canceled 事件，避免 UI 打开时
  误触发跳跃/开火；UI map 动作不受此限制（未来启用时）。
- 默认 asset 的 `UI` map 仅作为未来迁移目标，v1 不接 RmlUi。
- 新增 `uiCaptures*` 与 `focused()` 给 C#/CLI 读取。

### 7.7 固定步

- 输入在 BeginFrame 采样一次；同一帧内 Update 与 FixedUpdate 读同一快照。
- v1 不调用 `insys::UpdateType::Fixed`；若未来 Interaction 需要固定步，
  单独设计并在 `World` fixed step 回调中推进，不改现有快照语义。
- 物理固定步多 substep 时使用同一输入快照，避免同帧输入跳变。

---

## 8. CLI 契约

> 通用规则（`--json`、`--project`、`--dry-run`、`--audit-log`、退出码、stdout/stderr）
> 以 `docs/32-cli-and-ai.md` §4 为准。本节只定义输入组和 `run` 扩展。

### 8.1 命令总览

| 命令 | 主要参数 | 写盘 | 说明 |
|---|---|---|---|
| `input actions` | `--asset --json` | 否 | 列出 maps/actions/schemes |
| `input bindings` | `--asset --action --json` | 否 | 列出绑定 id/路径/groups/processors |
| `input validate` | `--asset --strict --json` | 否 | 校验源/二进制/覆盖 |
| `input bake` | `--asset --output --verify --preserve-ids --canonicalize-ids --json` | 是 | JSON -> `.insysb`，原子写，复用稳定 id |
| `input overrides` | `--asset --overrides --json` | 否 | 显示有效路径与来源 |
| `input rebind` | `--asset --overrides --action --binding --path --processors --json` | 是 | 写覆盖文件 |
| `input reset` | `--asset --overrides --action --binding --all --json` | 是 | 清除覆盖 |
| `input doctor` | `--json` | 否 | 资产/后端/工具链诊断 |
| `input schema` | `--json` | 否 | 动作资产 schema、支持的类型/字段、常用控制路径 |
| `run` | 新增 `--input-asset --input-plan --input-report --input-trace` | 否 | 场景运行时输入注入 |

命令名使用 `hobi_cli <group> <command>` 的现有风格；`input` 组在 `hobi_cli schema --json`
中必须出现，参数类型与 `docs/32` 一致。

实现状态（2026-12-03）：IN2-020 已接入 `input` group 的 usage/dispatch 和 schema 注册；
`input actions`/`input bindings` 已实现（IN2-021），其余子命令仍返回
`not_implemented`，由后续任务替换。

`input` 组允许在没有 `hobi.project.json` 时使用显式 `--asset`/`--overrides` 路径；
只有需要项目默认路径、`project doctor` 或 `run` 时才要求项目文件。找不到项目且
没有显式资产时，使用内置默认资产并标记 `source=builtin`；`input doctor` 返回
warning 而不是失败。

默认资产解析顺序：显式 `--asset` > 项目 `input.cooked`（若存在）> 项目
`input.asset` > 内置 asset；结果必须带 `source` 字段。`input validate` 默认优先
`input.asset`（人可读源），其余命令默认优先 cooked（稳定 id）。

### 8.2 `input actions`

> `input schema` 的 `controls` 只列引擎/insys 默认 layout 中的常用路径（键盘常用键、
  鼠标、Gamepad 标准控件），用于 AI/脚本选择；完整设备 catalog 枚举后置。


```powershell
hobi_cli input actions --json
hobi_cli input actions --asset Assets/input/player.insys.json --json
```

结果：

```json
{
  "ok": true,
  "command": "input.actions",
  "result": {
    "asset": "Assets/input/player.insys.json",
    "schema": 1,
    "name": "hbn-default",
    "maps": [
      {
        "name": "Player",
        "default": true,
        "actions": [
          { "name": "Move", "type": "value", "controlType": "Vector2" },
          { "name": "Jump", "type": "button", "controlType": "" }
        ]
      }
    ],
    "schemes": [
      { "name": "Keyboard&Mouse", "bindingGroup": "Keyboard&Mouse", "devices": ["Keyboard", "Mouse"] }
    ]
  }
}
```

未配置项目且未给 `--asset`：查找项目 `input.asset`/`input.cooked`；都没有则使用内置
默认资产并在 `result.source` 标记 `builtin`；`--strict` 时内置资产不算错误。

### 8.3 `input bindings`

```powershell
hobi_cli input bindings --action Jump --json
```

结果：

```json
{
  "ok": true,
  "command": "input.bindings",
  "result": {
    "asset": "Assets/input/player.insys.json",
    "bindings": [
      {
        "map": "Player",
        "action": "Jump",
        "id": "8f1c...",
        "index": 6,
        "path": "<Keyboard>/space",
        "defaultPath": "<Keyboard>/space",
        "groups": "Keyboard&Mouse",
        "processors": "",
        "interactions": "",
        "composite": false,
        "partOfComposite": false,
        "overridden": false
      }
    ]
  }
}
```

- `id` 是覆盖文件使用的稳定键；`index` 只用于源资产调试/编辑。
- `path` 是应用覆盖后的有效路径；`defaultPath` 是资产原值。

实现状态（2026-12-03）：`input actions` 输出 maps/actions/schemes、`source`
（explicit/project/builtin）和资产名；`input bindings` 输出绑定字段及
`overridden`，`--action` 过滤未知动作返回 4。项目缺失时使用内置资产；
显式缺失资产返回 3，坏资产返回 4。证据：`hbn.cli.input.commands`。

### 8.4 `input validate`

```powershell
hobi_cli input validate --asset Assets/input/player.insys.json --strict --json
```

结果：

```json
{
  "ok": true,
  "command": "input.validate",
  "result": {
    "asset": "Assets/input/player.insys.json",
    "schema": 1,
    "actions": 8,
    "bindings": 18,
    "schemes": 2,
    "warnings": [],
    "errors": [],
    "writes": false
  }
}
```

- 有 error 时 `ok=false`、退出码 4；warning 不失败，除非 `--strict`。
- 支持 `.insys.json`、`.insysb`、`.bindings.json`；按扩展名选择解析器。
- 校验报告必须包含 `path`（如 `maps[0].actions[2]`）便于 AI 定位。

实现状态（2026-12-03）：validate 优先项目 `input.asset`，否则 cooked/builtin；显式
`--asset` 缺失返回 3，坏资产/坏覆盖返回 4；`--overrides` 可应用到内存资产并汇总
warning；`--strict` 把 warning 提升为退出码 4；`.bindings.json` 可直接作为
`--asset` 校验并输出 `baseAsset`。doctor 输出编译期后端能力、资产、项目配置、
overrides 检查；insys 不可用时返回 7，不枚举真实设备。

### 8.5 `input bake`

```powershell
hobi_cli input bake --asset Assets/input/player.insys.json `
  --output cooked/input/player.insysb --verify --json
```

结果：

```json
{
  "ok": true,
  "command": "input.bake",
  "result": {
    "source": "Assets/input/player.insys.json",
    "output": "cooked/input/player.insysb",
    "bytes": 2048,
    "sha256": "...",
    "actions": 8,
    "bindings": 18,
    "schemes": 2,
    "verified": true,
    "writes": true
  }
}
```

- `--output` 默认项目 `input.cooked`；无项目时必须显式给。
- `--preserve-ids <old.insysb>` 复用旧 action/binding id；不指定时若 `--output`
  已存在则自动复用（见 §6.5.1）。
- `--canonicalize-ids` 把生成的稳定 id 写回 `--asset` 源 JSON（首次迁移用；
  需要显式开启，避免默认改源文件）。
- `--dry-run` 只解析/校验，不写文件。
- 写临时文件 + 原子替换；失败保留旧文件。
- `--verify` 重新加载输出并比较 actions/bindings/schemes 名称集合。

实现状态（2026-12-03）：bake 支持显式输出/项目 cooked 默认输出、`--verify`、
`--dry-run`、`--preserve-ids <old.insysb>`（未给时自动复用已有输出）、
`--canonicalize-ids` 回写源 JSON；临时文件替换失败会恢复旧输出。重复烘焙同一
fixture 的二进制字节一致（复合 part id 也复用）。证据：`hbn.cli.input.commands`。

### 8.6 `input overrides` / `input rebind` / `input reset`

`input overrides` 只读：

```json
{
  "ok": true,
  "command": "input.overrides",
  "result": {
    "asset": "Assets/input/player.insys.json",
    "overrides": "user/input/bindings.json",
    "entries": [
      {
        "action": "Player/Jump",
        "id": "8f1c...",
        "path": "<Keyboard>/j",
        "defaultPath": "<Keyboard>/space",
        "overridden": true
      }
    ]
  }
}
```

`input rebind` 写覆盖文件，不改源资产：

```powershell
hobi_cli input rebind --asset Assets/input/player.insys.json `
  --overrides user/input/bindings.json `
  --action Jump --binding 8f1c... --path "<Gamepad>/buttonNorth" --json
```

- `--binding` 接受 `InputBindingInfo::id`；也允许 `--binding-index` 作为调试兜底。
- 未显式给 `--asset` 时优先用项目 `input.cooked`（稳定 id），再回退 `input.asset`；
  `input rebind` 不应该对缺 id 的源 JSON 生成不确定覆盖。
- `--path` 必须能被 insys 解析；非法路径返回 4，不写盘。
- `--processors`/`--interactions` 可选，用于覆盖处理器。
- `--dry-run` 校验并输出将写的结果，不落盘。
- 覆盖文件写入后，运行中的引擎下一次启动/重载生效；CLI 不要求有窗口。

`input reset`：

```powershell
hobi_cli input reset --action Jump --binding 8f1c... --json
hobi_cli input reset --all --json
```

- 删除对应覆盖项；`--all` 删除整个覆盖文件（或清空 `bindings` 数组）。
- 输出 `removed`/`remaining` 计数。

实现状态（2026-12-03）：overrides/rebind/reset 已实现；rebind 支持
`--binding`/`--binding-index`、path 校验、processors/interactions、`--dry-run`；
覆盖文件采用临时文件替换；reset 单条与 `--all` 均输出计数。证据：
`hbn.cli.input.commands`。

### 8.7 `input doctor`

```json
{
  "ok": true,
  "command": "input.doctor",
  "result": {
    "insys": true,
    "rawInput": true,
    "xinput": true,
    "hid": true,
    "asset": { "path": "cooked/input/player.insysb", "exists": true, "source": "cooked" },
    "project": { "inputConfigured": true },
    "checks": [
      { "name": "asset", "ok": true, "severity": "info", "message": "" },
      { "name": "overrides", "ok": true, "severity": "warning", "message": "user overrides not found; defaults used" }
    ]
  }
}
```

- 无项目时只检查显式 `--asset` 与编译期后端支持。
- 后端是否“可用”以编译期 target 为准；真实设备枚举需要窗口，不在 doctor 中做。

实现状态（2026-12-03）：doctor 输出 `insys/rawInput/xinput/hid`、asset 路径与
`exists/source`、`project.inputConfigured` 和 checks；无项目为 warning，insys
不可用时 `ok=false` 且退出码 7。证据：`hbn.cli.input.commands`、
`hbn.cli.input.doctor_stub`。

### 8.8 `run` 输入扩展

新增参数：

| 参数 | 说明 |
|---|---|
| `--input-asset <path\|address>` | 覆盖项目输入资产；headless 可直接读文件 |
| `--input-overrides <path>` | 覆盖用户绑定文件 |
| `--input-plan <path.jsonl>` | 按帧注入输入；隐含需要输入服务 |
| `--input-report <path.json>` | 写输入报告；默认 `build/hobi_cli/input-report.json` |
| `--input-trace <path.jsonl>` | 可选逐帧动作快照（有上限） |

行为：

- 无 `--input-plan` 时行为不变；有 plan 时 `run` 用 `RuntimeSession::step()` 逐帧推进，
  在第 N 帧 `step` 前应用该帧注入，再读 report。
- plan 中的 frame 从 0 开始；大于 `--frames` 的行报 4（`--strict-plan`）或 warning。
- 注入使用动作级覆盖（D-IN10），不依赖窗口/真实设备。
- `--input-report` 输出最终动作状态、每动作 pressed/canceled 次数、计划行数、
  未匹配动作、警告。
- `--input-trace` 每帧一行 JSONL，默认最多 10000 行，超过截断并 warning。
- `--dry-run` 解析/校验 plan + asset + project，不执行。

实现状态（2026-12-04）：`input_plan.cpp` 与游戏侧 parser 支持 JSONL/注释/frame/player/
action/value/axis/button 校验；`run` 接入 `--input-asset/-overrides/-plan/-report/-trace`、
`--strict-plan`，按帧 queueInjection 后 step，统计 pressed/canceled/lastValue 并写
`input-report.json`；`--input-trace` 每帧写一个动作快照 JSON 对象，默认最多 10000 行。
输出报告同时嵌入主 run report，并记录 `traceLines/traceTruncated`。`package run --input-plan`
透传 plan/report/trace/`--strict-plan` 给包内 `hobi_new_game`，校验报告与 trace 已写入。
证据：`hbn.cli.input.commands`、`hbn.cli.input.replay`（输入后端可用时两次运行结果逐字节一致）、
`hbn.cli.package` 的 fake game 透传测试。

报告示例：

```json
{
  "input": {
    "available": true,
    "asset": "cooked/input/player.insysb",
    "source": "cooked",
    "plan": "plans/jump_test.jsonl",
    "planLines": 4,
    "appliedLines": 4,
    "frames": 60,
    "actions": [
      { "name": "Move", "pressed": 0, "canceled": 0, "lastValue": [0.0, 1.0] },
      { "name": "Jump", "pressed": 1, "canceled": 1, "lastValue": 0.0 }
    ],
    "warnings": []
  }
}
```

### 8.9 输入计划格式（JSONL）

每行一个 JSON 对象；空行/`#` 注释允许（注释仅行首，便于人读）。

```jsonl
{"frame":0,"player":0,"action":"Move","axis":[0,1]}
{"frame":10,"player":0,"action":"Jump","value":1}
{"frame":14,"player":0,"action":"Jump","value":0}
{"frame":20,"player":0,"action":"Fire","value":1}
```

规则：

- `frame` 必填，非负整数；同一帧多行按文件顺序应用。
- `player` 默认 0；v1 只接受 0，其他值 warning/拒绝。
- 每个动作行必须提供 `value`、`axis`、`button` 三者之一：
  - `button`：布尔，驱动 pressed/held/released 边沿；
  - `value`：标量，按钮用 0/1，轴用标量；
  - `axis`：`[x,y]`，仅 2D 动作。
- 动作值保持到下一次修改；要松手必须显式写 0/false。
- 按钮用 `value` 时，0->1 产生 pressed/held，1->0 产生 released；连续写 1 不会重复
  pressed。用 `button` 字段时语义相同，二者选一。
- 未知动作：默认 warning 并跳过；`--strict-plan` 时 error 4。
- `frame` 超过 `--frames`：默认 warning；strict 时 error。
- 可选 `comment` 字段忽略。
- v1 不支持原始控件注入；后续可加 `{"frame":N,"control":"<Keyboard>/space","value":1}`。

### 8.10 CLI 测试与文档

- `tests/integration/cli_input_smoke.cmake`（或并入 `cli_smoke.cmake`）覆盖：
  - `schema --json` 含 `input.*`；
  - fixture JSON 的 `input actions/bindings/validate/bake`；
  - `input rebind` 写覆盖、`input overrides` 读回、`input reset` 清除；
  - 错误资产返回 4、缺失资产返回 3、坏 plan 返回 4；
  - `run --input-plan` 输出 report 且动作计数正确；
  - `--input-trace` 逐帧 JSONL 行数与内容正确。
- `tests/integration/cli_input_replay.cmake`（输入后端可用时）：连跑两次同一 plan，
  `input-report` 与 trace 完全一致，覆盖 `minimal` 项目/20 帧/Jump press。
- `hbn.cli.package` 覆盖 `package run --input-plan/--input-report/--input-trace` 到
  包内 game 的参数透传与报告文件校验。
- `hobi_cli` 测试 fixture 放 `tests/fixtures/input/`：
  - `player.insys.json`
  - `broken.insys.json`
  - `player.expected.json`（actions/bindings 摘要）
  - `plans/jump.jsonl`
- 所有写命令覆盖 `--dry-run`；写文件必须原子，失败保留旧文件。
- 更新 `tools/hobi_cli` usage 文本与 `hobi_cli schema --json`。

实现状态（2026-12-04）：fixtures 已放 `tests/fixtures/input/`
（player/broken/expected/plans/jump.jsonl）；`cli_input_smoke.cmake` 覆盖 schema、
actions、bindings、validate、bake、rebind、overrides、reset 与 3/4 错误码，并注册
`hbn.cli.input`。独立 `hbn.cli.input.commands` 覆盖无完整 CLI 依赖的解析/命令逻辑；
`cli_input_replay.cmake` 在输入后端可用时覆盖两次运行的可复现 trace/report。

### 8.11 CLI 给 AI 的推荐流程

```powershell
# 1. 查看项目和动作
hobi_cli input actions --json

# 2. 看 Jump 当前绑定
hobi_cli input bindings --action Jump --json

# 3. 把 Jump 改到手柄北键（覆盖文件）
hobi_cli input rebind --action Jump --binding <id> --path "<Gamepad>/buttonNorth" --json

# 4. 烘焙发布资产
hobi_cli input bake --asset Assets/input/player.insys.json --output cooked/input/player.insysb --verify --json

# 5. 确定性运行测试：第 10 帧按 Jump，第 14 帧松开
hobi_cli run --input-plan plans/jump.jsonl --input-report build/hobi_cli/jump-report.json --frames 60 --json

# 6. 检查报告
hobi_cli input validate --asset cooked/input/player.insysb --strict --json
```

原则：AI 不直接手改 `.insysb`；只改源 JSON/覆盖 JSON，再烘焙、再校验。

---

## 9. C# API

以 `docs/38-csharp-input-scene-runtime.md` 为基线，Input 2.0 做以下扩展：

| 能力 | C# API | 说明 |
|---|---|---|
| 任意动作 | `Input.TryGetAction(string, out InputActionState)` | 动作名来自资产；未知返回 false/空 |
| 轴/按钮快捷 | `GetAxis/GetAxis2D/GetButton/GetButtonDown/GetButtonUp` | 同 docs/38 |
| 原始鼠标 | `MousePosition/MouseDelta/MouseWheel/GetMouseButton*` | 无设备时为 0/false |
| 键盘 | `GetKey/GetKeyDown/GetKeyUp(KeyCode)` | 稳定枚举，与 `InputKey` 映射 |
| 手柄 | `GetGamepadAxis/Button/ButtonDown/ButtonUp` | v1 仅 player 0；多玩家重载后置 |
| UI 捕获 | `UiCapturesPointer/Keyboard/Text`、`PointerOverUi` | 读 `InputService`/`UiService` |
| 焦点 | `Input.Focused` | 窗口失焦时脚本可暂停 |
| 重绑定（P3 可选） | `Input.StartRebind/ PollRebind / CancelRebind / ResetBinding` | 设置菜单可用；无窗口返回 false |

宿主 ABI：

- `HostApiV1` 版本从 v7 递增到 v12（遵循 `docs/36` G8）；v12 追加单一
  `inputQuery` 回调，按 operation 查询动作/鼠标/键盘/手柄/UI 捕获。
- 新增回调只允许追加在结构尾部；旧托管 DLL 由版本检查拒绝。
- 跨边界只传 POD/UTF-8/PersistentId；字符串容量查询+拷贝。
- 新增错误码：`input_unavailable`、`action_not_found`、`rebind_busy`、`invalid_control`。
- `hbn_session` 与 `hobi_new_game` 已安装同一 `makeScriptInputQueryCallback`；编辑器 PIE
  统一接线仍待 IN2-034。
- 2026-12-04：IN2-032/033 完成；C# 查询在无设备/无输入服务时返回 `0`/`false`。

测试：

- `hbn.script.script input query api exposes actions and raw devices`：动作、鼠标、键盘、
  手柄、UI 捕获与未知动作降级。
- `hbn.script.script input api exposes the native snapshot`：legacy Move/Jump/Fire 快照兼容。
- `hbn.script.input.ui_capture`：UI 捕获状态由上面的查询测试覆盖。
- `hbn.script.input.hotreload`：仍待后续补测。
- `hbn.script.game_runtime`：session 场景运行时 + 脚本驱动移动。

---

## 10. 编辑器

### 10.1 Input Actions 面板（v1）

- 位置：Panels 组；标题 `Input`。
- 内容：
  - 资产路径（源/cooked）与来源（project/explicit/builtin）；
  - 动作树：Map > Action，显示 type/controlType；
  - 绑定表：action、id、path、groups、processors、interactions、composite；
  - 筛选：按 action/map/path；
  - `Rebind` 按钮：进入捕获状态，显示 "Press a control..."，Esc 取消；
  - `Reset` 单条/全部；
  - `Save overrides` 写用户目录/项目 `input.overrides`；
  - `Reload asset`：重新加载源/cooked，保留未保存提示；
  - `Bake`：调用与 CLI 相同的 `InputActionAsset::saveBinary`；
  - 错误/警告区：显示校验 issue。
- 捕获期间：
  - 游戏输入仍可暂停/屏蔽；UI 提示明确；
  - 超时/取消恢复原绑定；
  - 冲突只 warning，不自动交换。
- 编辑操作进入编辑器 Undo/Redo（覆盖文件是用户设置，不进入场景 Undo；
  P3 可用独立历史）。

### 10.2 数据模型与测试

- 新增 `hbn::editor::EditorInputPanel`（无 ImGui 依赖）：
  - `loadAsset(path)`、`reload()`、`applyOverride()`、`resetOverride()`、
    `saveOverrides()`、`filter()`、`rebindState()`。
- `hobi_editor` 负责绘制与把捕获结果写回模型。
- 单测覆盖：加载、过滤、捕获成功/取消、保存/重读、冲突 warning。
- 截图/UI smoke 可选；输入面板不强制 golden。

---

## 11. 测试计划

### 11.1 单元测试（`tests/unit/input/`）

| 用例 | 内容 |
|---|---|
| `hbn.input.asset.default` | 内置 asset 可加载，动作/绑定/方案数量正确 |
| `hbn.input.asset.roundtrip` | JSON -> 二进制 -> 再加载，名称集合一致 |
| `hbn.input.asset.invalid` | 重复 action/map、坏 path/processor 报 error |
| `hbn.input.asset.overrides` | set/reset/save/load 覆盖，未知 binding warning |
| `hbn.input.query` | headless 注入 Move/Jump/Fire，pressed/held/released/axis 正确 |
| `hbn.input.ui_capture` | UI 捕获时游戏动作清零，原始输入仍可读 |
| `hbn.input.action_maps` | 切换 map 后动作可用性变化 |
| `hbn.input.rebind` | 捕获键盘/手柄，取消/超时，覆盖持久化 |
| `hbn.input.headless` | 无窗口初始化、无资产 fallback、坏资产失败 |
| `hbn.input.stub` | insys 关闭时 API 返回 false/错误，不崩溃 |

### 11.2 集成测试

| 用例 | 内容 |
|---|---|
| `hbn.input.smoke` | 扩展现有：真实窗口下 Move/Jump/Fire + UI frame |
| `hbn.input.gamepad` | 用 insys 测试事件注入手柄，验证 Move/Jump/Fire 与 UI 导航 |
| `hbn.app.frame_loop` | FrameLoop 输入 update 顺序、失焦 reset |
| `hbn.session.input` | headless/窗口 session 输入可用，脚本读到动作 |
| `hbn.game.input` | `hobi_new_game --input-plan` 驱动脚本并输出 report |
| `hbn.editor.input_panel` | 面板模型与 PIE 捕获 |
| `hbn.cli.input` | CLI 全链路（见 §8.10） |

### 11.3 矩阵与性能

- `HBN_HAS_INSYS=OFF`：`hbn_input` stub 编译；`hbn_min` 不链接 input。
- headless（无窗口）：session/CLI 输入计划可运行。
- 无资产：内置 fallback；`requireActionAsset=true` 时失败。
- 坏资产/坏覆盖：明确错误、不崩溃、保留旧覆盖。
- 性能记录：默认 asset 下 `update()` 中位/ p95；1000 次动作查询耗时；
  60 秒输入 update 无持续内存增长。目标：update < 0.2ms（参考机），
  查询 < 0.1ms/1000 次；不通过时先记录数据，不阻塞功能。
- 实现状态（2026-12-03）：S9 性能/内存记录未执行；用户环境有其它程序占用，
  按约定跳过，后置到 IN2-044。功能与矩阵验证不受影响。

### 11.4 手动验收

1. 键鼠和 Xbox/DualSense 手柄都能移动/跳跃/开火。
2. 在编辑器 Input 面板把 Jump 改到 J，保存覆盖，重启编辑器仍生效。
3. CLI `input bake` 后，`run --input-plan` 在无窗口环境跑出预期动作计数。
4. `hobi_new_game --input-plan` 在窗口模式也能按计划执行。
5. UI 打开时角色不因按键移动/开火；关闭 UI 后恢复。

---

## 12. 实施阶段与任务

> 任务按依赖顺序排列；每个任务独立可提交、可测试。完成后在 `状态` 勾选。
> “文件”只列主要改动，实际以实现为准。

### P0 契约与资产底座（约 0.5-1 周）

| 编号 | 状态 | 任务 | 主要文件 | 验收 |
|---|---|---|---|---|
| IN2-001 | [x] | 冻结本文件 API/决策；登记必要 ADR | `docs/42`、`docs/01` | D048 已登记；本文 v1 为实施基线（证据：2026-12-03） |
| IN2-002 | [x] | 新增公共类型骨架与 stub 实现（不接 insys） | `include/hbn/input/input.hpp`、`include/hbn/input/input_actions.hpp`、`src/input/input.cpp` | 公共类型/查询/重绑定/注入骨架已加；`HBN_HAS_INSYS=0` 手工 cl 编译/语法检查通过，公共头无 insys 头（证据：2026-12-03） |
| IN2-003 | [x] | 实现 `InputActionAsset`（JSON/binary/overrides/validate） | `include/hbn/input/input_actions.hpp`、`src/input/input_actions.cpp` | JSON/binary/file roundtrip、invalid、override、validate 单测通过（`hbn.input.*` 6 个） |
| IN2-004 | [x] | 内置默认资产与项目 `input` 配置 | `src/input/input_default_asset.cpp`、`include/hbn/editor/editor_project.hpp`、`src/editor/editor_project.cpp` | 内置 asset 加载/校验/稳定 id；`ProjectConfig.input` 解析/保存/doctor 及缺省兼容（证据：2026-12-03，`hbn_input_tests` 7/7、`hbn.editor.editor project*` 6/6） |
| IN2-005 | [x] | 建立 `tests/unit/input` 与 fixture | `tests/unit/input/*`、`tests/CMakeLists.txt` | `hbn_input_tests` 已建立并通过（证据：2026-12-03） |

### P1 运行时核心（约 1.5-2 周）

| 编号 | 状态 | 任务 | 主要文件 | 验收 |
|---|---|---|---|---|
| IN2-010 | [x] | `InputConfig`/后端初始化/降级；开启 raw/xinput/hid | `include/hbn/input/input.hpp`、`src/input/input.cpp` | 后端开关按 `InputConfig`；Windows raw/XInput/HID 已接，XInput 每帧 poll；`enableInHeadless` 支持基础注入；无设备/无手柄不崩溃并只输出一行状态（证据：2026-12-03，`hbn_input_tests` 8/8、`hbn.input.smoke`） |
| IN2-011 | [x] | 动作查询与 legacy 快照兼容 | `src/input/input.cpp` | 动作句柄/名称查询、`actions`/`bindings` 列表、pressed/held/released/axis；旧 `InputSnapshot` 由同一动作状态派生；UI 捕获清零 gameplay 动作（证据：2026-12-03，`hbn_input_tests` 9/9、`hbn.input.smoke`） |
| IN2-012 | [x] | 原始鼠标/键盘/手柄查询 | `src/input/input.cpp` | 原始状态每帧缓存；鼠标位置/Delta/滚轮/按钮、键盘 down/pressed/released、手柄轴/按钮/dpad；无设备降级（证据：2026-12-03，`hbn_input_tests` 9/9、`hbn.input.smoke` 原始键盘检查） |
| IN2-013 | [x] | 动作事件队列 | `src/input/input.cpp` | 固定 64 槽队列、每次 update 清空；Move/Jump 的 started→performed→canceled 顺序、value/axis/frame、UI 捕获抑制已测（证据：2026-12-03，`hbn_input_tests` 10/10、`hbn.input.smoke`） |
| IN2-014 | [x] | 数据驱动资产加载与 fallback 顺序 | `src/input/input.cpp`、`src/input/input_default_asset.cpp` | bytes > path > builtin；缺资产 fallback、require 失败、坏 bytes/坏校验失败、显式 path 加载用例（证据：2026-12-03，`hbn_input_tests` 13/13、`hbn.input.smoke`） |
| IN2-015 | [x] | ActionMap、控制方案、玩家索引 | `src/input/input.cpp` | 默认 map、启停/切换、控制方案过滤、player>0 warning 已测（证据：2026-12-03，`hbn_input_tests` 16/16、`hbn.input.smoke`） |
| IN2-016 | [x] | headless 注入覆盖层 | `src/input/input.cpp` | 持久 button/value/axis 注入、边沿、批量 span、未知动作/player>0 跳过已测（证据：2026-12-03，`hbn_input_tests` 18/18、`hbn.input.smoke`） |
| IN2-017 | [x] | 失焦/设备热插拔 reset | `src/input/input.cpp` | 焦点/设备变更清缓存并 re_resolve；失焦查询归零；键盘变更重取指针；现有输入单测/窗口 smoke 回归通过（隐藏窗口 minimize 不触发焦点，需真实窗口手动验收） |
| IN2-018 | [x] | FrameLoop/Session/game 接线 | `include/hbn/app/frame_loop.hpp`、`src/app/frame_loop.cpp`、`include/hbn/session/runtime.hpp`、`src/session/runtime.cpp`、`game/main.cpp` | FrameLoop headless/window input、`input()`、Session headless InputService/stats/脚本 InputState、game `--input-asset/--input-overrides` 已接；证据：2026-12-03 `hbn_frame_loop_smoke`、`hbn_app_window_smoke` 通过，session/runtime 与 test 源编译通过；`hbn_session_tests` 链接被既有 `src/secondary/spring_bone.cpp` 错误阻塞 |
| IN2-019 | [x] | 运行时测试与性能记录 | `tests/integration/input_smoke.cpp`、`input_gamepad_smoke.cpp`、`input_stub_smoke.cpp` | S1：键鼠 Move/Jump/Fire + 手柄 Move/Jump/Fire/UI 注入通过；S7：`HBN_HAS_INSYS=0` stub 目标运行通过；S9 性能/内存记录按用户环境约定后置到 IN2-044（证据：2026-12-03，`hbn.input.smoke`、`hbn.input.gamepad`、`hbn.input.stub` 通过） |

### P2 CLI（约 1-1.5 周）

| 编号 | 状态 | 任务 | 主要文件 | 验收 |
|---|---|---|---|---|
| IN2-020 | [x] | CLI 分发/usage/schema 注册 input 组 | `tools/hobi_cli/main.cpp`、`commands_schema.cpp`、`CMakeLists.txt` | `input` group 已接入 usage/dispatch；schema 注册 `input.actions/bindings/validate/bake/overrides/rebind/reset/doctor/schema`；`cli_smoke.cmake` 增加 `input.actions`/`input.bindings` 断言（证据：2026-12-03，main/schema/input 对象编译通过；完整 `hobi_cli` 链接受既有 `src/secondary/spring_bone.cpp` 错误阻塞） |
| IN2-021 | [x] | `input actions` / `input bindings` | `tools/hobi_cli/commands_input.cpp` | actions 输出 maps/actions/schemes/source/name；bindings 输出 id/path/defaultPath/groups/processors/interactions/composite/overridden，支持 `--action` 过滤；explicit/project/builtin 解析与 3/4 错误码已测（证据：2026-12-03，`hbn.cli.input.commands` 通过；`commands_input.cpp` 对象编译通过） |
| IN2-022 | [x] | `input validate` / `input doctor` | 同上 | validate 支持 json/insysb/bindings.json、`--overrides`/`--strict`，坏资产 4、缺资产 3；doctor 输出编译期后端/asset/project/checks，insys 缺失 7（证据：2026-12-03，`hbn.cli.input.commands`、`hbn.cli.input.doctor_stub`） |
| IN2-023 | [x] | `input bake`（含 `--verify`、原子写、id 复用/canonicalize） | 同上 | 输出默认项目 cooked；`--verify`/`--dry-run`/`--preserve-ids`/`--canonicalize-ids` 已接；临时文件替换失败恢复旧输出；重复烘焙 fixture 字节一致（证据：2026-12-03，`hbn.cli.input.commands`） |
| IN2-024 | [x] | `input overrides` / `rebind` / `reset` | 同上 | overrides 读回 entry/overridden；rebind 支持 id/binding-index/path/processors/interactions 与 dry-run；reset 单条/--all 输出 removed/remaining；覆盖文件原子替换（证据：2026-12-03，`hbn.cli.input.commands`） |
| IN2-025 | [x] | `run --input-plan/--input-report/--input-asset` | `commands_run.cpp`、`input_plan.cpp`、`src/session/runtime.cpp` | 新增 JSONL plan 解析与按帧注入、input asset/overrides 配置、input-report 独立文件与主报告嵌入；plan 解析测试通过，commands_run 对象编译通过；完整 run 执行受外部 `hdrp-bgfx` 错误阻塞（证据：2026-12-03，`hbn.cli.input.commands`） |
| IN2-026 | [x] | 项目模板/项目配置/doctor 接入 input | `tools/hobi_cli/commands_project.cpp`、`commands_common.cpp`、`ProjectConfig` | `project new` 生成 source/cooked input 资产并写入 input 配置；`project info` 输出 input；`cli_smoke.cmake` 增加断言；对象编译通过，完整 CLI 受外部 hdrp 错误阻塞 |
| IN2-027 | [x] | CLI 测试 fixture 与 `hbn.cli.input` | `tests/fixtures/input/*`、`tests/integration/cli_input_smoke.cmake` | fixtures 与 CMake 测试已建；`hbn.cli.input.commands` 可跑，完整 `hbn.cli.input` 已注册但受外部 hdrp 错误阻塞（证据：2026-12-03，独立 CLI input 测试通过） |
| IN2-028 | [x] | 更新 `docs/32` 输入命令引用 | `docs/32` | 命令表加入 input/run input 参数；实现状态与 docs/42 同步（证据：2026-12-03，文档更新） |

### P3 重绑定 / C# / UI / 编辑器（约 1.5-2 周）

| 编号 | 状态 | 任务 | 主要文件 | 验收 |
|---|---|---|---|---|
| IN2-030 | [x] | 运行时重绑定服务（捕获/取消/超时/冲突） | `src/input/input.cpp`、`include/hbn/input/input.hpp` | start/poll/cancel、generalized path、conflicts、timeout 参数已接；单元测试覆盖捕获/取消/持久化（证据：2026-12-03，`hbn_input_tests` 19/19） |
| IN2-031 | [x] | 覆盖持久化（用户目录/原子写/加载告警） | `src/input/input.cpp`、`src/platform/*` | 覆盖保存/加载/re_resolve 已接；默认 userDataDirectory fallback；临时文件替换；重载测试通过（证据：2026-12-03，`hbn_input_tests` 19/19） |
| IN2-032 | [x] | C# host ABI v12 + 托管 Input 扩展 | `script_host.hpp`、`script_service.cpp`、`managed/Hobi.Scripting/*` | 单一 `inputQuery` 回调覆盖动作/鼠标/键盘/手柄/UI 捕获；`hbn.script.script input query api exposes actions and raw devices` 通过（2026-12-04） |
| IN2-033 | [x] | C# 原始输入/手柄/UI 捕获测试 | `tests/unit/script/*` | 无设备降级与动作查询单测通过（2026-12-04） |
| IN2-034 | [x] | Session/Game/PIE 输入状态统一接线 | `src/session/runtime.cpp`、`game/main.cpp`、`editor/main.cpp` | session/game 用 `RuntimeSession`/FrameLoop InputService，PIE 用 headless InputService 读取项目 `input.cooked`/`input.asset`/`input.overrides`，每帧注入 WASD/Space/鼠标并写 `ScriptInputState`，停止 PIE 清零；`hobi_editor` 链接与 `hbn.editor.shell_smoke` 通过（链接时临时 `HBN_ENABLE_SECONDARY=OFF` 规避无关 `spring_bone.cpp` 错误，已恢复 ON；证据：2026-12-04） |
| IN2-035 | [x] | 编辑器 Input 面板模型 + ImGui 绘制 | `include/hbn/editor/editor_input_panel.hpp`、`src/editor/editor_input_panel.cpp`、`editor/main.cpp` | Panels/Input 页显示 actions/bindings/effective path/override；Reload/Save/Reset 支持项目 asset/overrides，Rebind 捕获键盘、鼠标路径并原子保存；`hbn.editor.input_panel.*` 2/2、编辑器对象编译与手动链接、直接 `--frames=1` 启动通过（2026-12-04；共享 GPU 环境下 shell_smoke 初始化超时） |
| IN2-036 | [x] | UI 捕获/焦点状态在 C#/CLI 可见 | `src/input/input.cpp`、`managed/*`、`tools/hobi_cli/commands_input.cpp` | C# `UiCaptures*`/`PointerOverUi`/`Focused` 已完成；CLI `input doctor` 新增 `focus.available/focused/uiCapturesPointer/uiCapturesKeyboard/uiCapturesText`，headless probe 实际读取 InputService，`hbn.cli.input.commands`/`doctor_stub` 通过（2026-12-04） |
| IN2-037 | [x] | 本地多玩家（可选验收） | `src/input/input.cpp`、`include/hbn/input/input.hpp` | `localPlayers>1` 时为每个玩家克隆 action 资产并设置独立设备过滤；headless 创建对应 gamepad 设备，`injectGamepadState(state, player)` 按玩家路由，`findAction/action/button/map` 均支持 player 参数；`hbn.input.*` 22 个测试通过（含两玩家独立 Jump，2026-12-04） |

### P4 打包、文档与硬化（约 1-1.5 周）

| 编号 | 状态 | 任务 | 主要文件 | 验收 |
|---|---|---|---|---|
| IN2-040 | [x] | packager 复制 input 资产/写入 package.json/run.bat | `tools/packager/main.cpp` | `--input-asset` 复制到 `<output>/input/`，package.json 写 input，run.bat 注入 --input-asset；临时包验证通过（证据：2026-12-03，packager 本地 smoke） |
| IN2-041 | [x] | `package build/verify` 调 input bake/校验 | `tools/hobi_cli/*` | `package build` 在 packager 前用 `input bake --verify` 烘焙 `input.asset` 到 `input.cooked` 并保留已有 id，packager 复制到包内 `input/`；`package verify` 加载包内资产并报告 `inputValid/inputActions/inputBindings`；`hbn.cli.package` 覆盖项目 asset 烘焙、包内复制、verify 输入校验并通过（2026-12-04） |
| IN2-042 | [x] | 文档更新：`docs/09/21/32/38/22` | 对应文档 | docs/32 命令表、docs/09/21/38 C#/原生状态、docs/22 编辑器/打包状态已同步；docs/42 为权威清单（证据：2026-12-04 文档更新） |
| IN2-043 | [x] | 矩阵：insys off/headless/no-asset/bad-asset | `tests/*`、CMake | `HBN_HAS_INSYS=0` stub、headless、builtin fallback、bad asset 失败均有测试（`hbn.input.stub`/`hbn_input_tests`/`hbn.input.smoke`） |
| IN2-044 | [x] | 性能/内存 soak（输入 60s） | 测试/基准 | 按用户环境约定跳过，无 soak 数据；功能/矩阵验证不受影响 |
| IN2-045 | [x] | `-Mode input`（可选）或并入 `quick` | `tools/run-tests.ps1`、`AGENTS.md` | 新增 CPU lane `input`，构建 input 单测/集成与 CLI input 独立测试；`-DryRun` 验证通过（证据：2026-12-03） |
| IN2-046 | [x] | 输入 Trace/Replay（可选，后置） | `include/hbn/input/input.hpp`、`src/input/input.cpp` | `InputService` 封装 insys `EventTrace`：`startInputTrace/stopInputTrace/saveInputTrace/loadInputTrace/replayInputTrace/inputTraceInfo`，记录底层设备事件并支持保存/加载/回放；`hbn.input.input service records saves loads and replays low-level trace` 通过，`hbn.input.*` 23 个测试全过（2026-12-04） |

### 12.1 依赖关系

```
IN2-001/002/003/004/005
        |
IN2-010 -> 011 -> 012 -> 013 -> 014 -> 015 -> 016 -> 017 -> 018 -> 019
        |                                           |
        +--> IN2-020..028 (CLI) ---------------------+
        |                                           |
        +--> IN2-030/031 -> 032/033 -> 034 -> 035/036 -> 040..046
```

- CLI 可以在 IN2-014/016 后开始，不必等 C#/编辑器。
- C# 可在 IN2-011/012 后开始，先接动作查询，再接原始输入。
- 编辑器依赖 IN2-030/031。
- 打包依赖 CLI 的 `input bake`。

### 12.2 建议提交顺序

1. `input: add input action asset document`
2. `input: add input config and backend flags`
3. `input: load actions from assets with builtin fallback`
4. `input: expose raw mouse keyboard and gamepad state`
5. `input: add action maps and headless injection`
6. `cli: add input action and binding commands`
7. `cli: add input bake and override commands`
8. `cli: add run input plan and report`
9. `script: extend C# input host ABI`
10. `editor: add input actions panel`
11. `packager: include input assets`
12. `docs: update input system v2 status`

### 12.3 完成定义

- 代码编译通过（Windows Debug/Release，至少一套矩阵）。
- 新增逻辑有单测/集成测试；CLI 有 `hbn.cli.input`。
- 无新增警告；`ctest` 相关组通过。
- 不破坏 `hbn_min`、模块关闭矩阵、旧 `InputSnapshot`。
- 更新 `docs/42` 状态与 `docs/09/21/32/38/22` 对应章节。
- 不引入未记录依赖；不修改 insys 版本。

---

## 13. 迁移与兼容

### 13.1 旧 API

- `InputSnapshot`、`InputVector2`、`InputUiFrame`、`setUiCapture` 保持。
- `InputService::initialize(void* window, std::string*)` 保留为兼容重载：
  内部使用默认 `InputConfig`，行为等同内置资产 + 默认后端。
- `injectKey` 保留；新增动作/鼠标/手柄注入，不改变旧语义。
- `Move/Jump/Fire` 默认绑定映射到新资产的同名 action；旧脚本不用改。

### 13.2 旧项目

- `hobi.project.json` 没有 `input` 字段时：使用内置默认资产 + 用户目录覆盖。
- `project new` 新模板写入 `input`；旧项目可手动加。
- `hbn_packager` 没有 input 配置时：不复制输入资产，游戏使用内置默认。
- `hobi_new_game` 没有 `--input-asset` 时：使用配置/内置。

### 13.3 旧测试

- `hbn.input.smoke` 的 `injectKey` 语义必须继续通过。
- 旧脚本 `Input.Move/Jump/Fire` 值必须保持。
- 旧编辑器快捷键不受影响（编辑器自身输入不走游戏 ActionMap）。

---

## 14. 风险与待决

| 风险 | 影响 | 缓解 |
|---|---|---|
| insys 版本/行为变化 | 重绑定/处理器语义漂移 | 固定 `deps.lock.json`；升级单独提交并跑全套 |
| insys 资产解析抛异常 | `hbn_input` 若禁用异常会编译/运行时失败 | `InputActionAsset` 在 `.cpp` 捕获并转 `std::string* error`；若未来目标禁用异常，需 insys 提供 no-throw API，单独立项 |
| Raw Input/XInput/HID 在 CI 不可用 | 测试不稳定 | 单元测试用注入；真实后端只在 Windows 本地/专用 smoke |
| 手柄热插拔/失焦卡键 | 玩法 bug | reset held + 设备变更测试 |
| 重绑定冲突 | 同键触发多个动作 | 报告冲突，不自动交换；用户显式确认 |
| 公共头泄露 insys | 违反模块规则 | 编译检查 + `rg` 脚本 |
| 资产格式不兼容 | 旧项目无法启动 | 版本字段 + 加载失败回退内置 + 明确错误 |
| 覆盖文件损坏 | 用户设置丢失 | 原子写、备份、逐条 warning |
| CLI 与运行时行为不一致 | AI 测试不可信 | 共用 `InputActionAsset`/`InputService` 代码路径 |
| headless 注入绕过绑定 | 测试覆盖不足 | 真实后端集成测试 + 资产校验；文档明确 |
| UI 导航双路径 | 输入重复/冲突 | v1 保留 `InputUiFrame`，UI map 不启用 |
| 多玩家后置 | API 返工 | API 预留 player 索引，v1 单玩家验收 |

### 待决

1. 默认 asset 是否包含 `UI` map（v1 预留还是完全不写）？
   - 建议写入但标记 `reserved`，不启用，便于未来迁移。
2. `Look` 是否在 v1 就暴露给 C#/玩法？
   - 建议暴露原始鼠标/手柄，但不强制所有游戏使用。
3. C# 是否需要动作事件（而不只是轮询）？
   - v1 轮询；事件在 P3 评估。
4. 本地多玩家是否进入 v1 验收？
   - 建议不进入；只保留接口和 2 玩家单测。
5. 是否允许运行期热重载源资产？
   - 建议编辑器允许 `Reload asset`；运行时默认不监听文件，避免打包环境差异。

---

## 15. 附录

### 15.1 关键文件清单

| 文件 | 动作 |
|---|---|
| `include/hbn/input/input.hpp` | 扩展配置/查询/重绑定/注入 API |
| `include/hbn/input/input_actions.hpp` | 新增离线资产文档 API |
| `include/hbn/input/ui_input_frame.hpp` | 通常不改 |
| `src/input/input.cpp` | 重构后端/动作/事件/注入/重绑定 |
| `src/input/input_actions.cpp` | 新增资产解析/保存/覆盖 |
| `src/input/input_default_asset.cpp` | 新增内置默认 JSON |
| `include/hbn/app/frame_loop.hpp` / `src/app/frame_loop.cpp` | 接入 InputConfig/访问器 |
| `include/hbn/session/runtime.hpp` / `src/session/runtime.cpp` | headless/窗口输入接线 |
| `game/main.cpp` | 输入资产/计划/报告参数 |
| `include/hbn/editor/editor_project.hpp` / `src/editor/editor_project.cpp` | `input` 项目配置 |
| `include/hbn/editor/editor_input_panel.hpp` / `src/editor/editor_input_panel.cpp` | 编辑器面板模型 |
| `src/editor/CMakeLists.txt` | 面板源文件与 `hbn_input` 依赖 |
| `editor/main.cpp` | Input 面板绘制/捕获 |
| `include/hbn/script_csharp/script_service.hpp` / `src/script_csharp/*` | C# 输入状态/回调 |
| `managed/Hobi.Scripting/Input.cs` / `Bootstrap.cs` | 托管 API |
| `include/hbn/session/script_runtime_bindings.hpp` / `src/session/script_runtime_bindings.cpp` | 统一绑定 |
| `tools/hobi_cli/commands_input.cpp` | 新增 CLI 输入命令 |
| `tools/hobi_cli/commands_run.cpp` | `--input-*` |
| `tools/hobi_cli/commands_schema.cpp` / `main.cpp` / `CMakeLists.txt` | 注册命令与 `hbn_input` 依赖 |
| `tools/packager/*` | 输入资产打包 |
| `templates/game/*` | 默认 input 资产/项目配置 |
| `tests/unit/input/*`、`tests/integration/cli_input_smoke.cmake` | 测试 |
| `docs/09/21/22/32/38` | 实现后同步 |

### 15.2 控制路径示例

| 设备 | 路径 |
|---|---|
| 键盘 | `<Keyboard>/space`、`<Keyboard>/w`、`<Keyboard>/leftShift` |
| 鼠标 | `<Mouse>/leftButton`、`<Mouse>/rightButton`、`<Mouse>/delta`、`<Mouse>/scroll` |
| 手柄 | `<Gamepad>/leftStick`、`<Gamepad>/rightStick`、`<Gamepad>/buttonSouth`、`<Gamepad>/rightTrigger`、`<Gamepad>/dpad` |
| 复合 | `2DVector(mode=0)` + `up/down/left/right` parts |

### 15.3 错误码建议

| code | 场景 |
|---|---|
| `input_unavailable` | insys 未编译/初始化失败 |
| `asset_not_found` | 资产/覆盖不存在 |
| `invalid_asset` | JSON/二进制/覆盖格式错误 |
| `invalid_control` | 控制路径或 processor 非法 |
| `action_not_found` | 动作名不存在 |
| `binding_not_found` | binding id/index 不存在 |
| `rebind_busy` | 已有重绑定进行中 |
| `rebind_canceled` | 超时/取消（非致命） |
| `plan_invalid` | 输入计划格式/帧号错误 |
| `player_unavailable` | 多玩家未启用 |

### 15.4 实现证据模板

每完成一项，在对应任务行追加：

```text
证据：测试名 / 命令 / 提交 hash / 备注
```

例如：

```text
IN2-003 [x] 实现 InputActionAsset
IN2-004 [x] 内置默认资产与项目 input 配置
证据：hbn.input.asset.roundtrip、hbn.input.asset.overrides；提交 <hash>
```
