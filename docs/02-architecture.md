# 02 架构

## 1. 分层

```
+--------------------------------------------------------------+
| game / editor                                                |
+--------------------------------------------------------------+
| script | ui | timeline | audio | camera | anim | scene | input|
+--------------------------------------------------------------+
| render (hbg fork 接入) | asset (Parcel) | diagnostics         |
+--------------------------------------------------------------+
| world (registry / scheduler / command buffer / module)       |
+--------------------------------------------------------------+
| platform (window / input backend / file / dll / services)    |
+--------------------------------------------------------------+
| core (log / assert / math alias / time / thread / ids)       |
+--------------------------------------------------------------+
| 第三方：bgfx entt parcel insys anim cinerig timeline openal rmlui ffmpeg(后置) |
+--------------------------------------------------------------+
```

依赖只允许自上而下；同层模块之间只通过服务接口，不允许包含对方私有头。

`tools/hobi_cli` 是外部 CLI/AI 入口，链接 `hbn_editor`/`hbn_session` 公共库，不进入模块契约；
`tools/hobi.ps1` 只负责发现工具链并透传参数/退出码。CLI 通过 `--audit-log` 追加 JSONL
审计记录，通过 `project doctor` 检查 toolchain、packager 与 renderer；CLI 工具层不维护额外
World，`run` 由 `hbn_session` 组合单个运行时 World。

## 2. World

```cpp
class hbn::World {
public:
    entt::registry& registry() noexcept;
    entt::dispatcher& events() noexcept;
    SystemScheduler& scheduler() noexcept;
    CommandBuffer& commands() noexcept;
    ModuleRegistry& modules() noexcept;

    PersistentId allocateId();
    entt::entity lookup(PersistentId id) const;
    PersistentId persistentId(entt::entity e) const;

private:
    entt::registry registry_;
    entt::dispatcher events_;
    SystemScheduler scheduler_;
    CommandBuffer commands_;
    ModuleRegistry modules_;
};
```

- 服务实例放 `registry_.ctx()`，在模块 attach 时写入；系统构造时取一次指针并缓存。
- `World` 不可复制；每个会话一个实例；编辑器 PIE/Prefab 使用独立 `World`（类型共享、ctx 隔离）。
- M0-07 已落地 `registry/events/scheduler/commands`、`PersistentIdIndex` 与
  `runFrame/endFrame`；M0-08 已接入 `modules()` 与 `ModuleRegistry`。
- `hbg::ecs` 的自由函数直接接收 `registry()`；不使用 `hbg::ecs::World`。

## 3. 组件归类

| 类别 | 示例 | 所有权 |
|---|---|---|
| 身份/层级 | `PersistentId`、`Name`、`Parent`、`Children`、`Disabled`、`Layer` | hbn_world / hbn_scene |
| 变换 | `LocalTransform`；`hbg::ecs::LocalToWorld`、`PreviousLocalToWorld` | hbn_world / hbn_render |
| 渲染 | `hbg::ecs::RenderBounds`、`WorldRenderBounds`、`MaterialMeshInfo`、`RenderFilterSettings`、LOD/Skin/BlendShape | hbn_render（别名导出） |
| 场景桥 | `MeshRenderer`、`Light`、`Camera`、`Decal`、`ReflectionProbe`、`LocalFogVolume`、`AudioSource`、`AudioListener`、`Script` | 各自模块 |
| 模块句柄 | `Animator`、`CameraRig`、`TimelinePlayer`、`VideoPlayer`(后置) | 各自模块 |

完整组件表与系统表见 `docs/04-ecs-world.md`。

## 4. 帧阶段

| 阶段 | 顺序 | 系统 |
|---|---|---|
| BeginFrame | 1 | 输入轮询、时间推进、命令缓冲只读检查 |
| FixedUpdate | 2 | 物理占位；后置导航 |
| Update | 3 | Timeline -> Script(Update) -> Animator -> SceneResolve -> Audio(逻辑) |
| PreTransform | 4 | Hierarchy -> Transform -> Motion |
| PostTransform | 5 | Bounds -> LOD -> FreezeStatic -> LightSync -> CameraSync |
| LateUpdate | 6 | Script(LateUpdate) -> CameraRig -> UiLayout |
| Extraction | 7 | `hbg::ecs_render::extractDirty(registry, RenderWorld, dirty)` |
| Render | 8 | RenderSubmit（地形后置）-> ForwardRenderer -> UI 合成 -> VFX(后置) |
| EndFrame | 9 | `CommandBuffer::flush()`、退役批次回收、事件派发、统计 |
| Present | 10 | `bgfx::frame()` |

阶段枚举固定，新增阶段需决策记录。系统只能在自己阶段内注册。

## 5. 线程与所有权

| 线程 | 允许的操作 | 禁止 |
|---|---|---|
| Main | registry 读写、系统执行、bgfx 调用、脚本执行 | 阻塞等待 worker 超 1 帧 |
| bgfx render | 后端提交/交换 | 引擎代码直接访问 |
| Worker pool（Parcel ThreadPool 升级前先用现有实现） | 资产解码、动画采样、剔除分块、视频解码(后置) | 出现 entt 类型、调用 bgfx、访问 World |
| `hbn::jobs`（core，应用入口初始化） | POD/SoA 数组的 fork-join `parallelFor`（地形 chunk、VFX 粒子积分）；调用线程参与并 join | 回调内出现 entt/World/bgfx/资产句柄；回调内嵌套并行或 shutdown |
| Streaming | Parcel OperationScheduler，每帧 2-4ms 预算 | 同上 |

