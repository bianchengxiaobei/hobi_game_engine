# 37 C# 实体、组件与 Prefab 脚本接口

## 0. 状态与范围

- 状态（2026-12-04）：ENT-001～ENT-010 已完成，ABI 当前 v20；v9 已加入实体/组件/Prefab/
  脚本回调，v12 追加输入查询，v13 追加场景请求/状态，v14/v15 追加 Animator 参数/层状态，v16 UI，v17 资产变体，v18 Animator 状态/操作，v19 动画事件，v20 P4.2/P5 服务回调。`ScriptService` setter；`Entities.Create/Destroy`、POD
  `Entity.Add/Remove<T>`、`Count/FindAll/TryFindByName`、名字/父子 API、
  `Scripts.Attach/Detach/Has` 与 `Prefab.Exists/Instantiate` 已可用；默认句柄、
  未注册组件与 bridge warning 已统一。`docs/09`/`docs/21`/`docs/06` 已同步，
  `tools/gen_csharp.py --check` 通过。
- 目标：让 C# 脚本在运行时创建实体、组装组件、实例化 Prefab、查询实体，
  仍然遵守 `CommandBuffer` + `EndFrame` 的结构变更规则。
- 非目标：Unity `GameObject`/`Transform` 层级 API、任意反射组件、运行时编译新组件类型、
  复杂场景流式加载；这些不在本册。

## 1. 现状

- `Entity` 提供 `Exists`、`Destroy`、Transform、`Get/TryGet/Set/Has`、`Add/Remove<T>`、
  `Name`、`Parent`、`SetParent`、`GetChildren`，`Scripts` 提供 `Attach/Detach/Has`，
  `Prefab` 提供 `Exists/Instantiate`；`Entities.Create/Destroy`、`Entities.Find` 与
  `Entities.Count/FindAll/TryFindByName` 已提供（`managed/Hobi.Scripting/ScriptBehaviour.cs`）。
- 托管侧对 `Id == 0` 的默认句柄提前返回默认值/`false`，不调用原生 registry；
  `Entities.Find` 对不存在/未 flush 的 id 返回 `Entity(0)`。
- `ComponentRegistry.IdOf<T>()` 对未注册类型抛 `NotSupportedException`；
  `IsBridge<T>()` 标记 `Collider2D`/`WheeledVehicle2D`，`Add/Remove` 返回 `false`
  并每个类型记录一次 warning。
- 原生 host 已声明 ABI v20（实体/组件/Prefab 回调自 v9）的 `CreateEntity`、
  `AddComponent`/`RemoveComponent`、查询、
  父子、脚本 attach/detach/has、Prefab 回调；`CreateEntity`、`AddComponent`、
  `RemoveComponent`、`FindEntityByName`、`ComponentCount`、`QueryComponent`、
  `Get/SetEntityName`、`Get/SetParent`、`GetChildren`、`Attach/Detach/HasScript`、
  `PrefabExists/Instantiate` bridge 已实现并接入。
- 当前 `EntityAliveFn`、`DestroyEntityFn`、`CreateEntityFn`、`ComponentHas/Get/Set`、
  `AddComponentFn`、`RemoveComponentFn`、`FindEntityByNameFn`、`ComponentCountFn`、
  `QueryComponentFn`、`Get/SetEntityNameFn`、`Get/SetParentFn`、`GetChildrenFn`、
  `Attach/Detach/HasScriptFn`、`PrefabExists/InstantiateFn` 均有实际实现
  （`src/script_csharp/script_host.hpp`）。
- 原生侧已具备能力：
  - `CommandBuffer::create/createWithId/destroy/addComponent/removeComponent/withComponent`
    （`include/hbn/world/command_buffer.hpp:28`）；
  - `Prefab::instantiateDeferred`（`include/hbn/scene/prefab.hpp`）；
  - `SceneLoader::instantiate/instantiateDeferred`（`include/hbn/scene/scene_loader.hpp:165`）；
  - `Name`/`Children` 组件（`include/hbn/scene/components.hpp:20`），`Parent`
    （`include/hbn/world/components.hpp:9`）。
- 生成组件目前 11 类；普通组件要求 trivially copyable/standard-layout，带 bridge 的
  `Collider2D`/`WheeledVehicle2D` 不走通用结构接口。

## 2. 设计原则

1. **结构变更全部入队**：创建、销毁、加/删组件、改父子关系都经 `CommandBuffer`。
2. **句柄先返回、状态后可见**：`Create` 返回 `PersistentId`；在 `EndFrame` flush 前
   `Exists()` 为 false，`Has/Get` 读不到新组件。
