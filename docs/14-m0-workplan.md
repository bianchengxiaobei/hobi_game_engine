# 14 M0 工作计划（可直接执行）

目标：在不动业务逻辑的前提下，把仓库、依赖、构建、模块骨架、诊断与插件契约跑通。
预计 8-10 个工作日。

前置：先完成 `docs/18-preflight-checklist.md` 第 5 节的五项验证；ImGui/GLFW 单份方案
必须在 M0-03 之前定下来。

## 任务清单

### M0-01 仓库止血（2 天）

| 子任务 | 命令/动作 | 验收 |
|---|---|---|
| ecs-graphics 提交推送 | 已完成：8 个提交已推送，HEAD=`ca3f9c2`（含 scene streaming），工作区干净 | `origin/main` 含新提交 |
| hdrp-bgfx 提交 | 90 个文件按 render/vfx/docs 提交，推 master | `git status` 干净 |
| Parcel 提交推送 | 已完成：3 个提交已推送，HEAD=`b066cfc`，工作区干净 | `origin/main` 含 importer 修复 |
| input 发布 CMake 改动 | 已完成：`input_system` main=`ed714d8`，含 `INSYS_BUILD_BACKENDS` | 发布树可独立构建 backend |
| anim/camera 核对 | 已完成：`AnimancerCpp/` vs `0b33e8e`、`CineRig/` vs `0a642ab` 均 0 diff | pin 保持不变 |
| timeline 首次推送 | 已完成：`92a68e2` 已推送到 `hobo_timeline.git` main，工作区干净 | 远端 main 与本地一致 |
| 本仓库初始化 | 已完成：`git init -b main`、LFS、`.gitignore`/`.gitattributes`/`.editorconfig`/`.clang-format`、LICENSE、THIRD_PARTY_NOTICES；初始提交 `13b3b15` | 文档与 lock 全部入库 |
| 模块 LICENSE | 为 ecs-graphics、Parcel、input、anim、timeline 补 MIT LICENSE + THIRD_PARTY_NOTICES 占位 | 每个仓库根目录存在 LICENSE |
| 模块库化加固 | insys 拆分已落地；为 ecs `tools`/`hbg`、Parcel 两个 CLI、anim validator 增加 opt-in 开关；引擎统一 `EXCLUDE_FROM_ALL` | 引擎构建不产出模块可执行文件 |

### M0-02 仓库基础文件（0.5 天，2026-11-23 已完成）

- `.gitignore`：`build*/`、`out/`、`Binaries*/`、`.vs/`、`vcpkg_installed/`、`*.user`、`CMakeUserPresets.json`。
- `.gitattributes`：LFS 规则（见 `docs/11`）。
- `.editorconfig`、`.clang-format`、`LICENSE`(MIT)、`THIRD_PARTY_NOTICES.md` 占位。
- 验收：`git check-attr` 对 `.png/.ab/.glb` 返回 lfs。

### M0-03 vcpkg 与预设（0.5 天，2026-11-23 已完成）

- `vcpkg.json`：entt、glm、flatbuffers、glfw3、rmlui、sol2、openal-soft、tracy、
  spdlog、tlsf、doctest、catch2；**imgui 不进 vcpkg**，使用 vendored 版本。
- `vcpkg-configuration.json`：baseline 固定 `3cd21e48a75f67acfef289da52893ce79144aaa1`；
  `glfw3` 用 override 固定 `3.4#1`，与渲染器一致。
- `CMakePresets.json`：`win-debug`、`win-release`、`linux-debug`、`macos-debug`、`ci`，
  含 build/test preset；Windows 使用 VS 2022 x64，Linux/macOS 使用 Ninja。
- 根 `CMakeLists.txt` 当前只声明 project、C++20 与选项，供预设验收；M0-04 再扩展。
- 验收：`cmake --preset win-debug` 通过，12 个直接依赖及传递依赖安装到
  `build/win-debug/vcpkg_installed`，无警告。

### M0-04 构建骨架（1 天，2026-11-23 已完成）

文件：

