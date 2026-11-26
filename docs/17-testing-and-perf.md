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
| `auto` | 按 git 改动选择 quick/anim/camera/timeline/data/render；跨组时 full | 日常默认 |
| `quick` | `build/win-<config>` 标准链 89 个 | 非动画、非相机、非 Timeline、非资产/场景、非渲染改动 |
| `anim` | 只构建 animation/animator target，跑 22 个单测与基准 | 动画/Animator 逻辑改动 |
| `camera` | 只构建 camera target，跑 6 个单测 | CineRig、相机优先级/混合、follow/lookAt、target group、输出改动 |
| `timeline` | 只构建 timeline target，跑 10 个单测 | Timeline JSON、轨道绑定、暂停/速度/Control 改动 |
| `data` | 只构建 asset/scene target，跑 18 个单测 | 资产、场景加载/写回、SceneResolve、Prefab 改动 |
| `render` | 构建 render/scene/asset target + `hbn_render_smoke`，跑 44 个含 GPU smoke | 渲染、golden、渲染集成改动 |
| `full` | full 目录 141 个 | 跨模块、CMake/依赖、每日、CI、发布前 |

```powershell
.\tools\run-tests.ps1 -Mode auto
.\tools\run-tests.ps1 -Mode anim
.\tools\run-tests.ps1 -Mode camera
.\tools\run-tests.ps1 -Mode timeline
.\tools\run-tests.ps1 -Mode anim -Filter "animator loops a clip sequence"
.\tools\run-tests.ps1 -Mode render -Filter "^hbn\.render\.animated"
.\tools\run-tests.ps1 -Mode auto -DryRun
```

`anim`/`camera`/`timeline`/`data`/`render` 只构建各自 target，不再先跑标准链再跑 full；`full` 直接跑
full 目录，避免标准链重复。`-Filter` 覆盖默认 `-R`，可只跑单个测试。仅文档改动
不跑测试；`-Config Debug` 切 Debug，`-SkipBuild` 跳过构建。开发迭代选一套配置即可，
完整 Debug/Release 矩阵由 CI 和每日任务覆盖。纯动画逻辑改动不需要跑 GPU smoke；
需要验证 animated golden 时用 `-Mode render -Filter "^hbn\.render\.animated"`。

## 3. Golden 策略

- 每个渲染改动至少覆盖：D3D11 与 Vulkan 各一张截图。
- 参考图来源于 `ecs-graphics` baseline；同后端要求 0 像素差异。
- 跨平台/跨驱动允许容差（默认 0.1% 像素、单通道差 <= 2），但必须在报告中说明。
- 固定：分辨率、相机、时间、随机种子、shader 版本、驱动版本。
- 失败产物保存实际图、diff 图、场景与参数，便于复现。
- Windows 有两类已接入基线：
  - `tests/golden/hbn_render_smoke.png`：HBN 自生成 ECS cube 冒烟，D3D11/Vulkan 共用。
  - `tests/golden/ecs_graphics_reference_d3d11.png` 与 `_vulkan.png`：用原工具生成
    3-cube lit reference：
    ```powershell
    E:\Learn\ecs-graphics\build\vs2022\tools\RelWithDebInfo\ecs_render_smoke.exe `
      --mode=reference --width=640 --height=360 --frames=5 --backend=d3d11 `
      --screenshot=ecs_graphics_reference_d3d11.png
    ```
    当前两后端均为 3339B，SHA256
    `8ADE6E1F86955E9A93F135B35D127F1D9D8E3610BC69B605485F68455AEB5A39`。
  - `hbn.render.reference_*` 复现同场景并逐字节比较；跨驱动容差 runner 仍后置。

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

## 5. 稳定性测试

- 示例工程连续运行 1 小时：无崩溃、无持续增长（每小时 < 1MB 视为稳定）。
  空场景循环可用 `tools/soak.ps1 -Frames 216000 -SampleSeconds 60` 记录进程内存曲线；
  该命令按 60 FPS realtime 运行约 1 小时。