3. **通用组件只支持 POD**：`Add<T>/Remove<T>` 只接受 `tools/scripting_components.json`
   中不带 `bridge` 的组件；非 POD 用专用 API。
4. **脚本组件专用接口**：`hbn::Script` 含字符串/PropertyBag，不放进通用组件生成器，
   用 `Scripts.Attach/Detach`。
5. **查询有上界**：结果由调用方提供缓冲区，host 只填充并返回数量；不跨 ABI 分配容器。
6. **父子关系复用现有逻辑**：`SetParent` 必须同时维护 `Parent`/`Children`，不能只改一边。

## 3. C# API

### 3.1 实体生命周期

```csharp
public static class Entities
{
    public static Entity Create(string? name = null);
    public static Entity Create(string? name, Entity parent, Vector3 position,
        Quaternion rotation, Vector3? scale = null);
    public static bool Destroy(Entity entity);
    public static Entity Find(ulong persistentId);
    public static bool TryFindByName(string name, out Entity entity);
    public static int Count<T>() where T : unmanaged;
    public static int FindAll<T>(Entity[] results) where T : unmanaged;
}
```

约束：

- `Create` 只创建 `PersistentId + Name(可选) + LocalTransform`；需要其他组件再 `Add<T>`。
- `Create` 后立即 `Add<T>` 会按调用顺序排队，flush 后可见。
- `FindAll` 返回实际数量；缓冲区不足时只填前 N 个，返回值可能大于 `results.Length`，
  调用方据此扩容。
- `Find` 只返回已 flush 且存活的实体；无效/未知 id 返回 `Entity(0)`，不抛异常。

### 3.2 组件结构操作

```csharp
public readonly struct Entity
{
    public bool Add<T>(in T value) where T : unmanaged;
    public bool Remove<T>() where T : unmanaged;
}
```

约束：

- `Add` 对已存在组件使用 `emplace_or_replace` 语义；`Remove` 对不存在组件是 no-op。
- `Add/Remove` 只支持生成清单中的 POD 组件；`Collider2D`/`WheeledVehicle2D` 等 bridge
  组件返回 `false` 并记录一次 warning，改用场景/Prefab 或专用 API。- `Has<T>` 读已 flush 状态；同帧 `Add` 后 `Has` 仍为 false，文档必须明确。
- `LocalTransform` 可用 `Add<LocalTransform>` 添加；`Name` 用属性 API，不用组件 API。

### 3.3 名字、父子与层级

```csharp
public readonly struct Entity
{
    public string Name { get; set; }             // 不存在 Name 时返回空串
    public Entity Parent { get; }
    public bool SetParent(Entity parent, bool keepWorld = false);
    public int GetChildren(Entity[] results);
}
```

- `Name` 的 get/set 走专用 host callback（`Name` 是 `std::string`）；空字符串会移除
  `Name` 组件，读取不存在时返回空串。
- `SetParent` 更新 `Parent` 和父实体的 `Children`，拒绝自引用与环；`keepWorld` 保持
  世界位置/旋转，非均匀缩放下为近似值。
- `GetChildren` 使用调用方缓冲区并返回总数；容量不足时只填前 N 个。

### 3.4 脚本组件

```csharp
public static class Scripts
{
    public static bool Attach(Entity entity, string className);
    public static bool Detach(Entity entity);
    public static bool Has(Entity entity);
}
```

- 走 `CommandBuffer` 添加/移除 `hbn::Script`；`className` 为空返回 false。
- `Attach` 不立即创建脚本实例；`ScriptUpdateSystem` 在下一帧发现组件后创建。
- `Has` 读取已 flush 的 `hbn::Script` 组件；同帧 Attach/Detach 后仍返回旧状态。
- 这是生成敌人的主要方式；Prefab 中已有 `Script` 时由 Prefab 实例化负责。

### 3.5 Prefab

```csharp
public static class Prefab
{
    public static bool Exists(string address);
    public static Entity Instantiate(string address);
    public static Entity Instantiate(string address, Entity parent, Vector3 position,
        Quaternion rotation);
    public static Entity Instantiate(string address, Entity parent, Vector3 position,
        Quaternion rotation, Vector3 scale);
}
```

- `address` 使用资产地址（Parcel/项目根），不是绝对文件路径。
- 实例化经 `Prefab::decode` + `instantiateDeferred`；父实体无效时按根实体处理。
- 返回根 `Entity`；子实体可通过 `GetChildren` 递归获得。
- 失败返回 `Entity(0)`，不抛托管异常。
- `Prefab.Exists` 只做资产查找，不加载/实例化。

### 3.6 校验与降级

