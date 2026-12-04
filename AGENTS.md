# AGENTS.md

本仓库的实现规则。任何自动化代理或贡献者在改动代码前必须先读本文件与相关 `docs/`。

## 阅读顺序

1. `docs/01-decisions.md`：已定决策，不得擅自推翻。
2. `docs/18-preflight-checklist.md`：开工前已核实事实与待决项。
3. `docs/02-architecture.md`：分层、线程、阶段。
4. `docs/03-modules-and-plugins.md`：模块边界。
5. 当前里程碑：`docs/13-roadmap.md` + 对应子系统文档。
6. 资产管线（导入设置/变体/材质源/LOD）：`docs/44-asset-pipeline.md`（D050/D051）。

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

**多 AI 并行时不要直接用下面的共享目录命令**；用 `-Agent <name> -Ninja`，见文末
「多 AI 并行开发（同一工作区）」。`anim/camera/timeline/audio/ai/world` 走 CPU lane，
不配置/构建 renderer，适合在 `E:/Learn/ecs-graphics` 被其他 agent 改动时使用。

日常开发只跑当前改动相关组，不要每个功能都跑 `full`，也不要每次都同时跑
Debug/Release 两套矩阵：

```powershell
.\tools\run-tests.ps1 -Mode auto       # 按 git 改动选 quick/anim/camera/timeline/vfx/audio/data/render/ui/editor/cli/video/sandbox/world/ai/input
.\tools\run-tests.ps1 -Mode quick      # 标准链 170 个；与动画/相机/Timeline/渲染无关的改动
.\tools\run-tests.ps1 -Mode anim       # 只构建并跑 animation/animator/anim_retarget/anim_compress 64 个
.\tools\run-tests.ps1 -Mode camera     # 只构建并跑 camera 8 个（full/CineRig）
.\tools\run-tests.ps1 -Mode timeline   # 只构建并跑 timeline 15 个（full/TimelineCpp）
.\tools\run-tests.ps1 -Mode vfx        # 只构建并跑 hbn.vfx.*（hbn_vfx_tests）
.\tools\run-tests.ps1 -Mode audio      # 只构建并跑 audio 16 个（full/OpenAL）
.\tools\run-tests.ps1 -Mode data       # 只构建并跑 asset/scene 62 个（含语言包挂载/扫描/安装）
.\tools\run-tests.ps1 -Mode asset      # data 的资产别名（AIP-130）
.\tools\run-tests.ps1 -Mode render     # render/scene/asset/UI + video surface smoke（含 GPU smoke）
.\tools\run-tests.ps1 -Mode veg        # 只构建 hbn_vegetation_tests/hbn_vegetation_render_smoke，跑 hbn.vegetation.* 与 hbn.render.vegetation.*
.\tools\run-tests.ps1 -Mode ui         # 只构建 hbn_ui_tests/hbn_ui_smoke，跑 hbn.ui.* 16 个
.\tools\run-tests.ps1 -Mode input      # CPU lane；构建 input 单测/集成和 CLI input 独立测试
.\tools\run-tests.ps1 -Mode debugtools -Agent <name> -Ninja  # CPU lane；capture/marker/CVar/Console/Profiler/min 19 个
.\tools\run-tests.ps1 -Mode editor     # 构建 editor 测试组与 hobi_editor，跑 hbn.editor.*
.\tools\run-tests.ps1 -Mode l10n       # CPU lane；构建 hbn_l10n_tests/hbn_editor_l10n_tests/hbn_asset_language_pack_tests/hbn_lang_pack_tests/hbn_app_tests，跑文本/序列化/设置/本地化项目/语言包安装/构建与 metadata/文案覆盖/切换编排测试
.\tools\run-tests.ps1 -Mode cli        # 构建 hobi_cli/hobi_new_game/编辑器测试/CLI checker（session 存在时含 session），跑 CLI demo、audit/doctor、game scene-runtime、command service、project config 与 session
.\tools\run-tests.ps1 -Mode video      # 只构建 hbn_video_tests；需 HBN_ENABLE_VIDEO=ON 的 build 目录
.\tools\run-tests.ps1 -Mode sandbox    # CPU lane；构建 hbn_platform_tests/hbn_plugin_tests/hbn_plugin_host，跑平台/插件 95 个
.\tools\run-tests.ps1 -Mode world      # CPU lane；构建 terrain/vegetation/water/streaming 单测，不构建 renderer
.\tools\run-tests.ps1 -Mode ai         # 构建 nav/ai 单测、nav_bake、ai_nav_bench；需 NAV/AI=ON
.\tools\run-tests.ps1 -Mode full       # full 277 个；跨模块/CMake/每日/CI
.\tools\run-tests.ps1 -Mode anim -Filter "animator loops a clip sequence"
.\tools\run-tests.ps1 -Mode auto -DryRun
py -3 tools\gen_csharp.py --check  # 验证 C# 组件生成物未过期
py -3 tools\check_l10n_coverage.py  # 验证编辑器 tr()/trId() 静态文案均有 zh-Hans 文案
.\tools\release.ps1 -BuildDir build\win-release -Version 0.9.0  # M11 发布演练
```