数据交换只通过：命令队列（worker -> main）、只读快照（main -> worker）、双缓冲 SoA。

`hbn::jobs` 只在显式初始化时创建 worker（`workerThreads` 含调用线程，0 取
`hardware_concurrency`，clamp [1,64]）；未调用 `initialize()` 时全部内联执行；
`HBN_ENABLE_JOBS=OFF` 编译为内联。游戏与编辑器入口已调用
`initializeFromEnvironment()`，运行期可用 `HBN_JOBS=off` 关闭。当前消费者是地形
chunk 网格生成；ECS 仍只在主线程访问，系统调度保持顺序执行，不引入 Job 图。

## 6. 实体标识

- `PersistentId`：u64，跨帧稳定；场景实体沿用 Parcel `SceneEntityId`，运行时实体由 `World::allocateId()` 分配。
- `World::lookup(id)` 返回 `entt::entity`（可能失效，调用方必须判断）。
- 脚本、CineRig、异步任务、存档只持有 `PersistentId`；帧内可缓存 `entt::entity`。
- 删除实体时 `PersistentId` 立即从索引移除，不回收，避免 ABA。

## 7. 目录结构

```
hobi_new/
  CMakeLists.txt
  CMakePresets.json
  vcpkg.json
  deps.lock.json
  cmake/            Modules.cmake Platform.cmake Dependencies.cmake Crt.cmake
  patches/          对子模块的补丁记录
  src/
    core/ platform/ world/ plugin/ reflection/ components/ systems/
    input/ asset/ asset_import/ scene/ render/ anim/ camera/ timeline/ vfx/ audio/ ui/
    script/ editor/ diagnostics/ save/ l10n/ net/ ai/
    terrain/ water/ vegetation/ video/            （后置模块占位）
    app/
  include/hbn/<module>/     各模块公共头
  game/                     示例游戏
  tools/                    hobi_cli / hobi.ps1 / new_module / packager / gen_meta
  plugins/hello/            动态插件示例
  tests/                    契约/集成测试
  third_party/              vendored（kcp、vfx 快照等）
  docs/
```

## 8. 错误与日志

- 引擎层允许异常，但跨模块 API 不抛异常：返回 `Result<T>` 或 `bool + error`。
- Parcel 关闭 RTTI/异常，调用方不得期待其抛异常。
- 日志分级：Trace/Debug/Info/Warn/Error/Fatal；日志分类由模块名/子系统名传入，
  spdlog 为每个分类维护独立等级。
- 日志后端：spdlog 控制台 + rotating file sink；默认目录
  `%LOCALAPPDATA%/hobi_new/logs`，默认 5 MiB × 5 文件。
- 诊断：`hbn_diagnostics` 负责日志路径/轮转、Windows minidump（`crashes/`）与 Tracy 初始化；
  Linux/macOS 崩溃处理为空实现。
- 断言：debug 用 `HBN_ASSERT`，release 记录并降级；fatal 走崩溃路径。

## 9. 时间

- `TimeService` 提供 `deltaTime / unscaledDeltaTime / time / fixedDeltaTime / frameIndex`。
- 固定步长上限 8 步/帧，超出丢弃并告警。
- 时间缩放与暂停由 `TimeService` 统一，动画/脚本/音频（DSP 不缩放）分别处理。
- 编辑器暂停时仍渲染，但 Update/LateUpdate 不推进（可单步）。

## 10. 依赖规则检查

CI 的 `tools/check_layering.py` 检查：

- `src/<module>` 不得包含 `src/<other>/` 私有头。
- 公共头不得包含第三方头（除接口需要的 forward declaration）。
- `_WIN32/__APPLE__/__linux__` 只允许出现在 `src/platform/backends/`。
- 公共头不得暴露 `HWND`、`NSView`、`GLFWwindow*` 等 native handle。
- 新增 `entt/flatbuffers/glm` 之外的大型依赖必须更新 `deps.lock.json`。

已记录的公共头例外：`entt/`（D001/D017 的 World 公共类型）与 `core/math.h`
（hbg 数学别名，`hbn/core/math.hpp`）。线程名/优先级是唯一放置在
`src/platform/backends/*/thread_*.cpp` 但编入 `hbn_core` 的后端实现。

`tools/check_modules.py` 解析每个 `hbn_module_add`、`src/CMakeLists.txt`、
`include/hbn/<module>/` 与生成的 `modules.json`，校验 target/name/依赖/循环一致。

## 11. 数学类型

- 引擎统一数学类型为 `hbn::Vec2/Vec3/Vec4/Mat3/Mat4`，等价于 `hbg` core math（hbg 当前无 `Quat`）。
- 跨模块公共头只允许出现引擎数学类型或 POD。
- glm 只允许出现在 `hbn_animation` 内部；在与引擎/渲染器边界处转换为 `hbn::Mat4`。
- CineRig 使用自带 native math，只在 `hbn_camera` 内部转换。
- Parcel 的 `parcel/math.hpp` 只在 `hbn_asset/hbn_scene` 内部使用，转换后出模块。
