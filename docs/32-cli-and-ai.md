# 32 CLI 化与 AI 开发接入（hobi_cli + hbn_session）

> 状态：实施中，P0/P1 完成，SESSION-001/002/003/004/005/006 + CLI-008/009/010 已完成（2026-12-03）；P2 继续资产与打包
> 决策：D046
> 实施顺序：P0 → P1（2 周纵切）→ P2 → P3 → P4
> 关联：`docs/01`、`docs/02`、`docs/03`、`docs/04`、`docs/06`、`docs/09`、`docs/10`、`docs/13`、`docs/19`、`docs/22`

## 1. 目标

### 1.1 用户目标

- 让 AI 通过 shell 使用 `hobi_cli` 开发游戏：读项目、改场景、写/编译 C#、跑场景、截图、读日志、打包发布。
- 不引入 MCP；不把 LLM/API Key 放进引擎进程。
- CLI 与编辑器共用同一套命令层；编辑器可查看/验收，也可在 Console 重放命令。
- 打包产物能加载并运行完整场景，而不是只跑 VFX/脚本演示。

### 1.2 成功标准

1. `hobi_cli project new` 创建可运行项目。
2. `hobi_cli batch` 批量改场景，事务回滚。
3. `hobi_cli script build` 返回结构化编译错误。
4. `hobi_cli run --screenshot` 输出截图 + JSON 运行报告。
5. `hobi_cli package build` + `hobi_cli package run` 产出可玩包。
6. 编辑器 `--project` 打开同一项目；Console 执行同一套命令。
7. 完整 Parcel import/pack 可用（纹理、shader、text、raw、IES、spritesheet、FBX、glTF）。
8. `hbn_min` 不受影响；模块关闭矩阵通过。

### 1.3 非目标

- 不做引擎内置聊天面板/LLM 客户端（P4 可选）。
- 不做 MCP server。
- 不做引擎内命令沙箱（用户选择允许任意命令；安全边界由 git/审查/审计日志承担）。
- 不做多进程并发编辑同一场景；v1 约定「AI 写、编辑器读」。
- 不做任意 UI 操作自动化；只做命令层。

## 2. 现状与缺口

### 2.1 可复用能力

| 能力 | 位置 |
|---|---|
| World / CommandBuffer / 调度 | `include/hbn/world/world.hpp`、`docs/04` |
| 组件读写、增删、Undo 快照 | `include/hbn/editor/editor_inspector.hpp`、`editor_entity_ops.hpp`、`editor_scene_snapshot.hpp` |
| 场景加载/保存/Prefab | `include/hbn/scene/scene_loader.hpp`、`scene_writer.hpp`、`EditorPrefabPanel` |
| PIE 独立 World | `include/hbn/editor/editor_pie.hpp` |
| C# 编译/热重载/类型查询 | `ScriptCompiler`、`ScriptService`、`ScriptBuildPanel` |
| 固定步长 FrameLoop | `include/hbn/app/frame_loop.hpp` |
| 截图 | `RenderDevice::requestScreenshot` |
| 游戏运行时基础 | `game/main.cpp`（物理、脚本、音频、VFX、资产） |
| 本地化 | `hbn_l10n`、`src/asset/language_pack.cpp`、`src/app/localization_runtime.cpp`、`tools/lang_pack` |
| 打包 | `tools/packager` |
| 完整 Parcel import/pack 库 | `parcel::import`、`parcel::pack` |

### 2.2 阻塞项

1. **完整场景运行时缺失**
   - `game/asset_scene.cpp:258` 的 `initializeScene` 只把场景相机/VFX 实例化到独立 VFX World，主 World 没有场景实体。
   - `hbn_new_game` 的物理/脚本/音频系统跑在主 World，但该 World 没有加载场景。
   - 因此打包后的游戏不能真正播放场景。
2. ~~**打包产物不记录启动场景**~~（PKG-001 已实现 `--scene`/`--report-json`）
3. **编辑器 PIE 只覆盖部分系统**
   - `src/editor/editor_pie.cpp` 只负责复制 World；物理/脚本系统在 `editor/main.cpp`，没有 audio/timeline/UI。
4. **场景设置会丢失**
   - `src/editor/editor_scene_snapshot.cpp` 保存时给 `SceneWriter::write` 传空 settings。
5. **缺少命令层和 CLI**
   - 编辑器逻辑大量在 `editor/main.cpp` 的 lambda 中，不能直接被 CLI 调用。
6. **Parcel CLI 未构建**
   - Parcel 的 `parcel_import`/`parcel_pack` 库可用，但工具链没有统一的项目级入口。

### 2.3 设计结论

- 新增 `hbn_session` 作为唯一运行时组合层。
- 新增 `hbn_editor::SceneDocument` / `EditorCommandService` 作为唯一场景编辑命令层。
- 新增 `hobi_cli` 作为外部 AI/CI 的唯一入口。
- 编辑器 GUI 复用同一命令层；不复制一套编辑逻辑。

## 3. 总体架构

```text
AI Agent / 人 / CI
   │  shell / CI script / editor Console
   ▼
hobi_cli
   ├─ project.* / scene.* / entity.* / component.* / prefab.*
   ├─ script.build/types
   ├─ asset.import/sync/pack/list/info/deps/verify   ← Parcel 全量
   ├─ run / screenshot                              ← hbn_session
   ├─ package.build/run/verify
   └─ release
        │
        ├─ hbn_editor::SceneDocument + EditorCommandService
        ├─ hbn_session::RuntimeSystems / RuntimeSession
        └─ hbn_packager / hbn_new_game / Parcel import+pack

hobi_editor
   ├─ --project 读取 hobi.project.json
   ├─ 场景编辑 / PIE / 视口 / Undo
   └─ Console 执行同一套 EditorCommandService 命令
```

### 3.1 World 与线程规则

- 每会话一个 `World`；CLI one-shot、batch、runtime session 各自一个。
- 编辑器 PIE 使用独立 World；系统与服务不得跨 World。
- CLI 只在主线程访问 registry；不引入 worker 线程访问 entt。
- 所有结构变更经 `CommandBuffer`；CLI 可在命令之间调用 `endFrame(0)`/`flushStructural()`，保证后续命令能 lookup。
- `hbn_session` 不改变 D001/D020/D021；只是把已有系统按 `docs/02` 组合。

### 3.2 模块边界

- `hbn_session` 依赖单个模块，不依赖 `hbn_full`；由根 CMake 把 session 链入 full。
- `hbn_session` 不进入 `hbn_min`；`HBN_ENABLE_SESSION` 默认 ON。
- `hbn_editor` 的命令层不依赖 ImGui；`hobi_editor` 只负责 UI。
- `hobi_cli` 是 app/tool，不是引擎模块；公共头不暴露 Parcel/hbg 类型。
- 公共头只允许 `std::string_view`/`std::string`/POD；JSON 只在实现内部用 Parcel `JsonValue`。

## 4. CLI 契约

### 4.1 调用方式

```powershell
hobi_cli <group> <command> [args] [--json] [--project path] [--dry-run]
```

- 未指定 `--project` 时，从当前目录向上查找 `hobi.project.json`。
- 工具链从 `hobi_cli.exe` 同目录的 `hobi_toolchain.json` 读取；可 `--toolchain` 覆盖。
- `tools/hobi.ps1` 包装器校验 `HOBI_CLI`；未设置时按已知 lane 路径选择最新
  `hobi_cli.exe`，并透传参数与退出码。
- stdout 只输出数据/JSON；stderr 输出日志和诊断。
- `--json` 输出机器可读结果；默认文本模式只用于人。
- `--dry-run` 不落盘；`--audit-log=path` 写 JSONL 审计记录。

### 4.2 输出与退出码

成功：

```json
{"ok":true,"command":"entity.create","result":{"id":"101"}}
```

失败：

```json
{"ok":false,"command":"entity.create","error":{"code":"not_found","message":"entity 999 not found"}}
```

退出码：

| 码 | 含义 |
|---|---|
| 0 | 成功 |
| 2 | 参数/用法错误 |
| 3 | 目标不存在 |
| 4 | 校验失败（场景/资产/配置） |
| 5 | 运行失败（脚本/物理/渲染） |
| 6 | 打包/发布失败 |
| 7 | 工具链/环境缺失 |
| 77 | 截图不可用（headless/无渲染设备） |

### 4.3 命令表（v1）

| 命令 | 主要参数 | 写盘 | 说明 |
|---|---|---|---|
| `schema` | `--json` | 否 | 返回所有命令、参数、类型、是否写盘 |
| `project new` | `--name --dir --template game|minimal` | 是 | 创建项目骨架、项目文件、初始场景；`game` 含示例脚本，`minimal` 不含 |
| `project info` | `--json` | 否 | 返回项目路径、场景、资产根、脚本、工具链 |
| `project validate` | `--json` | 否 | 校验路径、场景、资产清单、脚本工程 |
| `project doctor` | `--json` | 否 | 检查 dotnet/nethost/packager/renderer/Parcel importer/shader/FBX 工具 |
| `scene new` | `--path --template` | 是 | 创建默认 Scene/Player 场景 |
| `scene info` | `--json` | 否 | 实体数、组件数、设置引用、文件路径 |
| `scene describe` | `--depth --filter --components=none|types|full --max-entities` | 否 | 层级树 + 组件摘要 |
| `scene validate` | `--json` | 否 | 缺失资产、重复 ID、非法引用、设置缺失 |
| `scene save` | `--path` | 是 | 原子写回 `.hbnscene`；保留 settings |
| `entity create` | `--name --parent --position --rotation --scale --components` | 是 | 创建实体并可选初始化组件 |
| `entity destroy` | `--id` | 是 | 经 CommandBuffer 销毁 |
| `entity duplicate` | `--id --parent` | 是 | 复制子树 |
| `entity reparent` | `--id --parent` | 是 | 环检测 |
| `entity rename` | `--id --name` | 是 | 修改 Name |
| `entity transform` | `--id --position --rotation --scale` | 是 | 写 LocalTransform |
| `entity enable` | `--id --enabled` | 是 | 增删 Disabled |
| `entity get` | `--id --components` | 否 | 返回实体与组件 JSON |
| `entity list` | `--filter --json` | 否 | 扁平列表，带 parent |
| `component schema` | `--type` | 否 | 字段名、类型、默认值、是否 asset/entity 引用 |
| `component list` | `--entity` | 否 | 已挂载组件类型 |
| `component get` | `--entity --type` | 否 | 组件 JSON |
| `component set` | `--entity --type --json-file/--json-args` | 是 | 部分更新；未知字段报错 |
| `component add` | `--entity --type --json-file` | 是 | 缺失时添加；默认值可覆盖 |
| `component remove` | `--entity --type` | 是 | 移除 |
| `prefab create` | `--root --path` | 是 | P3 |
| `prefab instantiate` | `--guid/--path --parent --position` | 是 | P3 |
| `prefab apply/revert/refresh` | `--instance` | 是 | P3 |
| `batch` | `--file path.jsonl --dry-run --continue-on-error` | 是 | 事务式批量命令 |
| `script build` | `--project --config --output --json` | 是 | 调 `ScriptCompiler` |
| `script types` | `--assembly` | 否 | 返回脚本类/字段元数据 |
| `script attach` | `--entity --class` | 是 | 添加/更新 Script 组件 |
| `asset import` | `--source --output --db --target --jobs --force --dry-run` + shader build 参数 | 是 | 完整 Parcel importer |
| `asset sync` | 组合 | 是 | import + pack |
| `asset pack` | `--config pack.json` + 覆盖参数 | 是 | 完整 Parcel pack |
| `asset list` | `--json` | 否 | manifest 资产列表 |
| `asset info` | `--address/--guid` | 否 | 类型、路径、依赖、bundle |
| `asset deps` | `--address` | 否 | 递归依赖 |
| `asset verify` | `--root` | 否 | `VerifyPackOutput` |
| `input` | `actions/bindings/validate/bake/overrides/rebind/reset/doctor/schema` | 部分 | 见 `docs/42` §8；actions/bindings/validate/bake/overrides/rebind/reset/doctor 已接 |
| `run` | `--scene --assets-root --frames --dt --headless/--window --width --height --screenshot --report-json --input-asset --input-overrides --input-plan --input-report --input-trace --strict-plan --json` | 否 | 运行完整场景；写截图/报告（默认 `build/hobi_cli/run.json`），input plan 另写 `input-report.json`，`--input-trace` 逐帧 JSONL |
| `package build` | `--output --game --packager --config --pack-config --script-class --run --languages --languages-json --base-l10n --default-locale --language --language-settings --languages-root --force` | 是 | 脚本构建 + asset sync + packager + 静态校验；`--run` 可选冒烟 |
| `package run` | `--dir --frames --screenshot --report-json --input-plan --input-report --input-trace --strict-plan --headless/--window --no-audio --language --language-settings --languages-root --default-locale` | 否 | 运行 run.bat，校验退出码/截图/input-report/trace/run.json，并转发输入与语言参数 |
| `package verify` | `--dir` | 否 | 校验 package.json/assets/scene/scripts/input/world/localization |
| `release` | `--version --config --output --zip --frames --screenshot --headless/--window --languages --languages-json --base-l10n --default-locale --language --language-settings --languages-root --remote-manifest --base-url` | 是 | 完整发布流水线，支持语言包与基础 `l10n.json` |
| `editor` | `--project` | 否 | 启动 `hobi_editor` |

