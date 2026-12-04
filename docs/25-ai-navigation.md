# 25 AI 与导航：Recast/Detour、NavAgent、行为树（规划）

> 状态：**实现中（2026-12-04）；AI2/AI4 核心已实现并通过单测，AI5 编辑器库与主程序
> 已编译，链接/运行仍待并行 VFX 配置解锁**。
> 本文覆盖 `docs/16-post-beta-backlog.md` 第 11 项，并给出模块边界、数据格式、
> 阶段拆分、验收与风险。
> 关联：`docs/00` §3.2、`docs/01` D014/D035、`docs/03` 后置模块、`docs/04`、
> `docs/06`、`docs/10`、`docs/13`、`docs/17`、`docs/21`、`docs/23`。
>
> 结论：截至 2026-12-04，`hbn_nav` 已落地 AI2 核心（单 tile 构建/查询、
> `NavMeshService`、`NavAgentSystem`）与 `hbn_nav_bake`；`hbn_ai` 已落地
> BehaviorTree.CPP 运行时、XML/JSON 加载、内置节点与黑板/输出队列。AI2 单测
> 26/4306、AI4 单测 8/49 通过；标准 `-Mode editor` **166/166**，编辑器 shell smoke
> 与 10 次 PIE 启停（含 navmesh）已验证。
> `spikes/ai0` 仍是由 `HBN_BUILD_AI0_SPIKE` 控制的验证探针。
> 2026-12-01 用户已确认框架选择（D035）：
> - 导航用 `recastnavigation`（Recast/Detour/DetourCrowd，vcpkg、zlib、PRIVATE）。
> - 行为树用 `BehaviorTree.CPP` 4.10（vcpkg、MIT、PRIVATE）。
> - `.hbnbt` **XML 与 JSON 都支持**：XML 为权威格式，JSON 在加载/导入时由引擎
>   转换为 XML；Groot2 调试默认关闭，开发构建可选。
> - AI 配置扩展 Parcel `SceneComponent` type 25+，不使用 scene metadata。
> - **感知（Perception）归应用层**，引擎不提供 Perception 组件/系统；引擎只保留
>   NavMesh 查询与物理查询（Jolt raycast）等底层能力。
> - 首版按**完整后 Beta 范围**推进：含 cell tile 流式、DetourCrowd、编辑器、
>   C#、打包与硬化。
>
> 本文只做规划，**不改变 beta 范围**；实现前先完成第 9 节剩余待决项。

## 1. 目标与范围

### 1.1 目标

以单人可维护、可测试为前提，交付完整的后 Beta AI/导航链路：

- **导航网格烘焙**：从场景静态 `MeshRenderer`、碰撞体与地形生成 tiled navmesh；
  离线工具执行，输出确定、可重复、可校验；支持按 cell 分区与跨 cell 连接。
- **运行时查询**：最近点、投影、射线、路径、随机点、区域代价；C++ 与 C# 可用。
- **NavAgent**：目标跟随、路径重算、速度/加速度/角速度/停止距离、区域掩码、
  离网连接（跳跃/门）；DetourCrowd 避障；与 `CharacterController` 集成。
- **行为树**：使用 `BehaviorTree.CPP` 4.10 的运行时；`.hbnbt` 支持 XML 与 JSON
  （XML 权威，JSON 加载时转换为 XML）；引擎侧提供 NavAgent/动画/信号等自定义
  节点、类型化黑板、编辑器调试；BT 类型不进入公共头与 C ABI。
- **流式**：导航 tile 随 cell 加载/卸载；未加载 cell 的 agent 停用并清理路径；
  路径跨未加载 tile 时明确失败或等待，不产生瞬移/穿墙。
- **编辑器**：NavMesh 烘焙面板、agent/path/navmesh 可视化、行为树节点状态/黑板
  调试、NavAgent/BehaviorTree 检查器、PIE 运行。
- **打包**：`.hbnnav`、`.hbnbt` 与 Parcel 组件引用随包发布；打包产物可独立运行。
- **模块禁用矩阵**：AI/导航模块关闭时现有单场景 runtime/PIE/打包行为不变；
  `hbn_min` 不依赖任何 AI/导航模块。
- **应用层感知示例**：引擎不实现 FOV/听觉/记忆系统；在 `examples/` 或游戏侧用
  BT 黑板 + Jolt raycast 演示，证明接口足够，但不进入 `hbn_ai` API。

规模与预算基线（参考机，RTX 2060 级，1080p60）：

- 首个验收场景 1 km × 1 km、4 × 4 cells、200 个 agent；4 km/1024 cells 作为
  与 `docs/23` 流式世界的联调目标。
- 200 个 agent 的行为树 + 路径 + 转向 + DetourCrowd p95 ≤ 2.0 ms。
- 1000 个 agent（10 Hz 思考、LOD 简化）≤ 3.5 ms。
- 路径查询默认主线程预算 ≤ 1.0 ms/帧；开启 worker 后主线程 ≤ 0.3 ms/帧。
- 1 km² 场景烘焙 ≤ 3 分钟；重复烘焙输出可逐字节比较（不含时间戳）。
- navmesh tile 加载/卸载单次 ≤ 2 ms，且不产生 > 8 ms 的帧尖峰。
- 每个 agent 的 BT tick 默认 10 Hz；空转树 tick 不分配内存。

### 1.2 非目标

- 不在 beta 内交付；AI 仍按 D014 后置，不改变 `docs/13` 的 beta 里程碑。
- **不实现引擎级感知**：FOV、听觉、记忆、目标选择、团队共享归应用层/玩法；
  引擎只提供 NavMesh 查询、实体查询与 Jolt 射线等底层能力（D-AI13）。
- 不做网络同步 AI、服务器权威 AI、大规模 crowd 电影级模拟。
- 不做 GOAP/HTN/效用 AI/机器学习；行为树就是唯一决策模型。
- 不做运行时全场景重烘焙；运行时只做 agent 避障与（后置的）局部障碍物 carve。
- 不做飞行/游泳/攀爬三维 agent；v1 只做地面 agent 与简单离网连接。
- 不做多导航网格混合寻路（v1 每个世界一种 agent 尺寸；格式预留 agentTypes）。
- 不做运行时地形/植被/水编辑；地形导航输入只读。
- 不把 BehaviorTree.CPP/Recast/Detour 类型暴露到公共头、组件或 C ABI。
- C# 自定义 BT 节点通过 `ScriptAction` + `OnBehaviorTreeNode` 实现；
  v1 不支持脚本注册新的 C++ 节点类型。
- 不在 v1 做完整 dtTileCache 动态障碍物重烘焙（v1 只有避障与静态 navmesh）。
- 不为了 AI 修改渲染器或新增渲染 pass；编辑器可视化走 ImGui overlay。

### 1.3 验收基线

1. `ai/sandbox` 示例：200 个 agent 巡逻/追击/绕障，连续运行 10 分钟无卡死、
   无掉出地面、无导航相关泄漏。
2. 同一场景重复烘焙输出一致；几何变更后 source hash 失配的旧 navmesh 被拒绝。
3. agent 路径跨 cell 边界正确；cell 卸载时 agent 停用，重载后路径与 ID 稳定。
4. `.hbnbt` XML 资产通过编辑器打开、保存、运行时加载；BehaviorTree.CPP 的
   sequence/selector/parallel/decorator 语义与自定义节点单测一致；同一输入确定。
5. Parcel type 25+ 组件在场景/Prefab/cell/编辑器中往返一致；旧场景无 AI 组件
   时行为不变；新场景在旧 Parcel/旧引擎上明确拒绝，不崩溃。
6. 编辑器可烘焙、可视化 navmesh/path，查看 BT 节点状态与黑板，PIE 可运行。
7. 打包产物在干净目录启动并运行 AI 示例，资产零泄漏。
8. 关闭 `HBN_ENABLE_NAV`/`HBN_ENABLE_AI` 任一模块，剩余构建与单场景测试通过；
   `hbn_min` 与模块契约测试通过。
9. 性能达到 §1.1 的预算；`-Mode ai` 相关用例进 CI（实现后加入
   `tools/run-tests.ps1` 与 `docs/17`）。
10. 依赖与许可证记录完整：`recastnavigation`、`behaviortree-cpp`、`minitrace`、
    `tinyxml2` 进入 `vcpkg.json`/`docs/11`/`docs/12`；Parcel 新 pin 写入
    `deps.lock.json`。

## 2. 现状与约束

### 2.1 可直接复用的基础

| 能力 | 现状 | 证据 |
|---|---|---|
| ECS/World | 单 `World`、`SystemScheduler`、`CommandBuffer`、`PersistentId`、事件 | `docs/04` |
| 物理查询 | Jolt 射线/表面法线、layer/mask、ignore；`PhysicsWorld::raycast` | `include/hbn/physics/physics.hpp:159-160` |
| 角色移动 | Jolt `CharacterVirtual`；`CharacterController` 配置与 `velocity` | `include/hbn/physics/physics.hpp:187-193`、`include/hbn/scene/components.hpp:299-311` |
| 场景组件 | 27 类 Parcel 组件已映射（含 AI type 25-27）；`SceneLoader`/`SceneWriter`/Prefab 完整 | `docs/06` §5 |
| Parcel 扩展点 | `ComponentRegistry` 按 type id 注册；新类型加 codec 与 reference collector 即可 | `E:\Learn\Parcel\cpp\include\parcel\scene\scene_data.hpp:57-87`、`component_codec.cpp:1307` |
| 资产 | `AssetService` 异步加载、RawFile、`openRaw()` 区间读取、泄漏报告 | `docs/06` §2 |
| 流式 | cell 状态机、`ICellContentProvider`、`CellLoaded/CellUnloaded` 事件 | `docs/23` §4.2 |
| 地形规划 | heightfield 分块/采样已规划；navmesh 输入可接地形高度 | `docs/23` §6.3 |
| 编辑器 | 层级/检查器/视口/PIE/Undo/Prefab/资产浏览器；ImGui foreground draw list | `docs/10`、`editor/main.cpp:6397` |
| C# | hostfxr/ALC/FlatBuffers、脚本 API、组件生成器 | `docs/09`、`tools/gen_csharp.py` |
| 构建模式 | `hbn_module_add`、`EXCLUDE_FROM_ALL`、可选模块后置 | `docs/03` §2/§3、`src/streaming/CMakeLists.txt` |
| 测试 | `run-tests.ps1` 已有 quick/anim/camera/timeline/vfx/audio/data/render/ui/editor/full | `docs/17` §2.1 |

依赖可用性（vcpkg baseline `3cd21e48` 已核实）：

| 包 | 版本 | 许可证 | 备注 |
|---|---|---|---|
| `recastnavigation` | 1.6.0#1 | Zlib | Recast/Detour/DetourCrowd；无额外运行时依赖 |
| `behaviortree-cpp` | 4.10.0 | MIT | 依赖 `flatbuffers`、`minitrace`、`tinyxml2`；`groot`/`sqlite` 为可选特性 |
| `tinyxml2` | vcpkg baseline | Zlib | BT.CPP XML 解析 |
| `minitrace` | vcpkg baseline | MIT | BT.CPP 依赖；需核实 notices |

