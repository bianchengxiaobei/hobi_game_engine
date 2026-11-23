# 09 脚本系统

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
    public void Set<T>(in T value) where T : unmanaged;
    public bool Has<T>() where T : unmanaged;
    public void Destroy();
}
```

- 组件访问由 `tools/gen_csharp` 从 `entt::meta` 生成强类型包装；未知类型可走按名字的动态访问。
- `Entity` 内部是 `PersistentId`（u64），每次访问经宿主 API 解析，天然兼容热重载。
- 提供：`Time`、`Input`、`Assets`、`Audio`、`Ui`、`Debug.Log`、`Scene.Load`。
- 禁止：原生指针、线程、文件系统直接访问（只能走 Assets/Platform 服务）。

## 4. 原生侧

| 组件 | 字段 |
|---|---|
| `hbn::Script` | `ScriptTypeId type; uint32_t slot` |
| `hbn::ScriptState` | `std::vector<std::byte> blob`（FlatBuffers，热重载状态） |

- `ScriptUpdateSystem`：遍历 `Script`，按 slot 调托管 `OnUpdate`；`ScriptLateUpdateSystem` 同理。
- 每次调用传入 `dt`、`frameIndex`、`entity PersistentId`。
- 异常：托管异常被捕获，输出 C# 堆栈；连续 5 次异常禁用该脚本实例并保留实体。
- 脚本可以创建/销毁实体，但内部转成 `CommandBuffer`，在 EndFrame 生效。

## 5. PropertyBag 与热重载

状态模型：字段集合 = `ScriptTypeId` + 字段名 + 值（基础类型 / 向量 / 资产 GUID / 实体引用）。
托管侧通过 `[ScriptState]` 标注或显式 `State` 字典写入；原生侧保存为 FlatBuffers blob。

热重载步骤（在主线程帧边界执行）：

1. `ScriptService::beginReload()`：暂停脚本调度。
2. 序列化所有 `ScriptState`（按 `PersistentId + ScriptTypeId` 键）。
3. 请求卸载 ALC：`AssemblyLoadContext.Unload()`；`GC.Collect` + `WaitForPendingFinalizers` 最多 2 轮。
4. 读入新程序集字节，创建新 ALC 并加载。
5. 重新注册脚本类型（名称 -> 稳定 `ScriptTypeId = FNV1a64(assemblyQualifiedName)`）。
6. 重建实例并反序列化状态；类型缺失的实体销毁脚本组件并记录。
7. `endReload()` 恢复调度。

失败回滚：若新程序集加载/注册失败，恢复旧 ALC 继续运行，编辑器弹出错误面板。

## 6. 脚本类型注册

```cpp
struct ScriptTypeInfo {
    uint64_t id;            // 稳定哈希
    std::string name;       // 命名空间.类名
    std::vector<FieldDesc> fields;  // 供编辑器/PropertyBag
};
```

- 脚本类必须在托管侧实现无参构造（或提供工厂）。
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
5. 脚本创建/销毁实体经 CommandBuffer 生效，遍历安全。
6. API 面（组件 get/set、输入、时间、音频播放）各有冒烟测试。
