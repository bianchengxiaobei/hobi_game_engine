# 11 平台、构建与依赖

## 1. 平台抽象层（PAL）

```cpp
namespace hbn::platform {

class IWindow;        // create/destroy/poll/resize/nativeHandle/dpi
class IFileSystem;    // 读写/原子替换/删除/枚举/监视（监视后置）
class IDynamicLibrary;
class IClipboard;
class IDialog;        // 打开/保存/消息框（后置）
class IIme;           // 文本输入（beta 先接 insys pending_text）
class IPower;         // 电源/焦点（后置）
class IProcess;       // 启动外部进程（打包/编译脚本）
class IChildProcess;  // V3 子进程 supervisor：Job Object、继承/命名管道、受限 token、AppContainer
class ISharedMemory;  // V3 命名共享内存：只读 DACL、子进程 snapshot

struct PlatformServices {
    IWindow* window;
    IFileSystem* files;
    IDynamicLibrary* libraries;
    IClipboard* clipboard;
    IProcess* process;
};

}
```

规则：

- 公共头不出现 `HWND`、`NSView`、`Window`(X11)、`GLFWwindow*`。
- 平台宏 `_WIN32 / __APPLE__ / __linux__` 只允许出现在 `src/platform/backends/`。
- 渲染器需要的原生窗口句柄以 `void*` 传递。
- `hbg::Window` 的 `glfwWindow()` 访问器作为补丁记录在 `patches/`。

## 2. 目录约定

```
include/hbn/platform/          接口
src/platform/                  与平台无关实现
src/platform/backends/win32/   HWND、dll、进程
src/platform/backends/cocoa/   NSView、dylib（编译桩）
src/platform/backends/x11/     X11 Window、so（编译桩）
```

已落地：`hbn_platform` 提供 GLFW `IWindow`（内部 `glfwWindow()`）、跨平台文件系统、
Win32 动态库/进程/剪贴板；headless 配置不创建窗口。M1 按 D003 与 `hbg::Window`/insys 收敛。
V3 sandbox spike 另提供 Win32 `IChildProcess`（Job Object、挂起启动、匿名/命名管道、
显式 DACL + package SID、受限低完整性 token、AppContainer profile、超时/终止）和
`ISharedMemory`（命名映射；input 只读、result 可写 DACL + low mandatory label）；
AppContainer 网络 capability 只接受平台白名单枚举并通过 `DeriveCapabilitySidsFromName`
注入 profile/token。sandbox 仍需显式启用，不是默认安全边界。Windows 链接
`userenv`（AppContainer profile API）和 `OneCoreUAP`（capability SID 派生）。

## 3. 依赖管理

- `vcpkg.json`（manifest 模式）+ `vcpkg-configuration.json`（baseline）。
- 本地 vcpkg：`E:\Dev\vcpkg`（已存在）。
- triplets：`x64-windows`、`x64-windows-static-md`（可选）、`x64-linux`、`arm64-osx`。
- 二进制缓存：CI 使用 vcpkg binary cache；本地可选 `VCPKG_BINARY_SOURCES`。

首批包：

```json
{
  "dependencies": [
    "entt", "glm", "flatbuffers", "glfw3",
    "rmlui", "sol2",
    "openal-soft", "tracy", "spdlog", "tlsf",
    "doctest", "catch2"
  ]
}
```

实际解析（2026-11-23，baseline `3cd21e48`，x64-windows）：

- entt 3.16.0、glm 1.0.3、flatbuffers 25.12.19、glfw3 3.4#1（override）、
  rmlui 6.3[freetype]、sol2 3.5.0、openal-soft 1.25.2、tracy 0.14.1、
  spdlog 1.17.0、tlsf 2020-03-29、doctest 2.5.3、catch2 3.16.0。
- `hbn_world` 公共头按设计暴露 `entt::registry`/`entt::entity`，因此 `EnTT::EnTT`
  作为 PUBLIC 头依赖传播；运行时不产生额外链接库。
- 安装目录 `build/win-debug/vcpkg_installed`（已 gitignore）。

说明：

- **imgui 不进 vcpkg**：固定使用 vendored `third_party/imgui`（`v1.92.8-docking`，
  commit `b61e563`），渲染器与编辑器共用；`HBG_IMGUI_DIR` 指向它。两份 ImGui 不能共存。