### 2.2 必须遵守的约束

- 同一运行上下文只允许一个 `hbn::World`；AI 不创建第二 World（编辑器 PIE/Prefab
  仍按现有隔离规则）。
- 实体/组件结构变更只经 `CommandBuffer`，EndFrame flush；系统内不得直接
  create/destroy。
- `entt::registry` 只在主线程；worker 不出现 entt 类型，不调用 Jolt/bgfx。
- 系统只通过 `World` 与 `registry.ctx()` 服务交互；热路径缓存服务指针。
- 公共头不出现 Recast/Detour/BehaviorTree.CPP/Parcel 类型；第三方依赖 PRIVATE
  链接（`docs/03`）。
- 模块必须能在其他非核心模块关闭时编译与降级运行；缺失服务用空实现。
- 不新增帧阶段（`docs/02` §4）；AI 只使用 FixedUpdate/Update/PostTransform/EndFrame。
- **修改 Parcel 是 D035 的明确后果**：新增组件类型必须同时改 Parcel 的
  `components.hpp`、`component_codec.*`、`StandardComponentRegistry`、引用收集与
  测试；提交 Parcel、推送远端、更新 `deps.lock.json` 的 parcel commit。旧 Parcel
  不能加载含 type 25+ 的场景，新 Parcel 可加载旧场景。
- 物理拥有 `LocalTransform` 写权；导航不得与 Jolt 重复积分位移，不得直接写
  CharacterController 之外的运动状态造成双积分。
- 不把 BehaviorTree.CPP 的 `BT::Tree`/`BT::Blackboard`/`BT::NodeStatus` 放进
  `hbn_scene` 组件、`hbn_ai` 公共头或 C ABI；它们只存在于 `src/ai/*.cpp`。
- 场景权威格式仍是 Parcel SceneAsset；不链接 `parcel_hbg`（D025）。
- 依赖变更必须同步 `vcpkg.json`、`vcpkg-configuration.json`、`deps.lock.json`、
  `docs/11`、`docs/12`；禁止两处写版本。

### 2.3 关键差距

1. **`hbn_nav`/`hbn_ai` 已建**：两个模块及 `HBN_ENABLE_NAV`/`HBN_ENABLE_AI`
   已落地，契约测试通过。
2. **依赖已进正式模块**：`recastnavigation`/`behaviortree-cpp` 均为 PRIVATE；三平台
   AI CI matrix 已加入，待远端实跑。
3. **Parcel 与编辑器已接入**：type 25-27、Scene/Prefab/cell 往返、Inspector、
   资产 GUID/黑板编辑与 AI 页签 Bake/Clear 已落地；损坏 payload 专项用例已覆盖。
4. **数据/运行时已落地**：`.hbnnav` v2 多 tile、`.hbnbt` XML/JSON、DetourCrowd、
   路径预算、off-mesh、tile pin/budget、流式 cell 接线与 CharacterController 回退已接。
5. **编辑器可视化已落地**：navmesh/path、tile bounds/状态、AI 参数与 Bake 结果；
   感知由应用层 raycast + 黑板示例提供，不新增引擎模块。
6. **C# API 已完成核心**：`NavAgent`/`NavMeshVolume`/`Nav` helper、黑板/状态 host
   bridge 与 ABI v7 已接。
7. **测试/性能**：`hbn_nav_tests` 26 用例/4306 断言、`hbn_ai_tests` 8 用例/49
   断言通过；`-Mode ai` 已加入；AI lane 200k 帧 soak 内存稳定；realtime game soak 资产场景 1200 帧增长 0 MB。
8. **打包路径已接**：`.hbnnav`/`.hbnbt` 校验与 raw 打包已完成。

核查方式（2026-12-02）：`src/nav`、`include/hbn/nav`、`src/ai`、
`include/hbn/ai` 已存在；`vcpkg.json` 已加入 `recastnavigation`/
`behaviortree-cpp`；Parcel type 25-27 已落地。`spikes/ai0/` 仍是 AI0 探针，
不是正式模块。

## 3. 总体架构

### 3.1 模块划分

| 模块/仓库 | 职责 | 关键依赖 | 默认集成 |
|---|---|---|---|
| `hbn_nav` | navmesh 资产解码、Recast/Detour 封装、`NavMeshService`、查询、`NavAgentSystem`、DetourCrowd | core, world, scene, asset；Recast/Detour PRIVATE | `HBN_ENABLE_NAV`（默认 OFF） |
| `hbn_ai` | BehaviorTree.CPP 封装、BT 资产、黑板、内置节点、AI 调度 | core, world, scene, asset；`behaviortree-cpp` PRIVATE；可选 `hbn_nav` | `HBN_ENABLE_AI`（默认 OFF） |
| `hbn_scene`（扩展） | `NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent` 引擎组件、Parcel 映射、Prefab/cell 复制 | 现有依赖 | 现有 |
| Parcel（修改） | type 25 `NavAgentComponent`、26 `NavMeshVolumeComponent`、27 `BehaviorTreeComponent` 的 DTO/codec/引用收集 | Parcel 自身 | 更新 pin |
| `hbn_editor`（扩展） | NavMesh 烘焙/可视化、BT 调试、检查器、PIE | 上述模块可选 | 现有 |
| `hbn_script_csharp`（扩展） | `Nav`/`AI` API、黑板读写、host ABI 追加 | 现有 | 现有 |
| `hbn_physics`（现有） | 射线查询与 `CharacterController`；不新增依赖 | 现有 | 现有 |
| `hbn_world_bake`（扩展） | `--navmesh` 离线烘焙、tile 输出、source hash、报告 | `hbn_nav` + 场景/Mesh 解码 | host tool |
| `hbn_packager`（扩展） | `.hbnnav`/`.hbnbt`/tile 引用校验与打包 | 现有 + Parcel | 现有 |
| `game`/`hobi_editor`（扩展） | 注册系统、注入角色移动、PIE AI 预览 | 上述 | 现有 |

依赖方向：

```
editor
  ├── ai ──(optional)── nav
  ├── ai ── scene ── asset ── world ── core
  ├── nav ── scene（同上）
  └── physics（仅 game/editor 注入角色移动与射线，不反向依赖 ai/nav）
```

- `hbn_nav` 不硬依赖 `hbn_physics`：`NavAgentSystem` 只产出期望速度/朝向，
  game/editor 把期望速度写入 `CharacterController.velocity`，由下一次
  `PhysicsWorld::step` 消费；没有 CharacterController 时由 game 侧桥直接移动
  `LocalTransform`（仅供简单 NPC/测试）。
- `hbn_ai` 不硬依赖 `hbn_nav`：`MoveTo` 节点在 `HBN_HAS_NAV` 时写 `NavAgent`
  目标，缺失导航时返回失败并记录一次日志。
- `hbn_ai` 不依赖任何感知系统；应用层可以用 Jolt 射线与黑板自行实现感知。
- `hbn_scene` 只包含 AI 组件的**值类型**与 Parcel 映射，不链接 `hbn_nav`/
  `hbn_ai`，符合 `AnimationPlayer`/`CharacterController` 的既有模式。
- `hbn_ai` 内部的 BT 实例、黑板、节点状态放在 `BehaviorTreeService` 内部表，
  不进入场景序列化；组件的黑板配置只保存受支持的标量/字符串。

### 3.2 运行时数据流

```
场景/WorldPartition
        │ 烘焙（离线）
        v
.hbnnav（AI2 单文件容器；Parcel RawFileAsset）
        │ AssetService 异步加载
        v
NavMeshService（dtNavMesh、按 cell 的 tile 集合、查询对象池）
        │
        └── nav.agent（Update）：路径请求 + 路径跟随/DetourCrowd
                 → NavAgent.path/state、desiredVelocity/desiredRotation
                                             │
                                             v
                                  CharacterController.velocity
                                             │
                                             v
                                  PhysicsWorld::step（FixedUpdate，下一帧消费）
                                             │
                                             v
                                  LocalTransform → LocalToWorld → 渲染/动画

BehaviorTreeComponent（asset GUID + 黑板配置）
        │ AssetService 加载 .hbnbt XML
        v
BehaviorTreeService（BehaviorTreeFactory、自定义节点、每实体 BT::Tree）
        │
        └── ai.behavior_tree（FixedUpdate）：tick → Blackboard / NavRequest /
                                             AiCommand 事件
```

编辑器：烘焙、navmesh/path overlay、BT 节点状态、黑板、检查器、PIE。

### 3.3 帧阶段与系统顺序

不新增阶段；复用现有 FixedUpdate/Update/PostTransform/EndFrame：

| 阶段 | 系统 | 读 | 写 | 说明 |
|---|---|---|---|---|
| FixedUpdate | `ai.behavior_tree` | `BehaviorTreeAgent`、`Blackboard`、`NavAgent`、`LocalToWorld` | `Blackboard`、`BehaviorTreeState`、`NavRequest` | BT.CPP `tickOnce`；按 `tickInterval` 累计固定步 |
| Update | `nav.agent` | `NavRequest`、`NavAgent`、`LocalToWorld`、`NavMeshService` | `NavAgent`（path/state）、`CharacterController.velocity` | 路径处理 + 转向 + 避障合并为一个系统 |
| PostTransform | 现有 `updateLocalToWorld` | `LocalTransform` | `LocalToWorld` | AI 读取上一帧世界变换，允许 1 帧延迟 |
| EndFrame | 现有命令 flush/事件 | - | - | AI 生成/销毁仍走 `CommandBuffer` |

规则：

- `NavAgentSystem` 在 Update 写 `CharacterController.velocity`，下一次 FixedUpdate
  的 `PhysicsWorld::step` 消费；最多 1 个固定步延迟，换来无同阶段读写冲突。
  若后续需要零延迟，只允许在物理 step 前增加内部 hook，不新增公开阶段（D-AI5）。
- `ai.behavior_tree` 不直接写 `AnimationPlayer`/`AudioSource` 等其他模块组件；
  内置节点只写黑板/`NavRequest` 并发 `AiCommand` 事件，由 game/editor 桥在
  Update 消费。这样同一阶段的读写集不与其他模块交叉。
- BT 在 FixedUpdate tick，路径/转向在 Update；两者通过 `NavRequest` 传递，
  避免同阶段 `NavAgent` 读写冲突。
- `LocalToWorld` 在 PostTransform 才更新；FixedUpdate/Update 读到的是上一帧值，
  对 AI 可接受；需要精确瞬时位置时读 `LocalTransform`（无父级时等价）。
- `NavAgent` 的 path/state 是运行时字段，不写入场景；配置字段随 Parcel 组件保存。
- BT 组件被禁用、实体销毁、cell 卸载时，`BehaviorTreeService` 必须 `haltTree`
  并释放实例；重新启用时重建黑板的运行时值，不回放旧状态。

### 3.4 线程模型

