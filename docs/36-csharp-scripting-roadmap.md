# 36 C# 游戏脚本能力补全总规划

## 0. 文档状态

- 状态：规划稿，2026-12-03；等待按阶段实施。
- 定位：把当前「M9 核心运行时可用」补到「通用游戏逻辑可用」，不是做 Unity 兼容层。
- 用户已确认的方向：
  1. 先做通用底层，不先绑定 2D 或 3D 单一形态。
  2. C# API 保持 ECS 风格，继续用 `Entity` + 组件 + 服务 helper。
  3. 运行时 UI 继续用 RmlUi/RML，C# 负责元素绑定、事件和数据。
  4. 文档采用「总规划 + 分册」，每册可独立实现和验收。
- 相关文档：`docs/09-scripting.md`、`docs/21-script-api.md`、`docs/08-audio-and-ui.md`、
  `docs/07-animation-camera-timeline.md`、`docs/04-ecs-world.md`、`docs/06-assets-and-scene.md`、
  `docs/10-editor.md`、`docs/17-testing-and-perf.md`。

## 1. 结论与目标

当前 C# 脚本已经能完成生命周期、热重载、State、Transform、物理、角色控制器、
2D 物理、VFX、Video、部分 Nav/行为树，但还不是「只用 C# 就能做完整游戏」：

- `Entities.Create` 支持 Name/LocalTransform，`Entity.Add/Remove<T>` 支持 POD 组件，
  `Entities.Count/FindAll/TryFindByName` 支持单组件与名字查询，`Entity.Name`/
  `Parent`/`SetParent`/`GetChildren`、`Scripts.Attach/Detach/Has` 与 `Prefab.Exists/Instantiate` 已可用；尚不能
  操作 bridge 组件；
- 不能按 Tag、多组件集合或空间范围查询实体；
- UI 只有 `SetText`/`SetVisible`，没有点击、值变更、文档句柄、数据绑定扩展；
- UI、`Scene.Load`、Nav/行为树回调已在 `hbn_session` 统一接线；普通 `hobi_new_game --scene`
  和 CLI 已使用，编辑器 PIE 仍待迁移；
- 没有动画/Animator API；
- 输入只有 `Move`/`Jump`/`Fire` 三个固定动作；
- 音频、资产、存档等只有最小接口。

本规划的目标是补齐以下闭环：

1. **实体与关卡构建**：运行时生成实体、实例化 Prefab、增删 POD 组件、查询父子/名字/组件。
2. **输入与场景流程**：动作映射、鼠标/键盘/手柄、场景加载/重载/卸载、时间缩放与暂停。
3. **UI 交互**：RML 文档句柄、元素读写、点击/值变更事件、数据绑定、UI 捕获状态。
4. **角色表现**：AnimationPlayer 的播放、暂停、速度、层、事件、根运动；混合树/IK 后置。
5. **服务补全**：音频控制、资产加载、存档/读档、本地化查询、失败降级。
6. **垂直切片验收**：新增一个只用 C# 脚本驱动的示例，覆盖生成角色、移动、UI 和场景切换；
   有可复用动画资产时纳入动画验收。

非目标（本规划不做）：

- Lua/Python 后端；
- Unity `GameObject`/`MonoBehaviour` 兼容层；
- 网络同步、服务器、完整存档系统；
- 任意复杂反射/脚本动态代码生成；
- 脚本内直接访问原生指针、线程、文件系统；
- 在脚本中绕过 `CommandBuffer` 做结构性修改。

## 2. 当前实现核实（2026-12-03）

