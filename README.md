# hobi_new

C++20、entt-first、模块化、MIT 开源的实时 3D 游戏引擎。

目标是单人 12 个月交付可用 beta：Windows 运行（D3D11 / Vulkan），Linux 与 macOS 保持编译与
headless 测试常绿，编辑器内嵌（ImGui），玩法脚本以 C# 为主并支持热重载。

## 当前状态

| 项 | 状态 |
|---|---|
| 规划文档 | 完成（v1.0，2026-11-23） |
| 依赖锁定 | `deps.lock.json`：6 个模块全部锁定（timeline `92a68e2`） |
| 构建依赖 | M0-03 完成：vcpkg manifest（baseline `3cd21e48`）+ CMake presets，x64-windows 已解析 |
| 代码 | M0-13 完成：Parcel/insys/anim/timeline/CineRig 并入 hbn_full，空 game 冒烟 |
| 下一步 | `docs/14-m0-workplan.md` 的 M0-14 |

## 文档索引

| 文档 | 内容 |
|---|---|
| [docs/00-vision-and-scope.md](docs/00-vision-and-scope.md) | 定位、beta 范围与砍线、非目标、成功标准 |
| [docs/01-decisions.md](docs/01-decisions.md) | 决策记录（D001-D022），实现时不得擅自推翻 |
| [docs/02-architecture.md](docs/02-architecture.md) | 分层、World 模型、阶段、线程、目录、依赖规则 |
| [docs/03-modules-and-plugins.md](docs/03-modules-and-plugins.md) | 模块契约、服务、静态模块与 DLL 插件 ABI |
| [docs/04-ecs-world.md](docs/04-ecs-world.md) | 组件分层、系统表、实体标识、命令缓冲、存档 |
| [docs/05-rendering.md](docs/05-rendering.md) | 渲染器接入、Capability 层、shader pack、提交顺序 |
| [docs/06-assets-and-scene.md](docs/06-assets-and-scene.md) | Parcel 运行时、场景桥、Prefab、资产句柄 |
| [docs/07-animation-camera-timeline.md](docs/07-animation-camera-timeline.md) | 动画桥、CineRig 适配、Timeline 集成 |
| [docs/08-audio-and-ui.md](docs/08-audio-and-ui.md) | openal-soft、音频系统、RmlUi 与文本 |
| [docs/09-scripting.md](docs/09-scripting.md) | C# 宿主、反射绑定、PropertyBag 热重载、Lua/Python 接口 |
| [docs/10-editor.md](docs/10-editor.md) | ImGui 编辑器、PIE、undo、Prefab 模式、验收 |
| [docs/11-platform-build-deps.md](docs/11-platform-build-deps.md) | PAL、vcpkg、CRT、三平台构建与 CI |
| [docs/12-repo-release.md](docs/12-repo-release.md) | 仓库现状、远端迁移、许可证、改名 backlog |
| [docs/13-roadmap.md](docs/13-roadmap.md) | 12 个月里程碑与验收门 |
| [docs/14-m0-workplan.md](docs/14-m0-workplan.md) | M0 逐任务清单（可直接执行） |
| [docs/15-risks.md](docs/15-risks.md) | 风险登记与砍线触发器 |
| [docs/16-post-beta-backlog.md](docs/16-post-beta-backlog.md) | 地形/水/植被/视频/VFX/网络/AI 等后置项 |
| [docs/17-testing-and-perf.md](docs/17-testing-and-perf.md) | 测试金字塔、golden、基准、CI 门禁 |
| [docs/18-preflight-checklist.md](docs/18-preflight-checklist.md) | 开工前核查：已验证事实、必须决策项、待核实项 |
| [AGENTS.md](AGENTS.md) | 实现期编码代理规则与完成定义 |

## 关键约束

- 世界模型只有一个 `entt::registry`（每会话一个 `hbn::World`），结构变更只允许在 `CommandBuffer::flush()`。
- 渲染器唯一真源为 `E:\Learn\ecs-graphics\renderer`（hdrp-bgfx 的 fork，冻结），上游只取 VFX。
- 所有模块可编译期裁剪；新增能力优先做成模块，不改核心。
- 平台差异只允许出现在 `src/platform/backends/<os>/`。
- 本阶段不改任何模块名（AnimancerCpp / TimelineCpp / CineRig / hdrp-bgfx 保持原名）。
- 单人、12 个月 beta：范围以 `docs/00-vision-and-scope.md` 的砍线为准。

## 实现方式

按 `docs/14-m0-workplan.md` 开始，逐里程碑推进；每个里程碑的验收门写在 `docs/13-roadmap.md`。
实现前先读 `docs/01-decisions.md`，实现中遵守 `AGENTS.md`。
