# 12 仓库、许可证与发布

发布演练、符号收集与干净机器验证见 `docs/19-release-rehearsal.md`。

## 1. 仓库现状（核实日期 2026-11-30）

| 本地目录 | git | 远端 | 远端 HEAD | 本地状态 |
|---|---|---|---|---|
| `E:\Learn\ecs-graphics` | 有 | origin 已配置 | `ecs_bgfx_render.git` main = `31483f1` | 与远端一致；GPU pick/clear/docking 与 shader pack 已提交 |
| `E:\Learn\Parcel` | 有 | origin 已配置 | `resource_manager.git` main = `4c7a0cf` | 与远端一致，工作区干净 |
| `E:\Learn\hdrp-bgfx` | 有 | `render_bgfx.git` master | `be1ed57` | 与远端一致，90 个未提交文件 |
| `E:\Learn\InputSystem\CppInputSystem` | 有（父仓库 `E:\Learn\InputSystem`） | `input_system.git` main | `ed714d8` | 发布树含 `INSYS_BUILD_BACKENDS`；父仓库为 Unity fork |
| `E:\Learn\AnimancerPro\AnimancerCpp` | 有（父仓库 `E:\Learn\AnimancerPro`） | `hobi_animator` main | `0b33e8e` | 父仓库 master `d19d582`；`AnimancerCpp/` 与发布树 0 diff |
| `E:\Learn\com.unity.cinemachine\CineRig` | 有（父仓库 `E:\Learn\com.unity.cinemachine`） | `cine_camera` main | `0a642ab` | 父仓库 main `59603d3`；`CineRig/` 与发布树 0 diff |
| `E:\Learn\TimelineCpp` | 有 | origin 已配置 | `hobo_timeline.git` main = `3d1302a` | 与远端一致，工作区干净 |
| `E:\Learn\hobi_new` | 有 | 待建 | - | 已初始化；初始提交 `13b3b15`，LFS 已启用，vendored imgui 已入库 |

结论：模块仓库已止血；剩余为 hdrp-bgfx 分批提交、LICENSE/公告文件、引擎仓库初始化。

## 2. 迁移步骤

### 2.1 ecs-graphics

```powershell
cd E:\Learn\ecs-graphics
git log --oneline -5
git status
# 已推送至 31483f1（含 scene streaming/reflection probe、GPU pick/clear/docking 与 shader pack）
```

建议提交批次：

1. `renderer: sync ECS draw source, occlusion and picking`
2. `ecs: transform/bounds/LOD/motion systems and tests`
3. `ecs_gpu: instance store, batch builder, upload`
4. `docs: architecture and milestone checklists`
5. `tools: benchmarks and smoke tools`

### 2.2 Parcel

```powershell
cd E:\Learn\Parcel
git log --oneline -4
git status
# 已推送 f48f388..4c7a0cf；后续按批次继续提交
```

禁止重新 `git init` 或强推覆盖远端历史。

### 2.3 hdrp-bgfx

- 90 个未提交文件按 `render/vfx/docs/build` 分批提交，推送 `render_bgfx` master。
- 该仓库仅作为上游参考与 VFX 来源，不参与引擎构建。

### 2.4 input / anim / camera / timeline

远端已存在，按「已有远端」处理：

| 本地模块 | 所在 git 仓库 | 发布远端 | 处理 |
|---|---|---|---|
| `CppInputSystem` | `E:\Learn\InputSystem`（Unity fork，`develop 79858c25c`） | `input_system.git` main `ed714d8` | 已发布 `INSYS_BUILD_BACKENDS`；发布树与本地代码一致 |
| `AnimancerCpp` | `E:\Learn\AnimancerPro`（master `d19d582`） | `hobi_animator` main `0b33e8e` | 本地子树与发布树 0 diff，无需操作 |
| `CineRig` | `E:\Learn\com.unity.cinemachine`（main `59603d3`） | `cine_camera` main `0a642ab` | 本地子树与发布树 0 diff，无需操作 |
| `TimelineCpp` | `E:\Learn\TimelineCpp` | `hobo_timeline.git` main `3d1302a` | 已推送，工作区干净，无需操作 |

注意：

- 发布仓库是子树仓库（根目录就是模块内容），本地目录位于上游父仓库内部；不要把父仓库历史直接推到发布仓库。
- 本地目录名与仓库名不一致（`CppInputSystem` -> `input_system`，`AnimancerCpp` -> `hobi_animator`，
  `CineRig` -> `cine_camera`，`TimelineCpp` -> `hobo_timeline`），CMake 变量仍用本地路径。
- anim/camera 的父仓库 ahead 提交只是包装历史，模块树已与发布 HEAD 一致，不应据此改 pin。
- input/anim/camera 的发布 HEAD 均已与 `deps.lock.json` 对应；input 的 backend 拆分已包含。

每个仓库补齐：`.gitignore`、`LICENSE`(MIT)、`THIRD_PARTY_NOTICES.md`、首次提交。