| 能力 | 当前状态 | 证据 |
|---|---|---|
| hostfxr/ALC/热重载/State | 已可用 | `managed/Hobi.Scripting/Bootstrap.cs`、`tests/unit/script/test_script.cpp` |
| ScriptBehaviour 生命周期 | 已可用 | `managed/Hobi.Scripting/ScriptBehaviour.cs` |
| Transform/Exists/Destroy | 已可用 | `tests/unit/script/test_script.cpp` 的 managed entity API 用例 |
| 组件 Get/Set/Has | 14 类生成组件（含 5 个 bridge） | `tools/scripting_components.json`、`GeneratedComponents.cs` |
| 实体创建/Prefab 实例化 | 已可用 | `Entities.Create` 与 `Prefab.Exists/Instantiate`；实例化经 `instantiateDeferred` |
| 组件增删 | POD 已可用；bridge 拒绝 | `Entity.Add/Remove` 走 `CommandBuffer`，`Collider2D`/`WheeledVehicle2D`/Planar bridge 返回 false |
| 实体查询 | 名字/单组件已可用 | `Count/FindAll/TryFindByName`；Tag/多组件/空间查询后置 |
| 父子层级 | 已可用 | `Entity.Name`、`Parent`、`SetParent`、`GetChildren`；keepWorld 基本情形 |
| 脚本组件 | 已可用 | `Scripts.Attach/Detach/Has`，经 `CommandBuffer` 增删 `hbn::Script` |
| UI | 文档句柄 + 文本/值/样式/数据/捕获；事件待接 | `managed/Hobi.Scripting/Ui.cs`、`hbn.ui.*` |
| UI 事件 | 点击/委托/值变更已接 | `UiDocument.OnClick/OnClickDelegated/OnValueChanged`；实例销毁自动退订 |
| UI 宿主接线 | session/普通 game/editor PIE 已接；legacy game 未接 | `hbn_session`/PIE 通过 `applyServices` 传入真实 `UiService`；legacy 技术演示路径仍无 UI 服务 |
| Scene.Load | session/普通 game/编辑器 PIE 已接 | `ScriptRuntimeBindings.loadScene` 接 `RuntimeSystems::loadScene`；PIE 走 request/status 队列 |
| 动画 | **缺失** | `AnimationPlayer` 非 POD，未在 C# 生成组件清单 |
| 输入 | 固定三动作 | `src/input/input.cpp` 内建 Move/Jump/Fire |
| Nav/BehaviorTree | session 已接 | `Nav`/`BehaviorTree` 走服务；无服务时回退组件 |
| 运行时统一接线 | session/普通 game 已完成 | `script_runtime_bindings.cpp` 集中注册；编辑器 PIE 输入/场景/debug/video/physics/audio/animator/UI 已共用，nav 待迁移 |

## 3. 规划决策

以下编号是本规划内部决策，实施前再登记到 `docs/01-decisions.md`：

- **G1**：通用底层优先。顺序为「接线修复 → 实体/Prefab → 输入/场景 → UI → 动画 → 服务」。
- **G2**：保持 ECS 风格。C# 继续使用 `Entity(PersistentId)`、组件 `Get/TryGet/Set/Has` 和服务 helper；
  不引入 `GameObject`、场景图节点类或 Unity 反射生命周期。
- **G3**：所有结构性变更经 `CommandBuffer`，在 `EndFrame` flush；脚本内创建实体/加组件后，
  同一帧只能通过返回的 `PersistentId` 排后续命令，不能假设立即可见。
- **G4**：非 POD 能力用专用 API，不塞进通用组件生成器。动画、UI、Prefab、音频各自定义
  固定布局桥；只有 trivially copyable/standard-layout 组件走 `tools/gen_csharp.py`。
- **G5**：跨边界只传 POD、UTF-8 字符串和 `PersistentId`；字符串一律「容量查询 + 拷贝」；
  不跨 ABI 传 `std::string`、`std::vector`、entt 类型或托管对象。
- **G6**：主线程同步执行。UI 事件、动画事件、物理接触事件统一在帧边界排队后派发，
  不在 UI/RmlUi 回调栈内直接执行用户脚本。
- **G7**：可选服务缺失时返回 `false`/空实现，不崩溃；脚本错误继续按连续异常隔离。
- **G8**：每次修改 `HostApiV1` 都递增 ABI 版本（已从 v7 升到 v20），native 与
  `Hobi.Scripting` 同版本发布；旧托管 DLL 由版本检查拒绝。新字段只能追加到结构尾部，
  不改既有字段类型/顺序；版本内布局变化同样拒绝。