| 线程 | 工作 | 禁止 |
|---|---|---|
| Main | 场景组件实例化、agent 系统、BT tick、tile add/remove、C# 调用 | 阻塞等待 worker |
| Nav worker（可选，v2） | 只读 `dtNavMesh` 上的路径查询、结果写 POD 队列 | 触碰 entt、World、bgfx、Jolt、BT::Tree |
| Bake worker（离线） | Recast rasterize/region/contour/poly mesh、tile 序列化 | 不在运行时使用 |
| Asset worker | navmesh/BT RawFile 读取（沿用 Parcel 线程模型） | 不解析成 entt 组件 |
| Physics | Jolt 自有 worker | AI 不直接调用内部任务图 |

- v1 路径查询在主线程按预算执行，简单可测；v2 若预算不足，再引入 worker
  路径作业，tile add/remove 仅在主线程且查询静默窗口内执行。
- BT.CPP 的 factory/tree/tick 全部在主线程；`BT::Tree` 不跨线程。
- C# 黑板访问与 BT tick 同线程；脚本异常隔离沿用 `ScriptService`。

### 3.5 导航网格与流式 cell

- **单场景**：一个 `.hbnnav` 对应整个场景，加载后常驻。
- **流式世界**：一个 `dtNavMesh` 承载所有已加载 cell 的 tile；`.hbnnav` 的
  `cells[]` 按 `docs/23` 的 cell slot 组织；`NavMeshService` 在
  `CellLoaded`/`CellUnloaded` 时 add/remove tile。
- **跨 cell 连接**：烘焙时按 tile border 与邻接 cell 一起构建，保证边界处
  polygon 连通；cell 重烘焙必须同时校验邻接 cell 的 source hash，不一致时拒绝
  或标记需要重建。
- **加载策略**：至少预加载当前 cell 与玩家/相机所在 cell 的 1 环邻接；
  `alwaysLoaded` cell 的 navmesh 常驻；远 cell 按预算加载。
- **未加载 tile**：路径进入未加载区域时返回 `PathPending`（等待 tile）或
  `PathFailed`（明确不可达），不返回穿越空洞的路径；agent 停在最后有效点。
- **cell 卸载**：该 cell 的 agent 置为 `Inactive`，清空路径；重载后按
  `PersistentId` 恢复，重新请求路径。
- **4 km 世界**：32 × 32 cells，tile 尺寸默认 64 voxel；单 cell 可 1-4 个 tile；
  navmesh 显存/内存计入 `NavMeshStats`，超预算时优先卸载远 cell 的非 pinned tile。
- **动态障碍物**：v1 只做 agent 间避障与静态 navmesh；`dtTileCache`/障碍物 carve
  作为 v2，启用前必须评估重建预算与确定性。

### 3.6 调试与可观测性

- `NavMeshStats`：tile 数/字节、agent 数、活跃路径、待处理请求、平均/最大路径
  查询毫秒、失败路径、crowd 代理数、超预算次数。
- `BehaviorTreeStats`：实例数、tick 数、最近/最大 tick 毫秒、加载失败数、
  黑板 set/get 次数。
- Tracy zone（`hbn_profile`）：`nav/update`、`nav/path`、`nav/tile_add`、
  `nav/tile_remove`、`ai/behavior_tree`。
- 编辑器 overlay：navmesh 多边形、路径折线、agent 目标/速度、BT 节点状态/黑板；
  用 `ImGui::GetForegroundDrawList()->AddLine` 世界→屏幕投影，不改渲染模块。
- `BehaviorTreeService` 提供只读 `BehaviorTreeDebugSnapshot`（节点路径、类型、
  状态、黑板值），编辑器不直接接触 `BT::Tree`。
- 可选启用 BT.CPP 的 Groot2 publisher（`groot` 特性，需 `cppzmq`）；默认关闭，
  仅开发构建使用，发布包不启用（D-AI14）。

## 4. 数据格式

### 4.1 `.hbnnav`（自包含导航网格容器 v2）

AI2 先实现**单文件二进制容器**，作为 Parcel `RawFileAsset` 打包；JSON 世界清单
与独立 `.navtile` 留给流式/编辑器阶段（AI3/编辑器）：

```text
magic          8 bytes  "HBNNAV1\0"
version        u32      = 2
agentRadius    f32
agentHeight    f32
maxClimb       f32
maxSlopeDegrees f32
cellSize       f32
cellHeight     f32
sourceHash     u64      FNV-1a of vertices + indices
gridOriginX    f32      tile grid origin X（v2）
gridOriginZ    f32      tile grid origin Z（v2）
gridTileWidth  f32      tile grid width（v2）
gridTileHeight f32      tile grid height（v2）
tileCount      u32      = 1（每个文件一个 tile）
tileX          i32      = 0
tileY          i32      = 0
tileLayer      u32      = 0
tileBytes      u32
tileData       []byte   Detour tile（dtCreateNavMeshData）
polygonCount   u32
offMeshCount   u32      = 0
```

规则：

- 全部字段 little-endian；Detour tile 非跨端格式，加载端只接受同端烘焙产物。
- `sourceHash` 由参与烘焙的顶点/索引计算；几何变化后调用方应重新烘焙，旧资产
  由上层做 hash 校验（AI3）。
- v1 文件仍可加载；v2 增加 grid origin/tile width/height，供多 tile 邻接使用。
- split 输出的 tile 尺寸会按 `cellSize` 量化到整数倍；v2 字段写实际值。
- `.hbnnav` 文件仍只含一个 tile；`NavMeshService::load` 初始化容器，`addTile`
  追加多 tile；editor PIE 已有 local + packaged cell provider fallback。
- 顶点使用 Recast `rcPolyMesh` 的体素坐标 + `dtNavMeshCreateParams.cs/ch`；
  不要把 poly mesh 顶点提前转成世界坐标。
- `offMeshLinks`、JSON 世界清单、`agentTypes[]` 与独立 `.navtile` 后置。
- 缺失/截断/版本过高/尺寸非法均返回明确错误，不崩溃。

### 4.2 `.hbnbt`（BehaviorTree.CPP XML / JSON）

XML 是权威格式；JSON 是等价的紧凑输入，加载/导入时由 `hbn_ai` 转换为 XML 后
交给 BehaviorTree.CPP。扩展名 `.hbnbt`（XML）或 `.hbnbt.json`（JSON）：

```xml
<root BTCPP_format="4">
  <BehaviorTree ID="Guard">
    <Sequence name="root">
      <NavMoveTo name="chase" target="{target}" speed="4.0"/>
      <Wait name="pause" seconds="0.5"/>
    </Sequence>
  </BehaviorTree>
  <TreeNodeModel>
    <Action ID="NavMoveTo">
      <input_port name="target" type="Entity"/>
      <input_port name="speed" type="double" default="3.0"/>
    </Action>
  </TreeNodeModel>
</root>
```

规则：

- `BTCPP_format="4"` 必填；`BehaviorTree ID` 是资产内树名；`TreeNodeModel` 用于
  Groot2 与校验。
- v1 禁止 `<include path="...">` 外部文件，避免打包路径/搜索根问题；子树写在
  同一 XML 内。
- `.hbnbt` 只描述结构与默认端口；实体的黑板初值放在 `BehaviorTreeComponent`
  的 `blackboard` 数组，避免把场景实例数据写进共享资产。
- 端口/黑板运行时类型：bool、int64、double、std::string、Vec3、Entity；
  组件持久化初值只支持 bool、int64、float、string、Vec3；Entity 是运行时值，
  不写入 Parcel，避免跨 Prefab/cell 的悬挂引用。
- 节点 ID 由引擎注册；未知节点、端口缺失、类型不匹配、XML 解析失败都使该实体
  的行为树加载失败并记录明确错误，不崩溃。
- 保存时保留原始 XML 的格式与未知属性（编辑器只改已知字段），避免丢失
  Groot/TreeNodeModel 信息。
- 行为树资产随 Parcel 打包；`BehaviorTreeComponent.asset` 的 GUID 由 Parcel
  引用收集纳入依赖，打包器自动带出。

JSON 形态（v1 子集）：

```json
{
  "format": 4,
  "tree": {
    "id": "Guard",
    "type": "Sequence",
    "children": [
      { "type": "NavMoveTo", "target": "{target}", "speed": 4.0 },
      { "type": "Wait", "seconds": 0.5 }
    ]
  }
}
```

JSON 规则：

- 字段与 XML 一一对应：`id` -> `BehaviorTree ID`，`type` -> 节点 ID，
  `children` -> 子节点，其余键 -> 端口属性，`{key}` 仍表示黑板引用。
- 加载时 `hbn_ai` 将 JSON 转为 XML，并用 factory 的节点清单生成
  `TreeNodeModel`，保证 Groot2/校验可用；转换失败返回具体 JSON 路径错误。
- v1 只做 JSON -> XML；XML -> JSON 导出后置（编辑器默认保存 XML）。
- 不支持在 JSON 中写 `<include>`/自定义脚本；子树用嵌套 `children`。
- JSON 解析复用引擎现有 Parcel JSON 私有实现，不新增 JSON 依赖。

### 4.3 Parcel 组件 type 25+

Parcel 原先最大标准组件 type 为 24（`CompoundColliderComponent`）；D035 已新增
以下类型（已提交 Parcel `35f8135`），不使用 scene metadata：

| Parcel type | Parcel DTO | 引擎组件 | 关键字段 |
|---|---|---|---|
| 25 | `NavAgentComponent` | `hbn::NavAgent` | agentType、radius/height、speed、acceleration、angularSpeed、stoppingDistance、areaMask、avoidance、enabled；destination/destinationSet 是运行时字段，不写 Parcel |
| 26 | `NavMeshVolumeComponent` | `hbn::NavMeshVolume` | bounds/extents、agentType、area、include/exclude layer、source（render/collision/both） |
| 27 | `BehaviorTreeComponent` | `hbn::BehaviorTreeAgent` | asset GUID、tickInterval、enabled、blackboard[] |

`blackboard` 元素建议为固定小结构：

```cpp
enum class BlackboardValueType : std::uint8_t { Bool, Int, Float, String, Vec3 };
struct BlackboardValue {
    std::string name;
    BlackboardValueType type = BlackboardValueType::Bool;
    bool bool_value = false;
    std::int64_t int_value = 0;
    float float_value = 0.0f;
    std::string string_value;
    Vec3 vec3_value{};
};
```

Parcel 修改清单（必须与引擎同一提交窗口完成）：

1. `cpp/include/parcel/scene/components.hpp`：新增 type 常量 25/26/27 与 DTO。
2. `cpp/include/parcel/scene/component_codec.hpp`：声明三个 `ComponentCodec`。
3. `cpp/src/scene/component_codec.cpp`：Encode/Decode、边界校验、版本兼容；
   `BehaviorTreeComponent.asset` 的 GUID 要 `CollectComponentReferences`，
   否则打包器不会带出 `.hbnbt` 依赖；黑板 string 只做负载校验。