`.gitignore` 至少包含：`build*/`、`out/`、`Binaries*/`、`.vs/`、`*.pdb`、`*.user`、
`CMakeUserPresets.json`、`vcpkg_installed/`。

## 3. 分支与版本

- 默认分支 `main`（hdrp 保持 `master`）。
- 保护：禁止直接推送；CI 必须通过。
- 分支命名：`feat/<scope>`、`fix/<scope>`、`docs/<scope>`。
- 标签：`v0.x.y`；beta 为 `v0.9.0`，正式 `v1.0.0`。
- `deps.lock.json` 中的 commit 必须对应已推送提交。

## 4. 许可证与合规（MIT）

每个仓库需要：

- `LICENSE`：MIT 全文。
- `THIRD_PARTY_NOTICES.md`：列出直接与间接依赖、许可证、链接方式。
- `CONTRIBUTING.md`：DCO 或 CLA（二选一，beta 前定）。
- `SECURITY.md`：漏洞报告渠道。
- `CODE_OF_CONDUCT.md`（公开仓库建议）。
- `CHANGELOG.md`：Keep a Changelog 格式。

重点许可证：

| 依赖 | 许可证 | 处理 |
|---|---|---|
| openal-soft | LGPL-2.0 | DLL 动态链接、可替换、附源码获取方式 |
| FFmpeg（后置） | LGPL-2.1+ | 动态链接、禁 GPL 组件、附 notices；H.264 单独评估 |
| bgfx/bimg/bx | BSD-2 | 保留版权声明 |
| entt / glm / spdlog / tracy / RmlUi / sol2 / doctest | MIT/BSD | notices |
| Jolt Physics | MIT | notices；运行时 Jolt.dll 动态链接 |
| Box2D | MIT | notices；可选 2D 物理，运行时 box2d.dll 动态链接 |
| flatbuffers | Apache-2.0 | notices + 专利条款 |
| recastnavigation | zlib | notices；PRIVATE 静态链接（vcpkg，后 Beta AI 导航） |
| behaviortree-cpp | MIT | notices；PRIVATE 链接（vcpkg，后 Beta 行为树） |
| minitrace | MIT | notices；behaviortree-cpp 传递依赖 |
| tinyxml2 | zlib | notices；behaviortree-cpp 传递依赖 |
| kcp | MIT | notices |
| Python / .NET | PSF / MIT | 运行时分发说明 |

### 4.1 当前缺口（M0 补齐）

- 仅有 `CineRig` 带根目录 LICENSE；`ecs-graphics`、`Parcel`、`input_system`、
  `hobi_animator`、`hobo_timeline` 均无根目录 LICENSE（Parcel 只有 third_party 自带）。
- M0-01 为前五个仓库补 MIT `LICENSE` + `THIRD_PARTY_NOTICES.md` 占位。
- `hdrp-bgfx` 仅作上游参考，发布前再决定是否补许可证与公开源码。
- 详细清单见 `docs/18-preflight-checklist.md` 第 4 节。

## 5. 改名 backlog（本阶段不执行）

公开前需评估以下命名（D013：先不改）：

| 现名 | 风险 | 建议动作 |
|---|---|---|
| `AnimancerCpp` / `anim::` | Animancer 是商业 Unity 插件名 | 改产品名与仓库名；保留 `anim::` 可评估 |
| `TimelineCpp` | Unity Timeline 源码授权限制 | 溯源审查；改名；文档去除 Unity 引用 |
| `CineRig` | Cinemachine 是 Unity 商标 | 名称本身可用，删除 Cinemachine 引用 |
| `hdrp-bgfx` | HDRP 是 Unity 商标 | 不作为公开产品名；公共渲染器为 `ecs_bgfx_render` |
| `HDRPMaterialProperty*`、`Unity_*` 组件名 | 与 Unity 命名一致 | 评估重命名成本（涉及 shader uniform）；至少加 NOTICE 说明 |

IP 审计要求：

1. 每个模块记录代码来源与作者。
2. 明确哪些是 clean-room 行为重实现，哪些参考了公开文档。
3. 未确认来源的模块在确认前不发布源码（可先发布二进制或仅内部使用）。

## 6. 发布流程（beta）

1. 冻结 `main`，跑全量 CI（三平台编译、golden、perf）。
2. 更新 `CHANGELOG.md` 与版本文档。
3. 打 tag `v0.9.0`。
4. 生成 Windows 包（zip/安装器）、符号文件、LICENSE/NOTICE。
5. 上传 release，附构建说明与已知问题。
6. 归档 `deps.lock.json` 与工具链版本。

## 7. 备份与恢复

- 所有模块每日推送远端；本地 `E:\Learn` 不是唯一副本。
- `ecs-graphics` 的预编译 shader pack（`renderer/shaders/build.zip`）随仓库发布，确保 fetch 构建不依赖本机 shader 编译。
- 每季度验证一次「干净机器克隆 + 构建 + 跑示例」。