- **G9**：每个任务必须同时更新实现、单测/契约测试、`docs/21` 或对应分册；生成物用
  `py -3 tools/gen_csharp.py --check` 验证。

## 4. 阶段与里程碑

| 阶段 | 目标 | 分册 | 退出标准 |
|---|---|---|---|
| P0 基础接线修复 | 把已有回调接到所有运行时；修正文档与实现差距 | 本文件 §7 | UI/Scene/Nav/BT 在 game/session/editor PIE 都有明确接线；`hbn.script.*` 全绿 |
| P1 实体、组件与 Prefab | 运行时生成和组装关卡 | `docs/37` | C# 可创建实体、加/删 POD 组件、实例化 Prefab、按名字/组件查询 |
| P2 输入与场景流程 | 通用操作和场景生命周期 | `docs/38` | 动作映射、鼠标/键盘/手柄、场景加载/重载/卸载、时间缩放可用 |
| P3 UI 绑定 | RML 页面可被脚本驱动和响应 | `docs/39` | 文档句柄、文本/值/样式、点击/值变更事件、数据绑定、UI 捕获可用 |
| P4 动画 | 角色动画可脚本控制 | `docs/40` | 播放/暂停/速度/层/事件/根运动可用；混合树/IK 有明确后置范围 |
| P5 服务补全 | 音频、资产、存档、本地化 | `docs/41` | 至少完整音频播放控制、Prefab/场景/音频资产加载、基础存档 |
| P6 垂直切片验收 | 证明「C# 能做一个游戏切片」 | `docs/41` + 示例 | 示例只用脚本完成角色生成/移动/UI/场景切换；有动画资产时纳入动画，并有自动冒烟 |

P0 先做；P1 与 P2 可并行；P3/P4 依赖 P0，且应各自独立提交；P5 不阻塞 P1–P4。

## 5. 分册清单

| 文档 | 内容 | 状态 |
|---|---|---|
| `docs/36-csharp-scripting-roadmap.md` | 总规划、阶段、验收、测试矩阵 | 本文件 |
| `docs/37-csharp-entity-prefab-api.md` | 实体创建、组件增删、查询、父子、脚本、Prefab 实例化 | 进行中（ENT-008 完成） |
| `docs/38-csharp-input-scene-runtime.md` | 输入动作、鼠标/键盘/手柄、场景加载/重载、时间 | 已完成（Input/Scene/Time；编辑器宿主迁移 RT-001b 待办） |
| `docs/39-csharp-ui-binding.md` | RML 文档句柄、元素读写、点击/值事件、数据绑定 | 进行中（UI-001~UI-009 完成） |
| `docs/40-csharp-animation-api.md` | AnimationPlayer 播放控制、层、事件、根运动 | 待实施 |
| `docs/41-csharp-service-and-demo.md` | 音频/资产/存档/本地化、垂直切片示例 | 待实施 |

实施时需要同步更新的现有文档：

- `docs/09-scripting.md`：实现状态、ABI 版本、回调列表；
- `docs/21-script-api.md`：面向脚本作者的新 API 和限制；
- `docs/08-audio-and-ui.md`：UI 事件/数据绑定状态；
- `docs/07-animation-camera-timeline.md`：动画事件到脚本的接线；
- `docs/06-assets-and-scene.md`：Prefab/场景加载的脚本侧入口；
- `docs/10-editor.md`：编辑器 PIE 的脚本服务接线；
- `docs/17-testing-and-perf.md`：新增测试与预算；
- `docs/13-roadmap.md`、`docs/18-preflight-checklist.md`：里程碑状态。

## 6. 通用接口约定

### 6.1 句柄