4. `StandardRegistry()`：注册三个新类型，`schema_version = 1`。
5. Parcel 单测：空/满字段、截断 payload、超长字符串、重复/非法 type、
   引用收集、旧场景无新组件。
6. 提交并推送 Parcel；更新 `deps.lock.json` 的 `parcel.commit`/`local_hint`；
   在 `docs/06` 组件映射表补 25-27，`docs/11`/`docs/12` 记录依赖状态。
7. 引擎 `SceneLoader` 映射到 `hbn::NavAgent`/`hbn::NavMeshVolume`/
   `hbn::BehaviorTreeAgent`；`SceneWriter` 写回；`Prefab` copy/remap；
   `tests/unit/scene` 往返；编辑器检查器；C# 生成器按扁平字段生成。

兼容与版本：

- 新 Parcel 能加载旧场景（无 25-27）；旧 Parcel 遇到 25-27 按现有未知类型
  规则拒绝。含 AI 组件的场景不能回退到旧引擎，这是可接受的 post-beta 约束。
- 每个新组件 `schema_version = 1`；后续字段变更用尾部扩展块/版本号，不在
  原 payload 中间插入字段（参考 type 20/23 的扩展方式）。
- 不新增 `PerceptionComponent`；应用层感知数据由脚本/游戏自定义组件或黑板保存，
  不进 Parcel 标准 schema。
- v1 的 `.hbnbt` 组件初值不保存 Entity 引用；运行时黑板可以写入
  `PersistentId`，但不回写组件，避免模板跨场景污染。

### 4.4 打包与资产注册

- `.hbnnav`/`.hbnbt` 作为 RawFileAsset 进 Parcel；`hbn_packager` 后续校验
  cell/slot/tile 引用。AI2 的 `.hbnnav` 是单文件自包含容器，不产生独立 `.navtile`。
- `BehaviorTreeComponent.asset` 由 Parcel `CollectComponentReferences` 自动收集；
  引擎侧 `AssetService` 解析 GUID。NavAgent/NavMeshVolume 不持有资产引用。
- address 使用相对资产根路径；运行时通过 `AssetService` 解析，不硬编码绝对路径。
- 新增资产浏览器类型与依赖显示（`.hbnnav`、`.hbnbt`）。
- `recastnavigation` 与 `behaviortree-cpp` 及其传递依赖（`minitrace`、
  `tinyxml2`、`flatbuffers`）更新 `vcpkg.json`/`docs/11`/`docs/12`；
  `behaviortree-cpp` 默认关闭 `groot`/`sqlite` 特性。
- 第三方头只出现在 `hbn_nav`/`hbn_ai` 私有源文件；公共头用 pimpl。
- x64-windows 下 `behaviortree-cpp` 默认产出 DLL，并带 `minitrace.dll`/
  `tinyxml2.dll`；`hbn_fix_module_runtime_libraries`、game/editor 与
  `hbn_packager` 必须收集这些 DLL（AI0 spike 已由 CMake vcpkg applocal 部署验证）。
  若发布包不希望带这三个 DLL，再评估静态 triplet 或 `BTCPP_SHARED_LIBS=OFF`。

## 5. 模块设计

### 5.1 `hbn_nav`

公共头（已实现核心部分，pimpl 隐藏 Detour 类型）：

```cpp
namespace hbn::nav {

struct NavMeshBuildSettings {
    float agentRadius = 0.4f;
    float agentHeight = 1.8f;
    float maxClimb = 0.4f;
    float maxSlopeDegrees = 45.0f;
    float cellSize = 0.3f;
    float cellHeight = 0.2f;
    float maxEdgeLength = 12.0f;
    float maxSimplificationError = 1.3f;
    int minRegionArea = 64;
    int mergeRegionArea = 400;
};

struct NavMeshBuildResult {
    std::vector<std::byte> bytes;
    std::uint32_t polygonCount = 0;
    std::uint64_t sourceHash = 0;
};

enum class NavTraversalKind : std::uint8_t { Jump, Door };
inline constexpr std::uint8_t kNavPathOffMeshFlag = 0x04;
inline constexpr std::uint8_t kNavPathDoorFlag = 0x08;

struct NavOffMeshLink {
    Vec3 start{};
    Vec3 end{};
    float radius = 0.5f;
    unsigned short flags = 0x01;
    unsigned char area = 0;
    bool bidirectional = true;
    unsigned int userId = 0;
    NavTraversalKind traversal = NavTraversalKind::Jump;
};

using NavBakeProgressCallback = std::function<bool(float progress)>;

bool buildNavMesh(std::span<const float> vertices, std::span<const std::int32_t> indices,
                  const NavMeshBuildSettings& settings, NavMeshBuildResult& out,
                  std::string* error = nullptr,
                  std::span<const NavOffMeshLink> offMeshLinks = {},
                  NavBakeProgressCallback progress = {});

struct NavQueryFilter {
    std::uint32_t areaMask = 0xffffffffu;
    std::uint32_t excludeFlags = 0;
    float areaCosts[8] = {1, 1, 1, 1, 1, 1, 1, 1};
};

struct NavPath {
    std::vector<Vec3> points;
    std::vector<std::uint8_t> flags; // 0x04 off-mesh, 0x08 door
    bool complete = false;
};

struct NavTraversalEvent {
    PersistentId entity{};
    NavTraversalKind kind = NavTraversalKind::Jump;
    Vec3 from{};
    Vec3 to{};
};

enum class NavAgentStatus : std::uint8_t { Idle, Moving, PathPending, PathFailed, Inactive };
enum class NavTileState : std::uint8_t { Loaded, Missing, OutOfBounds };

struct NavMeshStats {
    std::uint32_t tiles = 0;
    std::uint64_t bytes = 0;
    std::uint32_t polygons = 0;
    double lastQueryMs = 0.0;
    double maxQueryMs = 0.0;
    std::uint64_t budgetBytes = 0;
};

class NavMeshService {
  public:
    bool load(std::span<const std::byte> bytes, std::string* error = nullptr);
    void unload();
    void setTileBudget(std::uint64_t bytes) noexcept;
    std::uint32_t trimTiles(Vec3 focus, std::uint32_t maxRemovals = 64);
    void setTilePinned(int tileX, int tileY, unsigned tileLayer, bool pinned);
    bool tilePinned(int tileX, int tileY, unsigned tileLayer) const noexcept;
    bool ready() const noexcept;

    bool samplePosition(Vec3 position, float maxDistance, Vec3& out) const;
    bool projectToNavMesh(Vec3 position, float maxDistance, Vec3& out) const;
    bool raycast(Vec3 from, Vec3 to, Vec3& hit) const;
    bool findPath(Vec3 from, Vec3 to, const NavQueryFilter& filter, NavPath& out,
                  std::string* error = nullptr) const;
    bool nearestPoly(Vec3 position, float maxDistance, std::uint64_t& reference) const;
    bool nearestPoly(Vec3 position, float maxDistance, const NavQueryFilter& filter,
                     std::uint64_t& reference) const;

    const NavMeshStats& stats() const noexcept;
};

struct NavAgentRuntimeState {
    Vec3 destination{};
    Vec3 desiredVelocity{};
    NavAgentStatus status = NavAgentStatus::Idle;
    std::size_t pathIndex = 0;
    NavPath path;
    bool destinationSet = false;
    bool fromComponent = false;
};

struct NavAgentSystemStats {
    std::uint32_t pathBudget = 4;
    std::uint32_t pathQueries = 0;
    std::uint32_t pendingPathRequests = 0;
    std::uint32_t crowdAgents = 0;
    double lastUpdateMs = 0.0;
};

class NavAgentSystem {
  public:
    explicit NavAgentSystem(NavMeshService& navMesh);
    void setDestination(PersistentId agent, Vec3 destination);
    void clearDestination(PersistentId agent);
    void cancelPath(PersistentId agent);
    void setPathBudget(std::uint32_t maxPathsPerFrame) noexcept;
    void setAreaCost(std::uint32_t area, float cost) noexcept;
    void setAgentPriority(PersistentId agent, int priority);
    void setAgentSeparationWeight(PersistentId agent, float weight);
    void setDirectMovement(bool enabled) noexcept;
    void setTraversalCallback(NavTraversalCallback callback);
    bool state(PersistentId agent, NavAgentRuntimeState& out) const;
    const NavAgentSystemStats& stats() const noexcept;
    void update(World& world, float deltaSeconds);
    void reset();
};

} // namespace hbn::nav
```

- AI2 v1 只支持单 tile 自包含 `.hbnnav`；`addCellTiles/removeCellTiles`、异步请求 ID、
  DetourCrowd 与每帧路径预算留到 AI3。
- `NavAgentSystem` 维护 `PersistentId -> NavAgentRuntimeState` 的运行时表，读取
  `NavAgent` 配置与 `LocalTransform`，写 `CharacterController.velocity`（存在时）；
  路径失败/目标不可达时状态为 `PathFailed`，不直接移动物理 body。
- 目标由 `setDestination` 设置；C#/脚本入口在 AI5 接入。
- 避障：`Crowd` 使用 DetourCrowd，`Steering` 使用简单分离转向；`None` 仅路径跟随。

- AI2 的 `NavMeshService` 由 game/editor 显式传给 `NavAgentSystem`；服务写入
  `registry.ctx()` 与 `NullNavMeshService` 在 AI3/游戏接线时补。
- 路径查询在 AI2 是同步的：`NavAgentSystem::update` 对无有效路径的 agent 直接
  `findPath`；每帧预算、请求队列与取消在 AI3 补。
- 区域过滤器结构已暴露，但 AI2 只使用默认 area/成本；离网连接、DetourCrowd
  与 agent 间距/优先级在 AI3。
- 运行时错误：未加载 navmesh、起点/终点不在网格、路径部分/完全失败、
  资产截断/版本不符，均通过状态/`std::string* error` 报告。
- 不使用 Recast 类型作公共字段；`NavMeshService` 内部持有 `dtNavMesh`/
  `dtNavMeshQuery`，查询对象池与 worker 在 AI3 评估。

### 5.2 `hbn_ai`（BehaviorTree.CPP 4.10）

**依赖与隔离**：

- vcpkg `behaviortree-cpp` 4.10.0，MIT；传递依赖 `flatbuffers`、`minitrace`、
  `tinyxml2`；默认关闭 `groot`/`sqlite` 特性。
- `hbn_ai` CMake PRIVATE 链接 BT.CPP；公共头只暴露引擎类型。
- `BT::` 类型只出现在 `src/ai/*.cpp` 与私有头；`hbn_ai` 公共头、Parcel 组件、
  C ABI 不出现 `BT::Tree`/`BT::Blackboard`/`BT::NodeStatus`。
- `.hbnbt` XML 直接交给 BT.CPP；`.hbnbt.json` 先经引擎 JSON→XML 转换，再走同一
  加载路径；转换器只支持第 4.2 节的子集。
- BT.CPP 抛出的异常在 `BehaviorTreeService` 边界捕获，转换为
  `std::string* error`/状态；不允许异常穿过系统调度。

