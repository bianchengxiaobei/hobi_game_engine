# AGENTS.md

本仓库的实现规则。任何自动化代理或贡献者在改动代码前必须先读本文件与相关 `docs/`。

## 阅读顺序

1. `docs/01-decisions.md`：已定决策，不得擅自推翻。
2. `docs/18-preflight-checklist.md`：开工前已核实事实与待决项。
3. `docs/02-architecture.md`：分层、线程、阶段。
4. `docs/03-modules-and-plugins.md`：模块边界。
5. 当前里程碑：`docs/13-roadmap.md` + 对应子系统文档。

## 硬性规则

- 同一运行上下文只允许一个 `hbn::World`；编辑器允许「编辑 / PIE / Prefab」多个隔离 World，但系统与服务不得跨 World 访问。
- 实体增删组件、创建/销毁实体只能经 `hbn::CommandBuffer`，在 `EndFrame` 阶段 flush。
- `entt::registry` 只在主线程访问；worker 线程不得出现 entt 类型。
- 系统只通过 `World` 与 `registry.ctx()` 中的服务交互；热路径在系统初始化时缓存服务指针。
- 平台相关代码只放 `src/platform/backends/<win32|cocoa|x11>/`；公共头禁止 `HWND`、`NSView`、`GLFWwindow*`。
- 第三方依赖一律 `PRIVATE` 链接；公共头不得暴露 vcpkg/第三方头路径。
- `hbg::ecs` 的渲染组件由 `hbn::components` 别名层再导出；对外名字冻结，内部可跟随渲染器。
- 本阶段禁止改名（`AnimancerCpp` / `TimelineCpp` / `CineRig` / `hdrp-bgfx` / 命名空间均保持原样）。
- 不提交 `build*`、`out`、`Binaries*`、`.vs`、`*.pdb`、生成物到源码仓库；大文件走 LFS。

## 模块规则

- 新增模块：一个目录 + `hbn_module_add(...)` 一行 + 描述符 + 契约测试。
- 模块必须能在其他非核心模块关闭时编译与降级运行；缺失服务用空实现。
- 模块不得包含其他模块的私有头；跨模块只依赖 `include/hbn/<module>/` 的公共接口。
- 引擎构建不得产出模块 demo/test/tool 可执行文件：模块一律 `EXCLUDE_FROM_ALL` 引入，
  并在引入前关闭其选项；引擎只链接库 target。
- 动态插件只允许使用 `HbnHostApiV1` 与 POD 组件；不得跨 DLL 传递 STL 类型或 entt 类型。

## 代码风格

- C++20，MSVC `/W4 /permissive- /utf-8`，警告视为错误（引擎自有 target）。
- 依赖注入优先于全局；`const` 正确性优先；热点容器预留容量。
- 不写无意义注释；公共接口在头文件注释约束与生命周期。
- 格式化使用仓库根 `.clang-format`（M0 生成）；不要提交未格式化代码。

## 完成定义（DoD）

一个任务完成需同时满足：

1. 代码编译通过（三平台编译任务至少在 Windows 通过）。
2. 新增/修改逻辑有单元测试或契约测试；渲染改动有 golden 或截图证据。
3. 无新增警告；`ctest` 相关用例通过。
4. 不破坏模块禁用矩阵与 `hbn_min` 构建。
5. 更新对应 `docs/` 中的实现状态或接口说明。
6. 不引入未记录的新依赖；依赖变更同步 `deps.lock.json` 与 `vcpkg.json`。

## 构建与测试命令

M0 完成后应存在以下命令；在此之前以实现 `docs/14-m0-workplan.md` 为准。

```powershell
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug
.\build\win-debug\tests\integration\Debug\hbn_min.exe --smoke
.\build\win-debug\game\Debug\hobi_new_game.exe
```

全量模块链使用 `docs/11` 8.2 节的 root 参数与 `build/full-debug`；CI 使用
`.github/workflows/ci.yml`。

日常按改动分层测试，不要每次跑完整 GPU smoke：

```powershell
.\tools\run-tests.ps1 -Mode auto       # 按 git 改动选择 quick/anim/render
.\tools\run-tests.ps1 -Mode quick      # win 标准链 77 个，渲染无关改动
.\tools\run-tests.ps1 -Mode anim       # 标准链 + animation/animator/animated golden
.\tools\run-tests.ps1 -Mode render     # 标准链 + full render/scene/asset
.\tools\run-tests.ps1 -Mode full       # 提交前/每日：标准链 + full 118
.\tools\run-tests.ps1 -Mode auto -DryRun
```

`-Config Debug` 切换 Debug，`-SkipBuild` 只跑已构建测试。`auto` 在仅文档改动时不跑
测试；渲染/组件改动至少跑 `render`。完整 `full` 留给提交前、每日或 CI。

## 提交约定

- 一个提交只做一件事；消息格式：`<scope>: <what>`，例如 `world: add command buffer flush`。
- 不提交密钥、账号、绝对路径、机器特定配置。
- 大范围重构与文档决策分开提交。
