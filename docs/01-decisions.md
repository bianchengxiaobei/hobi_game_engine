# 01 决策记录（ADR）

状态为「已定」的决策是实现约束；修改需新增一条决策并说明迁移影响。

| ID | 决策 | 理由 | 后果 |
|---|---|---|---|
| D001 | entt 为唯一世界模型，每会话一个 `hbn::World` | 统一数据访问、零拷贝提取、编辑器可隔离 | 所有子系统必须围绕 registry 设计 |
| D002 | 渲染器唯一真源为 `ecs-graphics/renderer`（hdrp-bgfx fork），冻结 | 该 fork 已有 EcsDrawSource/遮挡/拾取/间接绘制 | hdrp-bgfx 上游只取 VFX 等独立组件，不双线维护 |
| D003 | 窗口用 `hbg::Window`，补 `glfwWindow()` 供 insys 挂接 | 一套窗口、一条输入链路 | 对 fork 有一处小补丁，需记录 |
| D004 | 物理 v1 空实现 `IPhysicsWorld` | 聚焦渲染/资产/玩法闭环 | CineRig 碰撞类效果在 beta 关闭 |
| D005 | 脚本 C# 优先（CoreCLR），Lua/Python 后置 | 团队习惯与玩法效率；本机 .NET SDK 9 可用 | 脚本 ABI、PropertyBag、热重载必须一次设计对 |
| D006 | 音频 openal-soft，DLL 动态链接 | 本地源码可用、EFX/HRTF 完整 | LGPL 合规：可替换 DLL + NOTICE |
| D007 | 运行时 UI 用 RmlUi，复用 insys_ui_rmlui | 已有桥接与文本排版 | 需新增 bgfx UI 渲染 pass |
| D008 | 视频 FFmpeg + VP9/Opus，beta 后置 | 跨平台、免专利费 | H.264 需单独授权评估；beta 不含视频 |
| D009 | 模块 = 静态模块 + DLL 插件双轨 | 内置性能与第三方扩展兼顾 | 插件只能用 POD 组件与 HostApi，不做 entt 跨 DLL |
| D010 | 依赖锁定 `deps.lock.json`，开发走本地路径，CI 走 FetchContent | 单机开发便利 + CI 可复现 | 禁止在两处写死版本 |
| D011 | 第三方用 vcpkg manifest 统一，CRT 全工程 `/MD` | insys 已依赖 vcpkg；anim/Timeline 强制 `/MT` 会冲突 | 父工程覆盖 anim/Timeline 的 CRT 属性 |
| D012 | 平台：Windows 运行，Linux/macOS 编译 + headless 常绿 | 单人 12 个月无法三平台运行时验证 | Metal/Linux 运行时后置；Capability 层 M4 先做 |
| D013 | MIT 开源；本阶段不改名 | 开源决策已定，改名影响面大 | 公开仓库暂保留 Animancer/Timeline/CineRig 等名字，风险登记 |
| D014 | 地形/水/植被/VFX/网络/AI 后置 | 保编辑器+玩法闭环 | beta 不含大世界内容特性 |
| D015 | 编辑器 ImGui 内嵌，beta 只做 v1 清单 | 开发效率最高 | 不做完整资产编辑流水线 |
| D016 | 场景权威格式为 Parcel SceneAsset；文本变体后置 | 复用已有格式与工具链 | 二进制场景对 Git 不友好，先用 lock 流程 |
| D017 | 全工程唯一 entt（`E:\Learn\entt` 3.13） | 避免组件类型跨库不等价 | Parcel 必须指向同一份 entt |
| D018 | 不使用 `hbg::ecs::World` 包装，只用其自由函数 | 其 `m_size` 在直接 destroy 时漂移 | 引擎自持 `entt::registry` |
| D019 | 实体稳定标识用 `hbn::PersistentId`（u64） | 脚本/异步/存档/相机都需要跨帧句柄 | 场景实体沿用 Parcel `SceneEntityId` |
| D020 | 结构变更只经 CommandBuffer，在 EndFrame flush | 保证遍历稳定、为并行留空间 | 系统内不得直接 create/destroy |
| D021 | 系统调度声明式读写集 + 顺序执行 | 单人可调试；为 M9 并行留接口 | debug 下校验读写冲突 |
| D022 | 渲染组件直接暴露给脚本/编辑器（经 `hbn::components` 别名） | 零复制、编辑器所见即所得 | 渲染器组件变更即对外 API 变更，需冻结别名 |
| D023 | 场景实例化由引擎自研 `hbn::scene::SceneLoader` 完成，不使用 `parcel_entt::EnttSceneLoader` | 后者硬编码写入 Parcel DTO 组件（`parcel::scene::TransformComponent`、`parcel_entt::SceneEntityComponent`），导致同一 registry 出现两套变换/组件词汇；实例化线程可经 `AssetSystem::Update` 控制在主线程，但组件污染不可接受 | 场景加载用 `LoadAssetAsync<SceneAsset>` 后在主线程实例化；不链接 `parcel_entt` |
| D024 | 动画调色板采用「每动画实例一份动态 `asset::Skin`」 | `EcsBatchDrawSource` 按绘制项的 `asset::Skin` 每帧上传矩阵；`ecs_asset::AssetRegistry::addSkin` 与可变 `skin(handle)` 支持运行时更新 | 每实例内存为 boneCount×64B；实例数极大时再评估绘制项 palette 偏移方案 |
| D025 | 不链接 `parcel_hbg`；在 `hbn::asset` 内自研 Parcel→hbg 适配层 | 2026-11-23 实测：`parcel_hbg` 按旧渲染器 API 编写，对 fork 编译失败（`TextureWrap/TextureFilter/SkinVertex` 缺失，`PipelineSettings/ShadowSettings` 字段漂移），且包含与 D023 冲突的 `SceneRenderBridge` | 只链接 `parcel_runtime/parcel_assets/parcel_serialize`；材质化、设置映射、shader pack 落盘都在引擎侧实现 |
| D026 | 全工程只允许一份 GLFW 与一份 ImGui；ImGui 固定为 vendored `v1.92.8-docking` | 渲染器自带 GLFW/ImGui，insys 与编辑器若再引入会产生同名 target/重复符号；编辑器需要停靠 | `third_party/imgui`（commit `b61e563`）；`HBG_IMGUI_DIR` 指向它；GLFW 通过 renderer/insys 的 `TARGET glfw` 守卫统一（已验证） |
| D027 | 公开前每个仓库必须有 MIT LICENSE 与 THIRD_PARTY_NOTICES | 与 D013 开源决策配套；当前仅 CineRig 有 LICENSE | M0 补齐；IP 溯源未完成的模块暂不公开源码 |
| D028 | 模块以「库模式」嵌入引擎；demo/test/tool 仅在模块独立开发时构建 | 引擎不应产出模块可执行文件，但模块仍需保留独立测试便利 | 引擎 `add_subdirectory(... EXCLUDE_FROM_ALL)` 并强制模块选项 OFF；insys 的 GLFW/RmlUi 库已拆到 `INSYS_BUILD_BACKENDS` |

## 变更流程

1. 新决策以 `D0xx` 追加，不删除旧条目。
2. 若推翻旧决策，注明「取代 D0xx」，并列出代码/文档迁移清单。
3. 任何决策变更必须同步更新受影响的 `docs/` 与里程碑。