**公共 API 草案**：

```cpp
namespace hbn::ai {

struct BehaviorTreeStats {
    std::uint32_t instances = 0;
    std::uint64_t ticks = 0;
    double lastTickMs = 0.0;
    double maxTickMs = 0.0;
    std::uint32_t loadFailures = 0;
};

struct BehaviorTreeDebugNode {
    std::string name;
    std::string type;
    std::string status;
};

class BehaviorTreeService {
  public:
    bool initialize(World& world, std::string* error = nullptr);
    void shutdown();

    bool loadTree(PersistentId entity, asset::AssetGuid tree,
                  std::string* error = nullptr);
    bool reloadTree(PersistentId entity, std::string* error = nullptr);
    bool haltTree(PersistentId entity);
    bool restartTree(PersistentId entity);

    bool setBlackboard(PersistentId entity, std::string_view key,
                       const BlackboardValue& value);
    bool getBlackboard(PersistentId entity, std::string_view key,
                       BlackboardValue& out) const;

    bool setNavService(nav::NavMeshService* service);
    const BehaviorTreeStats& stats() const noexcept;
    bool debugSnapshot(PersistentId entity,
                       std::vector<BehaviorTreeDebugNode>& out) const;
};

void registerBehaviorTreeSystems(World& world, BehaviorTreeService& service);

} // namespace hbn::ai
```

- 一个 `BehaviorTreeService` 持有一个 `BT::BehaviorTreeFactory`；自定义节点在
  `initialize` 注册。
- 每个实体一个 `BT::Tree` 实例；`BehaviorTreeComponent.asset` 变化时重建；
  实体销毁/cell 卸载/组件禁用时 `haltTree` 并释放。
- 树实例与黑板按 `PersistentId` 索引；`BT::Blackboard` 只在私有实现中出现。
- `tickInterval` 按固定步累计；0 表示每个 FixedUpdate；tick 结果只用于调试/统计，
  不让外部依赖 `BT::NodeStatus`。
- 内置节点（引擎注册 ID）：
  - `NavMoveTo`：写 `NavAgent.destination`/`speed`，等待到达/失败；
  - `NavStop`：清空目标、减速；
  - `Wait`：固定步等待，无忙等；
  - `SetBlackboardValue`/`BlackboardCondition`：类型化读写；
  - `FaceTarget`：设置期望朝向；
  - `PlayAnimation`/`Signal`：发 `AiCommand` 事件，由 game/editor 桥消费；
  - `Log`：限流日志。
- 自定义节点的上下文：节点构造时注入 `BehaviorTreeContext*`（World&、
  `NavMeshService*`、事件队列、实体 `PersistentId`）；节点不得直接
  create/destroy 实体，结构变更走 `CommandBuffer`。
- 黑板写入的 entity 值使用 `PersistentId`；Prefab/cell 重映射时由场景侧同步。
- 应用层感知不在 `hbn_ai`：示例用 Jolt `PhysicsWorld::raycast` + BT 黑板实现
  FOV/遮挡，证明引擎接口足够；不新增 Perception 组件或系统。
- Groot2：可选 `groot` 特性（`cppzmq`）仅在开发构建启用，发布构建关闭；
  默认使用引擎编辑器快照调试（D-AI14）。

### 5.3 `hbn_scene` 与 Parcel 扩展

- 新增 `include/hbn/scene/ai_components.hpp`：`NavAgent`、`NavMeshVolume`、
  `BehaviorTreeAgent`、`BlackboardValue` 的值类型；`hbn_scene` 只依赖标准库与
  现有 `Vec3`/`PersistentId`/`AssetGuid`。
- `SceneLoader`：type 25/26/27 -> 引擎组件；缺失/非法字段回滚并报错。
- `SceneWriter`：引擎组件 -> Parcel DTO；原子保存保持；不写运行时字段。
- `Prefab`：copy/count 三个组件；v1 黑板初值无实体引用，无需重映射。
- `SceneLoadOptions{cellSlot}`：组件内没有跨实体引用时无需额外处理；黑板
  `PersistentId` 按现有 cell/global 规则重映射。
- 编辑器检查器：NavAgent/NavMeshVolume/BehaviorTree 字段、增删、Undo。
- `tests/unit/scene`：场景读写、Prefab、cell、缺失/损坏组件、旧版本拒绝。
- C# 生成器：`NavAgent`/`NavMeshVolume` 的扁平字段可进
  `tools/scripting_components.json`；黑板数组走 host API。

### 5.4 角色移动与物理桥

- `NavAgentSystem` 写 `CharacterController.velocity`；下一次 FixedUpdate 的
  `PhysicsWorld::step` 消费，写回 `LocalTransform`。
- 无 `CharacterController` 时，game 侧桥可按 `desiredVelocity * dt` 直接移动
  `LocalTransform`；仅用于简单 NPC/测试，不承诺碰撞。
- 动画：agent 速度/角速度写入黑板或 `AiCommand`，game 侧可驱动
  `AnimationPlayer`（移动/停止参数）；不把 Animator 写权交给 AI 系统。
- 根运动：使用 `AnimationPlayer.applyRootMotion` 时，agent 期望速度与根运动
  二选一；建议 AI 驱动时关闭根运动，或把根运动限制为视觉层（D-AI5）。
- 离网连接：BT 节点发起穿越，动画事件/物理完成后回到 navmesh；v1 只支持直线
  jump/door，不做攀爬。Door link 通过 `NavTraversalEvent` 暴露，session runtime
  以当前 `AnimationPlayer` clip 和 `Door` marker 入队 `AnimationEvent`；Jump
  保持原回调路径。

### 5.5 编辑器

| 面板/功能 | 内容 |
|---|---|
| NavMesh | AI 页签：创建 `NavMeshVolume`、bake 参数、后台 Bake/Cancel/Clear、进度/结果/source hash |
| NavMesh 可视化 | 多边形边线、tile bounds/数量/字节/热力图、缺失 tile、PIE tile overlay、选中位置 tile 状态、路径折线 |
| Behavior Tree | 选中实体树、节点路径/类型/状态、黑板值、tick 间隔、重载 |
| Inspector | `NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent` 字段、增删、Undo |
| PIE | 加载/烘焙 navmesh、启动 AI、停止时卸载 tile 与清空运行时表 |
| Bake | 当前编辑 World 的 MeshRenderer 几何；单文件或 grid 多 tile、source hash、结果统计 |

- 可视化使用 ImGui foreground draw list 做世界→屏幕投影，不改 `hbn_render`；
  大量线段时分帧/限条数，避免编辑器帧时间失控。
- 编辑器 Bake 在主线程收集已注册的 MeshRenderer 几何与静态 Collider/
  CompoundCollider/heightfield，再把纯数据交给后台 worker；worker 通过
  `NavBakeProgressCallback` 回写进度，Cancel 在 Recast 阶段间检查。输出单
  `.hbnnav` 或 `tile_<x>_<y>.hbnnav`，编辑器只写资产，不直接改运行时 navmesh。
  mesh 未注册、参数非法或写入失败会显示在状态栏。
- 编辑器手册：打开 AI 页签 → 可选 `Create NavMeshVolume` → 填写 agent/cell 参数
  → 选择输出文件或 grid 目录 → Bake；Clear 清空 overlay。感知调试用
  `PerceptionExample.cs` 的 `Physics.Raycast` + 黑板驱动 `CanSeeTarget`。
- 可选 Groot2 只作为开发辅助，不作为编辑器依赖。
- PIE 10 次进入/退出无 agent/navmesh/BT 实例残留；tile 卸载后可重新加载。

### 5.6 C# API

- 已生成 C# `NavAgent`/`NavMeshVolume` 组件（id 5/6），可直接 `Get/Set/Has`。
- `Nav`：`SetDestination`/`Stop`/`TryGetDestination`，以及
  `SamplePosition`/`IsPathPending`/`Warp`；后三者走 ABI v7 host 回调，
  无导航服务时 `Warp` 回退为修改 `LocalTransform`。
- `BehaviorTree` helper：`Set/Get` Bool/Int/Float/String/Vec3 黑板值，
  `Restart`/`Halt`/`SetEnabled`/`IsEnabled`/`GetStatus`；host ABI 升到 v6，
  `behaviorTreeSet/Get/Control/Enabled/Status` 与
  `navSamplePosition/navPathPending/navWarp` 追加到 `HostApiV1`。
- `hbn_session` 已通过 `ScriptRuntimeBindings` 接入 `NavMeshService`/`NavAgentSystem`/
  `BehaviorTreeService`：`Nav.SamplePosition`/`IsPathPending`/`Warp`、
  `BehaviorTree` 黑板/`Restart`/`Halt`/`GetStatus` 走服务；`SetEnabled`/`IsEnabled`
  仍由 host bridge 回退到 `BehaviorTreeAgent` 组件。无服务时回调为空。
- 未生成 `BehaviorTreeAgent` C# 组件（黑板是变长 `std::vector`，不能 memcpy）；
  helper 在没有树实例时读写组件黑板；`hbn_session` 启动时桥接到
  `BehaviorTreeService`。
- 自定义 BT 节点：`<ScriptAction script="NodeName"/>` 调用脚本
  `OnBehaviorTreeNode`；应用层感知/玩法逻辑可在 C# 中通过黑板
  与 `Physics.Raycast` 实现，再用内置节点驱动。
- `NavAgent`/`NavMeshVolume` 的扁平字段已进 `tools/scripting_components.json`；
  `py -3 tools/gen_csharp.py --check` 通过。
- C# 异常隔离沿用 `ScriptService`：AI 调用失败返回错误/默认值，不使引擎崩溃。
- 脚本快速开始/示例：`docs/35-ai-scripting.md`、`examples/ai-scripts/`。

### 5.7 烘焙工具

独立 host tool `hbn_nav_bake`（`HBN_BUILD_NAV_BAKE`，默认 ON；仅在
`HBN_ENABLE_NAV=ON` 且 Parcel 可用时构建）：

```text
hbn_nav_bake --scene=<file.hbns> --mesh-dir=<dir> --output=<file.hbnnav>
hbn_nav_bake --demo --output=<file.hbnnav> --report=<report.json>
hbn_nav_bake --demo --grid-origin-x=0 --grid-origin-z=0 \
  --grid-tile-width=20 --grid-tile-height=20 --grid-output-dir=<dir> \
  --report=<report.json>
```

- 输入收集（AI2/编辑器）：实例化场景后，`--source=render`（默认）收集静态
  `MeshRenderer`，从 `--mesh-dir` 的 `<guid>.prca`/`meshes/<guid>.prca` 解码
  MeshAsset；`--source=collision` 收集 `Collider`/`CompoundCollider`/`MeshCollision`/
  heightfield，`both` 合并两者；忽略无 mesh、空 mesh 与无 `LocalTransform` 的实体。
- 参数：`--agent-radius/--agent-height/--max-climb/--max-slope/--cell-size/
  --cell-height`；`--demo` 生成平地用于无资产冒烟。