完整参数以 `hobi_cli schema --json` 为准；本表只固定命令名和语义。

输入组命令（`input actions/bindings/validate/bake/overrides/rebind/reset/doctor`）与
`run --input-asset/--input-plan/--input-report/--input-trace` 的契约见
`docs/42-input-system-v2.md` §8；schema 已同步本表。

实现状态（2026-12-04）：actions/bindings/validate/bake/overrides/rebind/reset/doctor 已实现；
`run` 已接入 input asset/overrides、JSONL plan、input-report、`--input-trace` 与 strict-plan；
`package run --input-plan` 透传 plan/report/trace 给包内 `hobi_new_game`。测试见
`tests/integration/cli_input_smoke.cmake`、`cli_input_replay.cmake`、`cli_package.cmake` 与
`hbn.cli.input.commands`。

### 4.4 JSONL batch

文件每行一个命令：

```jsonl
{"cmd":"entity.create","args":{"name":"Ground","transform":{"position":[0,0,0],"scale":[20,0.2,20]},"components":{"MeshRenderer":{"mesh":"Assets/cube.gltf#mesh"}}}}
{"cmd":"entity.create","args":{"name":"Player","transform":{"position":[0,1,0]},"components":{"Camera":{},"Script":{"className":"SpinScript"}}}}
```

规则：

- 默认事务式：全部成功才保存；失败回滚并返回行号。
- `--continue-on-error` 时逐条执行，最后汇总错误；是否保存由 `--save-on-error` 决定（默认不保存）。
- 每条结构命令后 flush，保证后续命令能 lookup 到实体。
- 返回 `applied`、`created[]`、`warnings[]`、`failedLine`。
- 成功保存使用临时文件 + 原子替换；失败保留旧文件。

### 4.5 schema 示例

```json
{
  "ok": true,
  "commands": [
    {
      "name": "entity.create",
      "writes": true,
      "args": {
        "name": {"type": "string", "required": true},
        "parent": {"type": "uint64", "required": false},
        "transform": {"type": "Transform", "required": false},
        "components": {"type": "object<type,component>", "required": false}
      }
    }
  ]
}
```

### 4.6 审计与日志

- `--audit-log=<path>` 写 JSONL：时间、命令、参数、结果、耗时、cwd。
- 运行日志默认写 `build/hobi_cli/<command>-<timestamp>.log`；`run` 额外写项目内
  `build/hobi_cli/run.json`（`--report-json` 可覆盖）。
- 不记录资产二进制内容；只记录路径/地址/GUID。
- 实现：命令开始前打开/校验 `--audit-log`（父目录不存在时创建），命令结束后追加一行
  JSONL；写入失败返回环境错误，不静默丢失审计。记录包含 argv、结构化参数、结果 envelope、
  耗时、cwd 和 UTC 时间。

实现状态（2026-12-02）：CLI-005 已完成。`tools/hobi_cli` 提供 `main.cpp`、共享参数/JSON/退出码层和
`commands_*.cpp`，支持 `schema`、`project new/info/validate/doctor`、`scene new/info/describe/validate/save`、
`entity.*`、`component.*`、`batch`。成功输出 `{"ok":true,"command":...,"result":...}`，失败输出
`error.code/message`；退出码按参数、目标、校验、运行时、环境缺失分类。写命令成功后原子保存场景；
`--dry-run` 不落盘。`batch` 默认事务式不保存，支持 `--continue-on-error`/`--save-on-error`。
`project new` 已由 CLI-009 生成游戏模板：项目文件、pack 配置、AGENTS/.gitignore、示例 C# 脚本工程、
模板 glTF 源资产、`asset import` 生成的 cooked/meta/import.db 与 `asset pack` 资产包，以及带
Camera/Light/Cube/Player 的场景。CMake target、
`hobi_toolchain.json` 生成与 `tools/hobi.ps1` 已在 CLI-006 完成。契约 smoke
`tests/integration/cli_smoke.cmake` 已接入 `ctest`（`hbn.cli.smoke`）；`-Mode cli` 已在 CLI-007 完成。
实现状态（2026-12-03）：CLI-008/009 已完成 `script build`、`run` 与游戏模板。`run` 支持 fixed-step、
headless/window、`--screenshot`、`--report-json`，默认在项目内写 `build/hobi_cli/run.json`，截图不可用
返回 77；`project new` 生成的模板可直接 `script build` 和 `run`。

## 5. 项目文件

### 5.1 `hobi.project.json`

```json
{
  "schema": 1,
  "name": "my-game",
  "version": "0.1.0",
  "scene": "scenes/main.hbnscene",
  "assets": {
    "source": "Assets",
    "cooked": "cooked",
    "database": "import.db",
    "root": "build/windows/my_game/0.1.0",
    "package": "my_game",
    "version": "0.1.0",
    "packConfig": "pack.json",
    "importRules": "asset_import_rules.json",
    "variants": ["default", "low", "high"],
    "variantGroups": {
      "HeroOutfit": ["Assets/Materials/Hero_Body.hbnmaterial", "Assets/Textures/Hero.png"]
    }
  },
  "scripts": {
    "project": "scripts/MyGame.Scripts.csproj",
    "output": "build/scripts",
    "assembly": "build/scripts/MyGame.Scripts.dll"
  },
  "run": {
    "frames": 3,
    "width": 1280,
    "height": 720,
    "fixedDelta": 0.0166667
  },
  "package": {
    "output": "build/package"
  },
  "parcel": {
    "import": {
      "target": "windows",
      "jobs": 4,
      "shaderManifest": ""
    },
    "pack": {
      "config": "pack.json"
    }
  }
}
```

规则：

- 所有路径项目相对；禁止提交绝对路径。
- `assets.root` 可省略，由 pack 配置计算。
- `scripts.runtimeConfig`/`bootstrap` 可省略，默认从 `hobi_toolchain.json` 取。
- `schema` 不匹配时拒绝加载并提示迁移。
- 必填字段为 `schema`/`name`/`scene`；`assets` 对象存在时 `assets.source` 必填。`assets` 其他字段、`scripts`、`run`、`package`、`parcel` 可省略并使用默认值。
- 项目内路径必须相对；绝对路径在加载时拒绝。运行时由 `ProjectConfig::resolve()` 拼到项目根。
- `assets.importRules` 可省略；非空时必须是项目相对路径，`doctor` 会检查文件存在。
- `assets.variants` 可省略；缺省表示仅隐式 `default`。名称匹配 `[A-Za-z0-9_.-]{1,64}` 且不可重复。
- `assets.variantGroups` 可省略；group 名不可为空，成员必须是项目相对 source 路径，不可为空或重复；
  `doctor` 会检查成员文件存在。

### 5.2 `hobi_toolchain.json`

由 CMake 生成在 `hobi_cli.exe` 同目录：

```json
{
  "schema": 1,
  "engineVersion": "0.1.0",
  "buildDir": "E:/Learn/hobi_new/build/win-debug",
  "game": "E:/Learn/hobi_new/build/win-debug/game/Debug/hobi_new_game.exe",
  "packager": "E:/Learn/hobi_new/build/win-debug/tools/packager/Debug/hbn_packager.exe",
  "editor": "E:/Learn/hobi_new/build/win-debug/editor/Debug/hobi_editor.exe",
  "scripting": {
    "bootstrap": "E:/Learn/hobi_new/build/win-debug/managed-scripting/Hobi.Scripting.dll",
    "runtimeConfig": "E:/Learn/hobi_new/build/win-debug/managed-scripting/Hobi.Scripting.runtimeconfig.json"
  },
  "renderer": "ecs"
}
```

- 项目清单可覆盖 `engine.toolchain`。
- `hobi_cli project doctor` 在缺失时给出明确诊断，并输出 `tools` 诊断数组。

实现状态（2026-12-02）：CLI-006 已完成。`hobi_cli` 的 POST_BUILD 在可执行文件同目录生成
`hobi_toolchain.json`，写入 schema/engineVersion/buildDir/game/packager/editor/scripting/renderer；
`tools/hobi.ps1` 优先使用并校验 `HOBI_CLI`，否则从 `build/<lane>/tools/hobi_cli/*` 与
`build/agents/<agent>/<lane>/tools/hobi_cli/*` 选择最新构建并透传参数/退出码。
配置目录（Debug/Release）各自生成对应工具链。`-Mode cli` 与当前 CLI 测试矩阵已在 CLI-007 完成。

实现状态（2026-12-02）：CLI-002 已完成。`ProjectConfig` 读取/校验 `hobi.project.json`（schema、必填字段、相对路径、run/parcel 默认值），提供 `resolve()` 与 `doctor()`；`ToolchainConfig` 读取 `hobi_toolchain.json`，并支持从可执行文件同目录发现。JSON 复用 Parcel `parcel_assets`，以 PRIVATE 方式接入 `hbn_editor`；无 Parcel 时返回明确错误。toolchain 的 CMake 生成见 CLI-006。单测见
`tests/unit/editor/test_editor_project.cpp`。CLI-013 进一步校验 `renderer` 仅允许
`ecs`/`hdrp`/`stub`，并要求 `scripting.bootstrap` 与 `scripting.runtimeConfig` 同时配置。