```
CMakeLists.txt
cmake/Modules.cmake
cmake/Platform.cmake
cmake/Dependencies.cmake
cmake/Crt.cmake
cmake/VerifyModules.cmake
include/hbn/core/module_manifest.hpp
```

- `Modules.cmake`：`hbn_module_add(...)` 创建 target、设警告/CRT/平台定义、登记依赖；
  `hbn_modules_finalize()` 生成 `modules.json` 与 `modules.gen.cpp`，创建 `hbn_modules_gen`，
  并注册 `hbn.contract.modules` CTest 校验名称唯一、依赖存在、计数一致。
- `Platform.cmake`：Windows/Linux/macOS 检测与 `HBN_PLATFORM_*` 定义；
  `hbn_platform_add_backend_sources` 按平台收集后端源码。
- `Dependencies.cmake`：校验 vcpkg manifest、vendored ImGui、统一 `FETCHCONTENT_BASE_DIR`、
  校验本地模块路径。
- `Crt.cmake`：全局 `/MD`；`hbn_fix_module_runtime_libraries` 对 anim/timeline 覆盖 CRT。
- `hbn_min` 为空接口聚合 target，当前只链接生成的模块注册库与公共 include。
- 验收：`cmake --preset win-debug`、`cmake --build --preset win-debug`、
  `ctest --preset win-debug` 全部通过；临时双模块验证了依赖、`OPTIONAL` 与生成的注册表。

### M0-05 core 模块（1 天，2026-11-23 已完成）

- `include/hbn/core/{log,assert,time,thread,ids,math,result,span}.hpp`：
  流式日志与可替换 sink、断言 handler、固定步长时间服务、线程名/优先级、
  FNV1a64 + `PersistentId`、`Result<T>`/`Result<void>`、`Span` 别名。
- `src/core/`：日志/断言/时间/线程/ID 实现；`hbn_core` 已通过 `hbn_module_add` 注册。
- 数学别名在定义 `HBN_HAS_HBG_MATH` 且提供 `HBN_ECS_ROOT` 时转发
  `hbg::Vec2/Vec3/Vec4/Mat3/Mat4`；当前 hbg 无 `Quat`，不提供该别名。
- 测试：`tests/unit/core/test_core.cpp` 通过 doctest 接入 CTest；覆盖 FNV、
  ID 并发唯一性、时间缩放/暂停/固定步长上限、断言 handler、日志过滤、Result、Span、
  线程名/优先级。
- 验收：Debug 与 Release 的 `ctest --preset win-debug/win-release` 均 10/10 通过；
  `hbn_min` 已聚合 `hbn_core`。

### M0-06 platform 骨架（1 天，2026-11-23 已完成）

- 接口：`IWindow`、`IFileSystem`、`IDynamicLibrary`、`IProcess`、`IClipboard`；
  `Platform` 负责生命周期，`PlatformConfig.headless` 控制是否创建窗口。
- `backends/win32/`：GLFW 窗口（`GlfwWindow`，内部保留 `glfwWindow()`）、
  UTF-8 文件系统、`LoadLibraryW` 动态库、`CreateProcessW` 进程、Win32 剪贴板。
- `backends/x11/`、`backends/cocoa/`：编译桩；文件系统为跨平台实现。
- M0 先用 `IWindow` 封装 GLFW；M1 接入渲染器时按 D003 处理 `hbg::Window`/insys 收敛。
- 验收：`hbn.platform.headless` 不创建窗口；`hbn.platform.window` 创建 320×180
  窗口、poll 2 帧并退出；Debug/Release 均通过。

### M0-07 world 骨架（1 天，2026-11-24 已完成）

- `World`：单 registry + dispatcher + scheduler + command buffer；`runFrame` 按
  BeginFrame..Render 顺序执行，`endFrame` 跑 EndFrame 系统、flush 命令、派发事件。
- `SystemScheduler`：固定 9 阶段、每阶段按优先级稳定排序、读写集与冲突检测
  （读-写/写-写）。
- `CommandBuffer`：create（可带父 ID）/destroy/destroy(PersistentId)/typed
  add/remove/withComponent；按入队顺序 flush；create 立即返回 `PersistentId`。