- 渲染器与 Parcel 自带的 FetchContent 依赖（bgfx、glfw、cgltf、draco、basisu、lz4、zstd 等）
  通过 `FETCHCONTENT_BASE_DIR` 统一缓存，不重复下载。
- `ImGuizmo`（MIT）vendored。
- `kcp`、`stb_vorbis`、`dr_wav`、VFX 快照 vendored 到 `third_party/`。
- 禁止在源码中硬编码本机绝对路径；全部经 CMake cache 变量。
- 现状：首批 12 个依赖已通过 `cmake --preset win-debug` 安装；`glfw3` 固定 3.4#1，
  与渲染器共用单一 target。

## 4. CRT 与编译选项

- 全工程 `CMAKE_MSVC_RUNTIME_LIBRARY = MultiThreaded$<$<CONFIG:Debug>:Debug>DLL`（`/MD`）。
- 覆盖子模块强制项：
  - AnimancerCpp：`CMakeLists.txt` 内 `set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded...")`；
  - TimelineCpp：同样强制 `/MT`。
  - 父工程在 `add_subdirectory` 后对 `anim`、`timeline` 相关 target 设置
    `MSVC_RUNTIME_LIBRARY` 属性为 `/MD`。
- 引擎自有 target：`/W4 /permissive- /utf-8 /Zc:__cplusplus`，警告即错误。
- 第三方 target：不启用 `/WX`，减少噪音。
- 异常/RTTI：引擎开；`parcel_core`/`parcel_runtime` 保持 `PARCEL_HAS_RTTI=0`、
  `PARCEL_HAS_EXCEPTIONS=0` 的公开定义，调用方不得跨边界抛异常。

## 5. CMake 结构

```
CMakeLists.txt               # project + options + add_subdirectory(src)
cmake/Modules.cmake          # hbn_module_add、modules.gen.cpp
cmake/Dependencies.cmake     # vcpkg toolchain、third_party、deps.lock
cmake/Platform.cmake         # HBN_PLATFORM_*、backend 源文件
cmake/Crt.cmake              # /MD、anim/timeline 覆盖
cmake/VerifyModules.cmake    # 模块清单契约测试
CMakePresets.json            # win-debug/win-release/linux-debug/macos-debug/ci
```

开关：

```
HBN_ENABLE_EDITOR=ON|OFF
HBN_ENABLE_AUDIO=ON|OFF
HBN_ENABLE_UI=ON|OFF
HBN_ENABLE_SCRIPT_CSHARP=ON|OFF
HBN_ENABLE_VFX=OFF
HBN_ENABLE_VEGETATION=ON|OFF
HBN_ENABLE_WATER=ON|OFF
HBN_ENABLE_VIDEO=OFF
HBN_USE_LOCAL_DEPS=ON|OFF
HBN_DEPS=<semicolon-separated lock keys>
HBN_DEPS_LOCK=<path to deps.lock.json>
HBN_ECS_ROOT / HBN_PARCEL_ROOT / HBN_INPUT_ROOT / HBN_ANIM_ROOT / HBN_CAMERA_ROOT / HBN_TIMELINE_ROOT
```

渲染器相关开关（子模块）：

```
HBG_BUILD_TESTS=OFF
HBG_BUILD_SHADER_TOOLS=OFF        # shaderc 可使用现成可执行文件
HBG_BUILD_SHADERS=OFF             # 复用 renderer/shaders/build 产物
HBG_SHADERC=<path to shaderc.exe>
HBG_GLFW_DIR=<vendored glfw 3.4>
HBG_IMGUI_DIR=<repo>/third_party/imgui
```

模块库模式（见 `docs/18` 第 6 节）：引擎以 `add_subdirectory(... EXCLUDE_FROM_ALL)`
引入模块，并在引入前把各模块的 test/demo/tool 选项设为 OFF，只构建库 target。

## 6. 模块构建陷阱

