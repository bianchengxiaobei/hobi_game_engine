# 17 测试与性能

## 1. 测试金字塔

| 层级 | 内容 | 工具 | 频率 |
|---|---|---|---|
| 单元 | 单个模块内部逻辑 | doctest（引擎/renderer/ecs）、catch2（Parcel）、gtest（anim） | 每次提交 |
| 契约 | 模块 attach/detach、插件 ABI、服务缺失降级 | doctest | 每次提交 |
| 集成 | 资产加载 -> 场景 -> 渲染 -> 脚本 | 引擎测试程序 | 每次提交 |
| Golden | 截图与 reference 对比 | 自研 runner + PNG 对比 | 每日/手动 |
| 性能 | 1M 实体、帧预算、加载时间 | benchmark 工具 + Tracy | 每日 |
| Fuzz | Parcel 格式、场景/组件解码、manifest | libFuzzer/AFL | 每周 |

## 2. 测试目录

```
tests/
  unit/                 # 引擎单元测试
  contract/             # 模块/插件契约
  integration/          # 端到端冒烟
  golden/               # golden runner 与配置
  perf/                 # 基准与阈值
  fixtures/             # 小体积测试资产（LFS）
```

各模块也可自带测试 target，但 CI 统一通过 `ctest` 聚合。

## 2.1 本地分层测试

`tools/run-tests.ps1` 按改动选择测试范围，避免每次改动都跑全部 GPU smoke：

| Mode | 构建/测试内容 | 使用场景 |
|---|---|---|
| `auto` | 按 git 改动选择 quick/physics/anim/camera/timeline/audio/data/render/ui/editor/l10n/cli/sandbox；跨组时 full | 日常默认 |
| `quick` | `build/win-<config>` 标准链 170 个 | 非动画、非相机、非 Timeline、非资产/场景、非渲染改动 |
| `anim` | 只构建 animation/animator/anim_retarget/anim_compress target，跑 64 个单测与基准 | 动画/Animator/离线重定向/压缩/LOD 逻辑改动 |
| `camera` | 只构建 camera target，跑 8 个单测 | CineRig、相机优先级/混合、follow/lookAt、third-person body/aim、target group、deocclusion、输出改动 |
| `timeline` | 只构建 timeline target，跑 15 个单测 | Timeline JSON、轨道绑定、暂停/速度/Control、prefab source、camera track 改动 |
| `audio` | 只构建 audio target，跑 16 个单测 | OpenAL/WAV/OGG、Timeline audio 事件、总线、遮挡 resolver、ECS AudioSystem 改动 |
| `physics` | CPU lane 构建 `hbn_physics2d_tests`/`hbn_script_tests`/`hbn_scene_tests`，跑 `physics2d`/`2d physics` 过滤集 | 2D 物理、C# Physics2D/Character2D、2D 组件场景/预制体改动；不依赖 renderer |
| `secondary`（SpringBone/SoftBody/DynamicMeshSink/场景/Prefab/packager/破坏已落地，Mode 已接入） | `hbn.secondary.*`（SpringBone LOD、SoftBody system、cloth asset）、`hbn.scene.spring bone.*`/`hbn.scene.soft body metadata`/`hbn.scene.scene and prefab round-trip destructibles`、`hbn.packager.secondary_assets`、`hbn.destruction.*`（含 character/bench）、8 个 `hbn.secondary.{flag,cape}_*` golden、真实 Jolt `hbn.secondary.cloth_d3d11`/`hbn.secondary.cloth_hdrp_{d3d11,vulkan}`、`hbn.secondary.bench_springbone`、`hbn.destruction.bench_fracture`；GPU 用 `-Mode render -Filter "^hbn\\.secondary\\."` 或 `-Mode secondary` | P2 次级运动/布料/软体/破坏；HDRP golden 在 HDRP lane；destruction 4 组 golden 待外部渲染器恢复；见 `docs/45`/`docs/46` |
| `data` | 只构建 asset/scene target，跑 62 个单测（含语言包挂载/扫描） | 资产、语言包、场景加载/写回、SceneResolve、Prefab 改动 |
| `render` | 构建 render/scene/asset/UI target + `hbn_render_smoke`/`hbn_ui_tests`/`hbn_ui_smoke`，跑 render/scene/asset/UI 过滤集（含 GPU smoke） | 渲染、golden、渲染集成改动 |
| `ui` | 只构建 `hbn_ui_tests`/`hbn_ui_smoke`，跑 `hbn.ui.*` 16 个（14 单测 + 2 GPU smoke） | UI-only 改动；不跑 `render_smoke` |
| `editor` | 构建 editor 测试组与 `hobi_editor`，跑 `hbn.editor.*` 单测 + 项目配置/文案/设置/本地化项目测试 + shell/sprite/vfx smoke | 编辑器模块/壳改动；不跑 `render_smoke`/`ui_smoke` |
| `l10n` | CPU lane 构建 `hbn_l10n_tests`/`hbn_editor_l10n_tests`/`hbn_asset_language_pack_tests`/`hbn_lang_pack_tests`/`hbn_app_tests`，跑 38 个（19 个 `hbn.l10n.*`、9 个 `hbn.editor.l10n.*`、2 个语言包挂载/扫描、2 个语言包安装/HTTP 下载、3 个 `hbn.lang_pack.*`、`hbn.contract.l10n_coverage` 与 2 个 `hbn.app.*`） | 本地化文本/序列化/设置/项目模型/语言包构建/文案覆盖/切换编排改动；不依赖 renderer |
| `debugtools` | CPU lane 构建 `hbn_min_smoke`/`hbn_render_capture_tests`/`hbn_render_gpu_marker_tests`/`hbn_diagnostics_tests`/`hbn_editor_profiler_tests`，跑 19 个 capture/marker/CVar/Console/Profiler/min 用例 | RenderDoc capture、GPU marker、调试 CVar/Console、Profiler 模型与 `hbn_min` 降级改动；不构建 renderer/smoke |
| `cli` | 构建 `hobi_cli`/`hobi_new_game`/编辑器命令与项目测试，跑 `hbn.cli.*`、command service/project/config、session 与 game scene-runtime | CLI、模板、会话与包内运行改动；不跑 render_smoke |
| `sandbox` | CPU lane 构建 `hbn_platform_tests`/`hbn_platform_smoke`/`hbn_plugin_tests`/`hbn_plugin_host`，跑 95 个 `hbn.platform.*` + `hbn.plugin.*` | platform/plugin/sandbox 改动；不依赖 renderer，使用 agent 目录 |
| `full` | full 目录 277 个 | 跨模块、CMake/依赖、每日、CI、发布前 |

渲染现代化（P2，`docs/50-rendering-modernization.md`）使用 `-Mode render` 的定向过滤集：
`-Filter "^hbn\.render\.(modernization|pso|vt|hdr|upscale|multiview)"`；RM-020
契约用例为 `hbn.render.modernization.*`，不需要 GPU/渲染器；RM-030 骨架为
`hbn.render.modernization_smoke_d3d11` / `_vulkan`，无设备时返回 77。RM-120 PSO
用 `hbn.render.pso_d3d11` / `hbn.render.pso_vulkan`，覆盖冷写、热命中、截断回退、
版本失效、清除和 D3D11 no-op。VT 资产/打包用 `-Mode data`，
编辑器视口用 `-Mode editor`，包内运行用 `-Mode cli`/`-Mode full`。双端门禁分别在
`HBN_ECS_ROOT` 与 `HBN_HDRP_ROOT` 两个 agent lane 跑，禁止同一 GPU lane 并发；
关闭 PSO/VT/HDR/超分/多相机时必须保持既有 golden 0-diff。


```powershell
.\tools\run-tests.ps1 -Mode auto
.\tools\run-tests.ps1 -Mode anim
.\tools\run-tests.ps1 -Mode camera
.\tools\run-tests.ps1 -Mode timeline
.\tools\run-tests.ps1 -Mode audio
.\tools\run-tests.ps1 -Mode physics -Agent physics-agent -Ninja
.\tools\run-tests.ps1 -Mode ui
.\tools\run-tests.ps1 -Mode editor
.\tools\run-tests.ps1 -Mode cli
.\tools\run-tests.ps1 -Mode debugtools -Agent debugtools-agent -Ninja
.\tools\run-tests.ps1 -Mode sandbox -Agent sandbox-agent -Ninja
.\tools\run-tests.ps1 -Mode anim -Filter "animator loops a clip sequence"
.\tools\run-tests.ps1 -Mode render -Filter "^hbn\.render\.animated"
.\tools\run-tests.ps1 -Mode auto -DryRun
py -3 tools\check_l10n_coverage.py
```

多 AI 并行时不要共用 `build/win-*`：用 `-Agent <name>` 让 `run-tests.ps1` 使用
`build/agents/<agent>/<lane>` 和固定 `agent-*` preset；`-Ninja` 会初始化 VS 环境并
启用 sccache（共享 `build/_sccache`），VS generator 不启用 compiler launcher。
Ninja+sccache 的 MSVC depfile 可能为空；`E:/Learn/ecs-graphics` 头文件更新后，base lane
必须先强制重编 `src/render`，不能只重链接 smoke target，否则旧 vtable/ABI 会在 teardown 崩溃。
`-Mode auto -Agent ...` 需要 `-Scope` 限定改动路径；完整说明见 `docs/11` 8.3。