实现状态（2026-12-03）：AIP-020 已完成。`ProjectAssetsConfig` 增加
`importRules`/`variants`/`variantGroups`，加载、保存、相对路径校验与 doctor
覆盖 rules 文件及 group 成员；单测同样位于 `tests/unit/editor/test_editor_project.cpp`。

### 5.3 项目目录布局

```text
my-game/
  hobi.project.json
  Assets/                 # Parcel 源资产
  cooked/                 # Parcel import 输出（生成）
  import.db               # Parcel ImportDB（生成）
  pack.json               # Parcel pack 配置
  scenes/
    main.hbnscene
  localization/
    catalog.json
    zh-Hans.json
    en.json
    resources.json
    Assets/
  plans/
    main.jsonl
  scripts/
    Game.Scripts.csproj
    SpinScript.cs
  build/                  # hobi_cli 输出（生成）
    scripts/
    windows/
    package/
    screenshots/
  AGENTS.md               # AI 工作契约
```

### 5.4 `project new`

`--template game|minimal` 选择模板；模板目录递归复制，新增文件不需要再改 CLI 文件列表。

- `hobi.project.json`、`pack.json`、`AGENTS.md`、`.gitignore`。
- `game`：`Assets/Models/template_cube.gltf`、示例 `plans/main.jsonl`、
  `recipes/*.jsonl`、`scripts/Game.Scripts.csproj` + `SpinScript.cs`；
  场景为 Camera、Directional Light、Cube（MeshRenderer + Script）、Player（Script）。
- `minimal`：相同的项目/输入/资产骨架与 `plans/`、`recipes/`，不带示例 C# 工程；
  场景不挂 `Script`，用于纯场景/批量编辑项目。
- `project new` 优先通过 `hbn_asset_import::runImport` 导入模板源资产并 `runPack`；
  没有 asset import 或 `minimal` 时回退程序化 cube 资产，场景引用同一套 GUID。
- 脚本构建通过 `-p:HobiScriptingPath=<bootstrap>` 引用引擎托管程序集，不写机器绝对路径。
- `asset import` 或 `asset pack` 失败时保留已创建目录并返回具体修复错误，不生成半成品场景。

`recipes/` 是 AI batch 起点：`spawn-entity.jsonl`、`scripted-cube.jsonl`、`scale-entities.jsonl`；
复制到 `plans/` 后先 `batch --dry-run`，确认 `scene describe` 再应用。

## 6. 场景命令层

### 6.1 `SceneDocument`

新增：

- `include/hbn/editor/editor_scene_document.hpp`
- `src/editor/editor_scene_document.cpp`

职责：

- `createNew()`：默认 `Scene`/`Player` 根。
- `load(path, assets, error)`：读文件、`SceneLoader::decode`、instantiate、记录 `SceneSettingsReferences`。
- `save(path, error)`：`SceneWriter::write(world, settings, ...)` + `encode`，临时文件 + 原子替换。
- `settings()`：保留场景设置引用，不用 `EditorSceneSnapshot` 的空 settings。
- `validate(assets, report)`：缺失资产、重复 ID、非法实体引用、设置缺失。
- `describe(options)`：层级树、组件类型摘要、分页/过滤。返回结构化 `SceneDescription`，JSON 序列化留在 CLI 层，避免 `hbn_editor` 引入 Parcel 依赖。
- `resetIds()`：加载后 reserve ID，避免新实体与旧 ID 冲突。

实现状态（2026-12-02）：CLI-001 已完成，公共 API 为 `createNew` / `load` / `save` / `world` /
`settings` / `path` / `resetIds` / `describe` / `validate`；单测
`tests/unit/editor/test_editor_scene_document.cpp` 覆盖新建、保存重开、settings 保留、
校验、过滤分页和 ID 预留。

### 6.2 `EditorCommandService`

新增：

- `include/hbn/editor/editor_command_service.hpp`
- `src/editor/editor_command_service.cpp`

API（公共头只包含 hbn 公共类型/前向声明，不包含 Parcel/hbg 头）：

```cpp
namespace hbn::editor {

struct CommandContext {
    hbn::World* world = nullptr;
    hbn::asset::AssetService* assets = nullptr;
    hbn::scene::SceneSettingsReferences* settings = nullptr;
    std::function<void()> beforeMutation;
    std::function<void()> afterMutation;
};

struct CommandResult {
    bool ok = false;
    std::string text;
    std::string json;
    std::string errorCode;
    std::string error;
};

class EditorCommandService {
  public:
    CommandResult execute(std::string_view command, std::string_view argsJson,
                          const CommandContext& context);
    std::string schemaJson() const;
};

} // namespace hbn::editor
```

规则：

- `execute` 在主线程；结构变更走 `CommandBuffer`。
- 每个写命令执行后调用 `context.afterMutation`（编辑器用于 Undo 快照）。
- CLI 可传空回调；batch 由调用方做事务。
- 未知命令/字段/组件返回明确错误码，不静默忽略。
- 公共头不包含 Parcel/hbg 头；JSON 在 `.cpp` 内解析。

实现状态（2026-12-02）：CLI-003 已完成。`schemaJson()` 返回 entity/component 命令及参数；
`entity.create/destroy/duplicate/reparent/rename/transform/enable/get/list` 已接入
`CommandBuffer` 并在返回前 flush；`component.schema/list/get/set/add/remove` 已接入命令层。
无 Parcel 时 `execute` 返回 `unavailable`。写命令在成功 `afterMutation` 前调用
`beforeMutation`。单测 `tests/unit/editor/test_editor_command_service.cpp` 覆盖 schema、
实体 CRUD/层级/复制、组件命令、错误码与回调。

实现状态（2026-12-02）：CLI-004 已完成首批组件 codec。Name/Layer/Disabled/LocalTransform、
Camera、Light、MeshRenderer、SpriteRenderer、RigidBody、Collider、CharacterController、
Script、AudioSource、AnimationPlayer、VfxEmitter 均支持 get/set/add/remove。资产字段输出
32 位 hex GUID，输入接受 hex 或地址字符串；地址解析需要 `CommandContext::assets`。首批字段
没有实体引用字段；后续带实体引用的组件沿用 `PersistentId` 数字字符串规则。

### 6.3 组件 codec

| 组件 | 字段（lowerCamelCase，`schema` 为准） |
|---|---|
| Name/Layer/Disabled | `name`、`layer`、`disabled` |
| LocalTransform | `position`、`rotation`、`scale` |
| PrefabSource | `guid`、`sourceId`、`root` |
| Camera | `projection`、`yfovDegrees`、`aspect`、`nearClip`、`farClip`、`xmag`、`ymag`、`clearColor`、`cullingMask`、`priority` |
| Light | `type`、`color`、`intensity`、`range`、`innerConeDegrees`、`outerConeDegrees`、`castShadows`、`lightLayerMask` |
| MeshRenderer | `mesh`、`materials[]`、`submeshMaterials[]`、`castShadows`、`receiveShadows`、`sortingLayer`、`sortingOrder`、`lightLayerMask` |
| SpriteRenderer | `sprite`、`color`、`flipX`、`flipY`、`alphaClip`、`alphaCutoff`、`sortingLayer`、`sortingOrder`、`size`、`drawMode`、`tileMode`、`sortPoint` |
| RigidBody | `type`/`motionType`、`mass`、`drag`、`angularDrag`、`useGravity`、`constraints`、`interpolation` |
| Collider | `shape`、`size`、`center`、`trigger`、`friction`、`restitution`、`layer`、`mask` |
| CharacterController | `radius`、`height`、`mass`、`maxStrength`、`maxSlopeAngle`、`mask`、`useGravity` |
| Script | `className`、`enabled`、`properties[]` |
| AudioSource | `clip`、`bus`、`priority`、`volume`、`pitch`、`loop`、`playOnAwake`、`spatial`、`minDistance`、`maxDistance`、`rolloff`、`occlusionEnabled`、`occlusionGain`、`occlusionLowPassGain`、`occlusionLowPassGainHighFrequency` |
| AudioListener | `enabled` |
| AudioReverbZone | `halfExtents`、`preset`、`priority`、`transitionSeconds`、`enabled` |
| AnimationPlayer | `clips[]`、`layers[]`、`clipIndex`、`speed`、`time`、`fadeDuration`、`fadeMode`、`sequenceMode`、`playing`、`loop`、`applyRootMotion` |
| AnimationBlendTree | `enabled`、`mode`、`parameterX`、`parameterY`、`synchronizePhase`、`samples[]` |
| AnimationLOD | `enabled`、`fullRateDistance`、`halfRateDistance`、`lowRateDistance`、`cullDistance`、`maxUpdateStride` |
| AnimationRig | `bones[]` |
| AnimationFootIK | `enabled`、`left`、`right`、`useGroundQuery`、`groundLayerMask`、`maxStepHeight`、`footOffset`、`hipOffset`、`weight` |
| AnimationHandIK | `enabled`、`left`、`right`、`weight` |
| AnimationLookAtIK | `enabled`、`target`、`bodyWeight`、`headWeight`、`eyesWeight`、`clampWeight`、`maxYawDegrees`、`maxPitchDegrees` |
| MorphWeights | `weights[]`、`targetNames[]` |
| VfxEmitter | `name`、`assetPath`、`emissionRate`、`lifetime`、`startSpeed`、`gravity`、`size`、`duration`、`looping`、`maxParticles`、`seed`、`color`、`softParticles`、`softDistance`、`unlit`、`playing`、`playOnAwake`、`playRate`、`gpuUseEffectDesc`、`sortingLayer`、`sortingOrder`、`rendererPriority` |
| NavAgent | `agentType`、`radius`、`height`、`speed`、`acceleration`、`angularSpeed`、`stoppingDistance`、`areaMask`、`avoidance`、`enabled`、`destination`、`destinationSet` |
| NavMeshVolume | `center`、`extents`、`agentType`、`area`、`includeLayers`、`excludeLayers`、`source`、`enabled` |
| BehaviorTreeAgent | `asset`、`tickInterval`、`enabled`、`blackboard[]` |
| TimelinePlayerConfig | `asset`、`loop`、`speed`、`bindings[]`、`startTime` |
| VideoPlayer | `asset`、`assetPath`、`playOnAwake`、`paused`、`loop`、`muted`、`muteEmbeddedAudio`、`volume`、`playbackSpeed`、`renderMode`、`aspectMode`、`surfaceSize`、`doubleSided`、`receiveScenePostProcess`、`subtitlePath`、`subtitlesEnabled`、`sortingLayer`、`sortingOrder`、`rendererPriority` |