发布构建必须保留 `HBN_MSVC_DEBUG_INFO=ON`（默认）并收集同版本 PDB；完整步骤见
`docs/19-release-rehearsal.md`。

编辑器改动（`editor/`、`src/editor`、`include/hbn/editor`、`tests/unit/editor`）只跑
`-Mode editor`，不跑 render_smoke 或全量渲染测试。CLI/session 改动（`tools/hobi_cli`、`tools/hobi.ps1`、
`tests/integration/cli_smoke.cmake`、`tests/integration/cli_audit_doctor.cmake`、
`tests/integration/cli_demo_setup.cmake`、`tests/integration/cli_screenshot_check.cpp`、
`tests/integration/game_scene_runtime.cmake`、
`src/session`、`include/hbn/session`、`tests/unit/session`、`game/`）跑
`-Mode cli`，不跑 render_smoke。
`anim`/`camera`/`timeline`/`data`/`render`/`ui`/`editor`/`l10n`/`cli`/`video`/`sandbox`/`world`/`ai`/`input` 只构建各自 target，不再先跑一遍标准链再跑 full；`full`
直接跑 full 目录，避免重复。`-Filter` 覆盖 `-R`，用于只跑单个测试。`-Config`
默认 Release，开发迭代选一套配置即可；Debug/Release 矩阵由 CI/每日任务覆盖。
`full` 只在跨模块改动、CMake/依赖变更、每日任务或发布前使用；提交前一般跑
相关组即可。

未改动渲染模块（`src/render`/`include/hbn/render`、scene render sync、
camera → render 接线、render golden/GPU smoke 等）时，不跑 `render_smoke`、
`-Mode render` 或 render-smoke 全量测试；音频、动画、Timeline、资产逻辑等按
对应 mode 验证即可（用户约定，2026-11-27）。

**UI-only 改动**（`src/ui`、`include/hbn/ui`、`tests/unit/ui`、
`tests/integration/ui_smoke.cpp`、`ui_pixel.png`、`ui_renderer.*`、`tests/golden/hbn_ui_smoke_d3d11.png`、`tests/golden/hbn_ui_effects_d3d11.png`）只跑
`-Mode ui`，即 `hbn_ui_tests` + `hbn_ui_smoke` 的 `hbn.ui.*`（16 个）；
**不要跑 `-Mode render` 或 `render_smoke`**（用户约定，2026-11-27）。
`-Mode auto` 会将纯 UI 改动识别为 `ui`。

**Video-only 改动**（`src/video`、`include/hbn/video`、
`include/hbn/scene/video_components.hpp`、`tests/unit/video`、
`tests/fixtures/video`）只跑 `-Mode video -Agent <name>`；agent 模式使用
`agent-video` preset（已带 `HBN_ENABLE_VIDEO=ON`），不要给 `build/win-*` 加 `-D`。
V1 不涉及渲染链，不跑 `render_smoke`。

**AI/nav 改动**（`src/ai`、`src/nav`、`include/hbn/ai`、`include/hbn/nav`、
`include/hbn/scene/ai_components.hpp`、`tools/nav_bake`、`tests/unit/{ai,nav}`、
`tests/integration/packager_ai_assets.cmake`）只跑 `-Mode ai -Agent <name>`；
`agent-ai` preset 已带 `HBN_ENABLE_NAV=ON HBN_ENABLE_AI=ON HBN_BUILD_NAV_BAKE=ON`。

## 多 AI 并行开发（同一工作区）

同一 checkout 有多个 AI 改不同模块时，禁止共用 `build/win-*`、`build/render-smoke`、
`build/full-debug`。每个 AI 用唯一 `-Agent` 名字（不同会话不要复用）；也可以在
shell 里设置 `$env:HBN_AGENT=<name>` 后省略 `-Agent`。`run-tests.ps1` 会创建
`build/agents/<agent>/<lane>`（VS）或 `build/agents/<agent>/ninja-<lane>`（Ninja），
并通过 `agent-*` preset 固定 lane 选项，不再向共享 cache 传 `-D`。