`anim`/`camera`/`timeline`/`audio`/`data`/`render`/`ui`/`editor`/`l10n`/`cli`/`sandbox` 只构建各自 target，不再先跑标准链再跑 full；`full` 直接跑
full 目录，避免标准链重复。`-Filter` 覆盖默认 `-R`，可只跑单个测试。仅文档改动
不跑测试；`-Config Debug` 切 Debug，`-SkipBuild` 跳过构建。开发迭代选一套配置即可，
完整 Debug/Release 矩阵由 CI 和每日任务覆盖。`tools/run-tests.ps1`、`tools/release.ps1`
和 Windows CI 构建都会给 MSVC 加上 `/FS`，避免共享源码目录并行编译时 PDB 写冲突。纯动画逻辑改动不需要跑 GPU smoke；
需要验证 animated golden 时用 `-Mode render -Filter "^hbn\.render\.animated"`。
未改动渲染模块（`src/render`/`include/hbn/render`、scene render sync、
camera → render 接线、render golden/GPU smoke 等）时，不跑 `render_smoke`、
`-Mode render` 或 render-smoke 全量测试；音频、动画、Timeline、资产逻辑等按
对应 mode 验证即可。本地化文本/序列化/设置/项目模型改动优先跑
`-Mode l10n`（CPU lane，不依赖 renderer，含语言包挂载/构建与 `tools/check_l10n_coverage.py` 文案覆盖）；编辑器 UI/壳改动仍跑 `-Mode editor`。

**编辑器改动**（`editor/`、`src/editor`、`include/hbn/editor`、`tests/unit/editor`）只跑 `-Mode editor`，即 `hbn_editor_tests` + `hbn_editor_project_tests` + `hbn_editor_l10n_tests` + `hobi_editor` 与 `hbn.editor.*`（含项目配置、文案/设置/本地化项目测试 + shell/sprite/vfx smoke）；不要跑 `-Mode render`、`render_smoke` 或 `ui_smoke`。`-Mode auto` 将纯编辑器改动识别为 `editor`。

**UI-only 改动**（`src/ui`、`include/hbn/ui`、`tests/unit/ui`、
`tests/integration/ui_smoke.cpp`、`ui_pixel.png`、`ui_renderer.*`、`tests/golden/hbn_ui_smoke_d3d11.png`、`tests/golden/hbn_ui_effects_d3d11.png`）只跑
`-Mode ui`，即 `hbn_ui_tests` + `hbn_ui_smoke` 的 `hbn.ui.*`（16 个）；不要跑
`-Mode render` 或 `render_smoke`。`-Mode auto` 将纯 UI 改动识别为 `ui`。

**视频模块**默认 `HBN_ENABLE_VIDEO=OFF`，V0 不接入默认测试链。打开该开关后
构建 `hbn_video_tests`，跑 `hbn.video.*`；`hbn.contract.video_matrix` 在 ON/OFF
两种配置下检查 `modules.json` 与 `hbn_video` target 是否一致。V1 接入
`-Mode video` 后再加入按改动自动选择。

## 3. Golden 策略

- 每个渲染改动至少覆盖：D3D11 与 Vulkan 各一张截图。
- 参考图来源于 `ecs-graphics` baseline；同后端要求 0 像素差异。
- 跨平台/跨驱动允许容差（默认差异像素 <= 0.1%、单通道差 <= 2）；UI CTest 已启用，参考图仍默认逐字节。容差结果需在报告中说明。
- 固定：分辨率、相机、时间、随机种子、shader 版本、驱动版本。
- 失败产物保存实际图、diff 图、场景与参数，便于复现。
- Windows 已接入以下基线：
  - `tests/golden/hbn_render_smoke.png`：HBN 自生成 ECS cube 冒烟，D3D11/Vulkan 共用。
  - `tests/golden/hbn_ui_smoke_d3d11.png`：RmlUi 10 文档、字体/图片/CSS transform/opacity layer
    的 640x360 D3D11 基线，`hbn.ui.render_d3d11` 默认按单通道 <=2、差异像素
    <=0.1% 比较。
  - `tests/golden/hbn_ui_effects_d3d11.png`：color matrix、blur、drop-shadow、
    clip mask 与 box-shadow 基线，`hbn.ui.render_effects_d3d11` 使用相同容差。
  - `tests/golden/hbn_render_sprite_nine_slice.png`：ECS sprite Sliced/Tiled 场景，
    D3D11/Vulkan 共用基线；`hbn.render.sprite_nine_slice_d3d11` 与
    `hbn.render.sprite_nine_slice_vulkan` 逐字节比较。
  - `tests/golden/hbn_hdrp_sprite_d3d11.png`：HDRP/D3D11 的 sprite + cube 组合基线，
    `hbn.render.hdrp_smoke_d3d11` 逐字节比较；该测试同时覆盖 pick/skin/sprite。
    CTest 已注入 `HBN_INPUT_ROOT`；直接运行 exe 时需手动设置。
  - `tests/golden/hbn_secondary_{flag,cape}_{ecs,hdrp}_{d3d11,vulkan}.png`：动态网格
    旗帜/披风合成场景，`hbn.secondary.flag_*`/`hbn.secondary.cape_*` 逐字节比较；
    ECS 640x360、HDRP 320x180。
  - `tests/golden/hbn_secondary_cloth_ecs_d3d11.png`：session 内真实 Jolt SoftBody
    固定点/落地碰撞，`hbn.secondary.cloth_d3d11` 逐字节比较。
  - `tests/golden/hbn_secondary_cloth_hdrp_{d3d11,vulkan}.png`：HDRP dynamic pass
    上的真实 Jolt 布料，`hbn.secondary.cloth_hdrp_*` 逐字节比较。
  - `tests/golden/ecs_graphics_reference_d3d11.png` 与 `_vulkan.png`：用原工具生成
    3-cube lit reference：
    ```powershell
    E:\Learn\ecs-graphics\build\vs2022\tools\RelWithDebInfo\ecs_render_smoke.exe `
      --mode=reference --width=640 --height=360 --frames=5 --backend=d3d11 `
      --screenshot=ecs_graphics_reference_d3d11.png
    ```
    当前两后端均为 3339B，SHA256
    `8ADE6E1F86955E9A93F135B35D127F1D9D8E3610BC69B605485F68455AEB5A39`。
  - `hbn.render.reference_*` 复现同场景并仍逐字节比较；UI smoke 已接入可配置容差 runner。

## 4. 性能门禁

参考场景：1080p，RTX 2060 级，1M 静态 + 10k 动态 + 1000 动画实例 + 示例脚本/UI。

| 指标 | 上限 |
|---|---|
| 帧总时间（CPU） | 16.6ms |
| Transform + Motion | 1.2ms |
| Extraction | 1.0ms |
| 剔除 + 批次 | 2.0ms |
| 动画 | 2.0ms |
| 脚本 | 1.5ms |
| UI | 0.8ms |
| 音频逻辑 | 0.5ms |
| 资产流式（主线程） | 2.0ms/帧 |
| 内存峰值 | 由基线记录，回归不得超过 10% |

每日跑一次并记录趋势；连续两次回归 > 10% 必须定位。

P2 次级运动/布料/软体/破坏的独立预算（SpringBone、SoftBody、动态网格上传、
碎片生成/回收）见 `docs/45-secondary-motion.md` 第 9 节与
`docs/46-destruction.md` 第 11 节；SpringBone 已由 `hbn.secondary.bench_springbone`
接入（400 链/3200 骨，Release median 门限 2.0ms）；破坏碎块生成由
`hbn.destruction.bench_fracture` 接入（32 chunk、7 samples，Release median 门限
2.0ms），CTest 以 8.0ms 容忍共享宿主争用。

动画预算由 `hbn.animator.bench_1000` 实测：默认 1000 个实例、每个 8 骨、Release
60 帧，只计时 `AnimatorSystem::update` 的采样与 joint `LocalTransform` 写入。
`AnimationClip::Sampler` 与 `AnimatorSystem` 的逐实体/逐 Clip sampler 缓存避免每帧
重建 anim skeleton；本机空闲时中位 0.48–0.65ms，低于 2.0ms 上限。基准输出
min/p10/median/p95 并按 wall-p10 判定；CTest 使用 8.0ms 门限以容忍共享宿主争用，
参考机预算仍为 2.0ms。
1000×8 的 palette 约 512KiB/帧，当前 CPU 动画路径暂不引入 palette 偏移改造；
GPU skin/morph 的正确性由 animated golden 覆盖，palette 生成与上传计入渲染/提取
预算。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=1000 --bones=8 --warmup=10 --frames=60 --budget-ms=2.0
```

IK 预算由 `hbn.animator.bench_ik_100` 实测：100 个实例、每个 11 骨、每帧左右脚
各 1 条两骨链（共 200 链）+ ground query。本机 Release 参考机 p10 1.20ms、
median 1.36ms、p95 2.48ms，`ik-chains=200`、`ik-ground=200`、失败 0；CTest 使用
4.0ms 门限容忍共享宿主争用。`setIKChainBudget()` 可用于按角色/平台压低链数，
跳过数由 `ikChainBudgetSkipped` 统计。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=100 --bones=11 --warmup=10 --frames=60 --ik --budget-ms=4.0
```