- 资产字段接受地址字符串或 32 位 hex GUID；通过 `AssetService::find` 解析，输出 hex GUID。
- 实体引用字段（`PrefabSource.sourceId`、`TimelinePlayerConfig.bindings[]`、IK `target.entity`）接受 `PersistentId` 数字或十进制字符串。
- Script `properties[]`、`AnimationPlayer.layers[]`、`AnimationBlendTree.samples[]`、`BehaviorTreeAgent.blackboard[]` 和 IK target 使用对象数组；`schema` 是权威字段列表。
- 仍未实现的低频组件：`component.add/remove` 可用，`component.get/set` 返回 `unsupported_component`。
- CLI-014 已补齐 Prefab/音频/动画/VFX/Nav/AI/Timeline codec；后续按 Inspector 的 `Editor*Settings` 继续补残余组件。

实现状态（2026-12-04）：CLI-014 已完成。扩展 codec 覆盖 PrefabSource、AudioListener/AudioReverbZone、AudioSource/AnimationPlayer 完整字段、AnimationBlendTree/AnimationLOD/AnimationRig/AnimationFootIK/AnimationHandIK/AnimationLookAtIK/MorphWeights、VfxEmitter、NavAgent/NavMeshVolume/BehaviorTreeAgent、TimelinePlayerConfig 与 VideoPlayer。`component.schema` 与实现同步；单测覆盖 round-trip、实体/资产引用、枚举与范围错误。

### 6.4 事务与 Undo

- CLI `batch`：加载后拍快照；应用命令；失败恢复快照 + settings；成功保存。
- 编辑器 Console：写命令前后拍快照，推入 `EditorCommandStack`。
- 单条 `component set` 也进入 Undo（编辑器）；CLI one-shot 不保留 Undo。
- 快照使用 `EditorSceneSnapshot` 时只用于实体/组件；settings 由 `SceneDocument` 单独保存/恢复。

## 7. `hbn_session` 运行时

### 7.1 定位

- `hbn_session` 是运行时组合层，不是新玩法模块。
- 负责把已有模块的服务/系统按帧阶段接到一个 World 上。
- 供 `hobi_new_game`、编辑器 PIE、`hobi_cli run` 使用，避免三套接线漂移。

### 7.2 RuntimeConfig

```cpp
namespace hbn::session {

struct RuntimeConfig {
    std::string projectRoot;
    std::string scene;
    std::string assetsRoot;
    std::string package = "game";
    std::string scriptAssembly;
    std::string scriptRuntimeConfig;
    std::string scriptBootstrap;
    std::string worldManifest;

    bool headless = true;
    bool realtime = false;
    bool enablePhysics = true;
    bool enablePhysics2D = false;
    bool enableScripts = true;
    bool enableRender = true;
    bool enableAnimation = true;
    bool enableAudio = true;
    bool enableTimeline = true;
    bool enableUi = true;
    bool enableVfx = true;
    bool enableNav = false;
    bool enableAi = false;
    bool enableStreaming = false;
    bool enablePlugins = true;

    std::uint32_t width = 640;
    std::uint32_t height = 360;
    double fixedDelta = 1.0 / 60.0;
};

struct RuntimeFeatures {
    bool audio = false;
    bool timeline = false;
    bool ui = false;
    bool vfx = false;
    bool nav = false;
    bool ai = false;
    bool streaming = false;
};

struct RuntimeStats {
    std::uint64_t frame = 0;
    std::size_t entities = 0;
    std::size_t scriptsActive = 0;
    std::size_t scriptsFailed = 0;
    std::size_t physicsBodies = 0;
    std::size_t physics2DBodies = 0;
    std::size_t renderObjects = 0;
    std::size_t audioVoices = 0;
    std::size_t audioPlaying = 0;
    std::size_t timelinePlayers = 0;
    std::size_t vfxParticles = 0;
    std::size_t navAgents = 0;
    std::size_t behaviorTrees = 0;
    std::size_t streamingCells = 0;
    RuntimeFeatures features;
    double frameMs = 0.0;
    std::string lastError;
};

} // namespace hbn::session
```

### 7.3 RuntimeSystems / RuntimeSession

```cpp
class RuntimeSystems {
  public:
    bool attach(hbn::World& world, const RuntimeConfig& config,
                hbn::asset::AssetService* assets,
                hbn::render::RenderDevice* device,
                std::string* error);
    bool attachWithScripts(hbn::World& world, const RuntimeConfig& config,
                           hbn::asset::AssetService* assets,
                           hbn::render::RenderDevice* device,
                           hbn::script::ScriptService& scripts,
                           std::string* error);
    void detach(hbn::World& world);
    bool loadScene(hbn::World& world, std::string_view path, std::string* error);
    RuntimeStats stats(const hbn::World& world) const;
};

class RuntimeSession {
  public:
    bool initialize(const RuntimeConfig& config, std::string* error);
    bool loadScene(std::string_view path, std::string* error);
    bool step(float dt, std::string* error);
    bool runFrames(std::uint64_t count, std::string* error);
    bool screenshot(std::string_view path, std::string* error);
    hbn::World& world();
    RuntimeStats stats() const;
    void shutdown();
};
```

- `RuntimeSystems` 可注入外部 World + AssetService + RenderDevice，供编辑器 PIE 用。
- `attachWithScripts` 复用编辑器已初始化的 `ScriptService`（不重复加载程序集，也不覆盖
  编辑器注册的 physics/video/nav/BT 回调）；`scriptSystem()`/`physics()`/`physics2D()`
  暴露运行时系统供编辑器调试与状态读取。
- `RuntimeSession` 拥有 `World + FrameLoop + RuntimeSystems`，供 game/CLI 用。
- `enableRender=false` 时只运行仿真/动画/音频/时间线/UI/脚本，不创建 resolver/camera/
  light sync 或渲染资产队列；编辑器 PIE 的视口仍由编辑器负责。
- `enablePhysics2D=true` 时在 FixedUpdate 运行 Box2D，统计写入 `physics2DBodies`。
- 禁止在 `RuntimeSystems` 中创建第二个 World。
- shutdown 顺序：detach systems -> stop scripts/audio -> flush/destroy scene -> release assets -> device/loop -> world。

SESSION-001/002/003 实现状态：`include/hbn/session/runtime.hpp` 已提供 `RuntimeConfig`/`RuntimeStats`/
`RuntimeSystems`/`RuntimeSession` API；`HBN_ENABLE_SESSION` 默认 ON，`hbn_session` 链入
`hbn_full` 但不进入 `hbn_min`。SESSION-002 v0 已接入本地 `.hbnscene` 加载、EntityId 计数、
`PhysicsWorld`（FixedUpdate）、脚本程序集加载与 `attachScriptSystems`、`AnimatorSystem`、
`updateLocalToWorld`、`SceneResolveSystem`/LightSync/CameraPipeline，以及可选窗口渲染和
`screenshot`（请求后渲染并等待完整 PNG，最多 10 秒）。SESSION-003 已锁定场景内 `hbn::Script`
首帧自动实例化且不创建合成实体。SESSION-004 已接入可选 audio/timeline/UI/VFX/nav/AI/
streaming 服务与系统：目标存在且模块可用时初始化，`RuntimeStats.features` 报告实际启用项；
TimelineCpp 不可用、RmlUI 初始化失败或可选模块关闭时自动降级，不阻断 session；打包场景加载
留到 SESSION-005。SESSION-006 已让 `EditorPieSession` 复用该组合层：外部 `ScriptService`、
physics/2D physics/animation/audio/timeline/UI 在 PIE 帧通过 `World::runFrame` 推进，
编辑器保留 Nav/AI/Streaming/Video/插件和视口渲染。P2c 已把普通 `hobi_new_game --scene`
默认切到该组合层，`--scene-runtime` 作为兼容别名保留。

### 7.4 系统顺序

按 `docs/02`：

| 阶段 | 系统 |
|---|---|
| BeginFrame | 输入快照、时间推进、脚本 watch |
| FixedUpdate | `PhysicsWorld::step`、`Physics2DWorld::step`（可选） |
| Update | `TimelineSystem` -> `ScriptUpdateSystem(Update)` -> `AnimatorSystem` -> `AudioSystem` -> VFX 逻辑 |
| PreTransform | `updateLocalToWorld` / 层级变换 |
| PostTransform | `SceneResolveSystem`、`CameraSyncSystem`、`LightSyncSystem`、`CameraRigSystem` |
| LateUpdate | `ScriptUpdateSystem(LateUpdate)`、`UiLayoutSystem` |
| Extraction/Render | `EcsBridge` 提取、`RenderSubmitSystem`、UI/VFX 合成、截图 |
| EndFrame | `CommandBuffer::flush`、事件派发 |

- 系统名、读写集、优先级按现有模块文档；不要新增阶段。
- `SceneResolveSystem` 在 PostTransform 之前/之后的确切位置以现有游戏/测试路径为准，P1 用测试锁定。

SESSION-004 实际顺序：BeginFrame 资产轮询；FixedUpdate `hbn.session.ai`（可选）与
`hbn.session.physics`；Update `hbn.session.streaming`（可选）-> `hbn.session.timeline`
（TimelineCpp 可用时）-> `hbn.script.*`/`hbn.session.animation` -> `hbn.session.nav`（可选）->
`hbn.session.audio`；PreTransform `hbn.session.transforms`；PostTransform `hbn.session.scene`
（SceneResolve -> LightSync -> CameraPipeline -> EcsBridge/RenderSubmit）-> `hbn.session.vfx`；
LateUpdate `hbn.session.ui`（可选）；EndFrame 由 `World::runFrame` 统一 flush。无渲染器时跳过
scene/light/camera/VFX 渲染路径；可选服务不可用时只关闭对应 feature，不注册对应系统。

### 7.5 渲染与截图

- `headless=false` 时由 `FrameLoop` 创建窗口，`RenderDevice` 用 `nativeWindowHandle()` 初始化。
- `SceneResolveSystem` 把 `MeshRenderer` 解析为渲染组件并写入 `RenderAssetRegistry::scene()`；
  HBG 路径由 `EcsBridge` + `RenderSubmitSystem` 提取并提交，HDRP 路径直接调用
  `RenderDevice::render`。场景没有 `Camera` 时 `RuntimeSession` 补一个默认相机，保证截图路径可用。
- `screenshot` 清掉旧文件后 `requestScreenshot`，调用一次 render，并等待 PNG 完整写入
  （最多 10 秒）；headless 或无设备时返回明确错误，CLI 映射退出码 77。
- CLI 的 Windows 截图路径固定使用 D3D11（D3D12 当前截图不稳定）；其他平台保持 Auto。
- `hobi_cli run --screenshot` 默认创建窗口（可用 `--headless` 明确禁用）；窗口路径不要求 Input
  服务可用，输入缺失不会阻断截图。
- 截图路径、尺寸、后端和 `scripts.active/failed`、物理/渲染统计写入 `run.json`；
  `features` 与 audio/timeline/vfx/nav/ai/streaming 计数同时输出，便于 CI 判断可选模块是否真正接入。
- 资产包目前按包内 MaterialAsset/MeshAsset 全量加载；场景文件可来自源码绝对路径或
  `projectRoot`/`assetsRoot` 下的相对路径。SESSION-005 的 game scene-runtime 同时覆盖源码
  场景与复制进包内的 `.hbnscene`；Parcel SceneAsset 地址加载留到 ASSET/PKG 阶段。

### 7.6 场景脚本