| 陷阱 | 现象 | 处理 |
|---|---|---|
| `PARCEL_HBG_ROOT` 回退 | 未设置时 Parcel 自动指向 `E:/Learn/hdrp-bgfx` 并启用 `parcel_hbg`；该适配器与 fork API 不兼容，编译失败 | 禁用适配器（M0-01 加 `PARCEL_BUILD_HBG=OFF`）；不要把 root 指向 fork |
| Parcel 子目录 | 只加 `Parcel/cpp` 时缺 `lz4.h`/zstd/FlatBuffers | 从 Parcel 根目录 `add_subdirectory`，引入 `third_party` |
| GLFW 双份 | 渲染器与 insys 各自引入 | 已在 renderer/insys 加 `if(NOT TARGET glfw)` 守卫；固定一份 GLFW 3.4 |
| ImGui 双份 | 渲染器自带非 docking；旧本地目录是 1.89 | 统一用 vendored `v1.92.8-docking`，`HBG_IMGUI_DIR` 指向 `third_party/imgui` |
| 模块可执行文件被构建 | 模块默认构建 demo/test/tool | 引擎设选项 OFF + `EXCLUDE_FROM_ALL`；见 `docs/18` 第 6 节 |
| CRT | anim/timeline 强制 `/MT(d)` | 父工程覆盖 `MSVC_RUNTIME_LIBRARY` 为 `/MD` |
| Parcel RTTI/异常 | `parcel_runtime` 公开 `PARCEL_HAS_RTTI=0`、`PARCEL_HAS_EXCEPTIONS=0` | 不跨边界抛异常；引擎侧 `Result` |
| shaderc | 无编译器时 shader 构建失败 | 复用现有 shaderc 或 `HBG_BUILD_SHADERS=OFF` |
| 第二份 EntT | Parcel 与 ecs-graphics 各自引入 | 统一 `PARCEL_ENTT_ROOT=E:/Learn/entt`（3.13），禁止 add_subdirectory 两次 |

## 7. 依赖锁定

仓库根目录的 `deps.lock.json` 是唯一版本来源。当前已确认的远端：

| 模块 | 远端 | 分支 | 锁定 commit |
|---|---|---|---|
| ecs_graphics | `ecs_bgfx_render.git` | main | `ca3f9c2` |
| parcel | `resource_manager.git` | main | `b066cfc` |
| input | `input_system.git` | main | `ed714d8` |
| anim | `hobi_animator` | main | `0b33e8e` |
| camera | `cine_camera` | main | `0a642ab` |
| timeline | `hobo_timeline.git` | main | `92a68e2` |
| renderer_upstream | `render_bgfx.git` | master | `be1ed57`（仅参考，不构建） |

规则：

- 开发：`HBN_USE_LOCAL_DEPS=ON`，使用 `HBN_*_ROOT`（本地目录名与远端仓库名不一致，见 `docs/12`）。
- CI：`OFF`，按 lock 拉取；SHA 变更必须单独提交。
- `HBN_DEPS` 选择要解析的 lock key（默认全部）；`HBN_DEPS_LOCK` 可替换 lock 文件。
- 本地模式根未设置时跳过；设置后校验目录与 commit，并把 `HBN_DEP_<NAME>_SOURCE_DIR`
  与对应 `HBN_*_ROOT` 指向该目录。
- CI 模式校验 url/commit 后执行 `FetchContent_Populate`（不 add_subdirectory），
  commit 作为 `GIT_TAG`；结果同样写入 `HBN_DEP_<NAME>_SOURCE_DIR` 与 `HBN_*_ROOT`。
- 任一选中模块 `commit` 为空时，配置期失败（禁止 `null`）。
  timeline 已于 2026-11-23 首次推送并锁定（`92a68e2`）。
- 不把模块源码复制进本仓库（除 `third_party/` 明确 vendored 项）。
- 本地 commit 与远端不一致时，CI 以 lock 为准；开发者推送后更新 lock。

示例：

```powershell
cmake --preset win-debug -DHBN_DEPS=timeline -DHBN_TIMELINE_ROOT=E:/Learn/TimelineCpp
cmake --preset win-debug -DHBN_USE_LOCAL_DEPS=OFF -DHBN_DEPS=timeline
```

`ci` preset 固定 `HBN_USE_LOCAL_DEPS=OFF`。

### 7.1 渲染器子依赖

`HBN_ECS_ROOT` 非空时，`cmake/EcsGraphics.cmake` 以 `EXCLUDE_FROM_ALL` 引入
`hbg_app`/`ecs_core`/`ecs_gpu`/`ecs_deform`。宿主 EnTT target 通过空 shim 复用，不重复拉取 EnTT；
renderer/ecs 的 test、shader tool、IDL 生成默认关闭。