- PIE 进入/退出 10 次：实体数、资产句柄、脚本实例回到基线。
- 资产加载/卸载 1000 次：`LeakReport` 为空。
- 窗口 resize/最小化/焦点切换 100 次：无崩溃、无渲染错误。
- 热重载脚本 50 次：无 ALC 泄漏、无实体丢失。
- Windows 诊断冒烟：`hbn.diagnostics.crash_dump` 实际触发未处理异常，校验 minidump 生成。
- Windows 渲染冒烟：`hbn.render.smoke_d3d11` / `hbn.render.smoke_vulkan` 经
  `RenderDevice`/`RenderSubmitSystem` 正向渲染一个 ECS cube，相机与灯光由
  `CameraSyncSystem`/`LightSyncSystem` 写入，校验 GPU 实例缓冲、`opaqueInstances=1`、
  `ecsDrawSource=true` 与 `RenderCapabilities` 字段；最后一帧写出 640x360 PNG，校验
  PNG 签名、尺寸、非空，并与 `tests/golden/hbn_render_smoke.png` 逐字节比较；无
  GPU/窗口时以 77 退出并标记 skipped。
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
- Animator 单测覆盖 `clipIndex + fadeDuration` 的 50% Pose 交叉淡化、
  `NormalizedFromStart`、自定义 `fadeCurve`、`sequenceMode=Once/Loop` 自动推进
  与序列边界 End、带骨遮罩的 override/additive 层、层权重 fadeSpeed、状态机 End/Marker 转移、非循环 Clip 的
  `AnimationEventKind::End` 只派发一次，以及 morph 的跨 Clip 淡化、多层 override/additive 混合、
  targetNames/权重变化后的多 morph target 重绑定与层移除恢复基础权重。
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
  clear color/culling mask 输出、rig 销毁清理和 service reset；无 CineRig
  的标准链使用最高优先级 fallback 与相同 Dutch 规则。
- Timeline：`hbn.timeline.*` 用 JSON 资产覆盖 Animation/Activation/Audio/Signal/
  Control 轨道，校验 marker 在 1.5s 触发、seek 不触发 marker、pause 冻结时间、
  speed 缩放时间，以及解码 `.ab` 后 Animation 轨道把 Pose 写入 joint
  `LocalTransform`；同时校验 Activation 命令缓冲在 `endFrame` 移除 `Disabled`，
  Control 轨向绑定 target 与 `searchHierarchy` 子/孙对象发送 Start/SetTime/Stop，
  验证父 Control 轨把嵌套 `TimelinePlayer` 同步到 clip 时间，并覆盖预实例化
  prefab 池与注册的 particle target 适配器。
- Capability：`hbn.render.render device reports no capabilities before initialization`
  校验未初始化设备的 backend/profile 为 Unknown、能力布尔与上限为零，且截图请求返回
  明确错误。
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
- 相机/灯同步：`hbn.asset.camera sync writes prioritized ECS cameras into the render
  scene` 校验 priority 排序、变换/投影字段和缺失 `LocalToWorld` 跳过；
  `hbn.asset.camera pipeline updates rigs before syncing the render scene` 校验
  rig → override → scene 顺序及销毁回退；`hbn.asset.light sync writes ECS lights
  into the render scene` 校验类型、区域/阴影参数、名称、世界矩阵与缺失变换跳过，
  并验证空 World 清空场景列表。
- 全量链接冒烟：`hbn.integration.game_loop` 启动 `hobi_new_game --headless --frames=3`，
  链接 Parcel/insys/anim/timeline/cinerig 后运行空场景循环。
- 帧循环冒烟：`hbn.integration.frame_loop` 验证 3 帧、BeginFrame..EndFrame 顺序与
  present 回调；`hbn.integration.app_window` 在窗口模式下验证 input snapshot。
- 输入冒烟：`hbn.input.smoke` 建立 insys Move/Jump/Fire 快照，注入 W/D/Space 验证移动归一化与跳跃按下/释放；无 insys/窗口时以 77 跳过。
- 窗口状态：`hbn.platform.window_state` 验证 minimize/restore 与 resize/takeResized。
- 资产服务：`hbn.asset.*` 覆盖空 manifest 生命周期、缺失资产、Parcel pack 生成的
  RawFile 异步加载/字节读取/释放、损坏 bundle 失败路径与 `Leaks()`；无 Parcel 时验证
  stub 错误路径。
- 资产材质化：packed Mesh/Texture/Material 加载到 `RenderAssetRegistry`，校验
  texture→material index 重映射、Mesh submesh material、skin weights、morph target、
  GUID→stable id、assetRevision、占位资源和 clear；材质纹理依赖由
  `addMaterialAsync` 排队并自动加载，测试同时测量主线程 service/registry 更新
  并断言单帧 `< 2ms`（本地约 `0.435ms`）。无 hbg 时验证错误路径。
- 示例资产：`hbn.asset.sample_pack_create` 生成 Mesh/Material/Texture Parcel 包；
  `hbn.integration.game_assets` 让 `hobi_new_game` 加载并注册到 RenderScene，
  在 BeginFrame 更新，校验场景计数与退出零泄漏；`hbn_render_smoke` 每帧经
  `CameraPipeline` 同步相机，无 rig 时回退 ECS 相机；`hbn.camera.*` 同步覆盖实体
  follow/lookAt、CineRig 加权目标组与无 CineRig 的 fallback。