混合树预算由 `hbn.animator.bench_blend_1000` 实测：1000 个 8 骨角色、Linear1D
两 Clip、每帧 2000 sample。本机 Release 参考机 p10 4.27ms、median 5.22ms、
p95 8.30ms，`blend-samples=2000`；CTest 使用 8.0ms 门限。2026-12-03 用当前
AnimancerCpp 源码复测：默认 1000×8 p95 0.91ms、IK 100×11 p95 0.79ms、
LOD p95 0.44ms、blend p95 4.64ms；默认/IK/LOD 已低于 2ms，暂不接入 Job，
blend 仍在 8ms CTest 门限内。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=1000 --bones=8 --warmup=10 --frames=60 --blend --budget-ms=8.0
```

多层图预算由 `hbn.animator.bench_layers` 实测：1000 个 8 骨角色、3 层
AnimationGraph，每层 Linear1D BlendTree 2 sample，每帧 6000 sample。当前
agent Release lane p10 为 5.15–8.62ms，CTest 暂用 10.0ms 回归阈值；AE-S10 的
2ms 目标仍需在参考机复测/优化热路径，不能据此标记性能验收通过。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=1000 --bones=8 --warmup=10 --frames=60 --graph-layers --budget-ms=2.0
```

动画 LOD 预算由同一基准的 `--lod` / `--lod-realistic` 模式实测：1000 个 8 骨
实例。固定 60 单位（全 low、stride 4）时 wall-p10 0.28–0.31ms、median
0.32–0.50ms；真实分布（45% 近距、30% 中距、20% 低距、5% 剔除）wall-p10
0.55ms、median 0.83–1.08ms、p95 1.96–2.33ms；同轮关闭 LOD 的 p10 0.60–0.64ms、
median 0.75–0.99ms。采样按实体稳定相位错峰，避免所有远端角色同帧更新；该规模在
CTest 8ms 门限内。试验 15/30/70/120 阈值可把真实分布 median 降到 0.49–0.50ms，
但会让 15–30 单位角色提前降频；默认仍保留 20/40/80/120，项目可用
`--lod-full/--lod-half/--lod-low/--lod-cull/--lod-stride` 覆盖基准参数。`AnimationLOD` 已接入 scene metadata v5、Prefab、deferred
与实例化；相机位置由 session 用上一帧 `CameraFrame.position` 注入，原生 Inspector
与 C# Tools 面板均已接。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=1000 --bones=8 --warmup=10 --frames=60 --lod --budget-ms=8.0
.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe `
  --instances=1000 --bones=8 --warmup=10 --frames=60 --lod-realistic --budget-ms=8.0
```

Sprite 蒙皮 CPU 预算由 `hbn.sprite_skin.bench_1000` 实测：1000 个 8 骨实例、
16×16 控制网格、每点 2 个影响。当前 Release 参考机 p10 13.0ms、median 14.4ms，
CTest 使用 50ms 门限容忍共享宿主争用。基准覆盖 `buildSpriteSkinGeometry` 的
绑定矩阵、控制网格形变和四角采样；真实场景若使用更低密度网格会相应降低。

```powershell
.\build\render-smoke\tests\perf\Release\hbn_sprite_skin_bench.exe `
  --instances=1000 --bones=8 --warmup=5 --repeats=7 --budget-ms=50.0