- P2c 起 `hobi_new_game --scene` 默认走 `RuntimeSession`；`--scene-runtime` 保留为显式
  兼容别名。默认路径只实例化场景内的 `hbn::Script`，不再创建额外脚本实体，并拒绝
  `--script-class` 混用。
- SESSION-005 已加入 `hobi_new_game --scene-runtime`、`--report-json` 与
  `--script-expect-instances`；报告包含 runtime/scripts/physics/render/features/errors。
  `--scene` 可为源码绝对路径或相对 `--assets-root` 的包内路径；session 截图仍需
  `--window`，但不要求显式 `--render`。
- 默认 scene 路径需要 `HBN_ENABLE_SESSION=ON`；关闭时仍可构建 legacy game。以下尚未迁移的
  技术演示参数会自动选择 legacy 路径：`--scene-asset`、`--vfx-effect`、`--world-file`、
  `--expect-scene`、`--expect-animation-samples`、`--expect-world-cells`、
  `--vfx-expect-particles`、`--vfx-expect-gpu`、`--script-class`、`--script-compile`、
  `--script-watch`、插件/sandbox 参数和资产预算参数。显式 `--scene-runtime` 与这些参数混用
  返回 2。
- SESSION-002/003 v0 已实现：只要提供 `scriptAssembly + runtimeConfig + bootstrap`，`RuntimeSystems`
  就初始化 `ScriptService`、加载程序集、`attachScriptSystems`；场景文件中的 `hbn::Script` 由
  `ScriptUpdateSystem` 在首帧自动实例化，不再要求额外 `--script-class` 实体。
- SESSION-003 单测从 `.hbnscene` 加载带 `Script` 的实体，校验场景内脚本数量不变且首帧后
  `scriptsActive == 1`，锁定“不额外建实体”的行为。
- 脚本路径相对 `projectRoot`（为空时相对 `assetsRoot`）解析；脚本错误写入
  `RuntimeStats.lastError`，连续异常由现有机制禁用。
- `script build` 从项目配置或 `hobi_toolchain.json` 解析 `Hobi.Scripting.dll`，作为
  `HobiScriptingPath` MSBuild 属性传给模板工程；模板不包含机器绝对路径。
- `--script-class` 保留给 game 的兼容路径；CLI `run` 默认不建额外实体。

### 7.6.1 C# 输入、场景与时间运行时

- `hobi_cli run` 与 `hobi_new_game --scene` 的 `RuntimeSession` 通过
  `ScriptRuntimeBindings::applyInputAndScene` 安装 `inputQuery`/`sceneRequest`/`sceneStatus`；
  编辑器 PIE 共用同一适配，缺失服务时脚本收到安全默认值。
- C# `Input` 支持动作 Pressed/Held/Released/值/轴、鼠标/键盘/手柄原始查询和 UI 捕获/
  焦点查询；无对应后端时返回 `0`/`false`，不依赖窗口。UI 捕获状态可由脚本读取。
- C# `Scene.Load/Reload/Unload` 返回请求是否接受；session 在脚本帧后执行替换/卸载。
  `Scene.CurrentPath/IsLoaded/IsLoading/LastError` 读取实际状态；加载失败保留旧场景，
  失败原因进入 `RuntimeStats.lastError`/`run.json` 的 `errors`。
- C# `Time.TimeScale`/`Paused` 影响 `DeltaTime`，`UnscaledDeltaTime`/`Elapsed`/`Frame`
  不受影响；`TimeScale` 限制在 `[0, 100]`。
- 定向测试：runtime bindings 50 断言、script scene request 26、session 场景请求 11、
  编辑器 PIE 场景 16；不跑全量 smoke。

### 7.7 可选模块

- `hbn_session` 依赖的模块全部存在；可选模块按 target + 选项启用，编译宏：
  - `HBN_SESSION_HAS_AUDIO`（`HBN_ENABLE_AUDIO`）
  - `HBN_SESSION_HAS_PHYSICS2D`（`hbn_physics2d` target）
  - `HBN_SESSION_HAS_TIMELINE`（`hbn_timeline` target；运行时再检查 `timelineRuntimeAvailable()`）
  - `HBN_SESSION_HAS_UI`（`HBN_ENABLE_UI`）
  - `HBN_SESSION_HAS_VFX`（`HBN_ENABLE_VFX`）
  - `HBN_SESSION_HAS_NAV`（`HBN_ENABLE_NAV`）
  - `HBN_SESSION_HAS_AI`（`HBN_ENABLE_AI`）
  - `HBN_SESSION_HAS_STREAMING`（`HBN_ENABLE_STREAMING`）
- SESSION-004 已接入 audio/timeline/UI/VFX/nav/AI/streaming 服务；可选服务初始化失败或
  runtime 不可用时不注册系统，session 继续运行。
- AudioSystem 在 headless/离线截图使用逻辑 voice，不打开 OpenAL 设备；只有
  `headless=false && realtime=true` 才请求设备，避免 CI 截图被音频设备阻塞。
- `RuntimeConfig.enableXxx` 与 `worldManifest` 控制启用；`RuntimeStats.features` 和 `run.json`
  的 `features` 字段报告实际状态。
- 新增单测关闭全部可选系统后初始化成功且 feature 全 false；`hbn_min` 不链接 session。

### 7.8 迁移计划

1. **P1**：`RuntimeSystems` 只服务 `hobi_cli run` 新路径；不改 game/editor。
2. **P2a（完成）**：`hobi_new_game --scene-runtime` 走 `RuntimeSession`；源码和包内
   `.hbnscene`、场景脚本、`--report-json` 已由 `hbn.integration.game_scene_runtime` 覆盖；
   旧路径与 `--script-class` 继续保留到 P2c。
3. **P2b（完成）**：编辑器 PIE 的物理/2D 物理/脚本/动画/音频/时间线/UI 迁到
   `RuntimeSystems`；视口渲染仍由编辑器负责。`EditorPieSession` 复用编辑器的
   `ScriptService`，PIE 帧由 `World::runFrame` 推进；Nav/AI/Streaming/Video/插件仍由
   编辑器独立步进。`hbn.editor.editor pie can start and stop ten times` 覆盖 10 次启停。
4. **P2c（完成）**：普通 `hobi_new_game --scene` 默认走 `RuntimeSession`，`--scene-runtime`
   保留为兼容别名；默认路径复用 session 的物理/2D 物理/脚本/动画/音频/时间线/UI/渲染，
   不再执行旧 main 中的重复接线。旧 main 仅保留给尚未迁移的显式技术演示参数（VFX、流式世界、
   `--script-class`/编译监看、插件/sandbox、场景资产和采样预算），后续随对应模块迁移删除。
   默认/别名由 `hbn.integration.game_scene_runtime` 覆盖；窗口截图不再要求显式 `--render`。
5. 每一步都跑 PIE 10 次、场景加载/卸载泄漏测试。

## 8. 完整 Parcel 资产管线

> 详细需求、schema、编辑器/运行时设计、变体/材质源/自动 LOD 与任务清单见
> `docs/44-asset-pipeline.md`（D050/D051）。本节保留 CLI 契约；ASSET-001/002 在
> docs/44 中映射为 AIP-070/AIP-300..370 的 CLI 与打包任务，实施时两处状态同步。

### 8.1 `asset import`

进程内链接 `parcel::import`，映射完整 `parcel::import::ImportOptions`：

- `--project`、`--source`、`--output`、`--db`、`--target`、`--jobs`、`--force`、`--dry-run`。
- 显式源：`--source-file`（可重复）。
- Shader：
  - `--shader-manifest`
  - `--shader-build-python`
  - `--shader-build-script`
  - `--shader-build-shaderc`
  - `--shader-build-bgfx-src`
  - `--shader-build-root`
  - `--shader-build-jobs`
  - `--shader-build-timeout`
  - `--shader-build-force`
- 输出 `ImportSummary` 的 JSON：imported/skipped/failed/elapsed/entries/warnings。
- 支持 importer：texture、shader、text/json、rawfile、IES、spritesheet、FBX（assimp）、glTF/GLB。
- `import.db` 增量；删除 DB 可重建；meta 是权威。

实现状态（2026-12-03）：`hbn_asset_import::runImport` 已映射上述 `ImportOptions`，CLI 提供
`asset import`；`--source-file` 支持重复传参，显式源导入会在 Hobi 层合并旧 `import.db` 记录，
避免覆盖其他 source 的增量状态。`--dry-run` 不写 meta/output/DB；失败 source 计入
`failed` 并返回退出码 4。`asset sync`/`asset pack`/`asset verify` 已由 ASSET-002 补齐，
见 8.2 的实现状态。

### 8.2 `asset pack`

进程内链接 `parcel::pack`：

- `--config pack.json` 或项目清单 `parcel.pack.config`。
- 覆盖：`--project --cooked --output --package --version --target --compression --block-size --jobs --clean --verify-output`。
- `PackConfig` 支持 collectors、address rule、pack rule、filter、archive、share bundle。
- 输出 `PackReport` JSON：资产数、bundle 数、总字节、类型分布、未使用/重复/警告/错误。
- `asset verify` 调 `VerifyPackOutput`。

实现状态（2026-12-03）：`hbn_asset_import::runPack` 加载 `pack.json`/项目配置并支持
`cooked/output/package/version/target/compression/block-size/jobs/clean/verify-output`
覆盖；`runVerify` 校验 manifest/bundle/catalog/hash；`runSync` 按 import -> pack ->
verify 执行，导入或打包失败时停止后续阶段。`hobi_cli asset pack/verify/sync` 输出
结构化 JSON；打包/校验失败返回退出码 4，缺失参数返回 2。`asset sync` 使用项目的
`assets.source/cooked/database/packConfig`，并把导入输出作为 pack 的 cooked root。

### 8.3 项目布局与 `pack.json`

采用 Parcel 风格：

```json
{
  "package": "my_game",
  "version": "0.1.0",
  "target": "windows",
  "cooked": "cooked",
  "output": "build",
  "compression": "lz4",
  "collectors": [
    {
      "name": "main",
      "type": "main",
      "path": "",
      "recursive": true,
      "addressRule": "assetPath"
    }
  ]
}
```

- `assets.root` 默认 `<output>/<target>/<package>/<version>`。
- 项目清单的 `assets.packConfig` 指向 `pack.json`。
- `asset sync` = import + pack + 校验。

### 8.4 可选工具

- FBX 需要 assimp；`hobi_cli project doctor` 的 `tools` 报告 `fbx` 可用性。
- Shader build 需要 Python/shaderc/bgfx 源码；缺失时：
  - 若只导入预构建 shader manifest，仍可成功；
  - 需要构建时给出具体缺失项，不静默跳过。
- 不新增第三方依赖；JSON 用 Parcel `ParseJson/SerializeJson`。

### 8.5 asset 查询命令

- `asset list --json`：address、guid、type、path、tags。
- `asset info --address/--guid`：类型、路径、依赖、bundle。
- `asset deps --address`：递归依赖树，带深度限制。
- `asset verify --root`：校验 manifest/bundle/catalog/hash。
- 这些命令用 `hbn::asset::AssetService`，不启动渲染。

## 9. 打包与发布

### 9.1 `hbn_packager` 扩展