- 场景加载：`hbn.scene.*` 验证 15 类 Parcel 组件映射、名称/层级/变换、PersistentId
  分配器预留、损坏组件整体回滚，以及损坏 Parcel 场景字节的失败路径；
  `hbn.asset.asset service loads a packaged scene through the scene loader` 覆盖
  `AssetKind::Scene` 异步加载后实例化到 World。
- 场景设置：`hbn.asset.scene settings load and map packaged assets` 打包 5 类设置资产并
  经 GUID 异步加载，校验 pipeline/frame/postprocess/shadow/volumetric fog 映射、
  frame bit 查询、无引用默认 profile 和缺失设置资产失败路径。
- 场景写回：`hbn.scene.scene writer round trips a world` 验证 World→SceneData→编码→
  解码→World 后实体数、名称、层级、变换和组件值一致；`hbn.scene.scene envelope
  migrates older format versions` 验证 0→1 迁移链及未来版本拒绝。
- 原子保存：`hbn.scene.scene writer saves atomically and preserves the previous file`
  验证临时文件写入/替换、二次覆盖、替换失败时旧文件与目录内容不变；平台测试覆盖
  `IFileSystem::replaceFile/removeFile`。
- 渲染 ECS 基础：`hbn.render.transform composes hierarchy translation, rotation, and scale`
  校验根到叶 TRS；`hbn.render.transform rejects a cyclic hierarchy` 校验失败不写入；
  `hbn.render.ECS bridge extracts renderables and rebuilds batches` 校验 RenderWorld
  提取、batch 分配和实体移除后的重建；
  `hbn.render.ECS bridge draw source exposes batched draw items` 校验 opaque batch 的
  DrawItem、共享实例缓冲和 transparent 逐实例展开；
  `hbn.render.ECS bridge draw source emits every mesh submesh` 校验多 submesh 独立
  material/index range 与 opaque/transparent 混合拆分。
- 场景解析：`hbn.asset.render asset registry materializes a packaged scene` 同时验证
  `SceneResolveSystem` 写入 `MaterialMeshInfo`/`RenderBounds`/`RenderFilterSettings`、
  全部 submesh 材质解析、未注册材质跳过，以及移除 `MeshRenderer` 后组件清理。
- Prefab：`hbn.scene.prefab instantiates a template world repeatedly` 连续实例化 100 个
  三实体 Prefab，校验 300 个实体、100 个根、ID 唯一、层级/变换/Skin 重映射和
  `PrefabSource`；`hbn.scene.prefab extracts a subtree and rejects invalid parents`
  校验子树提取、目标父节点和非法父节点零残留。
- 最小引擎冒烟：`hbn.integration.min_smoke` 运行 `hbn_min --smoke`，验证 CommandBuffer
  创建/销毁与 `PersistentId` 查找。
- 插件生命周期：`hbn.plugin.plugin load/unload cycles release all registrations` 连续
  10 轮加载/卸载，检查实体、调度器、组件/资产类型登记全部清理。

## 6. Sanitizer 与静态检查

| 平台 | 工具 | 范围 |
|---|---|---|
| Windows | `/fsanitize=address` | 单元/契约测试 |
| Linux | ASan + UBSan | 单元/集成 |
| Linux | TSan（可选） | 资产/线程相关 |
| 全部 | clang-format、clang-tidy（bugprone/performance） | 引擎自有代码 |
| 全部 | 平台宏泄漏、依赖边界脚本 | 每次提交 |

## 7. CI 任务与预算

| Job | 预计时长 | 必过 |
|---|---|---|
| rules（规则 + 工具 self-test） | 2min | 是 |
| windows-full（fetch 模块 + ctest） | ≤120min | 是 |
| linux-headless（`hbn_min` + ctest） | ≤60min | 是 |
| macos-headless（arm64 `hbn_min` + ctest） | ≤60min | 是 |
| golden（Windows D3D11/Vulkan） | 15min | 冒烟与 reference 基线已接入；每日 runner 后置 |
| perf | 30min | 每日（后置） |
| fuzz | 2h | 每周（后置） |

## 8. 失败处理

- 主分支红：30 分钟内回滚或修复，不允许带红合并。
- Golden 差异：先判断是否为预期改动；预期改动需更新 reference 并在 PR 说明。
- 性能回归：先定位系统级 zone，再定位数据结构；禁止直接放宽阈值。
- 不稳定测试：标记 `flaky` 并限期修复；不得长期跳过。

## 9. 完成定义（测试部分）

1. 新逻辑有对应单元测试。
2. 模块变更通过契约测试与禁用矩阵。
3. 渲染变更附 golden 证据。
4. 性能相关变更附 Tracy/基准数据。
5. 不引入新的不稳定测试。