- 输出：单文件 `.hbnnav` v2（见 §4.1，兼容 v1）；`--grid-output-dir` 使用
  `buildNavMeshTiles` 输出 `tile_<x>_<y>.hbnnav` 多 tile，打印 tile 数、字节数与
  sourceHash；`--report=<file>` 写 JSON（source/split/tiles/polygons/bytes/sourceHash）。
- 确定性：输入顺序稳定、固定 Recast 参数、不写时间戳；重复执行字节一致。
- 已补：`Collider`/`CompoundCollider`/`MeshCollision`/heightfield 几何来源、
  `NavMeshVolume.source` 过滤、`--source=render|collision|both` 与 `--report` JSON；
  编辑器按 `NavMeshVolume.center/extents` 裁剪烘焙几何。
- 构建/运行验证：`hbn.nav.bake_grid` 已覆盖单文件/多 tile、v2 magic、缺失参数
  与 `--report` JSON；`--source` 的碰撞几何由 `hbn.nav.nav collision geometry`
  用例覆盖。

## 6. BehaviorTree.CPP 集成语义

- 选择理由：成熟、XML 原生、Groot2 可视化、节点/端口/黑板生态完整；相比自研
  可省掉树解析、状态机、调试协议，但必须严格隔离其类型与异常。
- 工厂与注册：`BehaviorTreeService::initialize` 创建 factory，注册内置节点与
  `TreeNodeModel`；资产加载用 `registerBehaviorTreeFromText`/`createTree` 或
  `createTreeFromText`，XML 来自 `AssetService` RawFile 字节，不直接读磁盘路径。
- XML/JSON：XML 直接加载；JSON 先转换为 XML（生成 `TreeNodeModel`）再加载。
  两种格式最终都只产生一个 `BT::Tree`，运行语义相同。
- 实体与树：`BehaviorTreeComponent.asset` 变化时销毁旧 `BT::Tree` 并重建；
  黑板初值从组件 `blackboard[]` 写入；运行时写入的黑板值不自动回写组件，
  除非编辑器/脚本显式保存。
- Tick：`BehaviorTreeSystem` 在 FixedUpdate 按 `tickInterval` 调 `tree.tickOnce()`
  （或 `tickExactlyOnce`），不等待 Running 自旋；节点必须快速返回，长任务用
  状态节点 + 每 tick 推进。
- 节点生命周期：`onStart/onRunning/onSuccess/onFailure/onHalted` 由 BT.CPP
  负责；引擎节点在 `halt` 时清理 NavAgent 目标/动画请求，避免残留。
- 黑板：引擎只暴露受支持类型；内部用 `BT::Any`，转换失败返回错误。实体值用
  `PersistentId`，不把 `entt::entity` 写入黑板。
- 异常：XML/端口/节点注册错误在加载期捕获并返回错误；tick 期异常捕获后
  `haltTree` 并禁用实例，记录一次日志。
- 确定性：同一 XML/黑板/世界状态下 tick 结果一致；不使用未播种随机；
  时间相关节点使用固定步累计时间，不读 wall clock。
- Groot2：可选 publisher 只读；发布构建关闭；编辑器默认用快照。
- 应用层感知：不进入 `hbn_ai`；示例在 `examples/ai-sandbox` 用
  `PhysicsWorld::raycast` + 黑板实现 FOV/遮挡/记忆，作为应用层代码，不计入
  引擎测试预算。

## 7. 里程碑与任务

估算为单人周，包含测试但不含跨里程碑缓冲。D035 选择完整后 Beta 范围，
总计约 **15-20 周**；Parcel 改动与双依赖接入是主要增量。

### AI0 预研与决策（2 周，核心完成）

- [x] Spike：`recastnavigation` 1.6.0#1 经 vcpkg 接入；CMake targets 为
      `RecastNavigation::Recast/Detour/DetourCrowd`；静态库、Zlib。
- [x] Spike：`behaviortree-cpp` 4.10.0 经 vcpkg 接入；target 为
      `BT::behaviortree_cpp`；加载 XML、注册自定义 Action/Condition、读写黑板
      通过；传递依赖 `minitrace`/`tinyxml2`，`flatbuffers` 复用现有版本。
- [x] Spike：Parcel type 25 临时探针（不改 Parcel）通过
      `ComponentRegistry` + `ComponentCodec` + `EncodeScene/DecodeScene` 往返；
      证明新增组件类型可行，实际 type 25-27 在 AI1 落地。
- [x] Spike：100 个 cube 场景烘焙 navmesh；374 polys，重复执行 hash 稳定
      （`b69cf20f7b68686c`）。**真正的多 tile add/跨 tile 查询仍留 AI2**。
- [x] Spike：`CharacterController` 跟随路径；240 步后位置 `(7.68, 0.00, 7.68)`、
      距目标 `0.45`、grounded=1；无穿地/爬升异常。
- [ ] 确认第 9 节剩余待决项（D-AI4/6/9/10/11/12/14/15）。
- [ ] Groot2 可选特性实际编译验证（默认关闭；留到 AI4）。
- 退出：spike demo 可运行，关键耗时/内存有数字，Parcel/BT.CPP 接入方式确定。

AI0 当前证据（2026-12-01）：

```powershell
cmake --preset win-debug -DHBN_BUILD_AI0_SPIKE=ON -DHBN_PARCEL_ROOT=E:/Learn/Parcel `
  -DHBN_ECS_ROOT=E:/Learn/ecs-graphics
cmake --build --preset win-debug --target hbn_ai0_spike hbn_ai0_character_spike
.\build\win-debug\spikes\ai0\Debug\hbn_ai0_spike.exe
.\build\win-debug\spikes\ai0\Debug\hbn_ai0_character_spike.exe
```

输出：

```text
[ai0] Recast/Detour navmesh spike
[ai0] navmesh ok: cubes=100 polys=374 path=1 straight=1 hash=b69cf20f7b68686c
[ai0] BehaviorTree.CPP spike
[ai0] behavior tree ok: blackboard result=ok
[ai0] Parcel type 25 component spike
[ai0] parcel ok: type=25 bytes=242 label=guard
[ai0] PASS

[ai0] CharacterController follow spike
[ai0] character ok: final=(7.68, -0.00, 7.68) remaining=0.45 grounded=1
[ai0] CharacterController PASS
```

Spike 代码在 `spikes/ai0/`，由 `HBN_BUILD_AI0_SPIKE` 控制，默认 OFF；正式模块
仍从 AI1 开始，不在 `src/` 中留下探针代码。

### AI1 Parcel 组件与场景桥（2 周，核心完成）

- [x] Parcel：type 25/26/27 常量、DTO、codec、registry、引用收集、单测。
- [x] 提交并推送 Parcel（`35f8135`）；更新 `deps.lock.json`、`docs/06`、`docs/11`。
- [x] `hbn_scene`：`NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent` 值类型与
      `SceneLoader`/`SceneWriter` 映射。
- [x] Prefab copy/count、场景/Prefab 往返；cell 写回复用同一 `addChunk` 路径。
- [x] 损坏 AI 组件 payload 的专门回滚用例（type 25-27 逐项覆盖）。
- [x] 编辑器 Inspector/Undo、C# 组件生成归入 AI5（不影响场景桥验收）。
- 退出：场景/Prefab/cell 往返通过；AI 组件关闭模块时仍可加载但无系统运行。

AI1 当前证据（2026-12-01）：

- Parcel 全量 `297` 用例 / `16093` 断言通过，新增
  `AI component codecs and references round-trip`。
- 引擎 `hbn_scene_tests` 30 用例 / 1108 断言通过，新增
  `scene round trips AI components and prefabs`。
- `deps.lock.json` parcel commit：`35f8135e65bcaf77b0e48cf285938e64b712568c`。

### AI2 导航核心（4 周，核心完成）

- [x] 新增 `hbn_nav` 模块骨架与 `HBN_ENABLE_NAV`（默认 OFF）；
      `hbn.contract.nav_matrix` 契约测试已通过。
- [x] `.hbnnav` v1/v2 自包含二进制容器（每文件 single tile；v2 grid 参数）
      编码/解码/错误路径；
      `.navtile` 拆分与版本迁移后置。
- [x] `NavMeshService`：load/addTile/removeTile/unload、sample/project/raycast/path。
- [x] `NavAgentSystem`：路径跟随、状态/错误、`CharacterController.velocity` 输出；
      同步查询，每帧预算/请求队列留到 AI3。
- [x] `hbn_nav_bake`：场景 MeshRenderer + `.prca` 合并、参数、`--demo`、
      单文件输出与 sourceHash；已构建并通过 `--demo`。
- [x] 单测：构建/加载/查询/确定性/非法输入/agent 跟随与失败路径。
- 退出：单场景 agent 可沿路径移动，路径失败有明确状态，模块关闭不影响现有测试。

AI3 当前证据（2026-12-03，`build/ai-debug`）：

```text
hbn_nav_tests: 26 test cases / 4306 assertions passed
hbn.contract.nav_matrix: Passed
hbn_nav_bake --demo: wrote hbn_nav_demo.hbnnav polygons=3 bytes=664 sourceHash=589145c3e9b4eac1
hbn_nav_bake --grid-output-dir: wrote 4 tiles (tile_-1_-1 .. tile_0_0)
hbn.nav.bake_grid: Passed
```

测试覆盖：平地 navmesh 构建、load/sample/path、重复构建字节/sourceHash 一致、
非法输入拒绝、agent 路径跟随与 CharacterController 速度、不可达目标 PathFailed。

```powershell
cmake --preset win-debug -DHBN_ENABLE_NAV=ON -DHBN_BUILD_AI0_SPIKE=ON `
  -DHBN_PARCEL_ROOT=E:/Learn/Parcel -DHBN_ECS_ROOT=E:/Learn/ecs-graphics
cmake --build build/ai-debug --target hbn_nav_tests
.\build\ai-debug\tests\unit\nav\Debug\hbn_nav_tests.exe
```

`hbn_nav_bake` 已构建并运行 `--demo`；`hbn.contract.nav_matrix` 已通过。

### AI3 导航运行时（3 周）

- [x] DetourCrowd 避障；agent 间距/优先级；简单转向回退（`Crowd`/`Steering` 单测）。
- [x] area mask/区域代价、off-mesh link 构建与 path off-mesh flags；遍历回调（Jump/Door）。
- [x] Door 类型区分与动画事件资产接线：`NavOffMeshLink.traversal` 编码 door
      poly flag，路径输出 `kNavPathDoorFlag`；`NavTraversalEvent` 与 session
      runtime 将 Door 事件写入 `AnimationEvent`（当前动画 clip + `Door` marker）。
- [x] `NavMeshService::addTile/removeTile` 多 tile 容器核心；`hbn_nav_bake`
      支持 `--tile-x/--tile-y/--tile-layer` 与 `--grid-output-dir` 多 tile 输出。