```

## 5. 稳定性测试

- 示例工程连续运行 1 小时：无崩溃、无持续增长（每小时 < 1MB 视为稳定）。
  空场景/资产场景循环可用 `tools/soak.ps1 -Frames 216000 -SampleSeconds 60`
  记录进程内存曲线；资产场景追加 `-AssetRoot <package> -Package hbn_sample`，
  无音频压测追加 `-ExtraArgs "--no-audio"`。5 分钟资产场景回归已确认默认
  Tracy gate 下 PrivateMemory 增长约 0.1MB（<1MB）。按用户 2026-11-28 要求，
  1 小时墙钟 soak 先跳过；发布前可按需再执行。
- PIE 进入/退出 10 次：实体数、资产句柄、脚本实例回到基线。
- 资产加载/卸载 1000 次：`LeakReport` 为空。`asset service loads a packaged raw
  asset` 已覆盖 1000 次 load/release 循环，每 100 次校验 `handleCount=0` 与
  Parcel `LeakReport` 为空；`AssetService` 复用已释放槽位，避免 entries 随循环增长。
  `asset service packages raw webm and vtt files` 验证 cooked `RawFileAsset` 以
  `AddressRule::Address` 生成 `video/intro.webm`/`.vtt` 地址，并经 `openRaw`
  逐字节读回。`video system plays a packaged raw webm through asset service`
  进一步打包真实 VP9 WebM + VTT，经 `VideoSystem::setAssetService` 异步解码并
  校验 duration 与字幕文本。
- 窗口 resize/最小化/焦点切换 100 次：无崩溃、无渲染错误。
- 热重载脚本 50 次：无 ALC 泄漏、无实体丢失。
- Windows 诊断冒烟：`hbn.diagnostics.crash_dump` 实际触发未处理异常，校验 minidump 生成。
- GPU 调试工具定向测试：`hbn.render.gpu marker.*` 覆盖 marker 开关、空名称过滤与
  emitted/skipped/last 状态；`hbn.render.frame capture.*` 覆盖 RenderDoc 缺失、单帧请求、
  多帧 begin/end 与析构强制结束，不要求安装 RenderDoc。`hbn.integration.game_console_exec`
  覆盖 `gpu.capture` 无 render device 错误；`hbn.ui.render_d3d11` 作为 `UI` marker 接线后的
  像素回归。真实 RenderDoc/PIX marker 视觉检查需桌面 GPU 与工具环境，手工执行。
- HDRP debug draw golden：`hbn.render.hdrp_debug_draw_d3d11` 在本地 `hdrp-bgfx` + Parcel
  lane 覆盖 depth-tested/overlay line，校验 `debugLines>0`、`debugDraws>0` 与像素
  golden；同 lane 的 `hbn.render.hdrp_smoke_d3d11` 保持 0-diff。
- Windows 渲染冒烟：`hbn.render.smoke_d3d11` / `hbn.render.smoke_vulkan` 创建设备并清屏；
  `RenderDevice`/`RenderSubmitSystem` 正向渲染一个 ECS cube，相机与灯光由
  `CameraSyncSystem`/`LightSyncSystem` 写入，校验 GPU 实例缓冲、`opaqueInstances=1`、
  `ecsDrawSource=true` 与 `RenderCapabilities` 字段；最后一帧写出 640x360 PNG，校验
  PNG 签名、尺寸、非空，并与 `tests/golden/hbn_render_smoke.png` 逐字节比较；无
  GPU/窗口时以 77 退出并标记 skipped。
- GPU 场景点选：`hbn.render.scene_pick_d3d11` 用单 cube `RenderScene` 请求中心点
  pick，校验 `RenderDevice::requestPick` 的 pick pass/readback 返回 slot 0；同时覆盖
  camera `clearColor` 的渲染路径。无设备时 77 skipped。
- Sprite 双后端：`hbn.render.sprite_nine_slice_d3d11` / `_vulkan` 用程序化
  16x16 RGBA 纹理生成 Sliced + Tiled 两个 actor，校验
  `opaqueInstances=1`、`ecsDrawSource=true` 与 640x360 截图，并共用
  `tests/golden/hbn_render_sprite_nine_slice.png` 逐字节比较。
  `hbn.render.hdrp_smoke_d3d11` 在 HDRP 降级路径渲染同一 Sliced/Tiled sprite
  （另有 cube/pick/skin 负载），匹配 `tests/golden/hbn_hdrp_sprite_d3d11.png`。
- ECS reference：`hbn.render.reference_d3d11` / `hbn.render.reference_vulkan` 以
  `--scene=reference --frames=5` 复现原 `ecs-graphics` reference 的 3-cube lit 场景，
  校验 `opaqueInstances=3`、`liveEntities=3`，并与原工具生成的 640x360 截图逐字节
  比较；`RenderDevice::setShadowsEnabled(false)` 与 reference 的阴影关闭一致。
- Skin：`hbn.render.skin_d3d11` / `hbn.render.skin_vulkan` 以 `--scene=skin --frames=5`
  渲染一具 1-bone 蒙皮 cube，校验 `opaqueInstances=1`、`liveEntities=1`、
  `gpuDeformation=true`、`deformationDispatches>0` 与 640x360 截图；`EcsBridge`
  单测校验 `SkinBinding` 解析后的 palette、per-instance draw、`forceSeparateBatch`、
  deformation 分配与跨帧 previous offset。两后端因浮点舍入有约 6 个像素差异，分别使用
  `tests/golden/hbn_render_skin_d3d11.png`、`_vulkan.png` 逐字节基线。
- Morph：`hbn.render.morph_d3d11` / `hbn.render.morph_vulkan` 以
  `--scene=morph --frames=5` 渲染 morph-only cube，`BlendShapeWeights` 经
  `EcsBridge::updateDeformation` 打包，compute shader 应用 position delta；校验
  `gpuDeformation=true`、`deformationDispatches>0`，并使用分后端
  `tests/golden/hbn_render_morph_d3d11.png`（2629B）、`_vulkan.png`（2615B）基线。
- 离线重定向：`hbn.anim_retarget.*` 用 20 骨程序化人形与临时 `.ab` 覆盖 1.35x
  目标骨架、缺失目标手骨回退、非法 fps、文件 roundtrip + decode 验证、目标
  skeleton/manifest sidecar + `--validate` 与坏 hash 拒绝、CLI `--help`；1.35x
  用例同时校验 Hips 位移缩放与根旋转烘焙。
- 离线压缩：`hbn.anim_compress.*` 覆盖恒定曲线削减、`.abh` header/统计、
  decompress 后 `.ab` 元数据与关键帧数、非法 epsilon、坏 magic 和坏 payload
  hash 拒绝、adaptive epsilon 以及 CLI `--help`；adaptive 用例先用
  `--no-adaptive-epsilon` 构造 verify 超差，再确认 0.9 倍重试成功并记录
  requested/effective epsilon 与 attempts。chunked 用例校验 chunk 表统计、
  decompress 和运行时拼接；`hbn.animation.*` 覆盖运行时 `.abh`/chunked decode、
  `decodeAsync()` worker 解码与坏 payload hash 拒绝。原始 Take001 默认
  `--epsilon 0.001` 第 2 次尝试成功（29,518 → 11,710 bytes，effective 0.0009，
  max error 0.000897169）。
- Animator 单测覆盖 `clipIndex + fadeDuration` 的 50% Pose 交叉淡化、
  `NormalizedFromStart`、自定义 `fadeCurve`、`sequenceMode=Once/Loop` 自动推进
  与序列边界 End、带骨遮罩的 override/additive 层、层权重 fadeSpeed、状态机 End/Marker 转移、非循环 Clip 的
  `AnimationEventKind::End` 只派发一次，以及 morph 的跨 Clip 淡化、多层 override/additive 混合、
  targetNames/权重变化后的多 morph target 重绑定与层移除恢复基础权重。
  LOD 用例覆盖距离阈值/stride 4、跳过帧累计 `dt`、远端剔除、关闭视点后恢复全速率，
  以及跨 LOD 跳过帧的 marker 事件不丢失；`lodFull/lodReduced/lodSkipped` 统计与
  清除视点恢复。scene 用例覆盖 `AnimationLOD` 的 metadata v5 编解码、Prefab
  round-trip、`Prefab::instantiate/deferred` 组件复制；editor 用例覆盖 LOD Inspector read/apply 与移除。`setClipCacheBudget` 覆盖 LRU 空闲淘汰、`AnimationPlayer.clips`
  pinning 与 `residentClips/streamingBytes/evictedClips` 统计；`AnimationClip::decodeAsync()`
  与 `AnimatorSystem::decodeClipAsync()` 覆盖 worker 解码、update 安装与错误结果；
  `setDecodeWorkerCount` 覆盖可配置 worker 数，`setDecodeBudget` 覆盖每帧安装上限
  与 ready-result 延后安装；AssetService RawFile ready 路径复用同一队列。
  IK 用例覆盖 foot rotation/hipOffset、look-at
  body/eyes/clamp、`setIKChainBudget` 与 root-motion previous-pose 隔离。
  Animated：`hbn.render.animated_d3d11`
  以 `--scene=animated --frames=5` 运行时编码
  带根骨位移与 morph 属性曲线的 `.ab`；校验 5 帧后 `MorphWeights`/`BlendShapeWeights`
  更新、`gpuDeformation=true`、`deformationDispatches>0`，并匹配
  `tests/golden/hbn_render_animated_d3d11.png`。`hbn.render.animated_morph_d3d11`
  以 `--scene=animated_morph` 验证无 `SkinBinding` 的 morph-only 实体，匹配
  `tests/golden/hbn_render_animated_morph_d3d11.png`。`hbn.render.animated_sparse_d3d11`
  以 `--scene=animated_sparse` 验证 8 骨、每顶点 8 影响的 sparse skin path，校验
  `bonesWritten==8`、deformation dispatch 与
  `tests/golden/hbn_render_animated_sparse_d3d11.png`。
- Cookie/IES：`hbn.render.cookie_d3d11` / `hbn.render.cookie_vulkan` 以
  `--scene=cookie --frames=5` 渲染带 checker cookie 与 IES cutoff 的 spot quad；
  校验 `opaqueInstances=1`，两后端分别匹配 `hbn_render_cookie_d3d11.png` /
  `_vulkan.png`。资产测试从临时 Parcel package 加载 RGBA8 texture 与 IES profile，
  经 `RenderAssetRegistry` 与 `LightSyncSystem` 校验 cookieSamples/cookieNative/
  iesSamples 及 `cookies=1`、`ies=1`、`missingAssets=0`。
- Culling/compaction：`hbn.render.culling_d3d11` / `hbn.render.culling_vulkan` 以
  `--scene=culling --frames=5` 放两个同 batch cube，一个在视锥内、一个完全在外；
  校验 `opaqueInstances=1`、`liveEntities=2`、`ecsDrawCommands=1`、
  `ecsCompactedInstances=1`，并匹配共享的 `tests/golden/hbn_render_culling.png`。
- Layer mask：`hbn.render.layers_d3d11` / `hbn.render.layers_vulkan` 以
  `--scene=layers --frames=5` 放两个都在视锥内的同 batch cube，分别位于 layer 0/1；
  相机 `cullingMask=1` 只保留 layer 0。校验 `opaqueInstances=1`、`liveEntities=2`，
  并匹配共享 `hbn_render_culling.png`；`EcsBridge` 单测覆盖 mask 1/全开/全关三态。
- Camera view state：相机同步单测校验排序后的 `CameraViewState` clear color、
  culling mask、priority，以及空 World 清空 active camera；全量链额外校验
  `CameraFrame` 成为首相机、正交/透视镜头、xmag/ymag、旋转矩阵与 clear/culling
  覆盖，以及 `clearCameraFrame()` 回退。
- CineRig：`hbn.camera.*` 覆盖启用/优先级选择、`Cut` 立即切换、默认 2 秒
  EaseInOut 混合中点位置、活动 rig 的 priority/透视/正交镜头、Dutch 朝向与
  clear color/culling mask 输出、实体/目标组 follow/lookAt、`ThirdPersonFollow`
  body 与 `ThirdPersonAim` procedural aim 在 CineRig/fallback 两条路径上的切换、
  通过 `CameraOcclusionQuery` 的 deocclusion、rig 销毁清理和 service reset；
  无 CineRig 的标准链使用最高优先级 fallback 与相同 Dutch 规则，并覆盖
  third-person 近似求解；`hbn.scene.scene occlusion query casts against collider
  bounds` 校验碰撞体 AABB、层级变换、layer/ignore 与 sphere cast。
- Timeline：`hbn.timeline.*` 用 JSON 资产覆盖 Animation/Activation/Audio/Signal/
  Control 轨道，校验 marker 在 1.5s 触发、seek 不触发 marker、pause 冻结时间、
  speed 缩放时间，以及解码 `.ab` 后 Animation 轨道把 Pose 写入 joint
  `LocalTransform`；同时校验 Activation 命令缓冲在 `endFrame` 移除 `Disabled`，
  Control 轨向绑定 target 与 `searchHierarchy` 子/孙对象发送 Start/SetTime/Stop，
  验证父 Control 轨把嵌套 `TimelinePlayer` 同步到 clip 时间，并覆盖预实例化
  prefab 池、运行时 prefab source、注册的 particle target 适配器与 CPU 粒子模拟；
  `HBN.CameraTrack` 校验相机位置/旋转/镜头参数写入及退出恢复。
  `hbn.timeline.timeline reloads localized assets and restores player time` 用
  `hbn_lang_pack` 构建同 GUID 的 en/fr Timeline 与缺少 Timeline 的 ja 包，覆盖
  base → en 的时长/事件变化、player 时间/播放状态恢复、缺失本地化 Timeline 回退
  基础 Timeline，以及 strict 模式下事件 ID 不匹配拒绝加载。
- Audio：`hbn.audio.*` 用内存/临时文件 WAV 与 OGG fixture 校验 OpenAL 后端初始化、
  PCM/Vorbis 解码、clip/voice 生命周期、Master/Music 总线增益、
  clip/file/memory WAV/OGG streaming、后台 `StreamDecoder` 解码队列与
  包级 archive raw WAV range streaming 与 asset stream 错误路径、HRTF/EFX 能力报告、
  per-bus reverb preset 过渡、
  low-pass 设置、逐 voice 遮挡增益/低通、listener AABB environment zone 选择/过渡与
  ECS `AudioReverbZone` 发布，以及 Schedule/Volume/Stop Timeline
  事件映射；新用例覆盖 ECS `AudioSource`/`AudioListener` 的层级位置同步、
  `playOnAwake`、priority/距离虚拟队列、低优先级 voice 抢占、语音上限、组件移除
  回收与 `AudioSystem::setOcclusionResolver` 的 source 遮挡插值；游戏主循环把
  `SceneOcclusionQuery` 接为 resolver；无音频设备时仍保留
  逻辑 voice。`hbn.audio.audio system reloads clips after active language pack
  changes` 用 `hbn_lang_pack` 构建 en WAV，覆盖 active 语言包切换、clip 缓存清理、
  playOnAwake 不自动重启及切回基础包。
- Capability：`hbn.render.render device reports no capabilities before initialization`
  校验未初始化设备的 backend/profile 为 Unknown、能力布尔与上限为零，且截图请求返回
  明确错误。
- 包清单：`hbn.l10n.package manifest exposes its default locale` 覆盖
  `package.json` 的 `locale.default` 解析与缺失字段拒绝，供打包运行时选择默认语言。
- 语言包：`hbn.asset.language pack mount overrides and falls back` 覆盖基础+语言包同 address/GUID 覆盖、回退、`findByGuid` 与安全卸载；`hbn.asset.language pack scan validates installed packs` 覆盖 package/userdata 扫描、`locale.json`/`l10n.json`/`manifest.bytes` 校验、userdata 优先、错误清单与扫描后直接挂载切换。
- 语言包构建：`hbn.lang_pack.language pack builder preserves base addresses and GUIDs`
  覆盖 Raw/Text/Texture 三类资源、基础 address/GUID/type parity、bundle 校验、
  force 覆盖，以及 `locale.json`/`l10n.json`/`files.json`/`languages.json`；
  `hbn.lang_pack.language pack builder rejects missing localized sources` 覆盖缺失源；
  `... rejects invalid translation metadata` 覆盖非法语言表与显式缺失表，均不生成最终输出。
- UI 语言包图片：`hbn.ui.ui raw image follows the active language pack` 使用
  `hbn_lang_pack` 构建 en 语言包，通过 UI FileInterface 验证同一 raw 图片 address
  的基础/语言包/基础切换。
- 切换编排：`hbn.app.localization runtime switches packs and restores state on
  failure` 覆盖 pause/reload/resume 回调顺序、active pack + locale 切换、UI reload
  失败时恢复旧 pack/locale/player 状态，以及未安装语言的明确错误。该测试与
  AUDIO-001/TIMELINE-001 的资源级测试共同覆盖本地化 P2 验收。
- 编辑器核心/壳：`hbn.editor.*` 单测（含 `hbn.editor.l10n.*` 8 个文案加载/前缀/设置/语言优先级/本地化项目测试）+ `hbn.editor.shell_smoke`/`hbn.editor.sprite_editor_smoke`/`hbn.editor.vfx_editor_smoke`，覆盖有界控制台、严重级别过滤、编译器输出分行、层级深度/Children 顺序/选择/过滤/折叠展开/启用切换/委托点击、LocalTransform 位置/旋转/缩放读写与组件增删、Euler/四元数往返、绕轴旋转、向量旋转、有限值校验、Name/Layer/Disabled 元数据、Script/MeshRenderer（含材质）/VideoPlayer/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider（含 Double Sided 与 MeshCollisionSettings 持久化）/CompoundCollider（parts 读写与 Collider 互斥）/Joint/WheeledVehicle（含调参字段）/Ragdoll/Animation/Morph 组件读写、命令栈 Undo/Redo/上限、场景快照命令 Undo/Redo、视口相机轨道/缩放/聚焦/按选中相机对齐、相机射线/AABB 拾取、CommandBuffer 实体增删/递归删除、实体浅拷贝、层级改父级/环检测/同父级排序、PIE 独立 World 快照（无 Parcel 走不可用错误路径）、场景快照捕获/恢复（同 World 重载与 ID 保留）、场景序列化保留 Children 同父级顺序及 ImGui 编辑器壳初始化、Package 命令构建/成功/失败/未配置/实际调用 packager、资产 manifest 大小写过滤、依赖树循环保护、地面射线、MeshAsset 插入场景、`.vfx.json` 扫描与 VfxEffectAsset 插入 VfxEmitter、`.hbnprefab` 扫描与 PrefabAsset 拖入场景、`.webm`/`.vtt` 扫描、内存 Prefab 创建/实例化、独立 Prefab World 编辑后保存回模板、实例属性 Apply/Revert、组件增删同步、实例子实体增删 Apply、完整实例重建、嵌套模板 GUID 刷新、嵌套实例属性 Apply/Revert 与 Q/MeshRenderer/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/Ragdoll/Animation/Morph 编辑壳、Q 框选、GPU 场景点选（CPU 回退）、Script 属性编辑/增删、组件增删、层级折叠与启用切换；SpriteSheet v5 二次纹理/骨骼/Atlas、数据 provider/module、默认 sprite 资产；PIE 脚本域通过 `ScriptUpdateSystem` 手动 tick，壳与 `--script-class/--script-assembly` 冒烟已验证。GPU 场景点选由 `hbn.render.scene_pick_d3d11` 覆盖；ImGui 编辑器壳随 `hbn.editor.shell_smoke` 初始化；编辑器资产加载/场景合并已用 sample package 手动跑通。
- CLI/项目/会话：`hbn.cli.smoke` 覆盖 `schema`、`project`、`scene`、`entity`/`component`、JSONL batch 与 `run`；`hbn.cli.asset_import`/`hbn.cli.package*`/`hbn.cli.release` 覆盖资产、包与发布；`hbn.cli.audit_doctor` 使用 fixture 项目校验 `project doctor` 的 `tools`（dotnet/nethost/packager/renderer/Parcel importer/shader/FBX）、`--audit-log` 的 JSONL 字段、非法 renderer 返回 7 与缺失 packager 返回 4；`hbn.cli.input.replay` 在输入后端可用时连跑两次 `run --input-plan/--input-report/--input-trace` 并比较输出；`hbn.cli.scale` 校验 1000 个带 `Script` 实体的创建数量与 2s 命令预算；`hbn.cli.package` 覆盖 `package run` 的 input plan/report/trace 透传；`hbn.editor.editor command service ...`/`... command stack ...` 与 `hbn.editor.editor project ...` 覆盖命令层、CLI-014 扩展组件 codec round-trip（Prefab/音频/动画/IK/VFX/Nav/AI/Timeline/Video）、写命令 Undo、项目目录/toolchain 解析和损坏配置错误。编辑器 Console 的单条命令与 `Run batch` 写命令均复用同一 Undo 栈。
- C# P4.2/P5：`script managed service APIs route through host callbacks` 覆盖资产预载/GUID/状态、音频 voice/bus、L10n、Scene.Save；`script runtime animator bindings control existing clips` 覆盖 state/blendtree/morph/IK/根运动快照与 player layer fallback。
- C# 脚本：`hbn.script.*` 共 49 个单测 + `game_runtime`/`compile_runtime` 两个进程级 smoke，启动 hostfxr/nethost 后加载
  collectible ALC 中的测试程序集，校验类型发现、稳定 ScriptTypeInfo ID、`[ScriptField]` 字段名称/类型、Create/Update/Destroy 生命周期、managed Time 的 dt/frame/elapsed 去重推进、Input snapshot 的 move/jump/fire/frame 读取、Scene.Load 回调路径、Assets.Exists、Assets.SetVariant/SetGroupVariant/ActiveVariant/TryGetVariantStatus、Audio.Play、Video.Add/Set/Get/Play/Pause/Stop/Seek、Ui.SetText/SetVisible、Physics.Raycast/force/impulse/velocity、Physics.CreateVehicle 每轮/引擎/差速器/防倾杆调参参数与 host ABI v17 握手、Character.Create/Move/State 回调路径、State 的 Vec2/Vec4/Entity 捕获与恢复。
  连续异常隔离与禁用、热重载 State 保留、坏程序集回滚、FlatBuffers PropertyBag
  类型 roundtrip、场景 `hbn::Script` 组件创建/禁用/移除生命周期（含 synthetic/non-CSharp 过滤）、World scheduler 挂载/卸载、项目加载后 failed class 重试、场景 ScriptProperty 初始化 managed State、State 到原生 FlatBuffers `ScriptState.blob` 捕获/恢复、managed Entity transform/Exists/Destroy、组件 Get/Set/Has（含 2D 组件和 Collider2D 固定点 bridge）、script watcher/hot reload、game CLI 脚本编译触发与加载、实例数校验、2D 物理 raycast/contact（含 normal impulse）/character state，以及 1000 实例 OnUpdate
  中位约 0.05ms（Release 预算 1.5ms）。托管 `Hobi.Scripting` 程序集由 CMake
  `dotnet build` 生成；dotnet/nethost 不可用时 `hbn_script_csharp` 仍以空后端构建，
  脚本测试不注册。
- C# Tools 契约：`hbn.editor.csharp_ui_contract` 通过 `dotnet run` 校验 C# 模型包含全部组件 section、`apply-csharp-*` action、Script 动态属性行与 IK hidden 行。
- 1M 静态基准：`hbn.render.bench_static_d3d11` / `hbn.render.bench_static_vulkan`
  在 Release 跑 60 帧、Debug 跑 20 帧；Release 创建 1M 实体、前 100k 组成可见网格，
  Debug 降为 200k。场景与 `ecs_render_smoke --ecs-bench` 对齐：lit default 材质、
  太阳光、相机 `(0,1.5,6)`、400x250 网格、关闭阴影；实体统一
  `motionMode=Camera`，首次全量 extraction/batch/upload 后，静态稳定帧直接复用 draw
  source。命令路径做视锥 batch/instance 剔除并输出 99 条 `EcsDrawCommand`，partial
  或 live 数不足的 batch 走 GPU compaction；校验可见实例不少于目标的 98%、未全量
  提交且 compaction 生效，输出 98400 实例、225 draws、400 compacted、CPU submit、
  GPU timer 与中位/p95 帧时，并执行预算（Release 16.6ms、Debug 40ms）。本机
  Release 60 帧中位：D3D11 1.57–2.31ms、Vulkan 2.32–2.45ms（宿主负载敏感）；同场景
  forward reference 中位 2.803/2.888ms。D3D11 仍有偶发 p95 尖峰（约 13–33ms，宿主
  相关），不计入中位门禁。
- 1080p60 综合基准：`hbn.render.bench_composite_d3d11` 在 1920x1080 下组合
  1M 静态实体（100k 可见、99 条 draw command）与 10 个 RmlUi 文档，Release 跑
  60 帧，CPU/GPU 中位均按 16.6ms 门禁，并校验 UI layer/composite 与 draw 提交。
  本机 Release 中位约 CPU 2.88ms / GPU 2.82ms；静态动画/独立 UI 基准仍分别覆盖
  1000x8 骨与 10 文档 0.8ms 预算。
- Tracy：`hbn_profile` 接口 target 为 app/world/asset/render/UI 打开
  `TRACY_ENABLE` 并链接 `TracyClient`；`FrameLoop` 设置主线程名、present 后发
  `FrameMark`，并覆盖 poll/input/world/present zone；`World`/`SystemScheduler`、
  `AssetService`/`RenderAssetRegistry`、`UiService`、`AssetScene` 与
  `RenderDevice::render` 均有命名 zone。TracyClient 使用 Windows delay-load，
  默认 `HBN_TRACY` 未设置时所有 zone 关闭且不加载 DLL，避免无 profiler 时
  Tracy 后台内存增长；需要采集时设 `HBN_TRACY=1`（或由 Diagnostics 开启）。
  `AssetService::updateStats()` 记录最近/最大 update 毫秒与次数，
  `AssetService.UpdateMs` plot 可直接对照 2.0ms 资产流式预算；游戏主循环在
  asset scene ready 时输出 `asset_updates`/`max_asset_service_ms` 与总
  `max_scene_update_ms`。`hbn.integration.game_assets` 传入
  `--vfx-effect=effects/minimal.vfx.json --vfx-expect-particles=1`
  `--asset-budget-ms=2.0 --max-scene-update-ms=8.0`；2.0ms 是参考机目标，
  8.0ms 是共享宿主 CI 的防退化阈值，超过时游戏以非零码失败。
- 相机/灯同步：`hbn.asset.camera sync writes prioritized ECS cameras into the render
  scene` 校验 priority 排序、变换/投影字段和缺失 `LocalToWorld` 跳过；
  `hbn.asset.camera pipeline updates rigs before syncing the render scene` 校验
  rig → override → scene 顺序及销毁回退；`hbn.asset.light sync writes ECS lights
  into the render scene` 校验类型、区域/阴影参数、名称、世界矩阵与缺失变换跳过，
  并验证空 World 清空场景列表。
- 示例冒烟：`hbn.example.hello_cube` 以 `--headless --frames=3 --no-audio` 启动
  `examples/hello-cube`，在无 GPU 环境校验 `hello_cube` Parcel Mesh/Material、WAV/RML raw 资产加载、RenderScene 构建与 C++/managed 脚本路径；
  窗口渲染、Parcel WAV 与 RmlUi HUD 由本机手动运行覆盖。
- 全量链接冒烟：`hbn.integration.game_loop` 启动 `hobi_new_game --headless --frames=3`，
  链接 Parcel/insys/anim/timeline/cinerig 后运行空场景循环。
- 帧循环冒烟：`hbn.integration.frame_loop` 验证 3 帧、BeginFrame..EndFrame 顺序与
  present 回调；`hbn.integration.app_window` 在窗口模式下验证 input snapshot。
- 输入冒烟：`hbn.input.smoke` 建立 insys Move/Jump/Fire 快照，注入 W/D/Space 验证移动归一化、跳跃按下/释放与 `InputUiFrame` 按键状态；设置 UI 键盘捕获后验证 Move 被清零，无 insys/窗口时以 77 跳过。
- UI 渲染冒烟：`hbn.ui.render_d3d11` 断言 RmlUi geometry 到达 GPU，并用 2x2 PNG
  验证 `createTextureFromEncoded`、文档 `<img>` 的 `LoadTexture` 路径与 CSS transform；
  文档面板使用 `filter: opacity(0.6)` 覆盖离屏 layer、预乘合成与 filter 句柄
  （断言 `layerPushes`/`layerComposites`）。默认显示 10 个文档并输出 GPU 时间
  中位数/p95，支持 `--width/--height/--documents/--frames/--warmup/--budget-ms`；
  `--warmup` 排除首帧上传/编译噪声，`--budget-ms` 按中位数判定超预算。
  1080p 10 文档 D3D11 本机中位数约 `0.75–0.79ms`（p95 受呈现节流影响，不作
  硬断言）；截图失败以 77 跳过，并校验 PNG 签名/尺寸后与
  `tests/golden/hbn_ui_smoke_d3d11.png` 按默认容差比较。
- UI effects 冒烟：`hbn.ui.render_effects_d3d11` 使用 `--effects` 加载
  `opacity/grayscale/drop-shadow`、`box-shadow`、`border-radius`、
  `overflow:hidden` 与 horizontal/vertical `mask-image`，断言
  `filterPasses`/`maskImages`/`clipMasks`/额外纹理，并与
  `tests/golden/hbn_ui_effects_d3d11.png` 按默认容差比较。两个 UI CTest 默认
  传入 `--golden-tolerance=2 --golden-max-diff-percent=0.1`；前者是单通道绝对差
  上限（0–255），后者是允许的差异像素百分比。未传入任一参数时仍保持 PNG
  字节逐字节比较。`--golden-tolerance`/`--golden-max-diff-percent` 必须配合
  `--golden` 使用，PNG 解码由 bimg 完成。filter shader 变更后用
  `py -3 tools/compile-ui-filter-shaders.py --shaderc <shaderc> --bgfx-include <bgfx>/src`
  重建内嵌 DXBC/SPIR-V。手动验证命令：

```powershell
hbn_ui_smoke --width=1920 --height=1080 --documents=10 `
  --frames=40 --warmup=10 --budget-ms=0.8
```