- `PersistentIdIndex` 存于 registry ctx；创建绑定、销毁解绑；`World::lookup`/
  `persistentId` 查询。
- 事件：`EntityCreated`/`EntityDestroyed` 在 EndFrame flush 后派发。
- `hbn_min` 已聚合 `hbn_world`；世界模块静态库无额外运行时依赖。
- `Null*Service` 不在 M0 预设空壳：服务接口属于 M1 的 asset/render/audio 等模块，
  届时提供 Null 实现写入 ctx；M0 无服务消费者。
- 验收：`hbn.world.*` 8 个用例覆盖命令顺序/flush、父链接、ID 查找、索引去重、
  阶段/优先级、读写冲突、生命周期事件；Debug/Release 24/24 通过。

### M0-08 模块注册（1 天，2026-11-24 已完成）

- `include/hbn/world/{module,module_registry}.hpp`：`IModule`、`ModuleDesc`、
  `ModuleContext`、`ModuleRegistry`；服务指针在 M1 前保持空。
- 拓扑排序（Kahn）：缺依赖/不可用依赖报错；可选模块缺依赖时跳过；检测环、
  重名、API 版本不匹配；attach 失败按逆序回滚。
- `parseModuleManifest` 最小 JSON 解析器（core），支持 `schema/modules/name/target/
  optional/requires`，测试同时解析生成的 `modules.json`。
- `World::modules()` 接入；`hbn_min` 聚合 core/platform/world；`hbn_full` 作为
  aggregate 目标（M0-09 追加 plugin host，当前等价 min + plugin）。
- 禁用/缺失可选模块时 registry 跳过，不阻断引擎构建或启动。
- 验收：core manifest 测试 + 5 个 module registry 用例；Debug/Release 32/32 通过。

### M0-09 插件 ABI（1 天，2026-11-24 已完成）

- `include/hbn/plugin/abi.h`：`HbnPluginDescV1`、`HbnHostApiV1`、
  `HbnComponentDesc`、`HbnSystemDesc`、`HbnAssetTypeDesc`；纯 C 类型。
- `hbn_plugin`：`ForeignComponentStore`（稳定 ID、对齐分配、实体键索引、
  类型卸载）+ `PluginHost`（结构/ABI 校验、attach/detach、系统/实体/类型/资产跟踪）。
- `plugins/hello`：注册 `plugin.hello.Spin` POD 组件、资产类型与 Update 系统；
  `plugins/bad_api`：API 版本不匹配用例。
- 插件 DLL 使用 `WINDOWS_EXPORT_ALL_SYMBOLS` 导出 `hbn_plugin_desc_v1`；
  宿主 API 指针在宿主生命周期内稳定。
- 验收：加载后创建实体并读写 POD、运行系统更新角度、卸载清理系统/组件/资产；
  重新加载、API 版本不匹配均通过；Debug/Release 36/36 通过。

### M0-10 诊断（0.5 天，2026-11-24 已完成）

- core 日志后端切换为 spdlog：每个分类独立 logger，支持全局级别、
  `setCategoryLevel`/`clearCategoryLevel`、控制台与 rotating file sink
  （默认 5 MiB × 5）；提供 `addFileSink`/`removeFileSink`/`flush`。
- `hbn_diagnostics`：`DiagnosticsConfig` 控制日志等级、文件轮转、崩溃处理与 Tracy；
  默认日志目录 `%LOCALAPPDATA%/hobi_new/logs`、崩溃目录 `.../hobi_new/crashes`，
  测试或嵌入方可覆盖路径；`Diagnostics::shutdown` 关闭 sink、卸载崩溃处理器。
- `hbn_platform` 新增 `platform::userDataDirectory`/`executablePath`/`executableDirectory`
  与 `ICrashHandler`；Windows 使用 unhandled exception filter + `MiniDumpWriteDump`，
  Linux/macOS 为空实现。
- Tracy：`TRACY_ENABLE` + `TracySetProgramName`；`TracyClient.dll` 随可执行文件
  app-local 复制。断言仍走 core 的 `HBN_ASSERT` 钩子并写入分类日志。
- 验收：日志分类过滤与文件轮转、路径解析、手动 minidump、真实崩溃子进程生成 dump、
  diagnostics 重复初始化均通过；Debug/Release 44/44 通过。