- [x] editor PIE local cell provider：按 `CellDesc.scene` 的 sibling `.hbnnav`
      add/remove tile（`StreamingService::registerProvider`）。
- [x] `buildNavMeshTiles` 全局 bake 后按 grid 裁剪 polygon 并生成 normal/portal
      邻接；4 tile sample 的跨 tile path 已通过。
- [x] editor PIE packaged cell `.hbnnav` fallback（`AssetService::openRaw`）；
- [x] game 运行时未加载邻接 tile 的 `PathPending`；`NavMeshService::tileState`
      区分 Loaded/Missing/OutOfBounds。
- [x] alwaysLoaded cell 的 navmesh tile pin，预算裁剪保留 pinned tile。
- [x] 运行时 tile 预算（`setTileBudget`/`trimTiles`）、`stats.bytes` 统计与预算字段。
- [x] Tracy zone：`nav/update`、`nav/path`、`nav/tile_add`、`nav/tile_trim`；
      按 `hbn::profile::tracyEnabled()` 门控。
- [x] `CharacterController.velocity` 输出；无 CharacterController 时直接移动回退。
- [x] 集成：4×4 cell 跨 cell 路径、1000 次加载/卸载统计归零。
- 退出：Release p95 与 200k 帧内存稳定性已通过（1000 agent 4.1 MB 稳定，BT+nav 17.2 MB 稳定）。

### AI4 行为树（4 周，核心完成）

- [x] `hbn_ai` 模块骨架、`HBN_ENABLE_AI`（默认 OFF）、BT.CPP PRIVATE 链接。
- [x] `.hbnbt` XML 加载/校验；JSON→XML 转换（有 Parcel 时）；资产 GUID 解析；
      错误路径。
- [x] `BehaviorTreeService`：factory、每实体树、黑板、tick 间隔、halt/reload/restart。
- [x] 内置节点：NavMoveTo/NavStop/Wait/SetBlackboardValue/BlackboardCondition/
      FaceTarget/PlayAnimation/Signal/Log。
- [x] `NavRequest`/`AiCommand` 输出队列（game/editor 桥在 AI5 接）。
- [x] C# 黑板读写与行为树启停；组件生成器更新（AI5 host ABI v4）。
- [x] 单测（test_ai.cpp）：XML/JSON、Wait、NavRequest/AiCommand、错误路径、debug snapshot。
- 退出：巡逻/追击/等待/搜索行为可数据驱动运行，编辑器可看到节点状态。

AI4 当前证据（2026-12-02，`build/ai-debug`）：

```text
hbn_ai_tests: 8 test cases / 49 assertions passed
hbn.contract.ai_matrix: Passed
```

覆盖 XML 黑板读写、JSON→XML、Wait 固定步长、NavRequest/AiCommand 输出、未知节点
/畸形 JSON 拒绝、debug snapshot。自定义类型化节点名为 `SetBlackboardValue`，
避免与 BehaviorTree.CPP 内置 `SetBlackboard` 冲突。

### AI5 编辑器、C#、打包与硬化（4 周，进行中）

- [x] C# `NavAgent`/`NavMeshVolume` 组件生成（id 5/6）与 `Nav` helper
      （SetDestination/Stop/TryGetDestination）；`gen_csharp.py --check` 通过。
- [x] AI 黑板/BehaviorTree C# host ABI（变长黑板，helper + host 回调）。
- [x] C# `Nav.SamplePosition`/`IsPathPending`/`Warp`（ABI v7；PIE 回调，
      `Warp` 无服务时回退 `LocalTransform`）。
- [x] NavMesh 面板：volume 创建/参数/Bake/Clear/进度/结果/source hash；Bake 在后台
      worker 执行，支持 Cancel 与逐帧进度回写。
- [x] 基础 overlay：NavMeshVolume AABB、选中 NavAgent 目标线、BT tick/enabled 标签。
- [x] `--navmesh=<file>` 加载：绘制 navmesh 边线；选中 NavAgent 时绘制路径折线。
- [x] BT 调试面板：选中 `BehaviorTreeAgent` 显示黑板默认值，支持
      `Load BT tree` 加载并列出节点 type/name/status。
- [x] 可视化：navmesh tile bounds/数量/字节/选中 tile 状态、缺失 tile 热力图；
      PIE 中绘制 navmesh tile overlay；应用层感知示例写入黑板。
- [x] 烘焙几何来源：MeshRenderer、Collider、CompoundCollider、MeshCollision 与
      HeightFieldCollider；`NavMeshVolume.source` 控制 render/collision 来源。
- [x] 编辑器 Add/Remove：`NavAgent`/`NavMeshVolume`/`BehaviorTreeAgent`
      已加入组件探针与 `EditorInspector::addComponent/removeComponent`。
- [x] Inspector 字段编辑 + Undo：NavAgent（type/radius/height/speed/stopping/
      areaMask/avoidance/enabled）、NavMeshVolume（area/source/center/extents/
      enabled）、BehaviorTree（tickInterval/enabled）。
- [x] Inspector 资产 GUID/黑板编辑；Prefab/cell 往返已由 `tests/unit/scene` 覆盖。
- [x] PIE 接线：启动时在 play World 初始化 `NavMeshService`/`BehaviorTreeService`，
      加载 `.hbnbt`，每帧先 tick BT → 转 `NavRequest` → `NavAgentSystem`；
      停止时释放 nav/ai 服务。
- [x] PIE 10 次启停无残留：`--pie-cycles=10 --navmesh=<demo>` 验证通过。
- [x] tile 卸载/BT halt 验收：nav unload 后 agent Inactive、速度归零、reload
      恢复 Moving；BT halt 移除实例、restart 保留树并恢复 Running。
- [x] `hbn_packager`：扫描并校验 `.hbnnav` header/size 与 `.hbnbt` XML/JSON，
      raw 资产随 assets 目录打包；新增 `hbn.packager.ai_assets` 集成测试。
- [x] 打包产物启动编辑器并加载 `.hbnnav`：`--pie-cycles=2 --navmesh=...` 退出 0。
- [x] sample pack 场景含 `BehaviorTreeAgent` + RawFileAsset `.hbnbt`；编辑器 PIE
      日志 `PIE AI ready: 1 trees, 0 failed`。
- [x] 模块矩阵：NAV/AI none/nav/ai/both 配置；`hbn.contract.nav/ai_matrix`
      与 `hbn.integration.min_smoke` 通过；both-ON 下 nav/ai 单测通过。
- [x] 三平台 CI matrix（AI/nav 测试与 bake target）已加入 `.github/workflows/ci.yml`，待实跑确认。
- [x] `-Mode ai` 加入 `tools/run-tests.ps1` 与 `docs/17`/`AGENTS.md`。
- [x] `hbn_nav_bake --source=render|collision|both` 与 `--report=<json>`；
      `hbn.nav.bake_grid` 断言 report source/split/tiles/sourceHash。
- [x] 编辑器 `NavMeshVolume.center/extents` 范围裁剪，`clipNavGeometryToBounds`
      单测覆盖相交/完全外部/非法 bounds。
- [x] `hbn_ai_nav_bench`：200 agent BT+路径、1000 agent、1000 次路径查询；
      Debug 预算 100/100/5 ms，Release 预算 8/6/1 ms。
- [x] 1 km² 烘焙（cell 0.3 90.6 s）与 600 帧 soak 基准；Release p95
      BT+nav 1.27 ms / 1000 agent 0.37 ms / path 0.006 ms；200k 帧内存稳定。
- [x] 峰值内存：1 km² cell 0.3 峰值 working set 399.6 MB、输出 40 KB；
      cell 1.0 峰值 42 MB。`tools/soak.ps1` 可跑 30 分钟 realtime（短跑通过）。
- [x] 长时间 soak：200k 帧（约 55 分钟模拟），1000 agent 4.1 MB、
      BT+nav 17.2 MB 稳定；realtime game soak 资产场景 1200 帧、5 s warmup
      后 PrivateMemory 增长 0 MB。
- [x] 快速开始/脚本 API/编辑器手册（`docs/35`、`examples/ai-scripts`、AI 页签）。
- [x] 应用层感知示例：`examples/ai-scripts/PerceptionExample.cs`。
- 退出：§1.3 验收除带 AI 树的场景运行外已通过。

AI5 当前证据（2026-12-04）：`gen_csharp.py --check` 通过；`hbn_editor.lib` 与
`hobi_editor` 主程序在 `build/ai-debug`（`HBN_ENABLE_NAV=ON`、`HBN_ENABLE_AI=ON`）
已编译并生成 `hobi_editor.exe`；标准 `-Mode editor` **166/166** 通过。AI lane
（VFX OFF）补齐 vfx adapter 后验证：`hbn.editor.shell_smoke` 通过，
`hbn.editor.pie_nav_cycles` CTest 通过；手动
`--pie-cycles=10 --navmesh=<demo>.hbnnav` 10/10 通过（`PIE AI ready: 0 trees`，
无树场景启停无崩溃）。已修复 AI 页签未调用 `ImGui::EndTabBar()` 的壳断言。
`tools/soak.ps1` 资产场景 1200 帧（`--expect-scene`，5 s warmup）PrivateMemory
baseline/final 30.66 MB、增长 0 MB。
现有源码覆盖 AI 页签后台 Bake/Cancel/tile overlay、Inspector 资产 GUID/黑板编辑、
Add/Remove 与 BT 调试。
`hbn_ai_nav_bench` Release 通过（AI lane 41/41）：BT+nav 200 agent p95
1.27 ms、600 帧 1.07 ms，1000 agent p95 0.37 ms，1000 次路径查询 p95
0.006 ms，均低于 8/6/1 ms 预算；200k 帧 profiler-off soak 中 nav 4.1 MB、
BT+nav 17.2 MB 稳定。Tracy zone 现按 `hbn::profile::tracyEnabled()` 启用，
无 profiler 的 benchmark 不再产生内存增长。
`hbn_nav_tests` 26 用例/4306 断言通过，覆盖
unload/reload、tile info、Door off-mesh、collision/heightfield 几何、真实凸包三角化、
体积范围裁剪、progress/cancel、4x4/1000-cycle/200-agent；AI 组件损坏 payload 回滚与
AI roundtrip 通过。`hbn.packager.ai_assets` 通过；`hbn.nav.bake_grid` 覆盖
`--report` JSON；`dotnet build examples/ai-scripts` 与 `check_l10n_coverage.py`
通过。三平台 AI CI matrix 已加入，待远端实跑。

## 8. 测试与性能

### 8.1 单元/契约

- `hbn.nav.mesh`：manifest 解析、schema 版本、endianness、缺失 tile、hash 失配。
- `hbn.nav.query`：sample/project/raycast/path、区域代价、部分路径、不可达。
- `hbn.nav.tile`：add/remove、重复 add、卸载后查询失效、跨 cell 连接。
- `hbn.nav.geometry`：Collider/Compound/Mesh/HeightField 收集、凸包三角化与体积范围裁剪。
- `hbn.nav.agent`：目标、重算、停止距离、速度/加速度、area mask、失败状态、
  cell 卸载停用、DetourCrowd 代理。