hbg 自己的 bgfx/cgltf/MikkTSpace/nlohmann_json 依赖默认走 FetchContent。离线开发可指向
已有 checkout：

```powershell
cmake --preset win-debug `
  -DHBN_ECS_ROOT=<ecs-graphics> `
  -DHBG_BGFX_CMAKE_DIR=<bgfx.cmake> `
  -DHBG_BGFX_SOURCE_DIR=<bgfx> `
  -DHBG_CGLTF_DIR=<cgltf> `
  -DHBG_MIKKTSPACE_DIR=<MikkTSpace> `
  -DHBG_NLOHMANN_JSON_DIR=<nlohmann_json>
ctest --test-dir build/win-debug -C Debug -R hbn.render
```

`hbn.render.smoke_d3d11`/`hbn.render.smoke_vulkan` 正向渲染一个 ECS cube，相机/灯光
经 ECS 同步并校验 GPU 实例提交、渲染能力、PNG 截图与 golden 逐字节匹配；
`hbn.render.reference_d3d11`/`hbn.render.reference_vulkan` 复现 `ecs-graphics`
3-cube lit reference 场景并逐字节匹配原工具截图；无窗口/GPU 时返回 77，CTest 记为
skipped。`hbn.render.bench_static_*` 在 Release 跑 1M 实体/100k 可见、Debug 跑
200k/100k，场景/相机/灯对齐 `ecs_render_smoke --ecs-bench`，校验剔除与中位帧预算
（Release 16.6ms、Debug 40ms，含宿主余量）。

### 7.2 兄弟模块

`cmake/SiblingModules.cmake` 在对应 `HBN_*_ROOT` 非空时以 `EXCLUDE_FROM_ALL` 引入：

| 模块 | 本地路径示例 | 链接目标 |
|---|---|---|
| Parcel | `E:/Learn/Parcel` | `parcel_core/serialize/scene/assets/runtime` |
| insys | `E:/Learn/InputSystem/CppInputSystem` | `insys`、`insys_backend_glfw`、`insys_ui_rmlui` |
| anim | `E:/Learn/AnimancerPro/AnimancerCpp` | `anim`（Timeline 内嵌） |
| timeline | `E:/Learn/TimelineCpp` | `timeline` |
| cinerig | `E:/Learn/com.unity.cinemachine/CineRig` | `cinerig` |

- 全部模块的 test/demo/tool 关闭；Parcel 的 `parcel_entt` 与 `parcel_hbg` 显式禁用；
  AnimancerCpp 的 EnTT adapter 关闭；EnTT 只保留宿主副本。
- `hbn_fix_module_runtime_libraries()` 在游戏链接前把 anim/timeline 的 `/MT` 覆盖为 `/MD`。
- `hbn_full` 汇总渲染与兄弟模块；`game/` 的 `hobi_new_game` 使用 `hbn_app::FrameLoop`，
  `--headless --frames=N` 为无窗口空场景循环，`--window` 创建窗口并挂接 insys 输入，
  `--realtime` 按固定 60 FPS 节流。1 小时稳定性用
  `tools/soak.ps1 -Frames 216000 -SampleSeconds 60`。
- 常规 `win-debug`/`win-release` 不设置 root，仍只跑引擎测试；传入全部 root 后再跑
  `ctest --test-dir build/full-debug -C Debug`（含 `hbn.integration.game_loop`）。

```powershell
cmake --preset win-debug `
  -DHBN_PARCEL_ROOT=E:/Learn/Parcel `
  -DHBN_INPUT_ROOT=E:/Learn/InputSystem/CppInputSystem `
  -DHBN_ANIM_ROOT=E:/Learn/AnimancerPro/AnimancerCpp `
  -DHBN_CAMERA_ROOT=E:/Learn/com.unity.cinemachine/CineRig `
  -DHBN_TIMELINE_ROOT=E:/Learn/TimelineCpp