- UI 数据绑定与点击：`hbn.ui.*` 覆盖 `bindData`/`setData` 与 `data-model="hbn"` 的
  `{{ title }}` 表达式更新、缺失变量返回 false，表单控件 `value`/`setValue`，以及
  容器内最近 id 元素的委托点击分发；`hbn.ui.ui service reads documents through an
  attached asset service` 验证 `UiFileInterface` 先经 `AssetService::openRaw` 读取
  raw 文档、再回退 `UiConfig.root`，并校验 detach 后不再访问资产包。
- UI reload：`hbn.ui.ui service reloads documents and clears runtime listeners`
  覆盖路径/内存文档重载、handle 稳定、监听器清理、`onLocaleChanged` 与字体加载
  错误；`hbn.ui.ui service reloads documents from the active language pack` 覆盖
  同 address RML 在基础包/语言包间切换并切回。
- 窗口状态：`hbn.platform.window_state` 验证 minimize/restore 与 resize/takeResized。
- 资产服务：`hbn.asset.*` 覆盖空 manifest 生命周期、缺失资产、Parcel pack 生成的
  RawFile 异步加载/字节读取/释放、`AssetService::openRaw()` range 读取与边界错误、
  损坏 bundle 失败路径与 `Leaks()`；无 Parcel 时验证 stub 错误路径。