### M0-11 依赖锁定（0.5 天，2026-11-24 已完成）

- `deps.lock.json` 已创建：6 个模块全部锁定（timeline = `92a68e2`）+ renderer 上游参考。
- `cmake/DepsLock.cmake` 统一读取/校验 lock；`cmake/Dependencies.cmake` 实现双模式：
  - 本地 `HBN_USE_LOCAL_DEPS=ON`：按 `HBN_*_ROOT` 校验并解析，根未设置时跳过；
  - CI `HBN_USE_LOCAL_DEPS=OFF`：按 lock 的 URL + commit 执行 `FetchContent_Populate`，
    只下载源码，不 `add_subdirectory`；解析结果写入 `HBN_DEP_<NAME>_SOURCE_DIR` 与
    `HBN_*_ROOT`。
- `HBN_DEPS` 选择要解析的 lock key（默认全部），`HBN_DEPS_LOCK` 可替换 lock 文件；
  `ci` preset 已切到 `HBN_USE_LOCAL_DEPS=OFF`。
- 任一选中模块 `commit` 为空时配置期失败；`hbn.contract.deps_lock` 校验真实 lock，
  `hbn.contract.deps_lock_rejects_empty_commit` 覆盖失败路径。
- 验收：本地模式与本地 git fixture 的 fetch 模式各配置一次；空 commit 配置失败；
  Debug/Release 46/46 通过。

### M0-12 渲染器接入冒烟（1 天，2026-11-24 已完成）

- 补丁：`ecs-graphics/renderer/src/app/window.{h,cpp}` 增加 `GLFWwindow* glfwWindow() const`，
  记录在 `patches/0001-window-glfw-handle.md`。
- `cmake/EcsGraphics.cmake` 在 `HBN_ECS_ROOT` 非空时以 `EXCLUDE_FROM_ALL` 引入
  `hbg_app`/`ecs_core`/`ecs_gpu`；关闭 renderer/ecs 的 test、shader tool、IDL 生成，
  复用宿主 EnTT target，并把三个 target 接入 `hbn_full`。
- `tests/integration/render_smoke.cpp` 用 `hbg::Window` + `hbg::gfx::Device` 创建窗口和
  设备，D3D11/Vulkan 各清屏一帧；无窗口/设备时返回 77，ctest 标记为 skipped。
- 验收：本机 RTX 2060 上 D3D11 与 Vulkan 均 `--require-device` 通过并清屏；
  集成构建 Debug 48/48；常规 Debug/Release 仍 46/46。

### M0-13 兄弟模块链接冒烟（1 天，2026-11-24 已完成）

- `cmake/SiblingModules.cmake` 以 `EXCLUDE_FROM_ALL` 接入 Parcel、insys、AnimancerCpp/
  TimelineCpp、CineRig；`hbn_full` 链接 `parcel_core/serialize/scene/assets/runtime`、
  `insys`/`insys_backend_glfw`/`insys_ui_rmlui`、`anim`、`timeline`、`cinerig`。
- 全部模块的 test/demo/tool 关闭；Parcel 的 `parcel_entt`/`parcel_hbg` 显式禁用，
  AnimancerCpp 的 EnTT adapter 关闭，保持宿主 EnTT 单份；Timeline 内嵌 AnimancerCpp。
- `hbn_fix_module_runtime_libraries()` 在游戏链接前把 anim/timeline 的 `/MT` 覆盖为 `/MD`；
  Debug 与 Release 均无 LNK2038。
- `game/main.cpp` 的 `hobi_new_game` 链接 `hbn_full`，条件引用 Parcel 五个库、insys、
  anim、timeline、cinerig 的符号后运行 3 帧空场景循环；CTest 为
  `hbn.integration.game_loop`（M1 起替代 M0 的 3 秒 sleep 冒烟）。
- 验收：全量集成 Debug/Release 的 game 冒烟分别 3.09s/3.30s 退出 0；集成 Debug 49/49；
  常规 Debug/Release 47/47；模块输出目录无 demo/CLI/tool 可执行文件。