- 新增 `--scene=<path>`：复制启动场景到 `<output>/scenes/<filename>`。
- `package.json` 增加 `"scene": "scenes/main.hbnscene"`。
- `run.bat` 增加 `"--scene=%~dp0scenes\main.hbnscene"`。
- 新增 `--report-json=<path>`：写入 `schema/package/version/output/game/scene/input/world/`
  `scripts/files/exitCode/error`；成功和失败都会写，失败时 `exitCode=1` 且保留错误信息，
  `files` 为包内相对路径列表。报告文件可位于包输出目录内。
- 保留现有 `--world` 路径；scene 与 world 二选一或同时存在时由运行参数决定。
- 已实现语言包输入：`--languages=<dir>` 校验/复制语言包，
  `--languages-json=<file>` 读取输入元数据，`--base-l10n=<file>` 校验/复制
  基础翻译表，`--default-locale`、`--remote-manifest`、`--base-url` 写
  `package.json` 的 `locale` 字段；最终根 `languages.json` 按复制结果重建。
- `release.ps1` 已支持 `-BaseL10n`、`-LanguagesDir`/`-LanguagesManifest` 打包
  预构建语言包，或 `-LocalizationDir` 读取 `catalog.json` 后逐语言调用
  `hbn_lang_pack`，并默认复制 `<localization>/<default>.json`。

### 9.2 `package build`

步骤：

1. `project.scripts.project` 存在时 `script build --config Release`；否则跳过。
2. `asset sync`（增量 import + Parcel pack + verify）。
3. 项目配置 `input.asset`/`input.cooked` 时先执行 `input bake --verify`（保留已有 cooked 的 id），再调用 `hbn_packager --game --assets --output --package --package-version --script-* --scene --input-asset`。
4. 静态校验 package.json/assets/scene/scripts/input 资产结构；可选 `--run` 冒烟。
5. 返回 package 目录、manifest hash、文件列表、各阶段报告。

默认输出为 `project.package.output`（默认 `build/package`）；`--game`/`--packager`
可覆盖 toolchain。脚本、输入、语言包和 world 参数会按项目根解析后传给 packager。

### 9.3 `package run/verify`

- `package run` 校验包后调 `<output>/run.bat`，追加 `--headless`/`--window`、
  `--no-audio`、`--frames`、`--screenshot`、`--report-json`；运行报告默认写到
  `<output>/run.json`。
- 校验：
  - 进程退出码 0；
  - 指定截图存在且非空；
  - `run.json` 存在且为 JSON；有 `errors` 数组时必须为空。
- `package verify` 只做静态校验：`package.json`、assets manifest、runtime、scene、
  input/world、脚本文件路径与本地化元数据；不启动进程。`locale.default` 必须与
  `languages.json` 默认一致，`l10n.json` 必须是非空 key 到字符串的映射，语言包目录
  必须包含 `locale.json`、`l10n.json` 与 `assets/manifest.bytes`；存在 `files.json`
  时逐项校验 path/size/SHA-256。
- 包内 input 资产会加载并执行 `validate()`，`package.verify` 结果报告
  `inputValid/inputActions/inputBindings`、
  `defaultLocale/languagePacks/languageFiles/localizationValid`。

### 9.4 `release`

默认步骤：

1. `project validate`。
2. `script build --config Release`。
3. `asset sync`。
4. `package build`。
5. `package run --frames=60 --screenshot`。
6. 生成 `release.json`：引擎版本、项目版本、git commit（可选）、文件 SHA-256、截图路径、测试结果。
7. `--zip` 时打 zip。
8. 失败时保留中间产物并返回明确阶段。

- `--output` 默认 `build/release/<package>-<version>`；包输出到 `<output>/package`，
  `release.json`、`run.json`、`screenshot.png` 和
  `<package>-<version>-win64.zip` 位于 `<output>` 根。
- 本地化参数（`--languages`/`--languages-json`/`--base-l10n`/
  `--default-locale`/`--language`/`--language-settings`/`--languages-root`）
  会透传给 packager 与包内运行；发布前由 `package verify` 校验包根 `l10n.json`、
  `languages.json` 和语言包完整性。
- `release.json` 记录 engine/project/package 版本、configuration、项目与 scene 路径、
  stages、`packageRun`、`localization`（默认语言/语言包/文件数）、逐文件
  `bytes/sha256`、manifest hash、截图 hash、zip hash、可选 git commit；失败时也写
  该文件并带 `stage`/`errors`。
- zip 只包含 `<output>/package` 内的运行时文件，不包含 `release.json`。
- `--frames` 默认 60；`--screenshot`/`--window`/`--headless`/`--no-audio` 覆盖运行参数。

### 9.5 本地化打包

- `hbn_lang_pack` 从 `localization/catalog.json`、语言表和 `resources.json` 生成
  `languages/<tag>/`，保持基础包 address/GUID，并写 `files.json` 与根
  `languages.json`。
- `hbn_packager` 接收 `--languages`/`--languages-json`/`--base-l10n`/
  `--default-locale`/`--remote-manifest`/`--base-url`，校验并复制语言包与基础
  `l10n.json`；`package.json` 写 `locale.default`/`available`/`remoteManifest`。
- `release.ps1` 已覆盖预构建语言包、显式 `-BaseL10n` 和从 `-LocalizationDir`
  自动构建两条路径。
- CLI-011 起 `hobi_cli package build` 透传 `--languages`/`--languages-json`/
  `--base-l10n`/`--default-locale`/`--remote-manifest`/`--base-url`；路径按项目根解析。
- packager 生成的 `run.bat` 传入 `--default-locale`、`--languages-root` 与
  `--language-settings`，使打包运行时使用包内默认语言并持久化切换。
- `package run` 与 `package build --run` 透传 `--language`、`--default-locale`、
  `--language-settings`、`--languages-root`；路径按项目根解析。

## 10. 编辑器接入

### 10.1 `--project`

- `hobi_editor --project <dir|hobi.project.json>`；目录形式自动追加
  `hobi.project.json`，同时支持 `--project=<dir|file>`。
- 设置 `assetsRoot`、`sourceRoot`、`sceneFile`、package/version/output、脚本项目/输出/
  runtime config/bootstrap/assembly、packager/game 路径；命令行显式参数优先。
- 先读项目 `engine.toolchain`，否则读取编辑器同目录或项目根目录的
  `hobi_toolchain.json`；编辑器构建会生成同目录 toolchain 文件。
- 标题栏显示 `hobi_new editor - <project> - <scene>`；成功/失败日志分别显示
  `editor project loaded`/`editor project failed`，场景加载成功显示
  `editor scene loaded`。
- `tests/integration/editor_project.cmake`（`hbn.editor.project`）使用 fixture 项目验证
  目录形式 `--project`、项目 scene 加载与无项目错误。

### 10.2 Console 命令

- Console tab 已实现命令输入、历史、`Run`、`Dry run`。
- v1 支持 entity/component 命令；scene 级命令通过编辑器现有按钮，后续加回调。
- 执行结果写 Console；写命令前后拍快照进 `EditorCommandStack`，单条与 batch 写命令均可 Undo。
- `Run batch` 粘贴 JSONL（`{"cmd":"entity.create","args":{...}}`），逐条执行并显示失败行；
  支持 `Continue on error`；`Dry run batch` 跳过写命令、只执行只读命令。

### 10.3 并发约定

- v1：AI 用 CLI 写，编辑器只读或关闭；不支持同时编辑同一场景。
- P3 增加编辑器 `scene reload` 命令，用于重新加载 CLI 写过的场景。
- 不做文件锁；文档明确约定，避免静默覆盖。

## 11. AI 使用契约

### 11.1 工作流

```text
project info -> scene describe -> 写 C#/plan.jsonl -> batch --dry-run
-> batch -> script build -> run --screenshot -> 读截图/日志 -> 迭代
-> scene validate -> package build -> package run -> release
```

### 11.2 项目 `AGENTS.md` 模板

```text
你正在用 hobi_new 引擎开发游戏。
- 用 hobi_cli schema --json 发现命令。
- 场景修改只走 hobi_cli，禁止手改 *.hbnscene 二进制。
- 批量修改先 batch --dry-run，再正式执行。
- 写 C# 后用 hobi_cli script build --json 验证。
- 每次改完用 hobi_cli run --screenshot 生成截图并查看。
- 发布前跑 scene validate、package build、package run。
- 所有命令加 --json；不要猜资产 GUID，先 asset list。
```

### 11.3 上下文纪律

- `scene describe` 默认不返回完整组件，只返回树 + 类型；需要时用 `entity get`。
- 大场景用 `--depth/--filter/--max-entities` 分页。
- `component schema` 查字段，不猜。
- 资产用 address，不用裸 GUID。
- 每次 batch 只做一个可验证的变更集；失败看行号回滚。

## 12. 实施计划

### 12.1 P0：命令层与 CLI 骨架（Week 1）

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| CLI-001 | `SceneDocument` 加载/保存/新建/校验，保留 settings | `include/hbn/editor/editor_scene_document.hpp`、`src/editor/editor_scene_document.cpp` | 保存/重开一致；settings 不丢；单测 |
| CLI-002 | `ProjectConfig` + `hobi.project.json` + toolchain 读取 | `include/hbn/editor/editor_project.hpp`、`src/editor/editor_project.cpp` | 路径解析、缺字段错误、doctor |
| CLI-003 | `EditorCommandService` 核心 + schema | `include/hbn/editor/editor_command_service.hpp`、`src/editor/editor_command_service.cpp` | entity/component 命令；未知命令/字段报错 |
| CLI-004 | 首批组件 codec | 同上 | get/set/add/remove 单测；asset/entity 引用 |
| CLI-005 | `hobi_cli` 骨架、参数、输出、退出码 | `tools/hobi_cli/main.cpp`、`commands_*.cpp` | `schema`、`project`、`scene`、`entity`、`component`、`batch` |
| CLI-006 | CMake target、toolchain 生成、`tools/hobi.ps1` | `tools/hobi_cli/CMakeLists.txt`、根 `CMakeLists.txt` | `hobi_cli.exe` 可运行；toolchain 正确 |
| CLI-007 | 单测/集成测试 + `-Mode cli` | `tests/unit/editor/test_editor_command_service.cpp`、`tests/integration/cli_smoke.cmake`、`tools/run-tests.ps1` | 测试通过；文档骨架 |

P0 验收：

```powershell
hobi_cli project new demo
hobi_cli batch demo/plans/main.jsonl --dry-run --json
hobi_cli batch demo/plans/main.jsonl --json
hobi_cli scene describe --project demo --depth=3 --json
hobi_cli scene save --project demo --json
```