- 变体打包运行时：`tests/integration/asset_variant_runtime.cpp` 用 `RunPack` 生成
  manifest+bundles，`AssetService` Package 模式 + package 内 catalog；`hbn.asset.variant_runtime`
  覆盖 texture/material/sprite 切换（55 assertions），`variant_group` 覆盖 group 切换/
  default 回退/未知 group（41），`variant_leaks` 覆盖重复切换、pending `releaseUnused`
  与 shutdown 句柄归零（41）。`-Mode asset` 构建并运行该 integration target。
- 材质覆盖元数据：`hbn.scene.scene and prefab round-trip material property blocks`
  验证 scene metadata v9 中 `_BaseColor`/`_EmissiveColor`/`_Metallic`/`_Smoothness` 的名称、
  分量与值；覆盖 SceneWriter/SceneLoader、普通/延迟实例化、Prefab create/encode/decode/
  instantiate/deferred（1/1、61 assertions）。
- 材质覆盖 ECS 映射：`hbn.scene.scene resolve maps material property blocks to ecs overrides`
  验证 `_BaseColor`/`_EmissiveColor`/`_AlphaCutoff`/`_Metallic`/`_Smoothness` 写入
  `HDRPMaterialProperty*`、属性子集更新时清理旧 override、移除 block 后清理，以及无 block 时
  直接编写的 HDRP 组件不被删除（1/1、31 assertions）；像素/golden 由 AIP-440 覆盖。
- 包级音频 range：`hbn.asset.audio streams WAV from packaged archive ranges` 打包
  archive raw WAV，经 `RawFileReader` 读取 RIFF header，并由
  `AudioService::playAssetStream()` 从 package range 解码，校验 Asset stream 的
  采样率/声道/时长/decodedFrames 与退出零泄漏。