- `hbn.nav.budget`：请求队列、每帧预算、超预算延后、取消。
- `hbn.ai.bt`：XML 解析/校验、未知节点/端口、子树立体、全部内置节点、
  中断/恢复、异常、确定性、上限。
- `hbn.ai.blackboard`：类型转换、缺失 key、运行时实体值、序列化初值。
- `hbn.scene.ai_components`：Parcel 25-27 往返、缺失/损坏、旧场景、Prefab/cell
  引用重映射、运行时字段不保存。
- Parcel 自身：codec/registry/ref collector/打包引用测试。
- 契约：`HBN_ENABLE_NAV`/`HBN_ENABLE_AI` 开/关 target 与 `modules.json` 一致；
  `hbn_min` 不链接 AI/导航。

### 8.2 集成

- 单场景 100 cube：烘焙 → 加载 → 200 agent 巡逻/追击，1000 帧无卡死。
- 4×4 cell：跨 cell 路径、cell 卸载停用、重载恢复、1000 次循环零泄漏。
- 行为树：巡逻/追击/等待/搜索示例；黑板与 NavAgent 联动；坏资产失败路径。
- 应用层感知示例：可见/遮挡/记忆；不进入引擎测试预算。
- 编辑器：Bake、可视化、Inspector 往返、PIE 10 次无残留。
- 打包：`hbn.packager.ai_assets` 校验 valid/invalid `.hbnnav`/`.hbnbt`；`.hbnnav`/`.hbnbt`
  进包，干净目录启动示例，资产零泄漏。
- 模块关闭：单场景 runtime/PIE/打包行为不变；`hbn_min` 通过。

### 8.3 性能

| 指标 | 目标 |
|---|---|
| 200 agent BT + 路径 + 转向 + DetourCrowd | p95 ≤ 2.0 ms |
| 1000 agent（10 Hz） | ≤ 3.5 ms |
| 路径查询（主线程，默认预算） | ≤ 1.0 ms/帧 |
| 路径查询 worker 模式主线程 | ≤ 0.3 ms/帧 |
| BT tick（200 agent，10 Hz） | ≤ 0.5 ms |
| tile 加载/卸载 | ≤ 2 ms，无 > 8 ms 尖峰 |
| 1 km² 烘焙 | ≤ 3 min，确定性 |
| 1 km² navmesh 内存 | ≤ 32 MB（首版目标，实测再调） |
| 1000 次 cell 加载/卸载 | 零泄漏、无持续内存增长 |

CI 门槛可按共享宿主放宽 2-4 倍；参考机预算按上表。性能相关改动必须附
Tracy/基准数据（`docs/17`）。

### 8.4 测试模式（实现后）

```powershell
.\tools\run-tests.ps1 -Mode ai
.\tools\run-tests.ps1 -Mode ai -Filter "hbn.nav.path"
```

`-Mode ai` 构建 `hbn_nav_tests`/`hbn_ai_tests` 与 `hbn_ai_smoke`，运行
`hbn.nav.*`/`hbn.ai.*`；`-Mode auto` 把纯 AI/导航改动识别为 `ai`。
在此之前不修改 `AGENTS.md` 的命令表。

## 9. 待决项与已定项

以下编号是本文局部编号；D035 已把已确认项写入 `docs/01`。

| 编号 | 问题 | 状态/推荐 | 影响 |
|---|---|---|---|
| D-AI1 | 导航库 | **已定（D035）**：`recastnavigation` 1.6，vcpkg、zlib、PRIVATE | 依赖/许可证/构建 |
| D-AI2 | AI 配置序列化 | **已定（D035）**：Parcel type 25+；改 Parcel 并更新 pin | 场景/Prefab/编辑器兼容 |
| D-AI3 | 模块拆分 | `hbn_nav` 与 `hbn_ai` 两个可选模块；AI 可选依赖 NAV | 构建矩阵/降级 |
| D-AI4 | tile 粒度 | 流式世界按 cell tile + border；单场景一个 navmesh；neighbors 预加载 | 跨 cell 路径/内存 |
| D-AI5 | agent 移动 | **已定（用户 2026-12-01）**：`CharacterController` 优先 + 直接移动回退 | 1 帧延迟/双积分风险 |
| D-AI6 | 避障 | 完整版接 DetourCrowd；保留简单转向回退 | 工作量/crowd 质量 |
| D-AI7 | 行为树库 | **已定（D035）**：`BehaviorTree.CPP` 4.10，vcpkg、MIT、PRIVATE | 依赖/ABI/异常 |
| D-AI8 | BT 资产格式 | **已定（用户 2026-12-01）**：XML 权威 + JSON 转换；组件黑板 | 工具链/编辑器 |
| D-AI9 | 动态障碍 | v1 只避障；dtTileCache/carve 后置 | 玩法/烘焙预算 |
| D-AI10 | C# 范围 | v1 黑板/启停/内置节点；自定义节点后置 | 脚本能力/ABI |
| D-AI11 | 路径线程 | v1 主线程预算；v2 worker 只读查询 + POD 结果 | 线程安全/预算 |
| D-AI12 | 资产类型 | `.hbnnav`/`.hbnbt` 走 RawFileAsset；暂不加 `AssetKind` | 打包/资产浏览器 |
| D-AI13 | 感知范围 | **已定（用户 2026-12-01）**：感知归应用层，引擎不实现 | 范围/API |
| D-AI14 | Groot2 | 推荐默认关闭；开发构建可选 `groot` 特性 | 依赖/调试体验 |
| D-AI15 | Parcel 修改流程 | 推荐：Parcel 单独提交/推送 -> 更新 `deps.lock.json` -> 引擎接入；确认可改 Parcel | 跨仓库/构建阻塞 |

## 10. 风险

| 风险 | 等级 | 缓解 |
|---|---|---|
| 修改 Parcel 与 pin 更新导致构建阻塞 | 高 | AI0 先验证临时 type；Parcel 单独提交；lock 与引擎同窗口更新 |
| Recast/Detour 版本/编译/CRT 差异 | 中 | AI0 spike；vcpkg 锁定；PRIVATE 链接；三平台编译 |
| BehaviorTree.CPP 传递依赖/许可证/异常 | 中 | AI0 验证 target 与异常；关闭 groot/sqlite；`docs/12` 记录 minitrace/tinyxml2 |
| BT.CPP 运行时 DLL 漏打包 | 中 | 收集 behaviortree_cpp/minitrace/tinyxml2 DLL；发布包冒烟；或改静态 triplet |
| BT 类型泄漏到公共头/ABI | 高 | pimpl + 私有头；代码审查；组件只存 GUID/黑板值 |
| 烘焙几何与渲染/碰撞不一致 | 高 | 明确 source 策略；source hash；可视化对比；示例场景回归 |
| 跨 cell tile 接缝/路径断裂 | 高 | border 一起烘焙；邻接 hash 校验；跨 cell 集成测试 |
| 流式卸载导致 agent/BT 悬空 | 高 | cell 事件停用 + halt；路径失效；PersistentId 恢复测试 |
| agent 与物理双积分/抖动 | 高 | 只写 CharacterController.velocity；固定步测试；关闭根运动 |
| Parcel 新组件破坏旧场景/打包 | 高 | 旧场景无组件测试；引用收集；packager 往返；版本/迁移 |
| DetourCrowd 稳定性/性能 | 中 | 可替换后端；200/1000 agent 基准；失败回退转向 |
| 编辑器可视化拖慢帧 | 中 | 分帧/限线段/选中实体优先；不改渲染模块 |
| C# ABI/热重载兼容 | 中 | 只追加 host ABI；组件生成器检查；异常隔离 |
| 4 km/1024 cells 导航内存 | 中 | tile 预算/pin/LOD；先做 1 km 验收；超预算卸载远 tile |
| 单人范围超载 | 高 | 严格按 AI0-AI5；先跑通单场景，再做流式/编辑器/打包 |

## 11. 与现有文档的关系

- `docs/01-decisions.md`：D035 记录 recastnavigation、BehaviorTree.CPP、
  Parcel type 25+ 与「感知归应用层」。
- `docs/16-post-beta-backlog.md` 第 11 项：本文是其实施规划；感知从引擎 backlog
  移除，改为应用层示例。
- `docs/13-roadmap.md`：在「后 Beta」新增 AI/导航阶段 AI0-AI5，不改变 beta 里程碑。
- `docs/03-modules-and-plugins.md`：后置模块 `hbn_nav`/`hbn_ai` 链接本文。
- `docs/00-vision-and-scope.md` §3.2 与 `docs/01` D014：AI 仍是后置项。
- `docs/04-ecs-world.md`：实现后补 AI/导航组件与系统表。
- `docs/06-assets-and-scene.md`：实现后补 Parcel type 25-27、`.hbnnav`/`.hbnbt`
  资产与 Prefab/cell 规则。
- `docs/10-editor.md`：实现后补 NavMesh/BT 面板与验收。
- `docs/17-testing-and-perf.md`：实现后补 `ai` 测试组、基准与 CI 门槛。
- `docs/21-script-api.md`：实现后补 `Nav`/`AI` API。
- `docs/23-large-world.md`：navmesh tile 复用其 cell/slot/流式生命周期；本文的
  导航流式是 `docs/23` §1.2 明确排除的后续项，不改变其 LW 阶段。
- `docs/12-repo-release.md`：实现时更新 recastnavigation、behaviortree-cpp、
  minitrace、tinyxml2 的许可证与 notices。
- 不再需要 `docs/24` 的 scene metadata TLV 方案；AI 配置走 Parcel 组件。



30 分钟 soak（realtime；`--frames=108000` 约 30 min，帧超预算时更久）：

```powershell
.\tools\soak.ps1 -Executable build\ai-debug\tests\perf\Debug\hbn_ai_nav_bench.exe `
  -Frames 108000 -SampleSeconds 60 -MaxGrowthMB 4 `
  -ExtraArgs @("--mode=bt_nav", "--agents=200")
```

内存 soak 在未连接 Tracy 时测量；nav zone 已按 `hbn::profile::tracyEnabled()` 门控。

`hbn_ai_nav_bench --mode=build --half-size=500 --cell-size=0.3` 同时输出
`peak_ws_mb`；当前 Debug 实测约 399.6 MB（Recast 峰值，最终 `.hbnnav` 40 KB）。

per-cell 烘焙示例（cell scene 与 `.hbnnav` 放在同一目录，PIE local provider 会按
`CellDesc.scene` 换扩展名加载）：

```powershell
.\build\ai-debug\tools\nav_bake\Debug\hbn_nav_bake.exe `
  --scene=cells/c_1_2.hbns --mesh-dir=assets/meshes `
  --tile-x=1 --tile-y=2 --output=cells/c_1_2.hbnnav
```

当前 provider 先读本地 sibling `.hbnnav`，失败时通过 `AssetService::openRaw` 读取打包的 `.hbnnav`；packaged cell 的编辑/PIE fallback 已接通。