- 实体：`Entity` 包装 `PersistentId`，跨帧稳定；创建后到 `EndFrame` 前 `Exists()` 为 `false`。
- UI 文档：`UiDocument` 包装 `uint32` handle；`UnloadDocument` 后句柄失效。
- 动画层/事件：用 int 索引和固定上限，不暴露原生容器。
- Prefab 实例：返回根 `Entity`；子实体用 `Entity.Children`/`GetParent` 或查询 API 获取。

### 6.2 字符串

所有字符串跨 ABI 使用：

1. 调用方先传 `nullptr, 0` 查询字节长度；
2. 分配缓冲区后再次调用拷贝；
3. 空字符串和无效句柄返回 `false`，不抛原生异常。

### 6.3 事件派发顺序

建议统一为：

1. `BeginFrame`：输入采样、时间推进；
2. `Update`：UI 事件、物理事件、动画事件在脚本 `OnUpdate` 前派发；
3. `OnUpdate` / `OnLateUpdate`；
4. `EndFrame`：`CommandBuffer` flush、UI 布局收尾。

事件回调中禁止销毁正在遍历的 UI 文档；结构性操作只入队。

### 6.4 失败与降级

- 服务未接线：返回 `false`，首次调用可记录一次 warning；
- 非法句柄：返回 `false`，不访问注册表；
- 组件类型未注册：`NotSupportedException`（保持现有行为）；
- 脚本异常：记录堆栈，连续 5 次禁用实例；
- 热重载失败：保留旧程序集和旧状态。

## 7. P0 基础接线修复

P0 不新增游戏能力，先把「文档说已接、实际没接」补齐，避免后续 API 建在空回调上。

### BASE-001 统一运行时绑定

- 状态（2026-12-04）：session 与编辑器 PIE 的输入/场景矩阵已接入。
  `hbn_session` 与编辑器 PIE 通过 `ScriptRuntimeBindings::applyInputAndScene` 统一安装
  `inputQuery`/`sceneRequest`/`sceneStatus`；普通 `hobi_new_game --scene`、
  `--scene-runtime` 与 `hobi_cli run` 走同一绑定（P2c）。编辑器 PIE 的 debug/video/
  physics/physics2D/joint/ragdoll/vehicle/character 已迁到 `ScriptRuntimeBindings`；
  audio/animator/UI 通过 `applyServices` 接入并在 PIE stop 清理；nav 仍由编辑器独立系统管理。
- 在 `hbn_session` 或应用组合层增加 `ScriptRuntimeBindings`，集中注册：
  audio/video/asset/physics/physics2d/character/joint/ragdoll/vehicle/nav/behavior_tree/ui/scene。
- `hobi_new_game`、`hobi_cli run`、编辑器 PIE 复用同一绑定，避免三套漂移。
- `hbn_script_csharp` 只保留 setter，不依赖 UI/音频模块。

验收：`grep` 生产代码中每个 `set*Callback` 至少有一个调用点；缺少服务的构建仍可编译。
当前 `ScriptRuntimeBindings::apply` 覆盖服务 setter，`applyInputAndScene` 供嵌入宿主保留自身
回调；`script runtime bindings install input and scene request callbacks` 50 断言通过。

### BASE-002 UI 最小接线

- 状态（2026-12-03）：session 与普通 `hobi_new_game --scene` 已接入真实 `UiService`；
  旧 `Ui.SetText/SetVisible` 按元素 id 映射到 `UiService::latestDocument()`，无文档时返回
  `false`。legacy 技术演示路径与编辑器 PIE 当前没有统一 `UiService`，随 UI-008 接入。
- 在 game/session/editor PIE 注册 `setUiSetTextCallback`、`setUiSetVisibleCallback`。
- 先保持现有「按 element id」语义；无 UI 服务时返回 `false`。
- 单元测试用真实 `UiService` 内存文档验证文本/可见性。

验收：`hbn.script.ui` 通过；游戏内 `Ui.SetText` 不再恒为 false。

### BASE-003 Scene.Load 接线