```powershell
# 每个 AI 会话开始先设唯一名字，之后省略 -Agent
$env:HBN_AGENT = "alice"
.\tools\run-tests.ps1 -Mode camera -Ninja                   # CPU lane，不构建 renderer
.\tools\run-tests.ps1 -Mode vfx -Ninja                      # renderer lane
.\tools\run-tests.ps1 -Mode world -Ninja                    # CPU lane，streaming ON，不构建 renderer
.\tools\run-tests.ps1 -Mode ai -Ninja                       # CPU lane
.\tools\run-tests.ps1 -Mode auto -Scope src/camera,include/hbn/camera
```

等价写法：`.\tools\run-tests.ps1 -Agent alice -Mode camera -Ninja`。`-Agent` 名字
不同会话不要复用；`-Ninja` 使用 sccache，建议作为默认。在 CodeMaker/opencode
会话里，未指定 `-Agent` 且未设置 `HBN_AGENT` 时会自动使用 `opencode-<OPENCODE_PID>`，
所以 agent 直接调用现有命令也会落进自己的 build 目录。

- lane 分组：`anim/camera/timeline/audio/l10n/sandbox/input/debugtools` -> `cpu`（不配置/构建 renderer）；
  `world` -> `world`（CPU，streaming ON，不构建 renderer）；`ai` -> `ai`（不配置/构建
  renderer）；`quick/data/render/veg/ui/editor/vfx` -> `base`；`video` -> `video`；
  `full` -> `full`。`quick` 仍构建标准链全部 target（目录已隔离），`full` 构建 `all`；
  其余 lane 只构建各自 target 列表。
- CPU lane（含 `world`）不依赖 `ecs-graphics`/`hdrp-bgfx`，在外部渲染器仓库被其他 agent
  改动时仍可构建；改渲染/VFX/UI/editor/data/quick 时才需要 `base`/`video`/`full` lane。
  渲染器 lane 使用共享的 `E:/Learn/ecs-graphics`；如果另一个 agent 正在改该仓库，
  先等它可编译或改用 CPU lane，不要在 agent 目录里改外部渲染器。
- `agent-*` preset 使用共享 `build/vcpkg_installed`（`VCPKG_MANIFEST_INSTALL=OFF`），
  首次缺失时从 `build/render-smoke/vcpkg_installed` 播种；不要在 agent 目录里再跑
  `vcpkg install`，否则会卡在 `E:\Dev\vcpkg\buildtrees\vcpkg-running.lock`。
  `vcpkg.json`/`deps.lock.json` 变更时由构建基建负责人更新共享树，agent 只消费。
- `-Ninja` 会初始化 VS 环境并启用 sccache（`build/_sccache`）。VS generator 不支持
  compiler launcher，所以默认 VS lane 不使用 sccache；需要缓存时加 `-Ninja`。
  Ninja lane 切换 `-Config` 需要加 `-Reconfigure`（同一目录按 build type 复用）。
- `-Ninja` + sccache 的 MSVC depfile 可能为空；`E:/Learn/ecs-graphics` 头文件更新后，
  base lane 必须强制重编 `src/render`（touch 或 clean），否则旧 vtable/ABI 会在
  render teardown 中崩溃。不要只重链接 smoke target。
- 不要用 `-Agent` 或 `-BuildDir` 指向 `build/win-*`/`render-smoke`/`full-debug`；
  `Assert-LaneCache` 会在 lane 标志不符时直接报错并提示换目录。旧 agent 目录
  （例如 CPU split 前的 `ai`/`base`）标志不匹配时，用 `-Reset` 重建当前 lane，或换名。
- 旧 agent 如果仍调用 `tools/run-tests.ps1`，无需改命令，会自动使用
  `opencode-<PID>`/`HBN_AGENT`；仍直接跑 `cmake --preset win-*` 的会话必须改为
  `run-tests.ps1 -Agent`，否则继续共享目录。
- 同一工作区下 A 的 build 仍会看到 B 的未提交改动，共享 `core/scene/asset` 头时
  尤其明显；每个 feature 完成后尽快按 scope 提交，GPU 测试不要跨 agent 并发跑。
- `win-debug`/`win-release`/`ci` 保留给人与 CI；agent 模式不会修改它们。

## 提交约定

- 一个提交只做一件事；消息格式：`<scope>: <what>`，例如 `world: add command buffer flush`。
- 不提交密钥、账号、绝对路径、机器特定配置。
- 大范围重构与文档决策分开提交。