### M0-14 CI 与规则检查（1 天，2026-11-24 已完成）

- `.github/workflows/ci.yml`：`rules` 规则 job、`windows-full`（`ci` preset，fetch 全部模块）、
  `linux-headless`/`macos-headless`（`linux-debug`/`macos-debug`，`hbn_min` + ctest）。
  vcpkg 固定到 baseline `3cd21e48`。
- `tools/check_layering.py`：跨模块私有头、`_WIN32`/`__APPLE__`/`__linux__` 泄漏、
  公共头第三方 include/native handle。`entt/` 与 `core/math.h` 为已记录例外。
- `tools/check_modules.py`：静态解析 `hbn_module_add`、`src/CMakeLists.txt` 与
  `include/hbn/<module>/`，校验依赖/循环，并可用 `--manifest` 对比生成的 `modules.json`。
- 线程名/优先级实现从 `src/core` 移到 `src/platform/backends/{win32,cocoa,x11}/thread_*.cpp`，
  由 `hbn_core` 按平台选择编译；`hbn_platform` 的 glob 排除这些文件，消除平台宏越界。
- `tools/tests/test_checks.py` 5 个自测；本地规则、manifest 对比与自测均通过；
  常规 Debug/Release 47/47，全量集成 Debug 49/49，Release game 冒烟 3.27s。
- 验收：PR 上 `rules`、Windows 全量、Linux/macOS headless 四类 job 均定义；远端首次运行
  待推送仓库后确认。

### M0-15 契约测试（0.5 天，2026-11-24 已完成）

- 新增 `tests/integration/min_smoke.cpp`，目标 `hbn_min_smoke` 输出 `hbn_min`：
  链接 `hbn_min`，执行 `hbn_min --smoke`，验证 CommandBuffer 创建/销毁与
  `PersistentId` 查找；CTest `hbn.integration.min_smoke`。
- `test_modules.cpp` 增加 optional 依赖缺失的禁用矩阵级联测试：缺失 feature 跳过自身、
  依赖它的 app 也跳过，base/tool 仍按顺序 attach/detach。
- `test_plugin.cpp` 增加同一 World/PluginHost 连续 10 次 load/unload；每轮校验实体销毁、
  scheduler/component/asset 注册清空、无残留实体。
- 既有 command buffer 顺序/flush、parent/destroy、PersistentId、重复 bind 测试保留并通过。
- 验收：常规 Debug/Release 50/50，全量集成 Debug 52/52；插件循环 10 次通过；
  `hbn_min --smoke` 退出 0。

### M0-16 文档与提交（0.5 天，2026-11-24 已完成）

- `README.md` 更新为 M0 完成、`v0.0.1-m0`、快速开始与实际路径。
- `docs/11` 增加 `hbn_min`、`hbn_full`、全量 CTest 与 Release 命令。
- 新增 `CHANGELOG.md`（Keep a Changelog），记录 M0 交付、验证和已知限制。
- `docs/13` 标记 M0 完成；`docs/14` 记录 M0-16。
- 已提交并创建本地 annotated tag `v0.0.1-m0`；远端待仓库建立后推送。
- 环境限制：本机无 WSL/Docker/第二平台 SDK，Linux/macOS 仅由 CI workflow 定义，
  尚未在本地或远端实际构建；M0-16 不伪造三平台通过。

## 退出标准

1. Windows Debug/Release 构建通过，`hbn_min` 与 `hbn_full` 均可执行。
2. Linux/macOS 构建脚本可运行（本机至少完成一次交叉配置验证）。
3. 插件示例、模块禁用矩阵、命令缓冲、ID 测试全部通过。
4. 仓库无未提交的业务文件；`deps.lock.json` 可复现。
5. 无 LNK2038、无重复 entt、无平台宏泄漏。

## 风险提示

- Parcel 远端合并可能产生大量冲突：优先保留远端历史，工作区差异按目录分批提交。
- 渲染器链接会拉入 bgfx/glfw/imgui 等依赖，注意 include 路径污染。
- `anim`/`timeline` 的 `/MT` 覆盖必须在 target 创建后立即设置，否则链接期才暴露。