- 状态（2026-12-03）：`hbn_session` 已把 `ScriptRuntimeBindings.loadScene` 接到
  `RuntimeSystems::loadScene`；P0 仍只允许加载一次，重复请求返回
  `runtime systems already loaded a scene`。`ScriptService` 记录失败原因到
  `lastError()`，`RuntimeSystems`/`RuntimeStats` 也会回退读取它。面向脚本的
  `Scene.LastError`/`IsLoading` 属性留到 SCENE-004。
- 把 `setSceneLoadCallback` 接到运行时场景服务；明确「只允许加载一次」还是「可重载」，
  P0 先按现有 session 行为返回明确错误。
- 记录拒绝原因到脚本 `lastError`，避免静默 false。

验收：单测 + `hbn.integration.game_loop`；加载不存在场景返回可诊断错误。
已通过：`hbn.script.script scene api delegates scene loading`、
`hbn.session.runtime session forwards script scene load rejection`、
`hbn.session.runtime session reports missing script scene path`、`hbn.integration.game_loop`、
`hbn.integration.game_scene_runtime`。

### BASE-004 Nav/BehaviorTree 接线

- 状态（2026-12-03）：`hbn_session` 已把 `NavMeshService`/`NavAgentSystem` 和
  `BehaviorTreeService` 传给 `ScriptRuntimeBindings`。`Nav.SamplePosition/IsPathPending/Warp`
  与 `BehaviorTree` 黑板/`Restart/Halt/GetStatus` 走服务；`SetEnabled/IsEnabled` 仍由 host
  bridge 回退组件。无 NAV/AI 服务时回调为空，`Nav.Warp` 仍只改 `LocalTransform`。
- game/session 注册 Nav 和 BehaviorTree 回调；无 NAV/AI 模块时回退到组件。
- 补 `docs/35`/`docs/25` 的「运行时接线状态」。

验收：`-Mode ai` 相关用例；无服务时 `Nav.Warp` 仍只改 Transform。
已通过：`hbn.session.script runtime nav bindings use nav services`、
`hbn.session.script runtime behavior tree bindings use ai service`、
`hbn.script.script nav advanced api bridges callbacks and fallback`、
`hbn.script.script behavior tree callbacks override component fallback`。

### BASE-005 文档与 ABI 对齐

- 状态（2026-12-03）：已完成。`docs/09` 增加 ABI v7 回调表、x64 布局与版本策略
  （ENT-001 已升到 v8）；`docs/09`/`docs/21` 已把「脚本可创建实体」「UI 已委托」改为实际状态。
- 契约测试当时固定 v7 版本/结构大小/关键偏移，并验证旧托管版本与空函数表被拒绝；
  managed 侧 `Bootstrap.Initialize` 改为要求 `api->Size == sizeof(HostApiV1)`；
  ENT-001 已把该测试升级到 v8。
- 更新 `docs/09`、`docs/21`：把「脚本可创建实体」「UI 已委托」等描述改成实际状态；
- 在 `docs/09` 记录 ABI v7 当前回调表和新增版本策略（ENT-001 已更新到 v8）；
- 增加一个契约测试：ABI 版本/结构大小/旧 DLL 拒绝。

验收：`py -3 tools/gen_csharp.py --check`；`hbn.script.*` 全绿。
当时已通过：`py -3 tools/gen_csharp.py --check`、`hbn.script.script host ABI contract`、
`hbn.script.script host loads a managed project and runs lifecycle`。

### ENT-001 ABI v8 回调与 setter

- 状态（2026-12-03）：已完成。`HostApiV1` 从 600 字节扩到 720 字节，在结构尾部新增
  `createEntity`、`addComponent`、`removeComponent`、实体名字/查询、父子、脚本 attach/detach、
  Prefab exists/instantiate 共 15 个回调；C# `HostApiV1` 镜像同步，ABI 版本升到 v8。
- `ScriptService` 增加对应 15 个 setter；ENT-002～ENT-007 已接入 create/组件/查询/名字/父子/脚本/Prefab。
  缺服务或未接回调时保持返回 false。