- 资产材质化：packed Mesh/Texture/Material 加载到 `RenderAssetRegistry`，校验
  texture→material index 重映射、Mesh submesh material、skin weights、morph target、
  GUID→stable id、assetRevision、占位资源和 clear；材质纹理依赖由
  `addMaterialAsync` 排队并自动加载，测试同时测量主线程 service/registry 更新
  并断言单帧 `< 2ms`（本地约 `0.435ms`）。无 hbg 时验证错误路径。
- 场景驱动 VFX：`hbn.integration.game_scene_vfx` 以 `--scene=scenes/minimal.hbnscene`
  启动 `hobi_new_game`；示例包由 fixture 通过 `SceneWriter` 生成包含 Camera 与
  VfxEmitter 的 `.hbnscene`，游戏用 `SceneLoader` 实例化并校验粒子数与 mesh 对象。
- 游戏渲染入口：`hbn.integration.game_vfx_render` 以 `--window --render` 启动
  `hobi_new_game`，用同一 `.hbnscene` 实例化相机/VFX，经 AssetScene 把示例
  mesh `RenderObject` 与 VFX billboard 渲染到同一 RenderScene，并校验
  `--screenshot` 文件写入；`--expect-scene-objects=1` 断言 mesh 实例存在。
  GPU 不可用时返回 77 跳过。同一 CTest 在 ECS 与 HDRP 构建中运行；HDRP 构建
  需设置 `HBN_INPUT_ROOT` 才能创建窗口，已用 HDRP/D3D12 实际出图验证。
- 打包：`hbn.packager.package_game` 将 `hobi_new_game`、运行时 DLL、示例资产和
  managed 脚本复制到临时输出目录并生成 `package.json`/`run.bat`；
  `hbn.packager.run_packaged_game` 从输出目录启动 `run.bat`，校验资产场景与
  包内 `.vfx.json` 便携 VFX 粒子与 `CounterScript` 实例。
- 示例渲染：`hbn.integration.game_vfx_render` 只验证 game render/VFX 接线；
  不替换现有 render/VFX GPU smoke 的 golden 覆盖。
- 示例资产：`hbn.asset.sample_pack_create` 生成 Mesh/Material/Texture Parcel 包和
  `effects/minimal.vfx.json`；`hbn.integration.game_assets` 让 `hobi_new_game`
  加载并注册到 RenderScene；首个 Mesh 还注册为 `RenderObject`，用
  `--expect-scene-objects=1` 校验。在 BeginFrame 更新，并用 `--vfx-effect` 在
  Update 模拟便携 VFX，校验粒子数、场景计数与退出零泄漏；`hbn_render_smoke` 每帧经
  `CameraPipeline` 同步相机，无 rig 时回退 ECS 相机；`hbn.camera.*` 同步覆盖实体
  follow/lookAt、CineRig 加权目标组、third-person body/aim 与 occlusion query，
  以及无 CineRig 的 fallback。
- 人形正式资产路径：`hbn_sample_pack --humanoid` 生成 Parcel TextureAsset、
  MaterialAsset（非灰色纹理）、带 skinVertices 的 MeshAsset、RawFileAsset `.ab` 和
  引用这些 GUID 的 SceneAsset；`hbn.asset.humanoid_pack_create` 生成 fixture，
  `hbn.integration.game_humanoid_assets` 用 `--realtime --frames=30` 校验
  SceneLoader 实例化、`AnimatorSystem` RawFile 加载、`SkinBinding` 采样与
  `--expect-animation-samples=1`；`game_humanoid_render/pixels` 在 D3D11 截图并
  校验 skin 与背景像素。实际 GLB 的 Parcel glTF import 已验证产出
  13 MeshAsset/11 MaterialAsset/SceneAsset/AnimationClipAsset；最后一项到引擎
  RawFile `.ab` 的离线转换与骨骼顺序重映射仍未实现，属于回退项。
- 物理：`hbn.physics.*` 验证 Jolt 动态箱体落到静态地面、动态 Transform 写回、组件移除销毁 body、sensor 接触事件、layer/mask 与 ignore 的射线查询（含表面法线）、施力/冲量/角冲量与线/角速度读写、Jolt CharacterVirtual 坠落/行走/teleport/地面状态，Fixed/Hinge/Distance 约束的创建、统计与销毁、ECS `Joint` 的自动创建/移除、场景/Prefab 往返与实体引用重映射、Ragdoll 骨骼物理组件/约束的构建与清理（含 C# callback 参数）、ECS `Ragdoll` 自动创建/配置更新/移除与 Prefab 骨骼引用重映射、WheeledVehicle 创建/输入/销毁、转向角对横摆的影响、刹车扭矩对减速的影响（含 C# callback 每轮调参与引擎/差速器/防倾杆参数与 ECS `WheeledVehicle` 自动同步/移除）、双面 Mesh 的反面射线命中与薄墙两侧动态箱体阻挡、Mesh Collision Settings 场景往返与 SceneResolve 携带、CompoundCollider 多 part 单 body 坠落/接触与单形状 Collider 优先级、ConvexHull 落地与退化输入 Box fallback、离线凸分解预算/sidecar roundtrip/过期 source 拒绝与 CompoundCollider 运行时装载、Mesh Collider 烘焙三角形网格落到动态箱体，以及 ECS `CharacterController` 的自动创建/移动/Transform 写回/组件移除清理和动画根运动暂存消费；`hbn.animator.*` 的根运动用例覆盖直接 Transform 写回及有 `CharacterController` 时的暂存路径。`script physics api delegates raycast and rigid body operations` 覆盖 C# `Physics.Raycast`、force/impulse/torque、velocity 读写、joint create/has/destroy、Character create/move/state/teleport/destroy 和 host callback 参数。2D `hbn.physics2d.*` 覆盖动态落地/冲量、层掩码与层碰撞矩阵、sensor、单向平台、Polygon、关节、Wheel、车辆装配、joint 调试快照、角色与运动平台；2D 场景/Prefab 与 C# 组件桥走同一组 `physics` lane 用例。
- 场景加载：`hbn.scene.*` 验证 24 类 Parcel 组件映射、名称/层级/变换、PersistentId
  分配器预留、CharacterController/Joint/WheeledVehicle/Ragdoll/CompoundCollider 场景/Prefab 往返、Joint/WheeledVehicle/Ragdoll 实体引用重映射、损坏组件整体回滚，以及损坏 Parcel 场景字节的失败路径；
  `hbn.asset.asset service loads a packaged scene through the scene loader` 覆盖
  `AssetKind::Scene` 异步加载后实例化到 World。
- 场景设置：`hbn.asset.scene settings load and map packaged assets` 打包 5 类设置资产并
  经 GUID 异步加载，校验 pipeline/frame/postprocess/shadow/volumetric fog 映射、
  frame bit 查询、无引用默认 profile 和缺失设置资产失败路径。
- 场景写回：`hbn.scene.scene writer round trips a world` 验证 World→SceneData→编码→
  解码→World 后实体数、名称、层级、变换和组件值一致，并校验 `AudioReverbZone`
  与 AudioSource 的 bus/priority/occlusion 通过原生 `AudioSourceMixComponent` /
  `AudioReverbZoneComponent` 往返（旧 `HBN.Audio.*` Script 仍可加载）；
  `hbn.scene.scene envelope migrates older format versions` 验证 0→1 迁移链及未来版本拒绝；`hbn.scene.scene save preserves prefab sources` 验证 HBNS `PrefabSource` 元数据保存/恢复；
  `hbn.scene.scene and prefab round-trip video players` 验证 metadata v4 的
  `VideoPlayer` 字段、瞬态 seek 清理及 eager/deferred/Prefab 往返。
- 原子保存：`hbn.scene.scene writer saves atomically and preserves the previous file`
  验证临时文件写入/替换、二次覆盖、替换失败时旧文件与目录内容不变；平台测试覆盖
  `IFileSystem::replaceFile/removeFile`。
- 渲染 ECS 基础：`hbn.render.transform composes hierarchy translation, rotation, and scale`
  校验根到叶 TRS；`hbn.render.transform rejects a cyclic hierarchy` 校验失败不写入；
  `hbn.render.ECS bridge extracts renderables and rebuilds batches` 校验 RenderWorld
  提取、batch 分配和实体移除后的重建；
  `hbn.render.ECS bridge draw source exposes batched draw items` 校验 opaque batch 的
  DrawItem、共享实例缓冲和 transparent 逐实例展开。
  `hbn.render.ECS bridge draw source emits every mesh submesh` 校验多 submesh 独立
  material/index range 与 opaque/transparent 混合拆分；
  `hbn.render.ECS bridge packs per-entity material property overrides` 校验
  `MaterialPropertyRegistry` 接入后 `_BaseColor`/`_Metallic` 组件进入
  `instancePropertyMask`，属性移除后 mask 归零（1/1、14 assertions）。
- HDRP 材质覆盖：`hbn.scene.hdrp_sync` 验证 `MaterialPropertyBlock` 生成/清除
  variant material；`hbn.render.hdrp_material_override_d3d11` 使用新 golden
  校验 D3D11 输出；既有 `hbn.render.hdrp_smoke_d3d11` 保持 0-diff。