- `Entity` 的 `Id == 0` 句柄：`Exists/Destroy/SetTransform/SetParent/Add/Remove`
  返回 `false`，`Get<T>` 返回默认值，`Name` 返回空串且写入被忽略，父子/Transform/
  脚本 API 不进入原生调用。
- `ComponentRegistry.IdOf<T>()` 未注册类型抛 `NotSupportedException`；
  `Count/FindAll/Get/TryGet/Set/Add/Remove/Has` 均先做类型校验。
- `Collider2D`/`WheeledVehicle2D` 的 `Add/Remove` 返回 `false`，每个类型只记录一次
  `script` warning；查询与 `Get/Set/Has` 仍支持 bridge 组件。
- `Entities.Find` 只返回当前已 flush 且存活的实体；无效/未知 id 返回 `Entity(0)`。
- 无 World、无 Prefab/Asset callback 时，实体创建/查询/组件操作与 Prefab 实例化
  返回 `0`/`false`，不崩溃；场景加载与脚本系统连续帧集成测试覆盖该降级路径。

## 4. 原生与 ABI 设计

### 4.1 新增 host 回调（ABI v9，ENT-001/ENT-006）

```cpp
using CreateEntityFn = int (*)(const std::uint8_t* name, int nameLength,
    std::uint64_t parent, const float* position, const float* rotation,
    const float* scale, std::uint64_t* outEntity);
using AddComponentFn = int (*)(std::uint64_t entity, std::uint32_t type,
    const std::uint8_t* data, int size);
using RemoveComponentFn = int (*)(std::uint64_t entity, std::uint32_t type);
using GetNameFn = int (*)(std::uint64_t entity, std::uint8_t* buffer, int capacity);
using SetNameFn = int (*)(std::uint64_t entity, const std::uint8_t* name, int length);
using FindByNameFn = int (*)(const std::uint8_t* name, int length,
    std::uint64_t* outEntity);
using CountComponentFn = int (*)(std::uint32_t type);
using QueryComponentFn = int (*)(std::uint32_t type, std::uint64_t* outEntities,
    int capacity);
using GetParentFn = int (*)(std::uint64_t entity, std::uint64_t* outParent);
using SetParentFn = int (*)(std::uint64_t child, std::uint64_t parent, int keepWorld);
using GetChildrenFn = int (*)(std::uint64_t entity, std::uint64_t* outChildren,
    int capacity);
using AttachScriptFn = int (*)(std::uint64_t entity, const std::uint8_t* className,
    int length);
using DetachScriptFn = int (*)(std::uint64_t entity);
using HasScriptFn = int (*)(std::uint64_t entity);
using PrefabExistsFn = int (*)(const std::uint8_t* address, int length);
using PrefabInstantiateFn = int (*)(const std::uint8_t* address, int length,
    std::uint64_t parent, const float* position, const float* rotation,
    const float* scale, std::uint64_t* outRoot);
```

- 所有回调在 `ScriptService` 的 World 上下文执行；无 World 时返回 0。
- `CreateEntity` 用 `world.commands().create(...)`，`Name/LocalTransform` 在 init 回调里设置。
- `AddComponent`/`RemoveComponent` 用 `commands().withComponent(id, ...)`，按类型 ID
  dispatch 到生成的 setter；未知或 bridge 类型返回 0。
- `QueryComponent` 用 `registry.view<T>()` 遍历，按 `PersistentId` 写出；容量不足时
  返回总数量，不截断错误。`Count`/`Query` 同时适用于 POD 与 bridge 组件。
- `FindEntityByName` 精确匹配 `Name`，重复名字返回遍历到的第一个带 `PersistentId` 的实体。
- `AttachScript`/`DetachScript` 通过 `commands().withComponent` 增删 `hbn::Script`；
  `HasScript` 直接读当前组件，不做排队。
- `PrefabInstantiate` 需要 `AssetService`（由运行时组合层注入），读取 raw prefab 字节后
  `Prefab::decode`，再 `instantiateDeferred`；解码后的 Prefab 缓存到 flush 之后，
  避免 `CommandBuffer` 持有悬垂 staging 数据。

### 4.2 ABI 与错误码

- `1` 成功；`0` 服务缺失/非法参数/未注册类型；不返回负值给 C#（C# 统一转 bool）。
- 字符串查询沿用「先查长度，再拷贝」。
- `PersistentId` 使用 u64；`0` 为无效。
- 结构尾部追加新回调，ABI 版本已从 v7 升到 v20；native 与 `Hobi.Scripting` 同版本。
   ENT-001 完成 v8 字段/setter，ENT-002～ENT-005 接入 create/add/remove/query/name/parent，
  ENT-006 在尾部追加 `hasScript` 并升到 v9，ENT-007 接入 Prefab 回调；
  ENT-008 只做托管侧校验/warning，不改 ABI。