- 契约测试固定 v8 版本、720 字节大小、`createEntity`/`prefabInstantiate` 偏移，并拒绝 v7 及以下。

验收：v8 契约测试与 managed 生命周期通过；旧 v7 托管 DLL 被拒绝。

### ENT-002 CreateEntity/DestroyEntity

- 状态（2026-12-03）：已完成。新增 native `createEntity` bridge，`Entities.Create` 在
  `CommandBuffer` 中创建 `PersistentId + Name(可选) + LocalTransform`；返回句柄在
  `EndFrame` 前不可见。`Entities.Destroy`/`Entity.Destroy` 均走 `CommandBuffer`。
- 测试 `hbn.script.script entity create queues name and transform` 验证 flush 前不可见、
  flush 后 Name/Position/Rotation/Scale 正确；既有销毁用例保持通过。
- 后续组件查询、父子维护、脚本 attach/detach、Prefab 分别由 ENT-004～ENT-007 推进。

验收：创建/销毁相关单测通过；无 `-Mode full`/全量 smoke。

### ENT-003 AddComponent/RemoveComponent

- 状态（2026-12-03）：已完成。生成器新增 `componentAdd/componentRemove` dispatch；
  `Entity.Add/Remove<T>` 经 `CommandBuffer::withComponent(PersistentId, ...)` 排队，
  支持生成清单中的 POD 组件；`Collider2D`/`WheeledVehicle2D` 返回 0。
- 测试 `hbn.script.script entity create queues name and transform` 已覆盖同帧
  `Create → Add Layer → Remove LocalTransform`、flush 后组件可见性及 bridge 拒绝。
- 查询/父子/名字/脚本 attach/Prefab 已由 ENT-004～ENT-007 完成。

验收：POD 增删与 bridge 拒绝用例通过；未跑全量 smoke。

### ENT-004 Count/FindAll/FindByName

- 状态（2026-12-03）：已完成。生成器新增 `componentCount/componentQuery` dispatch，
  支持 POD 与 bridge 组件；`FindAll` 按调用方缓冲区填充并返回总数，
  `TryFindByName` 精确匹配 `Name` 并返回 `PersistentId`。
- 测试 `hbn.script.script entity query counts finds and reports totals` 覆盖
  `Count<LocalTransform>`、容量不足时的 `FindAll` 总数、bridge 组件查询、
  名字命中/缺失。
- `Name` 属性与父子层级已由 ENT-005 完成；脚本 attach 已由 ENT-006 完成；Prefab 已由 ENT-007 完成。

验收：查询相关单测通过；未跑全量 smoke。

### ENT-005 Name/Parent/Children/SetParent

- 状态（2026-12-03）：已完成。`Entity.Name` 通过 `getEntityName/setEntityName` 读写；
  `Parent`、`SetParent`、`GetChildren` 维护 `Parent` 与 `Children` 两侧，支持
  同名去重、自引用/环检测和 `keepWorld` 基本平移保持。
- 测试 `hbn.script.script entity hierarchy reparents children and preserves world position`
  覆盖 keepWorld 平移、非 keepWorld 本地位置、父子/子列表刷新、自引用/环拒绝、
  名字读写；未跑全量 smoke。

验收：父子与名字相关单测通过；Prefab 已由 ENT-007 完成。

### ENT-006 Scripts.Attach/Detach/Has

- 状态（2026-12-03）：已完成。`Scripts.Attach`/`Detach` 经 `CommandBuffer` 增删
  `hbn::Script`；`Attach` 不立即创建实例，`ScriptUpdateSystem` 下一帧接管。
- 为支持 `Scripts.Has`，`HostApiV1` 尾部追加 `hasScript`，ABI 从 v8 升到 v9，
  native/C# 镜像和契约测试同步。
- 测试 `hbn.script.script scripts attach detach and report presence` 覆盖 attach 前
  Has=false、flush 后 Has=true、`ScriptUpdateSystem` 创建实例、detach 后实例销毁和
  Has=false；未跑全量 smoke。