- 场景解析：`hbn.asset.render asset registry materializes a packaged scene` 同时验证
  `SceneResolveSystem` 写入 `MaterialMeshInfo`/`RenderBounds`/`RenderFilterSettings`、
  全部 submesh 材质解析、未注册材质跳过，以及移除 `MeshRenderer` 后组件清理；
  `hbn.asset.render asset registry truncates scene sprites` 验证 `sceneSpriteCount`
  与 `truncateSceneSprites` 的边界行为，供游戏侧逐帧 VFX sprite 截断使用。
- Prefab：`hbn.scene.prefab instantiates a template world repeatedly` 连续实例化 100 个
  三实体 Prefab，校验 300 个实体、100 个根、ID 唯一、层级/变换/Skin 重映射和
  `PrefabSource`；`hbn.scene.prefab encodes and decodes a template` 验证 HBPF 保存/恢复；`hbn.scene.prefab preserves nested prefab sources through encode and decode` 验证 v2 嵌套来源表与直接/延迟实例化；`hbn.scene.prefab applies and reverts nested instance overrides` 验证按层级匹配的嵌套属性 Apply/Revert；`hbn.scene.prefab queues command-buffer instantiation` 验证延迟命令缓冲路径；`hbn.scene.prefab extracts a subtree and rejects invalid parents`
  校验子树提取、目标父节点和非法父节点零残留。
- 最小引擎冒烟：`hbn.integration.min_smoke` 运行 `hbn_min --smoke`，验证 CommandBuffer
  创建/销毁与 `PersistentId` 查找。
- 插件生命周期：`hbn.plugin.plugin load/unload cycles release all registrations` 连续
  10 轮加载/卸载，检查实体、调度器、组件/资产类型登记全部清理。
- 插件 V1/V2：`hbn.plugin.*` 24 个 V1/V2 用例覆盖多插件、依赖、热重载、异常/SEH、
  配额、看门狗、detach 泄漏、hostRefs/sticky 和 reload busy；`plugin_smoke` 与
  游戏 `--plugin` 覆盖真实 DLL。
- V3 sandbox：插件 `hbn.plugin.*` 共 50 个用例、1835 assertions
  （Debug/Release），其中 26 个前瞻用例覆盖 IPC 帧/hello、命令队列、World applier、
  shared-memory/component snapshot、deterministic protocol fuzz、资产命令桥与
  allowed roots、插件路径和 `--plugin-root` 前缀校验、UTF-8 DLL 路径和 host
  参数校验。平台 `hbn.platform.*` 共 35 个用例、533 assertions，
  覆盖 Job Object、匿名/命名管道、受限低完整性 token、AppContainer
  profile/package SID、跨进程 snapshot、AppContainer named-pipe/shared-memory
  helper、子进程写入的 result snapshot、queued `SandboxCommand`→`Ack` IPC
  round-trip、`IpcFrameStreamDecoder` 重组的 Ack/Log/Heartbeat 事件流、typed
  Log/Heartbeat/Stop/Error 事件 wire 与序号校验、`SandboxHostSession`
  handshake/command/event 路由、正式 `hbn_plugin_host` 加载真实 hello DLL 并通过
  HostApi command/ack 驱动宿主实体与组件、每帧 input/result component snapshot
  同步、AppContainer 下真实 plugin host 的 DLL 加载与双向 snapshot、child host
  的默认 DLL 搜索目录限制、插件路径 canonical/UNC/traversal/reparse 校验，以及
  runtime/host 对插件根目录白名单的拒绝和放行校验、`SandboxHostController` 的
  stop/restart、超时 terminate 和 child 崩溃检测、`SandboxPluginRuntime` 的
  attach/tick/stop、AppContainer 文件 ACL 的
  dual-principal（当前用户 + package SID）拒绝/放行测试、无网络 capability 时
  AppContainer 对 loopback 连接失败，以及 capability allowlist 注入 child token
  的测试。V3 未接入默认插件加载，也不是安全沙箱；
  `-Mode sandbox -Agent <name> -Ninja` 的 CPU lane 已通过 88 个 CTest；游戏/编辑器
  另有 `hbn_slow_plugin` sandbox smoke。

### 5.1 动画资产回退开关与未做项

- `HBN_BUILD_ANIM_COMPRESS=OFF` 跳过 `.abh` 工具；`--no-adaptive-epsilon` 关闭
  verify 超差重试；无 AnimancerCpp 时 `hbn_animation` stub 必须通过。
- 人形正式路径不可用时，`AssetScene` 保留 fallback mesh；开发期仍可用
  `hbn_render_smoke --scene=humanoid --humanoid-mesh` 验证临时网格，但不得作为发布资产。
- 未做：时间/TRS 量化、损坏 `.abh` 自动回退原 `.ab`、按 chunk 独立流式读取、
  Parcel `AnimationClipAsset` → RawFile `.ab`/骨骼顺序重映射、动画图、C# 动画参数
  API、动画 LOD 与渲染 LOD 共用距离、跨系统 Clip 引用计数。

## 6. Sanitizer 与静态检查

| 平台 | 工具 | 范围 |
|---|---|---|
| Windows | `/fsanitize=address` | 单元/契约测试 |
| Linux | ASan + UBSan | 单元/集成 |
| Linux | TSan（可选） | 资产/线程相关 |
| 全部 | clang-format、clang-tidy（bugprone/performance） | 引擎自有代码 |
| 全部 | 平台宏泄漏、依赖边界脚本 | 每次提交 |

## 7. 发布演练

`tools/release.ps1` 已在 `build/render-smoke` 上跑通：全量 `259/259`、sample
资产打包、包内 headless 冒烟、PDB 收集、发布 ZIP 与
`SHA256SUMS`/`release-manifest.json` 生成。Windows 发布构建使用
`HBN_MSVC_DEBUG_INFO=ON`（默认），并给 `hobi_new_game` 加 `/DEBUG:FULL`；
干净机器和 1 小时 soak 步骤见 `docs/19-release-rehearsal.md`。

## 8. CI 任务与预算

| Job | 预计时长 | 必过 |
|---|---|---|
| rules（规则 + 工具 self-test） | 2min | 是 |
| windows-full（fetch 模块 + ctest） | ≤120min | 是 |
| linux-headless（`hbn_min` + ctest） | ≤60min | 是 |
| macos-headless（arm64 `hbn_min` + ctest） | ≤60min | 是 |
| golden（Windows D3D11/Vulkan） | 15min | 冒烟与 reference 基线已接入；每日 runner 后置 |
| perf | 30min | 每日（后置） |
| fuzz | 2h | 每周（后置） |

## 9. 失败处理

- 主分支红：30 分钟内回滚或修复，不允许带红合并。
- Golden 差异：先判断是否为预期改动；预期改动需更新 reference 并在 PR 说明。
- 性能回归：先定位系统级 zone，再定位数据结构；禁止直接放宽阈值。
- 不稳定测试：标记 `flaky` 并限期修复；不得长期跳过。

## 10. 完成定义（测试部分）

1. 新逻辑有对应单元测试。
2. 模块变更通过契约测试与禁用矩阵。
3. 渲染变更附 golden 证据。
4. 性能相关变更附 Tracy/基准数据。
5. 不引入新的不稳定测试。

## 11. VFX 便携预览与测试

- CPU 粒子积分已接入 `hbn::jobs`：`VfxSimulation::step` 在粒子数 >= 16384 时并行，
  发射/删除/GPU 提交仍串行；新增 `hbn.scene.vfx particle integration matches serial execution with jobs`
  验证串行/并行逐粒子一致。
- 粒子基准：`hbn.vfx.bench_particles`（默认 50000 particles）输出 serial/parallel/p50；
  本地 16 线程测得 16k 粒子 Debug 约 5x、Release 约 1.5-2.2x，50k 粒子
  Debug 约 4.7-5x、Release 约 4-6x，200k 粒子受内存带宽限制约 1.7-2x；
  共享宿主噪声下仍按预算与 p50 观察。

VFX 便携后端当前单测为 12 个用例 / 117 个断言（含显式相机 basis、父层级 world transform、softDistance、`.vfx.json` 解析/文件加载、playOnAwake 与一次性 duration 生命周期覆盖）；
`hbn.vfx.ecs_d3d11`、`hbn.vfx.ecs_soft_d3d11` 与 hdrp CPU/GPU/soft smoke 继续独立运行；
hdrp GPU 用例使用相对 `.vfxb` 和 asset root 验证包内路径。编辑器视口预览的
应用级 smoke 受外部渲染器 WIP shader manifest 影响，恢复后应补截图证据。

软粒子像素证据（只跑 VFX 相关 smoke）：

```powershell
.\build\render-smoke\tests\integration\Debug\hbn_vfx_smoke.exe --occluder --screenshot=build/soft_ecs_on.png
.\build\render-smoke\tests\integration\Debug\hbn_vfx_smoke.exe --occluder --soft-off --screenshot=build/soft_ecs_off.png
```

同命令在 `build/hdrp-adapter/tests/integration/Debug/hbn_hdrp_vfx_smoke.exe`
验证 hdrp CPU 便携路径；ECS/HDRP soft-on center green 明显低于 soft-off。