### 12.2 P1：2 周纵切（Week 2）

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| SESSION-001 | `hbn_session` 模块骨架、CMake、契约测试 | `src/session/*`、`include/hbn/session/*` | 模块可编译；`hbn_min` 不受影响 |
| SESSION-002 | RuntimeSystems v0：场景、变换、物理、脚本、动画、相机、渲染、截图 | `src/session/runtime.cpp` | 场景加载；脚本/物理 step；截图非空 |
| SESSION-003 | 场景脚本初始化（不需要 `--script-class` 额外实体） | `src/session/*` | 场景 `hbn::Script` 自动实例化 |
| CLI-008 | `hobi_cli run` + `script build` + `run.json` | `tools/hobi_cli/commands_run.cpp`、`commands_script.cpp` | 固定步长；JSON 报告；截图 |
| CLI-009 | 模板项目 + 程序化 cube 资产 + 示例脚本 | `templates/game/*`、`tools/hobi_cli/commands_project.cpp` | `project new` 后可 run |
| CLI-010 | `hbn.cli.demo` 集成测试 + 文档 | `tests/integration/cli_demo_setup.cmake`、`cli_screenshot_check.cpp`、`docs/32` | 项目→batch→build→run→截图通过 |

P1 验收：

```powershell
hobi_cli project new demo
hobi_cli batch demo/plans/main.jsonl --json
hobi_cli script build --project demo --json
hobi_cli run --project demo --scene scenes/main.hbnscene --frames=120 `
  --screenshot=build/demo.png --json