验收：脚本 attach/detach/has 单测通过；Prefab 已由 ENT-007 完成。

### ENT-007 Prefab.Exists/Instantiate

- 状态（2026-12-03）：已完成。native `prefabExists/prefabInstantiate` bridge 接到
  `ScriptService` 回调；运行时 `ScriptRuntimeBindings` 用注入的 `AssetService` 读取
  raw prefab 字节，`Prefab::decode` 后 `instantiateDeferred` 入队。
- 实例化缓存已解码 Prefab 直至 `EndFrame`，并修复 `Children` 队列捕获悬垂引用；
  返回根句柄，`PrefabSource` 与子层级由 Prefab 生成。
- 测试 `hbn.script.script prefab exists and instantiates from asset callbacks` 使用
  真实 `.hbnprefab` 字节覆盖 Exists/缺失、根变换、子实体/PrefabSource、缺失资产失败；
  未跑全量 smoke。

验收：Prefab Exists/Instantiate 单测通过；下一步 ENT-008 托管 API 校验。

### ENT-008 托管 API 校验与降级

- 状态（2026-12-03）：已完成。`Entities.Find(id)` 只对已 flush 且存活的
  `PersistentId` 返回 `Entity`；`Id == 0` 的默认句柄在读取、写入、Destroy、
  Transform、父子、组件和脚本操作上提前返回默认值/`false`，不进入原生 registry。
- `ComponentRegistry` 对未注册类型继续抛 `NotSupportedException`；生成器新增
  `IsBridge<T>()`，`Add/Remove` 对 `Collider2D`/`WheeledVehicle2D`/Planar bridge 返回 `false`，
  并通过 `Bootstrap.WarnOnce` 每个组件类型只记录一次 warning。
- 测试 `hbn.script.script entity create queues name and transform` 扩展为 84 个断言：
  捕获 `script` warning 校验只出现一次，覆盖未注册类型异常、默认句柄、无效 Find、
  flush 前后 Find；未跑全量 smoke。

验收：托管 API 校验与 warning 单测通过；下一步 ENT-009 集成与缺失服务降级。

### ENT-009 单测/集成/缺失服务降级

- 状态（2026-12-04）：已完成。新增缺失服务单测：无 World、无 Prefab/Asset callback 时，
  `Entities.Create/Add/Remove/Find` 与 `Prefab.Exists/Instantiate` 返回 `0`/`false`，
  不崩溃；未注册组件仍抛 `NotSupportedException`。
- 新增场景级集成测试：`SceneWriter` 编码、`SceneLoader` 加载含两个脚本的场景，
  `ScriptUpdateSystem` 连续两帧后 `Created/AddTarget/RemoveTarget` 均已 flush，
  bridge 组件拒绝和缺失 Prefab 资产不产生 `PrefabSource`。
- 测试 `hbn.script.script entity and prefab APIs degrade without world or asset callbacks`
  （53 断言）与 `hbn.script.scene scripts create and remove entities without asset service`
  （22 断言）通过；未跑全量 smoke。

验收：缺失服务降级与场景脚本集成单测通过；下一步 ENT-010 文档与生成物收尾。

### ENT-010 文档与生成物收尾

- 状态（2026-12-04）：已完成。`docs/09`、`docs/21` 补充实体/组件/Prefab 的
  `CommandBuffer`/`EndFrame` 语义与缺失服务降级；`docs/06` 记录 C# Prefab 经
  `AssetService` + `instantiateDeferred` 的路径；`docs/37` 任务与验收表同步。
- `py -3 tools/gen_csharp.py --check` 通过，生成组件镜像与 manifest 一致；
  ENT-009 的缺失服务与场景集成测试仍为定向验收用例，不跑全量 smoke。

验收：文档与生成物一致；ENT-001～ENT-010 全部完成，下一步进入后续输入/场景/UI 分册。

## 8. 测试与验收矩阵