```

`HBN_TIMELINE_ROOT` 需要同时设置 `HBN_ANIM_ROOT`；缺少 anim root 时 timeline 会跳过。

## 8. 三平台构建

| 平台 | 后端 | 预设 | 验证级别 |
|---|---|---|---|
| Windows | D3D11 + Vulkan | `win-debug` / `win-release` | 运行 + golden + 性能 |
| Linux | Vulkan | `linux-debug` | 编译 + headless ctest |
| macOS | Metal（预留） | `macos-debug` | 编译 + headless ctest |

### 8.1 Windows 最小构建（hbn_min）

```powershell
$env:VCPKG_ROOT = "E:/Dev/vcpkg"
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug
.\build\win-debug\tests\integration\Debug\hbn_min.exe --smoke
```

Release 将 preset 改为 `win-release`，可执行文件在 `...\Release\`。`ctest` 会同时运行
`hbn.integration.min_smoke`、单元/契约测试与插件 10 轮生命周期测试。

### 8.2 Windows 全量模块构建（hbn_full）

```powershell
cmake --preset win-debug -B build/full-debug `
  -DHBN_ECS_ROOT=E:/Learn/ecs-graphics `
  -DHBN_PARCEL_ROOT=E:/Learn/Parcel `
  -DHBN_INPUT_ROOT=E:/Learn/InputSystem/CppInputSystem `
  -DHBN_ANIM_ROOT=E:/Learn/AnimancerPro/AnimancerCpp `
  -DHBN_CAMERA_ROOT=E:/Learn/com.unity.cinemachine/CineRig `
  -DHBN_TIMELINE_ROOT=E:/Learn/TimelineCpp