```

截图可见场景；`run.json` 的 `scripts.active > 0`、`errors` 为空。
如运行时集成超时，退路是 `run` 先调 `hobi_editor --pie` 出图，命令接口不变；`hbn_session` 在 P2 继续。

### 12.3 P2：完整运行时 + 完整 Parcel（Week 3-4）

| ID | 交付 | 验收 |
|---|---|---|
| SESSION-004 | audio/timeline/UI/nav/AI/streaming 接入 RuntimeSystems；可选模块降级 | 关闭各模块仍可编译；功能测试 |
| SESSION-005 | `hobi_new_game --scene-runtime` 走 RuntimeSession；`--report-json`；场景脚本 | 包内/源码场景可运行 |
| SESSION-006 | 编辑器 PIE 迁移到 RuntimeSystems；PIE 10 次无泄漏 | `hbn.editor.editor pie can start and stop ten times` 通过 |
| P2C | `hobi_new_game --scene` 默认走 RuntimeSession；显式高级参数保留 legacy 技术演示 | 默认/别名源码与包内场景、窗口截图通过 |
| ASSET-001 | `asset import` 完整 ImportOptions + 全部 importer（完成） | 各格式导入测试；增量/force/dry-run |
| ASSET-002 | `asset pack/sync/verify` + PackReport（完成） | collector/compression/verify 测试 |
| ASSET-003 | 模板改用真实 `Assets/` 源资产（完成） | `project new` 走 import+pack |
| PKG-001 | `hbn_packager --scene --report-json`；package.json/run.bat（完成） | 包内 scene 字段正确 |
| CLI-011 | `package build/run/verify`（完成） | 打包产物可玩；截图通过 |

### 12.4 P3：发布与编辑器接入（Week 5）

| ID | 交付 | 验收 |
|---|---|---|
| CLI-012 | `release` 全流程 + `release.json` + zip（完成） | 一条命令出发布目录 |
| EDITOR-001 | `hobi_editor --project`（完成） | 打开项目资源/场景/脚本 |
| EDITOR-002 | Console 命令输入 + Undo + batch 粘贴（完成） | 人可重放 AI 命令 |
| CLI-013 | `doctor`、audit log、toolchain 硬化、`tools/hobi.ps1`（完成） | 缺失工具诊断清晰 |
| DOC-001 | 更新 `docs/01/02/03/10/13/16/17/19/22` 与 `AGENTS.md`（完成） | 文档与实现一致 |

### 12.5 P4：硬化（Week 6）

| ID | 交付 | 验收 |
|---|---|---|
| CLI-014 | 组件 codec 补齐（Prefab/音频/动画/VFX/Nav/AI/Timeline）（完成） | schema 与实现一致 |
| CLI-015 | 输入注入/回放：`run --input-trace`、`package run` 透传、固定输入回归（完成） | 固定输入测试可复现 |
| CLI-016 | 性能/规模：1000 实体/脚本命令、帧预算沿用脚本基准（完成） | `hbn.cli.scale` 达预算 |
| CLI-017 | AI 模板/recipes/示例工程：`--template game|minimal` + recipes（完成） | 新项目按文档可跑 |
| CLI-018 | CI/每日任务加入 `-Mode cli`（完成） | 每日窗口任务稳定通过 |

P4 实现证据（2026-12-04）：

- CLI-015：`hobi_cli run --input-trace <jsonl>` 按帧写动作快照，默认上限 10000 行；
  `package run --input-plan` 把 plan/report/trace 透传给包内 `hobi_new_game`；
  `hbn.cli.input.replay` 在输入后端可用时连跑两次并比较 report/trace。
- CLI-016：`hbn.cli.scale` 通过 `EditorCommandService` 创建 1000 个带 `Script` 的实体，
  校验数量且命令耗时不超过 2s；脚本运行时 1000 实例帧预算沿用 `docs/09` 的
  `hbn.script.*` 基准（< 1.5ms）。
- CLI-017：`project new --template game|minimal`；模板目录递归复制，`game` 带示例脚本，
  `minimal` 不带脚本但保留 plans/recipes；`plans/` 生成入口和 `recipes/*.jsonl` 可直接
  作为 AI batch 起点。
- CLI-018：CI 增加每日 `schedule`，Windows 全量构建后执行
  `tools/run-tests.ps1 -Mode cli -BuildDir build/ci -Config RelWithDebInfo -SkipBuild`。

### 12.6 依赖关系

```text
CLI-001/002/003/004 -> CLI-005/006/007
CLI-005/007/008 + SESSION-001/002/003 -> CLI-009/010
P1 -> SESSION-004/005/006 -> ASSET-001/002/003 -> PKG-001 -> CLI-011
CLI-011 + CLI-005 -> CLI-012
CLI-003 -> EDITOR-002
P2/P3 -> CLI-014/015/016/017/018
```

### 12.7 进度看板

> 实施时逐项勾选；每项完成需附测试命令与结果。

- [x] P0 命令层与 CLI 骨架（Week 1）
  - [x] CLI-001 SceneDocument
  - [x] CLI-002 ProjectConfig + toolchain
  - [x] CLI-003 EditorCommandService
  - [x] CLI-004 首批组件 codec
  - [x] CLI-005 hobi_cli 骨架
  - [x] CLI-006 CMake / toolchain / wrapper
  - [x] CLI-007 单测 / -Mode cli
- [x] P1 2 周纵切（Week 2）
  - [x] SESSION-001 hbn_session 骨架
  - [x] SESSION-002 RuntimeSystems v0
  - [x] SESSION-003 场景脚本初始化
  - [x] CLI-008 run / script build / run.json
  - [x] CLI-009 模板项目 / 示例
  - [x] CLI-010 集成测试 / 文档
- [x] P2 完整运行时 + Parcel（Week 3-4）
  - [x] SESSION-004 audio/timeline/UI/nav/AI/streaming
  - [x] SESSION-005 hobi_new_game 迁移
  - [x] SESSION-006 editor PIE 迁移
  - [x] P2c game 默认入口切 session
  - [x] ASSET-001 asset import
  - [x] ASSET-002 asset pack/sync/verify
  - [x] ASSET-003 模板真实资产
  - [x] PKG-001 packager scene/report
  - [x] CLI-011 package build/run/verify
- [x] P3 发布与编辑器（Week 5）
  - [x] CLI-012 release
  - [x] EDITOR-001 --project
  - [x] EDITOR-002 Console
  - [x] CLI-013 doctor / audit / wrapper
  - [x] DOC-001 文档同步
- [x] P4 硬化（Week 6）
  - [x] CLI-014 组件 codec 补齐
  - [x] CLI-015 输入注入/回放
  - [x] CLI-016 性能/规模
  - [x] CLI-017 AI 模板/recipes
  - [x] CLI-018 CI/每日

## 13. 测试与验收

### 13.1 单元测试

- `hbn.editor.*command service/stack`（doctest 名形如 `editor command service ...`）
  - entity CRUD / reparent / duplicate / 环检测
  - component get/set/add/remove
  - 首批与 CLI-014 codec round-trip：PrefabSource、AudioListener/AudioReverbZone、AnimationBlendTree/LOD/Rig/FootIK/HandIK/LookAtIK/MorphWeights、NavAgent/NavMeshVolume/BehaviorTreeAgent、TimelinePlayerConfig、VideoPlayer、VfxEmitter
  - 未知命令/字段/类型错误；LOD/Timeline 非法范围拒绝
  - settings 保存/加载
  - batch 回滚
- `hbn.editor.console_batch.*`
  - JSONL 逐条执行与失败行号
  - `dry-run` 跳过写命令、`continue-on-error` 继续执行
  - 非 object `args` 拒绝
- `hbn.cli.*`
  - schema、项目创建、工具链发现、describe/save
  - batch dry-run/失败不保存、错误退出码
  - toolchain renderer/scripting 组合校验
- `hbn.session.*`
  - runtime config 默认值与 headless/fixed-step 生命周期
  - `RuntimeSystems` attach/detach 不拥有 World；可复用外部 `ScriptService`
  - `RuntimeSession` 拥有 World 并推进 fixed frames
  - 本地 `.hbnscene` 加载、EntityId/PhysicsBody 统计与动态刚体下落
  - 缺失场景、headless 截图返回清晰错误
  - 场景文件内 `hbn::Script` 自动实例化，不创建额外脚本实体（dotnet 可用时）
  - 关闭全部可选系统后 session 初始化成功且 `features` 全 false；`hbn.editor.editor pie can start and stop ten times` 覆盖 PIE 10 次启停
- `templates/game/*`
  - `project new` 生成 C# 工程、示例脚本、`plans/main.jsonl`、`Assets/Models/template_cube.gltf`、
    由 import+pack 产生的 cooked/meta/import.db 资产包，以及 Camera/Light/Cube/Player 场景；
  - `batch plans/main.jsonl` 创建 `BatchMarker` 并保存；
  - `script build` + headless `run` 后 `run.json` 的 `scripts.active == 2`、`render.objects == 1`，
    `errors` 为空。
- `hbn.contract.session_matrix`
  - `HBN_ENABLE_SESSION` 与 target 一致
  - `hbn_session` 链入 `hbn_full`，不进入 `hbn_min`
- `hbn.asset_import.*` / `hbn.asset.pack.*`
  - `asset import` 标准 importer；增量/显式源合并不丢记录；force；dry-run；路径校验
  - `asset pack` 写入 manifest/bundle/catalog；`--verify-output` 校验哈希；`asset verify` 校验包输出
  - `asset sync` 按 import -> pack -> verify 执行，导入/打包失败时停止后续阶段

### 13.2 集成测试

- `tests/integration/cli_smoke.cmake`（`hbn.cli.smoke`）：
  - 创建临时项目，校验生成工具链；
  - `schema`、`project new/info/doctor/validate`、`scene describe/save`；
  - `entity`/`component` 命令与 JSON envelope；
  - `batch` dry-run、成功保存、失败回滚/退出码；
  - `run --dry-run` 与 headless `run --frames=2`，并检查 `build/hobi_cli/run.json` 与
    `features` 字段；
  - `script build --dry-run` 的工程/输出/assembly 解析；
  - `project new` 复制 `Assets/Models/template_cube.gltf`、`recipes/` 并生成
    `.parcelmeta`/`import.db`/cooked mesh；`pack.json` 含 collectors；
  - `project new --template minimal` 不带示例脚本、保留 recipes；
  - `asset import` 导入源文件、写 `.parcelmeta`/`import_report.json`，再次执行走增量 skip。
- `tests/integration/cli_input_replay.cmake`（`hbn.cli.input.replay`，输入后端可用时）：
  `minimal` 项目连跑两次 `run --input-plan`，比较 `input-report` 与逐帧 trace 完全一致；
  校验 20 帧 trace 和 Jump pressed 计数。
- `tests/integration/cli_scale.cpp`（`hbn.cli.scale`）：1000 个带 `Script` 实体经
  `EditorCommandService` 创建，校验实体/脚本数量与命令耗时上限。
- `tests/integration/cli_audit_doctor.cmake`（`hbn.cli.audit_doctor`）：fixture 项目执行
  `project doctor --audit-log`，校验 `tools`（dotnet/nethost/packager/renderer/Parcel
  importer/shader）诊断、JSONL 的 command/durationMs/cwd，以及非法 renderer 返回 7、
  缺失 packager 返回 4。
- `tests/integration/asset_import.cmake`（`hbn.cli.asset_import`）：独立临时项目执行
  `asset import` 两源导入、显式 `--source-file` 增量合并、全量 skip、`--dry-run` 不写
  meta 与缺失源退出码 4；不需要场景/渲染。
- `tests/integration/asset_pack.cmake`（`hbn.cli.asset_pack`）：独立临时项目执行
  `asset pack --verify-output`、`asset verify --root`、`asset sync`，校验 manifest/
  bundle/catalog、损坏 bundle 的 verify 退出码 4 与缺失 pack 配置的 pack 退出码 4。
- `tests/integration/cli_demo_setup.cmake`（`hbn.cli.demo.setup`）：
  - `project new` → 模板 `plans/main.jsonl` → `batch` → `script build` → headless `run`；
  - 校验 `BatchMarker` 已保存、`Game.Scripts.dll` 存在、`run.json` 的
    `scripts.active == 2` / `render.objects == 1` / `errors` 为空。
- `hbn.cli.demo`：在 setup 项目上执行 `run --frames=3 --screenshot=...`；无 GPU/截图可用时
  由 `hobi_cli` 返回 77 跳过。
- `hbn.cli.demo.check`（`cli_screenshot_check.cpp`）：读取 `run.json` 校验 active/objects/errors，
  解码 PNG 并校验尺寸与至少 1000 个非背景像素；截图缺失返回 77。
- `hbn.integration.game_scene_runtime`（`game_scene_runtime.cmake`）：用 CLI demo fixture
  分别以默认 `--scene` 路径的源码绝对路径/包内相对路径启动 `hobi_new_game`，并额外覆盖
  `--scene-runtime` 兼容别名；校验两个场景脚本 active、`report-json` 的
  scene/runtime/ok/errors，并覆盖 package root 下的 `.hbnscene`；仅在 `TARGET hbn_session`
  存在时注册。
- `tests/integration/cli_package.cmake`：
  - `package build`（fixture 项目 + 真实 Parcel sync/pack），带
    `--base-l10n`/`--languages`/`--default-locale` 并校验包根
    `l10n.json`/`languages.json`、staged `en` 语言包与本地化元数据；
  - `package verify` 与缺 scene 的失败路径；
  - `package run --frames=3 --screenshot`（fake game 校验 run.bat 参数/截图/报告）；
  - `package run --input-plan/--input-report/--input-trace` 校验 fake game 收到透传参数并写出报告与 trace。
- `tests/integration/cli_package_locale.cmake`（`hbn.cli.package_locale`）：
  校验基础 `l10n.json`/`locale.default`、非法翻译表拒绝，以及 `package run` 的
  `--language`/`--default-locale` 透传。
- `tests/integration/cli_release.cmake`（`hbn.cli.release`）：临时项目执行完整
  `release --version=9.9.9 --zip`，带 `--base-l10n`/`--languages`/
  `--default-locale`/`--language` 并校验 `release.json` 的 stages/逐文件 SHA-256/
  packageRun/zip、截图、包内版本、包根 `l10n.json`、staged 语言包与 locale 元数据，
  以及失败时保留 `release.json` 并返回 `project_validate` 阶段。
- `hbn.packager.scene_report`：校验场景复制、`package.json` scene、`run.bat`
  `--scene` 参数、成功/失败报告与退出码。
- `hbn.packager.language_packs`：校验有效语言包复制、`languages.json` 重建、
  `package.json` locale 元数据，以及非法语言包 tag 拒绝。

### 13.3 命令

```powershell
.\tools\run-tests.ps1 -Mode cli
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.asset"
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.demo"
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.release"
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.audit_doctor"
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.scale"
.\tools\run-tests.ps1 -Mode cli -Filter "hbn.cli.input.replay"
.\tools\run-tests.ps1 -Mode editor
.\tools\run-tests.ps1 -Mode data
.\tools\run-tests.ps1 -Mode full
```

- `-Mode cli`：构建 `hobi_cli`、`hbn_editor_tests`、`hbn_editor_project_tests`、
  `hbn_cli_screenshot_check`、`hbn_cli_scale_tests`；`src/session/CMakeLists.txt`
  存在时附加 `hbn_session_tests`。测试过滤
  `^hbn\.cli\.|^hbn\.editor\..*command (service|stack)|^hbn\.editor\.editor project|^hbn\.session\.`。
  CI 每日（`schedule`）和手动触发在 Windows 全量构建后执行
  `-Mode cli -BuildDir build/ci -Config RelWithDebInfo -SkipBuild`。
- `-Mode auto` 将 `tools/hobi_cli/`、`tools/hobi.ps1`、`templates/`、`cli_smoke.cmake`、
  `cli_demo_setup.cmake`、`cli_screenshot_check.cpp`、`hbn_session` / `hbn/session` /
  `unit/session` 识别为 `cli`。
- 截图测试加 `RESOURCE_LOCK hbn_gpu`。
- `-Mode editor` 的 `hbn.editor.project` 用 fixture 项目验证编辑器目录形式
  `--project`、项目/场景加载日志和 scene snapshot 打开；`hbn.editor.shell_smoke`
  继续覆盖基础编辑器启动。
- 运行时/渲染接线改动按 `-Mode render` 或 full 验证；不改渲染器本身时不跑全量 render_smoke。

实现状态（2026-12-03）：CLI-007/008/009/010、SESSION-001/002/003/004 已完成。`-Mode cli` 使用
`build/win-release` 或 agent base lane，构建 CLI/编辑命令/session/screenshot-checker 并跑
CLI smoke、demo/screenshot checker、command service/stack 与 `hbn.session.*`；auto 模式可识别
纯 CLI/session 改动。`hbn.cli.smoke` 覆盖工具链生成/发现、项目/场景命令、实体/组件、batch
回滚和退出码，生成模板后执行 `asset import`、模板 batch plan、`script build`、
`run --dry-run` 与 headless `run --frames=2`，检查 `run.json`、`scripts.active == 2` 与
`render.objects == 1`；
`hbn.cli.demo.setup` 执行项目→batch→build→headless run，`hbn.cli.demo` 执行窗口截图，
`hbn.cli.demo.check` 解码 PNG 并校验报告；`hbn.session.*` 覆盖生命周期、场景加载、物理 step、
场景内脚本首帧实例化、可选系统关闭与 headless 错误；`run.json` 输出 features 与各服务计数。
`hbn.contract.session_matrix` 锁定 `HBN_ENABLE_SESSION`、`hbn_full` 链接与 `hbn_min` 不链接 session。
CLI-015/016/017/018 增补：`hbn.cli.input.replay` 连跑两次固定 plan 比较 report/trace；
`hbn.cli.scale` 实测 1000 实体/脚本命令（本机约 5ms，预算 2s）；`cli_smoke` 覆盖
`recipes/` 与 `--template minimal`；`hbn.cli.package` 覆盖包内输入参数透传。

### 13.4 DoD

1. 代码编译通过，无新增警告。
2. 新增逻辑有单测/集成测试。
3. `hbn_min` 与模块关闭矩阵通过。
4. `hobi_cli` 各命令错误路径有测试。
5. 文档与 `AGENTS.md` 更新。
6. 不引入未记录依赖；JSON 用 Parcel，不新增库。
7. 场景保存/重开一致；settings 不丢。
8. 打包产物可启动、加载场景、截图。

## 14. 风险与待决项

| 风险 | 影响 | 处理 |
|---|---|---|
| `hbn_session` 接线顺序/生命周期错误 | 高 | 先只接 `hobi_cli run` 新路径；逐阶段测试；PIE 10 次泄漏 |
| `hobi_new_game`/editor PIE 迁移回归 | 高 | 分阶段：新路径 → 旧路径共存 → 默认切换 → 删除旧代码 |
| 场景 settings 丢失 | 中 | `SceneDocument` 显式保存/恢复；往返单测 |
| 完整 Parcel import 链接/编译 | 中 | 先 spike 进程内链接；shader build 外部工具缺失时明确诊断 |
| 组件 codec 覆盖不足 | 中 | `schema` 显式列出 unsupported；按高频表补齐 |
| 编辑器 `main.cpp` 改动风险 | 中 | 只加 Console 命令入口，不重写 UI |
| 资产地址/GUID 误用 | 中 | codec 接受地址并解析；`asset list` 提供权威来源 |
| 任意命令无沙箱 | 中 | 文档约定 + `--dry-run` + audit log + git 分支审查 |
| 并发编辑同一场景 | 中 | v1 约定 AI 写/编辑器读；P3 加 reload |
| 大场景 JSON/上下文过大 | 中 | `describe` 默认摘要；分页/过滤；batch 增量 |

待决项：

- `hbn_session` 是否默认进入 `hbn_full`：建议 ON（P1 定）。
- v1 `hobi_cli` 是否要求 `HBN_ENABLE_EDITOR=ON`：建议是；P4 再拆分。
- 启动场景打包策略：v1 复制源 `.hbnscene` 到包内；P2 再评估 Parcel SceneAsset。
- 输入注入是否进 v1：建议 P4。
- 编辑器 Console 是否支持 scene 级命令：建议 P3 先 entity/component，scene 后置。

## 15. 参考

- `docs/01-decisions.md` D046
- `docs/02-architecture.md` 帧阶段/World/线程
- `docs/03-modules-and-plugins.md` 模块规则
- `docs/04-ecs-world.md` CommandBuffer
- `docs/06-assets-and-scene.md` 场景/资产
- `docs/09-scripting.md` 脚本
- `docs/10-editor.md` 编辑器
- `docs/19-release-rehearsal.md` 发布
- `docs/22-editor-manual.md` 编辑器手册
- `include/hbn/editor/editor_inspector.hpp`
- `include/hbn/editor/editor_scene_snapshot.hpp`
- `include/hbn/scene/scene_writer.hpp`
- `include/hbn/scene/scene_loader.hpp`
- `include/hbn/app/frame_loop.hpp`
- `tools/packager/main.cpp`
- Parcel `parcel/import/pipeline.hpp`、`parcel/pack/pack.hpp`