| 层 | 命令/用例 | 覆盖 |
|---|---|---|
| 托管单测 | `dotnet build managed/Hobi.Scripting/Hobi.Scripting.csproj -c Release` | API 编译、ABI 结构 |
| 脚本单测 | `ctest -R hbn.script` 或 `.\tools\run-tests.ps1 -Mode quick -Filter "script"` | 生命周期、热重载、回调桥 |
| 游戏运行时 | `hbn.script.game_runtime`、`hbn.script.compile_runtime` | 进程级加载/编译/热重载 |
| 游戏循环 | `hbn.integration.game_loop` | 3 帧 headless |
| UI | `.\tools\run-tests.ps1 -Mode ui` | 真实 RmlUi 文档、点击/值事件 |
| 动画 | `.\tools\run-tests.ps1 -Mode anim` | AnimatorSystem + 脚本桥 |
| CLI/session | `.\tools\run-tests.ps1 -Mode cli` | `hobi_cli run`、场景运行时 |
| 全量 | `.\tools\run-tests.ps1 -Mode full` | 跨模块/ABI 变更/合并前 |

每个阶段至少包含：

1. 一条成功路径单测；
2. 一条服务缺失/非法句柄降级测试；
3. 一条热重载或重建后状态保持测试（涉及 State 时）；
4. 一条实际运行时集成测试（game 或 CLI）；
5. 性能敏感路径（实体批量创建、UI 事件、1000 实例）有预算断言。

## 9. 风险与待决

| 风险 | 影响 | 缓解 |
|---|---|---|
| ABI 频繁 bump | 托管/原生 DLL 不匹配，旧包不可用 | 每阶段一次 bump；契约测试；同版本发布 |
| `hbn_session` 与 `game` 接线重复 | 行为漂移 | BASE-001 统一绑定 |
| UI 事件重入 | 脚本在 RmlUi 回调中销毁文档 | 事件排队到帧边界；文档句柄失效检查 |
| 实体创建时序 | 脚本以为创建后立即可查 | 文档明确 `EndFrame` 后可见；测试覆盖 |
| 动画非 POD | 生成器无法覆盖 | 专用 `Animator` API + 固定布局桥 |
| 输入动作格式未定 | 自定义按键/手柄范围不清 | P2 先做默认动作 + 原始输入，动作资产后置 |
| 文档再次漂移 | 使用者按旧文档写错 | G9；每任务更新 09/21/分册 |

需要用户后续确认但已有默认值的问题：

1. 输入动作是否走项目配置文件（默认：P2 先默认动作 + 原始输入，P5 再做动作资产）。
2. UI 是否允许脚本在运行时创建新文档（默认：P3 只加载/卸载已有 RML，C# 声明式 UI 不做）。
3. 动画是否首版包含混合树/IK 参数（默认：首版只播放/层/事件/根运动，混合树/IK 二期）。
4. 存档是否需要脚本 API（默认：P5 只做基础槽位存档，不做复杂序列化）。

## 10. 实施规则

- 每个 task 单独提交，消息格式 `<scope>: <what>`；
- 先写/更新分册中的任务状态，再改代码；
- 不改名 `Hobi.Scripting`、`hbn_script_csharp`、`hbn::Script`；
- 新增依赖必须同步 `vcpkg.json`/`deps.lock.json`；
- 不提交生成物、`build*`、绝对路径；
- 渲染相关改动只在 UI 事件/动画可见性需要时动 `render_smoke`，其余按 `AGENTS.md` 的 mode 选择；
- 所有新 API 在 `docs/21` 有面向脚本作者的最小示例。

## 11. 开工顺序

1. 先完成 BASE-001～BASE-005，合并一次「接线修复」提交；
2. 按 `docs/37` 做 ENT-001～ENT-010（已完成）；
3. 按 `docs/38` 做 INP/SCENE 任务；
4. 按 `docs/39` 做 UI 任务；
5. 按 `docs/40` 做动画任务；
6. 按 `docs/41` 做服务与垂直切片；
7. P6 验收通过后，更新 `docs/13`/`docs/18`，再考虑 Lua/Python 或高级动画。