cmake --build "build/full-debug" --config Debug --target hobi_new_game
ctest --test-dir "build/full-debug" -C Debug
.\build\full-debug\game\Debug\hobi_new_game.exe --headless --frames=3
```

hbg 的 bgfx/cgltf/MikkTSpace/nlohmann_json 默认 FetchContent；离线时按 7.1 节传入缓存路径。
`HBN_TIMELINE_ROOT` 必须同时设置 `HBN_ANIM_ROOT`。全量用例 141 个；常规
`win-debug`/`win-release` 89 个（`hbn.input.smoke` 与 `hbn.integration.app_window`
在无 insys/窗口时 skipped；skin/morph/cookie/culling/layer/animator 渲染测试只进入全量链）。
`hbn_animation` 在无 `anim` target 时编译 stub；`hbn.animator.*` 单测仍构建，
`hbn.render.animated_d3d11`、`hbn.render.animated_morph_d3d11` 与
`hbn.render.animated_sparse_d3d11` 仅在存在 `anim` target 时注册。

- headless 模式：`--headless --smoke`，不创建窗口，跑 ECS/资产/脚本冒烟。
- shader：Windows 产 dxbc + spirv；Linux 用 spirv；macOS 后置产 metal。
- Python 3 用于 shader/IDL 生成；缺失时允许使用已提交生成物。

### 8.3 多 AI / 多 lane 隔离构建

同一 checkout 并行开发时，用 `-Agent` 固定每人的 build 目录和 lane 选项：

```powershell
.\tools\run-tests.ps1 -Agent alice -Mode camera
.\tools\run-tests.ps1 -Agent alice -Mode camera -Ninja
```

- `agent-cpu` / `agent-base` / `agent-ai` / `agent-video` / `agent-full` preset 写入
  `build/agents/$env{HBN_AGENT}/<lane>`；`run-tests.ps1` 设置 `HBN_AGENT`，只在目录
  未配置时执行 `cmake --preset`，不会改写共享 cache。CodeMaker/opencode 会话未显式
  指定 `-Agent` 时会自动使用 `opencode-<OPENCODE_PID>`，不同会话目录互不相同。
- `anim/camera/timeline/audio/ai/physics` 走 CPU lane，不传 renderer roots，使用
  `hbn_render` stub；改渲染/VFX/UI/editor/data/quick 时才需要
  `base`/`video`/`full` lane。这样外部 `ecs-graphics` 被其他 agent 改动时，CPU lane
  仍可独立构建；渲染器 lane 需要等该仓库可编译，或使用独立的 `HBN_ECS_ROOT`。
- 共享 `build/vcpkg_installed`，`VCPKG_MANIFEST_INSTALL=OFF`，避免每个目录重新
  `vcpkg install` 和全局 `vcpkg-running.lock` 等待；缺失时从
  `build/render-smoke/vcpkg_installed` 播种。`vcpkg.json`/`deps.lock.json` 变更时
  由构建基建负责人更新该共享树，agent 目录不单独安装。
- `-Ninja` 使用 `VsDevCmd.bat` 初始化 MSVC 环境并启用 sccache（`build/_sccache`）；
  VS generator 不支持 `CMAKE_*_COMPILER_LAUNCHER`，所以只有 Ninja lane 命中缓存。
  Windows 可用 `winget install Mozilla.sccache` 安装；`run-tests.ps1` 会自动定位
  WinGet 包里的 `sccache.exe`，也可把 `sccache` 放到 `PATH`。
- `-Agent` 模式下 `-Mode auto` 需配合 `-Scope <path,path>`；否则整棵工作区的未提交
  改动都会参与选择。跨 lane 仍回落 `full`。
- 旧 agent 仍调用 `run-tests.ps1` 时无需改命令，会自动使用 `opencode-<PID>`/
  `HBN_AGENT`；仍直接跑 `cmake --preset win-*` 的会话必须改用 `-Agent`。旧 lane
  目录标志不匹配时用 `-Reset` 重建当前 lane，或换一个 agent 名字。
- 每个 build 目录有 named mutex，避免同一 agent 的并发 build；不同 agent 目录互不
  阻塞。GPU 测试仍需人工/外层互斥。

## 9. CI 任务

`.github/workflows/ci.yml` 使用 vcpkg baseline `3cd21e48`：

| Job | 触发 | 内容 |
|---|---|---|
| `rules` | push / PR | `check_layering.py`、`check_modules.py`、工具 unittest |
| `windows-full` | push / PR | `ci` preset fetch 全部模块，构建 + 全量 ctest |
| `linux-headless` | push / PR | `linux-debug`，`hbn_min` + headless ctest |
| `macos-headless` | push / PR | `macos-debug`，`hbn_min` + arm64 headless ctest |
| golden | 每日/手动 | D3D11/Vulkan 冒烟与 ecs-graphics reference 已接入；每日 runner 后置 |
| perf | 每日/全量 | 1M 基准、帧预算 |
| fuzz | 每周 | Parcel 格式 fuzz（后置） |

Linux/macOS CI 不设置 `HBN_*_ROOT`，只构建引擎自有模块与 `hbn_min`；完整外部模块链接由
Windows `ci` 与本地全量构建覆盖。Windows `ci` 在 configure 后执行
`check_modules.py --manifest build/ci/generated/hbn_modules/modules.json`。

规则检查：

```powershell
python tools/check_layering.py
python tools/check_modules.py
python tools/check_modules.py --manifest build/win-debug/generated/hbn_modules/modules.json
python -m unittest discover -s tools/tests -v
```

## 10. Git LFS

`.gitattributes` 至少覆盖：

```
*.png filter=lfs diff=lfs merge=lfs -text
*.jpg filter=lfs diff=lfs merge=lfs -text
*.exr filter=lfs diff=lfs merge=lfs -text
*.ab  filter=lfs diff=lfs merge=lfs -text
*.glb filter=lfs diff=lfs merge=lfs -text
*.vfxb filter=lfs diff=lfs merge=lfs -text
*.dll filter=lfs diff=lfs merge=lfs -text
```

shader 源码进 Git；`shaders/build` 生成物进 LFS 或作为 CI 产物。大视频/音频不进 Git。

## 11. 质量工具

- `.clang-format`（M0 生成，基于 LLVM 风格，120 列）。
- `.editorconfig`（UTF-8、LF、4 空格）。
- `clang-tidy` 可选，先跑 `bugprone-*` 与 `performance-*`。
- Windows ASan（`/fsanitize=address`）用于单元测试；Linux/macOS ASan/UBSan。
- 依赖边界检查脚本 `tools/check_layering.py`；模块清单检查 `tools/check_modules.py`。

## 12. 诊断产物

- 日志：`%LOCALAPPDATA%/hobi_new/logs/hobi_new.log`，rotating 5 MiB × 5；
  `hbn_diagnostics::DiagnosticsConfig.logDirectory` 可覆盖。
- 崩溃：Windows unhandled exception 生成
  `%LOCALAPPDATA%/hobi_new/crashes/hbn_<reason>_<timestamp>_<pid>.dmp`；
  `crashDirectory` 可覆盖。
- Tracy：`TRACY_ENABLE` 客户端初始化，默认监听 8086；`TracyClient.dll` 由
  vcpkg app-local 复制到可执行文件目录。
- Linux/macOS 目前仅保留 `ICrashHandler` 空实现；跨平台 minidump 后置。
