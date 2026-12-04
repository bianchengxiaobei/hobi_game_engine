# 00 定位、范围与成功标准

## 1. 定位

`hobi_new` 是一个 C++20 实时 3D 游戏引擎，面向桌面 Windows，架构以 entt 为唯一世界模型，
渲染基于 bgfx（D3D11 / Vulkan，macOS 预留 Metal），资产管线复用 Parcel，动画复用 anim，
相机复用 CineRig，输入复用 insys。

开发约束：单人、12 个月交付 beta、MIT 开源、代码量可维护优先于功能数量。

## 2. Beta 定义

Beta 是可被外部开发者下载、构建、打开示例工程并完成「编辑 -> 运行 -> 出包」闭环的版本，包含：

1. 示例工程：地形外的室内/室外小场景，含静态网格、骨骼动画角色、虚拟相机、C# 玩法脚本、
   音效与 3D 定位声源、RmlUi HUD。
2. 编辑器：层级、检查器、视口 gizmo、PIE、资产浏览器、undo/redo、控制台/统计、打包入口。
3. 运行时：SceneAsset 加载、ECS 渲染、动画、相机、音频、UI、C# 热重载、存档/读档。
4. 工程化：三平台编译 CI、Windows 运行、golden 截图回归、1M 静态实体基准、发布包。

## 3. 范围与砍线

### 3.1 进入 beta

| 领域 | 内容 |
|---|---|
| 核心 | World、SystemScheduler、CommandBuffer、PersistentId、模块系统、PAL |
| 资产 | Parcel 运行时、流式队列、AssetHandle、依赖与引用 |
| 场景 | SceneAsset -> 组件桥 -> registry、存档回写、Prefab（第二 World） |
| 渲染 | ECS 渲染闭环、灯/相机同步、Capability 层、shader pack（dxbc/spirv） |
| 动画 | anim 运行时、palette -> ecs_deform 桥、GPU skin/morph |
| 相机 | CineRig 虚拟相机、混合、LateUpdate 输出 |
| 时间线 | TimelineCpp 与 anim/相机/音频/激活轨集成 |
| 音频 | openal-soft、3D 定位、总线、流式/预加载、基础遮挡 |
| UI | RmlUi 文档、布局、bgfx UI pass、字体与文本 |
| 脚本 | C#（hostfxr/ALC/FlatBuffers）、PropertyBag 热重载 |
| 编辑器 | ImGui 内嵌，见 `docs/10-editor.md` 的 beta 清单 |
| 工程 | vcpkg、deps.lock、三平台编译 CI、诊断、打包 |

### 3.2 后置（beta 之后）

地形、水、植被、HLOD/世界分区、视频播放、VFX 运行时与编辑器、Lua/Python 后端、
Metal/Linux 运行时验证、动态插件热卸载、网络、AI/导航、完整资产/场景编辑流水线、
布料/软体/破坏（P2，v1 范围见 `docs/45-secondary-motion.md`、`docs/46-destruction.md`）、
渲染现代化（P2：PSO 缓存、纹理流送与标准材质 VT、HDR10、Vulkan FSR2 + D3D11 TAAU、
游戏 RenderTarget/2 人分屏；DLSS 仅接口；见 `docs/50-rendering-modernization.md`）、
GI 新特性。详见 `docs/16-post-beta-backlog.md`。

### 3.3 非目标（不承诺）

- 主机、移动端运行时。
- 光追、虚拟几何、Mesh Shader、DDGI。
- 面部动捕、联机大厅、反作弊；布料/软体/破坏的 v1 范围已移入 3.2 P2。
- Unity API/资产/Shader 兼容。

## 4. 成功标准（可度量）

| 指标 | 目标 |
|---|---|
| 渲染基准 | 1080p，RTX 2060 级，参考场景 60fps |
| 静态规模 | 1M 实体静态场景导入与渲染基准通过（与 ecs-graphics 基线一致） |
| 编辑器启动 | 冷启动 < 10s（示例工程） |
| PIE 进入 | < 2s |
| C# 热重载 | 改脚本到生效 < 3s，实体状态不丢 |
| 场景加载 | 示例工程 < 5s（本地 SSD），异步不阻塞主线程 > 2ms/帧 |
| 平台 | Windows D3D11+Vulkan 运行；Linux/macOS 编译 + headless ctest 通过 |
| 稳定性 | 示例工程连续运行 1 小时无崩溃、无持续内存增长 |
| 开源 | 三仓库可公开构建，LICENSE/NOTICE/CI 齐全（改名后置） |

## 5. 目标平台与硬件

- 运行时：Windows 10/11 x64。
- 编译目标：Windows x64、Linux x64、macOS arm64（x64 可选）。
- 图形：D3D11 Feature Level 11_0、Vulkan 1.1；macOS 预留 Metal。
- 最低性能基线：1080p60 / RTX 2060 级独立显卡。
- 构建工具链：VS2022、CMake 3.24+、Python 3（shader/IDL）、.NET SDK（C# 脚本）。

## 6. 质量门槛

- 引擎自有代码零警告（MSVC /W4 /permissive-）。
- 渲染改动必须有 golden 或截图对比证据。
- 每个阶段结束跑一次 `ctest` + 示例 smoke，不得以「下个阶段修」为由跳过。
- 公开 API 变更必须更新文档并在 CHANGELOG 记录。

## 7. 团队与节奏

- 单人开发，12 个月含约 2 周缓冲。
- 每月一个里程碑门禁；任何里程碑超期 2 周触发砍线评审（见 `docs/15-risks.md`）。
- 每月固定一天做「可运行 demo」自检，避免长期不可运行。