## 5. 生命周期与持久化

1. `Create` 分配 `PersistentId`，入队创建命令；脚本拿到的 `Entity` 立即可用于后续
   `Add`/`SetParent`/`Attach`，但读取要等 `EndFrame`。
2. `EndFrame` flush 按调用顺序执行：创建 → 组件 → 父子 → 脚本组件。
3. Prefab 实例化生成的子实体带 `PrefabSource`，保存/重建与编辑器现有逻辑一致。
4. 热重载：已创建实体和 ECS 组件不随 ABI 重载销毁；脚本实例按 `PersistentId` 恢复。
5. PIE 停止/场景卸载：实体销毁，脚本实例按 `OnDestroy` 清理；C# 侧句柄随后失效。

## 6. 测试计划

| 测试 | 类型 | 内容 |
|---|---|---|
| `script.entity.create` | 单测 | 创建实体、Name/Transform、默认句柄、无效 Find、未注册类型、EndFrame 后可见 |
| `script.entity.components` | 单测 | Add/Remove POD、重复 Add、bridge 组件拒绝与 warning |
| `script.entity.query` | 单测 | Count/FindAll、容量不足、按名字查找 |
| `script.entity.parent` | 单测 | SetParent/Children、keepWorld 基本情形 |
| `script.entity.scripts` | 单测 | Attach/Detach Script、下一帧实例化 |
| `script.prefab.instantiate` | 单测 | 真实 `.hbnprefab` 字节、根/子实体、PrefabSource |
| `script.prefab.failure` | 单测 | 缺失资产、坏字节、无效父实体 |
| `script.entity.fallback` | 单测 | 无 World/Asset callback 时创建、查询、Prefab 降级 |
| `script.scene.runtime` | 集成 | SceneLoader + ScriptUpdateSystem 连续帧实体创建/删除 |
| `hbn.script.game_runtime` | 集成 | 运行时创建 + 销毁，无泄漏 |
| 生成物 | `py -3 tools/gen_csharp.py --check` | C# 组件镜像与 manifest 一致 |
| 性能 | 基准 | 1000 实体创建 + 查询，记录中位耗时（不强制预算，先建基线） |

测试沿用 `tests/unit/script/test_script.cpp` 的 stub host 模式；Prefab 测试可直接构造
`SceneData` 再 `Prefab::create/encode`，避免依赖外部资产。

## 7. 任务清单

- [x] ENT-001 增加 host 回调类型与 `ScriptService` setter（ABI v8）。
- [x] ENT-002 实现 `CreateEntity`/`DestroyEntity` 与 Name/Transform 初始化。
- [x] ENT-003 实现 `AddComponent`/`RemoveComponent` 的生成组件 dispatch。
- [x] ENT-004 实现 `Count<T>`/`FindAll<T>`/`FindByName`。
- [x] ENT-005 实现 `Parent`/`Children`/`SetParent`，复用现有父子维护逻辑。
- [x] ENT-006 实现 `Scripts.Attach/Detach/Has`。
- [x] ENT-007 实现 `Prefab.Exists/Instantiate`，注入 `AssetService`。
- [x] ENT-008 托管 API 校验、`ComponentRegistry` bridge/未注册检查、异常与 warning。
- [x] ENT-009 缺失服务降级单测与场景脚本集成测试。
- [x] ENT-010 更新 `docs/09`、`docs/21`、`docs/06` 与 `tools/gen_csharp.py --check`。

## 8. 验收标准

- C# 能在空 World 中创建实体、加 `LocalTransform`/`Layer`/`Camera` 等 POD 组件并读取。
- 能实例化一个真实 `.hbnprefab`，返回根实体并能遍历子实体。
- 能按名字和组件类型查询，结果稳定；容量不足不崩溃。
- 同帧创建后读取返回 false/空，`EndFrame` 后读取成功；文档明确该语义。
- 服务缺失、坏资产、未知组件类型都有可诊断错误，不崩溃。
- 热重载后实体、组件和脚本实例保持。
- 不破坏 `hbn_min` 构建和模块禁用矩阵。

## 9. 限制与后续

- P1 不暴露任意组件反射；新增组件必须更新 `tools/scripting_components.json`。
- 非均匀缩放 + 旋转下的 `keepWorld` 父子重挂可能只保证近似；需要时在 P2 补矩阵分解。
- 运行时分帧实例化（大批量 Prefab）不在 P1；先同步入队，性能不足再开 `instantiateDeferred` 分帧。
- 复杂查询（按 Tag、按组件集合、空间查询）后置；P1 只做名字/单组件。
