# 33 本地化（实现依据）

状态：P0 L10N-001 / L10N-002 / L10N-003 / EDITOR-001 / EDITOR-002 / EDITOR-003 / TEST-001、P1 ASSET-001 / ASSET-002 / UI-001 / UI-002 / LANGPACK-001 / LANGPACK-002 / TEST-002 与 P2 AUDIO-001 / TIMELINE-001 / RUNTIME-001 / TEST-003 已实现（2026-12-03），其余阶段规划中。本文件是
后续实现的唯一需求与拆分依据；实现完成后在此更新状态、接口与测试结果。

已落地：

- `hbn_l10n` 模块：`Catalog`、`TranslationTable`、`LocalizationService`；
- 平铺 JSON 解析、BOM/转义/重复 key 校验、catalog schema/fallback 校验；
- fallback 链（显式 fallback + 默认 locale）、缺 key 回退与一次告警；
- 命名/位置占位符、`{{`/`}}` 转义、缺参数保留与一次告警、跨语言占位符校验；
- `UiService` 接入 `LocalizationService`：attach/detach、加载后自动应用
  `data-l10n`、`refreshLocalization`、`setLocalizedText`、子结构跳过；
- `tests/unit/l10n` 18 个用例，`hbn_ui_tests` 增加 attach/refresh 用例，
  `hbn.contract.modules` 通过。
- 编辑器启动语言：`editor::resolveEditorLanguage()` 按 CLI → `editor-settings.ini`
  → 系统语言解析；首次无设置时保存 `editor-language`。
- 编辑器 CJK 字体：`--editor-font` → 内置候选 → 系统字体；加载失败回退英文。
- 编辑器设置/平台用例：`hbn.editor.l10n.*` 覆盖设置往返、语言优先级与
  `LocalizationProject` 加载/校验/保存/Undo/Redo/RML 用量扫描；
  `hbn.platform.*` 覆盖 locale 归一化与系统字体路径。
- 编辑器 Panels 新增 Localization 页签：key 表格、语言列、缺失/多余/占位符状态、
  搜索、添加/删除/重命名、复制默认语言、Apply/Revert、Save、Undo/Redo、
  RML `data-l10n` 用量扫描；模型与 UI 分离，模型可单测。
- 文案覆盖检查：`tools/check_l10n_coverage.py` 扫描 editor `tr()`/`trId()` 静态字面量，
  支持相邻跨行拼接、转义/raw 字符串与 `": "` 状态前缀；CI
  `hbn.contract.l10n_coverage` 与 `-Mode l10n` 执行，缺失 key 报源文件行号。
- P1 ASSET-001：`AssetService` 支持基础包 + 语言包挂载；active pack 按
  address/GUID 覆盖，缺失回退基础包；`findByGuid` 按当前包 → 基础包 →
  当前包同 address 回退。卸载时拒绝仍有 AssetHandle/RawAssetReader 的包。
- P1 ASSET-002：`scanLanguagePacks` 扫描 package/userdata 的 `languages/`，
  校验 `locale.json`、`l10n.json` 与 `locale.root/manifest.bytes`；userdata
  同 locale 优先，错误包进入 issue 清单，成功项返回可直接挂载的
  `LanguagePackInfo`。
- P1 UI-001：`UiService::attachAssetService` 后，`UiFileInterface` 对相对路径
  先经 `AssetService::openRaw` 读取（range seek/read），失败再回退
  `UiConfig.root`；detach 后不再访问资产服务。
- P1 UI-002：`UiService::reloadDocuments` 保留文档 handle，按原始路径/内存
  内容重载，先释放 RmlUi texture/geometry 与样式/模板缓存；`UiConfig::fonts`
  预加载额外 fallback 字体，`loadFonts`/`loadedFonts` 支持启动后追加；
  `UiConfig::onLocaleChanged` 在重载完成后触发，调用方重建点击/委托监听器。
  `hbn.ui.*` 覆盖文件系统与语言包同 address 文档的重新读取、监听器清理和回退。
- P1 LANGPACK-001：新增 `hbn_lang_pack` 构建核心/CLI（`HBN_BUILD_LANG_PACK`，默认
  OFF）。读取基础 Parcel manifest 与 `localization/resources.json`，按 locale
  选择源文件，生成 `<languages>/<tag>/assets`；Raw/Text 资源直接编码，
  TextureAsset 经 Parcel texture import 后重映射到基础 GUID。构建前后校验
  address/GUID/type parity，并支持 force/原子输出。`hbn.lang_pack.*` 覆盖三类
  资源、GUID parity、重复输出与缺失源错误。
- P1 LANGPACK-002：`hbn_lang_pack` 生成 `locale.json`、稳定排序 `l10n.json`、
  递归 `files.json`（相对 `/` 路径、size、SHA-256、排除自身）和
  `<output>/../languages.json`（默认 locale、baseUrl `{locale}`、size 汇总）；
  `catalog.json` 可补全 name/fallback/fonts，CLI 覆盖；translation table 默认
  `<resources-dir>/<locale>.json`，显式缺失或非法时报错且不生成最终目录。
  `hbn.lang_pack.*` 覆盖 metadata 内容、文件哈希列表、aggregate manifest 与非法表拒绝。
- P1 TEST-002：`hbn.ui.ui raw image follows the active language pack` 用
  `hbn_lang_pack` 构建基础 fixture 的 en 语言包，经 UI `FileInterface` 按
  base/language/base 顺序读取同一 raw 图片 address，覆盖双 Package 覆盖与回退以及
  语言包构建集成；不依赖 GPU smoke。
- P2 AUDIO-001：`AudioService::loadWav` 继续经 active `AssetService::openRaw`
  读取；`AudioSystem` 通过 `findByGuid` 使用 active 语言包，并新增
  `clearClipCache()`/`handleLocaleChanged()`：后者停止所有 voice、卸载系统缓存的
  clip、保留 `AudioSource` slot 不自动重启；`hbn.audio.*` 覆盖 en 语言包切换后
  重新加载本地化 WAV 及回退基础包。
- P2 TIMELINE-001：`TimelineService::loadAsset(AssetService&, baseGuid)` 通过
  active 语言包解析同 address/GUID 的 Timeline JSON，但仍以基础 GUID 为运行时
  key；`reloadLocalizedAssets`/`handleLocaleChanged` 先保存所有 `TimelinePlayer`
  的 time/state，验证候选资产后替换并重新 `setTime`。`localizationReport()` 报告
  轨道/事件 ID 差异、Timeline/音频 clip 时长变化；`strict` 将结构差异升级为错误。
  缺失本地化 Timeline 时 `findByGuid` 回退基础 Timeline，音频仍按 active 语言包
  解析。

关联文档：`docs/08-audio-and-ui.md`、`docs/10-editor.md`、`docs/22-editor-manual.md`、
`docs/18-preflight-checklist.md`、`docs/32-cli-and-ai.md`。

## 1. 目标

1. 运行时可动态切换语言，不需要重启游戏或重载当前场景。
2. 本地化范围：
   - 文本：UI 文案、代码/脚本 `translate`、占位符；
   - 图片：UI 图片、UI 字体（RawFileAsset）；
   - 音频：BGM、音效、语音；
   - Timeline：per-locale Timeline 覆盖，用于语音时长同步。
3. 按语言拆分语言包：基础包内置默认中文，其他语言为独立包，可本地安装或远程下载。
4. 编辑器提供 en / zh-Hans UI，并提供字符串 + 资源的本地化面板。
5. 默认语言 `zh-Hans`；编辑器 UI 跟随系统语言并持久化。
6. 运行时引擎原始日志保持英文；编辑器自有可见文案全部本地化。

## 2. 非目标

- 3D 贴图、材质、网格、动画的本地化。
- Scene / Prefab 结构按语言替换。
- 视频本地化。
- World streaming `.hbns` / world package 本地化。
- 脚本内部状态跨语言切换保留。
- 复数、性别、富文本、事件绑定、RTL。
- 游戏内网络下载器之外的复杂商店/审核流程。

## 3. 已确认决策

| 项 | 决策 |
|---|---|
| 打包形态 | 基础包 + 独立语言包（B） |
| 默认语言 | `zh-Hans` |
| 语言包来源 | 本地已安装优先；未安装时下载 |
| 下载目录 | 用户数据目录 `languages/`（实现时使用平台用户数据目录） |
| 下载协议 | 逐文件 HTTP 下载，生成 `files.json`，不使用 zip |
| HTTP | Windows 先用 Parcel `WinHttpTransport`；macOS/Linux 后续补 |
| 远程地址 | 暂时没有；做成可配置项，集成测试用本地 HTTP 服务器 |
| 语言包资源 | 与基础包相同 Parcel address + GUID |
| 动态切换 | 不重载场景；切 UI 文本/图片 + 音频/Timeline |
| 切换后状态 | 保留 Timeline 时间；脚本状态不保留 |
| 下载完成 | 自动切换 |
| 编辑器 UI | en / zh-Hans；跟随系统；持久化 |
| 编辑器日志 | 引擎原始日志英文；编辑器可见错误/状态本地化 |
| 编辑器面板 | 字符串 + 资源；直接构建 + 显示 CLI 命令 |

## 4. 现状与差距

已存在：

- `UiService` 已支持平铺 JSON、`data-l10n`、缺 key 回退、attach
  `LocalizationService`、加载后自动应用、`refreshLocalization` 与
  `setLocalizedText`。
- `UiConfig` 主字体 + 单 fallback + 额外字体列表；`reloadDocuments`/`loadFonts`/
  `loadedFonts` 与 `onLocaleChanged` 见 `include/hbn/ui/ui_service.hpp`。
- `UiFileInterface` 支持 `AssetService::openRaw` range stream，失败回退文件系统根，
  见 `src/ui/ui.cpp`。
- `AssetService` 已支持基础 Parcel package + 语言包挂载与 active 覆盖，见
  `src/asset/asset.cpp`。
- `AudioService::loadWav` 通过 `AssetService::openRaw` 读字节；
  `AudioSystem::setClipResolver`/`findByGuid` 已存在；AUDIO-001 新增
  `clearClipCache()` 与 `handleLocaleChanged()`，见 `include/hbn/audio/audio.hpp`。
- `TimelineService` 音频事件使用逻辑 clip 路径；TIMELINE-001 新增 active
  Timeline JSON 解析、切换时保存/恢复 player 时间与结构/时长报告，见
  `include/hbn/timeline/timeline.hpp`。
- `hbn_packager` 直接复制 assets，见 `tools/packager/main.cpp:630`。
- 编辑器 UI 由 `editor/main.cpp`、`editor/sprite_editor_window.cpp`、
  `editor/vfx_editor_window.cpp` 的 ImGui 绘制；C# Tools 面板文案在
  `managed/Hobi.Editor.UI/EditorUi.cs`。`DebugUI` 初始化 ImGui 默认字体，编辑器按语言追加 CJK 字体。
- 编辑器已有 `editor/l10n/zh-Hans.json`、`editor::tr`/`trId` 与
  `setEditorLanguage`；菜单、工具栏、面板、Sprite/VFX 编辑器、C# Tools 与
  常见状态/错误已接入。语言按 CLI → `editor-settings.ini` → 系统语言选择，
  并在首次无设置时持久化。

主要差距：

- game 尚未 attach `LocalizationService`，也还没有运行时语言切换编排。
- 已有语言包挂载、扫描与校验；尚无安装、下载及运行时切换编排。

## 5. 总体架构

### 5.1 包结构

```text
package/
  hobi_new_game.exe
  assets/                         # 基础 Parcel 包：公共资源 + 默认中文
  languages/
    en/
      assets/                     # 独立 Parcel 语言包
      l10n.json
      locale.json
      files.json                  # 远程下载文件列表/哈希
    ja/
      ...
  languages.json                  # 已安装 + 可下载清单
  package.json                    # default locale + 语言包信息
```

### 5.2 语言包规则

- 语言包只包含文本、UI RawFileAsset、字体、音频、Timeline JSON。
- 语言包中的资源必须与基础包使用**相同 Parcel address + 相同 GUID**。
- 构建语言包时复制基础包资产的 `.parcelmeta`/`sourceGuid`，保证子资产
  local id/GUID 一致。
- 语言包缺少某个资源时回退基础包。
- 默认中文直接放在基础包；其他语言包可以单独分发。
- 本地安装目录：
  - `<package>/languages/`
  - `<userdata>/languages/`（下载安装的目标目录）

### 5.3 模块边界

| 模块 | 职责 |
|---|---|
| `hbn_l10n`（新增） | 语言目录、平铺表、fallback、占位符、查询 |
| `hbn_asset` | 多 Parcel Package 挂载、语言包扫描/安装/下载、AssetService 覆盖 |
| `hbn_ui` | `data-l10n` 应用、UI RawFileAsset 读取、文档 reload、字体链 |
| `hbn_audio` | 通过 `openRaw` 读取当前语言音频；缓存清理 |
| `hbn_timeline` | 本地化 Timeline 加载与时间恢复 |
| `hbn_app`（组合层） | 语言切换编排、语言包状态、设置持久化接口 |
| `hbn_editor` / `hobi_editor` | 编辑器 UI 文案、本地化面板 |
| `hbn_lang_pack`（新增工具） | 从项目 localization 源构建语言包 |

`hbn_l10n` 不依赖 RmlUi、不依赖 Parcel；`hbn_ui` 可选链接它。
`hbn_app` 通过回调编排 UI/音频/Timeline，避免把具体 UI/音频类型放进 l10n。

## 6. 文本

### 6.1 项目源目录

```text
<project>/localization/
  catalog.json
  zh-Hans.json
  en.json
  resources.json
  Assets/
    zh-Hans/
    en/
```

`catalog.json`：

```json
{
  "schema": 1,
  "default": "zh-Hans",
  "locales": [
    {
      "tag": "zh-Hans",
      "name": "简体中文",
      "fallback": [],
      "fonts": ["fonts/NotoSansSC-Regular.otf"]
    },
    {
      "tag": "en",
      "name": "English",
      "fallback": ["zh-Hans"],
      "fonts": ["fonts/NotoSans-Regular.ttf"]
    }
  ]
}
```

`zh-Hans.json` / `en.json`：

```json
{
  "menu.file": "文件",
  "menu.file.save": "保存",
  "hud.score": "得分：{score}"
}
```

规则：

- 平铺 `{key: string}`，UTF-8，无 BOM。
- 重复 key 视为错误。
- key 推荐命名字符集 `[A-Za-z0-9_.-]+`，按功能命名空间组织。
- 值是纯文本，不解析 RML；`data-l10n` 写入时做 RML 转义。
- 缺 key 查找顺序：当前 locale → 显式 fallback 链 → 默认 locale → 原 key。
- 缺 key 每个 `(locale, key)` 只告警一次。

### 6.2 占位符

- 命名：`{name}`；位置：`{0}`、`{1}`。位置参数按 `arguments` 下标读取，
  命名参数按 `name` 匹配。
- 转义：`{{` → `{`，`}}` → `}`；`{{{name}}}` → `{` + 参数 + `}`。
- 参数由代码传入，`data-l10n` 不绑定参数。
- 未闭合、空或含非法字符的占位符按字面量保留；不做运行时错误。
- 缺少参数时保留原占位符，并按 `(locale, key, placeholder)` 只告警一次。
- 实现：

```cpp
struct LocaleArgument {
    std::string_view name;
    std::string_view value;
};

std::string translate(std::string_view key) const;
std::string translate(std::string_view key,
                      std::span<const LocaleArgument> arguments) const;
```

- 校验：

```cpp
enum class PlaceholderIssue : std::uint8_t { MissingInTarget, ExtraInTarget };

struct PlaceholderMismatch {
    std::string key;
    std::string placeholder; // 规范化后的 {name} 或 {0}
    PlaceholderIssue issue;
};

bool validatePlaceholders(const TranslationTable& reference,
                          const TranslationTable& target,
                          std::vector<PlaceholderMismatch>& mismatches);
```

- `validatePlaceholders` 只比较两个表都存在的 key；`{0}` 与 `{00}` 视为同一下标；
  转义对与未闭合括号不算占位符；结果按 key/issue/placeholder 排序。
- 构建语言包时以默认语言表为 reference，逐个目标语言调用该函数。

### 6.3 UiService

新增：

```cpp
bool attachLocalization(LocalizationService& service);
void detachLocalization();
bool refreshLocalization();
bool setLocalizedText(UiDocumentHandle document, std::string_view elementId,
                      std::string_view key,
                      std::span<const l10n::LocaleArgument> arguments = {});
```

行为：

- `attachLocalization` 只保存外部服务指针，服务必须比 `UiService` 活得久；
  attach 后 `localize()` 与 `data-l10n` 优先使用它，`loadLocalization()` 保留为
  未 attach 时的兼容路径。
- `loadDocument` / `loadDocumentFromMemory` 后自动应用一次 `data-l10n`，前提是
  已有可用文案表（attach 的 `LocalizationService` 有当前 fallback 链内的表，
  或 `loadLocalization()` 已加载字符串）；否则保留 RML 内 fallback 文本。
- locale 变化时 `refreshLocalization()` 重新应用所有已加载文档；无可用文案表时
  返回 true 且不改文档。通过 `setLocalizedText` 写入的动态文本需要在 locale
  切换后重新调用。
- `data-l10n` 只替换纯文本元素的 inner text；元素含非文本子结构时运行时跳过，
  不清空结构。
- `setLocalizedText` 用于动态文本，参数格式化要求已 attach `LocalizationService`；
  未 attach 且传参数返回 false。
- 未接 `LocalizationService` 时保持旧行为：`localize(key)` 查
  `loadLocalization()` 表，缺 key 返回 key。
- `UiConfig::fonts` 预加载文件系统 fallback 字体；attach `AssetService` 后可用
  `UiService::loadFonts` 追加语言包 raw 字体，`loadedFonts` 返回成功路径。

### 6.4 编辑器 UI 文案

- 文件：`editor/l10n/zh-Hans.json`（英文走源文 fallback）。
- key 为英文源文，例如 `"File": "文件"`；缺 key 回退英文。
- 覆盖所有可见 ImGui 文案：
  - `editor/main.cpp`
  - `editor/sprite_editor_window.cpp`
  - `editor/vfx_editor_window.cpp`
  - C# Tools 面板（`managed/Hobi.Editor.UI/EditorUi.cs`）
  - 编辑器自有状态/错误弹窗
- 实现：`include/hbn/editor/editor_localization.hpp` 提供 `tr()`、`trId()`、
  `setEditorLanguage()`；`tr()` 先精确匹配，再匹配以 `": "` 结尾的状态前缀，
  动态后缀保留。表在 UI 创建前加载，主线程使用。
- C# Tools 的 label/text 在 C++ `drawCSharpPanel` 绘制时翻译，不修改 C# 生成的
  模型结构；组合框显示翻译文案但内部值保持英文。
- 启动语言优先级：`--editor-language` → 工作目录 `editor-settings.ini` → 系统语言；
  无设置时保存一次 `editor-language`。
- `--editor-l10n=<path>` 可覆盖文案表；`--editor-font=<path>` 可覆盖 CJK 字体。
- CJK 字体加载顺序：`--editor-font` → `editor/fonts`/可执行目录 `fonts` 内置候选
  → `platform::systemCjkFontPath()`；找不到或加载失败时回退英文并告警。
- 系统语言：平台 API `platform::systemLocale()`（Windows `GetUserDefaultLocaleName`；
  POSIX 使用 `LC_ALL`/`LC_MESSAGES`/`LANG`；`zh*` → `zh-Hans`，其他 → `en`）。
- 引擎 `HBN_LOG_*` 保持英文。

## 7. UI 图片 / 字体

- UI 图片/字体统一使用 `RawFileAsset`（PNG/TGA/TTF/OTF 原始字节）。
- `UiFileInterface` 已实现 `AssetService` 分支：
  - 相对路径先经 `AssetService::openRaw(path)`；
  - `RawAssetReader` 通过 `Seek`/`Tell`/`Read` 提供 range 内存 stream；
  - 找不到再回退 `UiConfig.root` 文件系统；
  - 通过 `UiService::attachAssetService`/`detachAssetService` 绑定，资产服务必须
    比 `UiService` 活得久。
- 语言包与基础包 address 相同，因此 UI RML 不需要写语言相关路径。
- 切换语言时：
  - 文本先重新应用；
  - 再 `reloadDocuments()`：卸载并重载 RML、释放 texture/geometry 与样式/模板
    缓存、重新应用本地化；文档 handle 保持不变；
  - reload 会清空运行时点击/委托监听器，`UiConfig::onLocaleChanged` 在重载完成后
    触发；游戏 UI 控制器在该回调中重新注册监听器并重建动态行。
- 字体在安装/启动时加载；避免运行时重建字体 atlas。`UiConfig::fonts` 可预加载
  文件系统 fallback 字体；语言包 raw 字体在 `attachAssetService` 后通过
  `loadFonts` 追加。
- `Rml::ReleaseTextures` 仅作为 reload 的辅助，不作为唯一图片刷新手段。

## 8. 音频与 Timeline

### 8.1 音频

- `AudioService::loadWav` 通过 `openRaw` 读取当前语言包资源。
- `AudioSystem` 的基础 GUID 通过 `findByGuid` 解析当前语言包：
  - 当前语言包按 GUID 找；
  - 找不到则基础包 GUID → address → 当前语言包同 address；
  - 仍找不到回退基础包。
- 语言切换时：
  - 停止所有语音、BGM、Timeline 音频；
  - 清空 AudioSystem clip 缓存；
  - 触发 `onLocaleChanged`，由游戏重启循环 BGM；
  - 短音效不恢复，下一次播放使用新语言。

### 8.2 per-locale Timeline

- 语言包可提供同 address 的 Timeline JSON。
- 加载时使用当前语言包内容，运行时仍以基础 Timeline GUID 作为 key。
- 每个语言可以调整语音事件的 `time/duration` 及必要的字幕/动画事件。
- 切换时保存每个 Timeline player 的时间，重新 `setTime` 后继续。
- 构建校验：
  - 轨道/事件 ID 对齐；
  - 本地化音频时长 vs 事件时长报告；
  - 缺失本地化 Timeline 回退基础 Timeline + 本地化音频；
  - `--strict-l10n` 可将关键不匹配升级为错误。

已实现：`TimelineService::loadAsset(AssetService&, baseGuid)` 使用 active 语言包，
`reloadLocalizedAssets`/`handleLocaleChanged` 保存并恢复每个 player 的 time/state；
`TimelineLocalizationReport` 报告 track/clip/marker 结构差异与音频 clip 时长变化，
`TimelineLocalizationOptions::strict` 将结构差异升级为失败。缺失 Timeline 的
语言包已验证回退基础 Timeline，音频事件仍按 active 语言包路径播放。

## 9. 动态切换

`hbn::app::LocalizationRuntime` 负责编排：

1. `pauseForLocaleSwitch()`：暂停输入、停止音频、暂停 Timeline，
   保存每个 Timeline 时间与播放状态。
2. 目标语言未安装：进入下载/安装；完成后继续。
3. `AssetService::setActiveLanguagePack(tag)`。
4. `LocalizationService::setLocale(tag)`。
5. 重刷 UI 文本。
6. `UiService::reloadDocuments()`：切换 UI 图片/字体。
7. 清音频缓存，重新加载本地化 Timeline，`setTime` 恢复。
8. `onLocaleChanged` 回调：游戏重启 BGM、重建动态 UI、重新注册 UI 回调。
9. `resumeAfterLocaleSwitch()`：恢复输入。

不重载 World，不重建实体，不保存脚本状态。

失败回滚：

- 切换前保存当前语言 tag 和 Timeline 时间。
- 任一步失败（语言包损坏、资源缺失、UI reload 失败）：
  - 恢复旧语言包；
  - 重新加载旧语言表；
  - 恢复 Timeline 时间；
  - UI/音频按旧语言重建；
  - 返回明确错误。

已实现 `hbn::app::LocalizationRuntime`：按 pauseInput/pauseAudio/pauseTimeline →
切换 active pack → `LocalizationService::setLocale` → reloadUi → reloadTimeline →
onLocaleChanged → resume 的顺序执行；UI/Timeline reload 失败时恢复旧 active pack、
旧 locale，并重跑旧语言的 reload 与 onLocaleChanged。安装/下载入口留在 INSTALL-001/
002。

## 10. 语言包安装与下载

### 10.1 本地

- 扫描 `<package>/languages/` 和 `<userdata>/languages/`。
- 校验 `locale.json`、`l10n.json`、`assets/manifest.bytes`。
- 已安装语言直接可切换。
- 已实现 `asset::scanLanguagePacks`：调用方传入
  `LanguagePackRoot{path, source}`；成功项按 locale 排序写入
  `LanguagePackScanResult::installed`，目录名/JSON/manifest 错误写入 `issues`。
- `locale.json` 校验 schema、tag、name、package、root、fallback/fonts；目录名
  必须等于 tag，root 必须是包内相对路径；manifest 解析成功且 package 名一致。
- userdata 包与 package 包同 locale 时 userdata 覆盖 package；同 source 重复
  只保留首个并报告 issue；隐藏目录（`.` 开头）忽略，缺失扫描根目录忽略。
- `LanguagePackInfo::mount()` 返回 `LanguagePackMount{name, root, locale}`，
  可交给 `AssetService::mountLanguagePack` 后直接 `setActiveLanguagePack`。

### 10.2 远程

- `languages.json` 提供可下载语言及 `baseUrl`/版本/大小。
- 语言包目录生成 `files.json`：

```json
{
  "files": [
    {"path": "locale.json", "size": 123, "sha256": "..."},
    {"path": "l10n.json", "size": 123, "sha256": "..."},
    {"path": "assets/manifest.bytes", "size": 123, "sha256": "..."},
    {"path": "assets/bundles/....pkg", "size": 123, "sha256": "..."}
  ]
}
```

- 下载器：
  - 由 `hbn_lang_pack` 生成 `files.json`；
  - 复用 Parcel `IHttpTransport`（Windows 先 `WinHttpTransport`）；
  - 逐文件下载到用户数据临时目录，校验大小/SHA-256；
  - 全部成功后原子替换 `languages/<tag>/`；
  - 支持取消、重试、进度事件、失败清理；
  - 只接受数据文件，拒绝 DLL/可执行文件。
- 远程 URL 未配置时：
  - 只显示已安装语言；
  - 选择未安装语言显示“不可用”，不报致命错误。
- 下载完成 → 安装 → **自动切换**（用户不需要再点一次）。
- 测试使用本地 HTTP 服务器提供 `languages.json`、`files.json` 和文件。

## 11. 编辑器本地化面板

`EditorLocalizationPanel` + `LocalizationProject`（纯 C++ 模型）：

### 11.1 Strings

- 读取/保存 `localization/catalog.json`、`<locale>.json`。
- 表格：key、各语言、状态（已翻译/缺失/多余/占位符不一致）。
- 搜索、过滤、添加/删除/重命名 key、复制默认语言、Undo/Redo。
- `data-l10n` 用量扫描：RML 文件中的 key；标记未使用 key（仅 RML 范围）。
- 原子保存、按 key 排序、UTF-8、稳定 diff。
- 已实现：`hbn::editor::LocalizationProject`（纯模型）与 `hbn_editor` 的
  Localization 页签；`l10n::serializeCatalog`/`serializeTranslationTable`
  提供稳定序列化。默认读取 `<source-root>/localization`，可用
  `--localization-root` 覆盖；RML 扫描根为 source root。

### 11.2 Resources

- 读取/保存 `localization/resources.json`。
- 只列 UI 图片、字体、音频、Timeline。
- 每行：基础 address、类型、默认资源、各语言源文件、状态。
- 预览：图片/音频。
- 校验：
  - 基础 address 存在；
  - 每个语言源文件存在；
  - 构建后语言包 address/GUID 与基础包一致；
  - 缺失变体回退基础资源。
- “Build”：
  - 直接调用 `hbn_lang_pack`；
  - 同屏显示可复制的 CLI 命令；
  - 输出/错误进入编辑器控制台。
- 面板自身走编辑器 en/zh 文案表。

## 12. 构建与打包

### 12.1 `hbn_lang_pack`

输入：

- 基础 Parcel 包/`pack.json`；
- `localization/resources.json`；
- `localization/catalog.json`、语言表；
- 目标平台/配置。

输出：

```text
languages/<tag>/
  assets/          # Parcel 包，address/GUID 与基础包一致
  l10n.json
  locale.json
  files.json
languages.json     # 默认写到 <output>/../languages.json
```

已实现（LANGPACK-001/002）：

```powershell
hbn_lang_pack --base-package=<package-root> --resources=<localization/resources.json> `
  --catalog=<localization/catalog.json> --l10n=<localization/en.json> `
  --locale=en --output=<languages-root> [--source-root=<dir>] [--package=hbn_lang_en] `
  [--name=English] [--engine=">=0.9"] [--fallback=zh-Hans] [--default-locale=zh-Hans] `
  [--font=<address>]... [--base-url=https://example.invalid/languages/{locale}] `
  [--languages-json=<file>] [--version=1.0.0] [--target=windows] [--jobs=1] [--force]
```

`--base-package` 可为包含 `manifest.bytes` 的包根或 manifest 文件；`--base=` 为别名。
`--catalog` 缺省为 `<resources-dir>/catalog.json`，用于补全 `name`/`fallback`/`fonts`；
`--l10n` 缺省为 `<resources-dir>/<locale>.json`，不存在时写空表 `{}`，显式指定但缺失则报错。
`--languages-json` 缺省写到 `outputRoot.parent_path()/languages.json`。

流程：

1. 读取基础 `manifest.bytes`，按 `resources.json` 的 address 校验基础
   GUID/type；无对应 locale 源文件的资源跳过并由基础包回退；
2. Raw/Text 资源直接编码为基础 GUID 的 `.prca`；TextureAsset 经 Parcel
   texture import 后把 cooked 文件名重映射为基础 GUID（当前 Parcel texture
   dedup 会给出 canonical GUID，不能直接依赖 `.parcelmeta`）；
3. Parcel pack，每个资源使用显式 address，保持基础包 address/GUID；
4. 校验语言 manifest 的 address/GUID/type parity 与 bundle hash；
5. 在 staging 写 `locale.json`、稳定排序的 `l10n.json`，再递归写 `files.json`
   （路径使用 `/`，包含除自身外的所有文件、size 与 SHA-256）；
6. 原子替换 `languages/<tag>`；扫描 output 下有效语言包，写 `languages.json`
   （`baseUrl` 中的 `{locale}` 会替换，size 为 `files.json` 中文件大小之和）；
7. 失败不生成最终目录（`.building` staging 保留用于诊断）。

### 12.2 `hbn_packager`

- 复制基础 `assets/`。
- 复制已构建的 `languages/`（含每个包的 `files.json`）。
- 生成/合并 `languages.json`；`hbn_lang_pack` 已能在输出目录生成，packager 最终以复制结果为准。
- `package.json` 写 `default: zh-Hans` 和语言列表。
- 不把 `hbn_lang_pack` 加入游戏/编辑器依赖图。

### 12.3 发布

- 基础包：中文 + 公共资源。
- 语言包：每种语言独立目录/zip 或 HTTP 文件树。
- 本地安装：解压到 `languages/`。
- 远程安装：上传语言包目录与 `languages.json`，运行时按 `files.json` 下载。

## 13. 数据格式

### 13.1 `localization/resources.json`

```json
{
  "schema": 1,
  "resources": [
    {
      "address": "ui/logo",
      "type": "image",
      "sources": {
        "zh-Hans": "Assets/zh-Hans/ui/logo.png",
        "en": "Assets/en/ui/logo.png"
      }
    },
    {
      "address": "audio/vo/intro",
      "type": "audio",
      "sources": {
        "zh-Hans": "Assets/zh-Hans/audio/vo/intro.ogg",
        "en": "Assets/en/audio/vo/intro.ogg"
      }
    },
    {
      "address": "timelines/cutscene_01",
      "type": "timeline",
      "sources": {
        "zh-Hans": "Assets/zh-Hans/timelines/cutscene_01.json",
        "en": "Assets/en/timelines/cutscene_01.json"
      }
    }
  ]
}
```

### 13.2 `locale.json`

```json
{
  "schema": 1,
  "tag": "en",
  "name": "English",
  "version": "1.0.0",
  "engine": ">=0.9",
  "fallback": "zh-Hans",
  "package": "hbn_sample_en",
  "root": "assets",
  "fonts": ["fonts/NotoSans-Regular.ttf"]
}
```

`name`/`fallback`/`fonts` 可由 `catalog.json` 对应 locale 补全，CLI 显式值优先；
非默认 locale 未指定 fallback 时使用 `zh-Hans`。

### 13.3 `languages.json`

```json
{
  "schema": 1,
  "default": "zh-Hans",
  "packs": [
    {
      "tag": "en",
      "name": "English",
      "version": "1.0.0",
      "baseUrl": "https://example.invalid/languages/en",
      "size": 123456
    }
  ]
}
```

`hbn_lang_pack` 默认写到 `<output>/../languages.json`；`baseUrl` 支持 `{locale}` 占位；
`size` 为 `files.json` 中文件大小之和。

### 13.4 `package.json`

```json
{
  "locale": {
    "default": "zh-Hans",
    "available": ["zh-Hans"],
    "remoteManifest": ""
  }
}
```

`remoteManifest` 为空表示不启用远程下载。

## 14. 公开 API 草案

### 14.1 `hbn::l10n::LocalizationService`

```cpp
bool parseCatalog(std::string_view json, Catalog& out, std::string* error = nullptr);
bool parseTranslationTable(std::string_view locale, std::string_view json,
                           TranslationTable& out, std::string* error = nullptr);

struct LocaleManifest {
    int schema = 1;
    std::string tag;
    std::string name;
    std::string version;
    std::string engine;
    std::string fallback;
    std::string package;
    std::string root = "assets";
    std::vector<std::string> fonts;
};

bool parseLocaleManifest(std::string_view json, LocaleManifest& out,
                         std::string* error = nullptr);

struct LocaleArgument {
    std::string_view name;
    std::string_view value;
};

enum class PlaceholderIssue : std::uint8_t { MissingInTarget, ExtraInTarget };

struct PlaceholderMismatch {
    std::string key;
    std::string placeholder;
    PlaceholderIssue issue;
};

bool validatePlaceholders(const TranslationTable& reference,
                          const TranslationTable& target,
                          std::vector<PlaceholderMismatch>& mismatches);

class LocalizationService {
  public:
    bool loadCatalog(std::string_view json, std::string* error = nullptr);
    bool loadTable(std::string_view locale, std::string_view json,
                   std::string* error = nullptr);
    bool setLocale(std::string_view locale, std::string* error = nullptr);

    std::string_view locale() const noexcept;
    const Catalog& catalog() const noexcept;
    std::span<const std::string> fallbackChain() const noexcept;
    bool has(std::string_view locale, std::string_view key) const;
    const TranslationTable* table(std::string_view locale) const noexcept;
    std::string translate(std::string_view key) const;
    std::string translate(std::string_view key,
                          std::span<const LocaleArgument> arguments) const;
    const MissingKeySet& missingKeys() const noexcept;
};
```

`has(locale, key)` 只查指定 locale 的表，不沿 fallback 链。

### 14.2 `hbn::asset::AssetService`

```cpp
struct LanguagePackMount {
    std::string name;
    std::string root;
    std::string locale;
};

bool mountLanguagePack(const LanguagePackMount& mount, std::string* error = nullptr);
bool unmountLanguagePack(std::string_view locale, std::string* error = nullptr);
bool setActiveLanguagePack(std::string_view locale);
std::string_view activeLanguagePack() const noexcept;
std::vector<LanguagePackMount> mountedLanguagePacks() const;

enum class LanguagePackSource : std::uint8_t { Package = 0, UserData };

struct LanguagePackRoot {
    std::string path; // <package>/languages or <userdata>/languages
    LanguagePackSource source = LanguagePackSource::Package;
};

struct LanguagePackInfo {
    std::string locale;
    std::string name;
    std::string version;
    std::string fallback;
    std::string package;
    std::string path;  // pack directory
    std::string root;  // Parcel builtin root containing manifest.bytes
    std::vector<std::string> fonts;
    LanguagePackSource source = LanguagePackSource::Package;
    LanguagePackMount mount() const;
};

struct LanguagePackIssue {
    std::string locale;
    std::string path;
    std::string error;
};

struct LanguagePackScanResult {
    std::vector<LanguagePackInfo> installed;
    std::vector<LanguagePackIssue> issues;
    const LanguagePackInfo* find(std::string_view locale) const noexcept;
    const LanguagePackIssue* findIssue(std::string_view locale) const noexcept;
};

LanguagePackScanResult scanLanguagePacks(std::span<const LanguagePackRoot> roots);
```

`root` 是包含 `manifest.bytes` 的 Parcel builtin root；`name` 在单个
`AssetService` 内唯一。挂载后默认不生效，需 `setActiveLanguagePack(locale)`；
空 locale 恢复基础包。active pack 只覆盖其 manifest 中存在的 address/GUID，
其余资源逐项回退基础包。`load`/`find`/`openRaw`/`dependencies` 先查 active，
缺失回退基础包；`assets()` 返回基础包并按 address 应用 active 覆盖，语言包独有
资源追加。`unmountLanguagePack` 在包仍被 handle 或 `RawAssetReader` 使用时
返回 false，避免悬挂引用。扫描器不打开 Parcel Package，只验证目录/JSON/
manifest；挂载时 Parcel 仍会做最终 bundle 校验。

### 14.3 `hbn::ui::UiService`

```cpp
struct UiConfig {
    // ... existing fields ...
    std::vector<std::string> fonts;             // extra fallback faces
    std::function<void()> onLocaleChanged;      // after reloadDocuments
};

bool attachAssetService(asset::AssetService& service);
void detachAssetService();

bool attachLocalization(l10n::LocalizationService& service);
void detachLocalization();
bool refreshLocalization();
bool setLocalizedText(UiDocumentHandle document, std::string_view elementId,
                      std::string_view key,
                      std::span<const l10n::LocaleArgument> arguments = {});

bool reloadDocuments(std::string* error = nullptr);
bool loadFonts(std::span<const std::string> fontPaths,
               std::string* error = nullptr);
std::vector<std::string> loadedFonts() const;
```

`attachAssetService` 让相对 UI 文件优先经 `AssetService::openRaw`，失败回退
`UiConfig.root`。`reloadDocuments` 保留 handle 并按原始路径/内存内容重载所有
文档；重载前释放 texture/geometry 与样式/模板缓存，使图片从 active 语言包重新
读取；重载后重新应用 `data-l10n` 并触发 `UiConfig::onLocaleChanged`。监听器不会
恢复，调用方需在回调中重建。`loadFonts` 走同一 FileInterface，支持已挂载语言包
的 raw 字体；字体列表在启动/安装时加载，避免运行时重建字体 atlas。

### 14.4 `hbn::app::LocalizationRuntime`

```cpp
struct LocaleSwitchCallbacks {
    std::function<void()> pauseAudio;
    std::function<void()> resumeAudio;
    std::function<void()> onLocaleChanged;
    std::function<bool(std::string*)> reloadUi;
    std::function<bool(std::string*)> reloadTimeline;
    std::function<void()> pauseInput;
    std::function<void()> resumeInput;
    std::function<void()> pauseTimeline;
    std::function<void()> resumeTimeline;
};

struct LanguagePackState {
    std::string locale;
    bool installed = false;
    bool active = false;
    std::string error;
};

class LocalizationRuntime {
  public:
    bool initialize(asset::AssetService& assets,
                    l10n::LocalizationService& text,
                    LocaleSwitchCallbacks callbacks,
                    std::string* error = nullptr);
    bool setLocale(std::string_view tag, std::string* error = nullptr);
    const LanguagePackState& state() const noexcept;
};
```

`setLocale` 的 pause/reload/resume 顺序与第 9 节一致；UI/Timeline reload 失败时恢复
旧 active pack、旧 locale，并重新调用两个 reload 回调和 `onLocaleChanged`。安装/
下载入口属于 INSTALL-001/002，尚未放入 runtime。

具体签名以实现时头文件为准；本文件约束行为与依赖方向。

## 15. 实施清单

### P0 文本 + 编辑器 UI

- [x] L10N-001：新增 `hbn_l10n` 模块、平铺 JSON 解析、catalog、fallback（2026-12-02）。
- [x] L10N-002：占位符 `{name}`/`{0}`、转义、校验、缺参数告警（2026-12-02）。
- [x] L10N-003：`UiService::attachLocalization`、自动应用、`refreshLocalization`、
      `setLocalizedText`（2026-12-02）。
- [x] EDITOR-001：`editor/l10n/zh-Hans.json`、`tr()`、全部可见文案接入（2026-12-02）。
- [x] EDITOR-002：系统语言、`editor-settings.ini`、CJK 字体加载/回退（2026-12-02）。
- [x] EDITOR-003：`LocalizationProject` 与 Localization 面板 Strings 页签、校验、保存、Undo/Redo（2026-12-03）。
- [x] TEST-001：`hbn_l10n` 单测、`hbn.ui` attach/refresh、编辑器 locale/前缀 fallback、设置持久化与语言优先级测试；`tools/check_l10n_coverage.py` 覆盖 editor `tr()`/`trId()` 静态字面量并接入 CI/`-Mode l10n`（2026-12-03）。

### P1 语言包 + UI 图片

- [x] ASSET-001：`AssetService` 基础+语言包挂载、active 优先级、`findByGuid` 回退与安全卸载（2026-12-03）。
- [x] ASSET-002：语言包扫描/校验/本地安装状态（2026-12-03）。
- [x] UI-001：`UiFileInterface` 支持 `AssetService::openRaw` 内存 stream（2026-12-03）。
- [x] UI-002：文档 reload、纹理释放、字体列表、`onLocaleChanged` UI 重建（2026-12-03）。
- [x] LANGPACK-001：`hbn_lang_pack` 构建同 address/GUID 语言包（2026-12-03）。
- [x] LANGPACK-002：`l10n.json`、`locale.json`、`files.json`、`languages.json` 与 catalog/table 输入（2026-12-03）。
- [x] TEST-002：`hbn_lang_pack` 构建 fixture + 双 Package 覆盖 + UI Raw 图片切换（2026-12-03）。

### P2 音频 + Timeline

- [x] AUDIO-001：AudioService/AudioSystem 使用当前语言包；`handleLocaleChanged` 停止 voice、卸载缓存并禁止 playOnAwake 自动恢复（2026-12-03）。
- [x] TIMELINE-001：per-locale Timeline 加载、时间恢复、事件/时长校验（2026-12-03）。
- [x] RUNTIME-001：`LocalizationRuntime` 切换编排、失败回滚（2026-12-03）。
- [x] TEST-003：音频本地化、Timeline 时间恢复、切换失败回滚；由 AUDIO-001、TIMELINE-001、RUNTIME-001 的资产级测试共同覆盖（2026-12-03）。

### P3 下载 + 面板资源

- [ ] INSTALL-001：本地/远程语言包安装器、`files.json` 下载、哈希校验、
      原子安装、进度/取消/重试。
- [ ] INSTALL-002：未安装语言自动下载并切换。
- [ ] EDITOR-004：Resources 页签、预览、直接构建、CLI 命令显示。
- [ ] PKG-001：packager/release 脚本生成基础包 + 语言包。
- [ ] DOC-001：更新 `docs/08`、`docs/10`、`docs/18`、`docs/32`、
      本文件状态。
- [ ] TEST-004：本地 HTTP 下载测试、packager smoke、编辑器面板测试。

## 16. 测试与验收

1. `hbn_l10n`：
   - fallback 链、缺 key 一次告警、重复 key 错误；
   - `{name}`/`{0}`/`{{`/`}}`、缺失参数保留与一次告警；
   - 各语言共享 key 的占位符不一致检测、位置下标规范化。
2. `hbn.asset`（ASSET-001/ASSET-002，已实现）：
   - 双 Parcel 包同 address/GUID 覆盖；
   - 当前语言包缺失回退基础包；
   - `findByGuid` 当前包 → 基础包 → 当前包同 address 回退；
   - 卸载语言包不泄漏、不悬挂 RawAssetReader；
   - package/userdata 扫描、userdata 优先、`locale.json`/`l10n.json`/
     `manifest.bytes` 校验与错误清单；
   - 扫描结果可直接挂载并切换。
3. `hbn.ui`：
   - 文档自动应用 `data-l10n`、`refreshLocalization`、`setLocalizedText`（已实现）；
   - 子结构元素跳过、无文案表时保留 fallback（已实现）；
   - `UiFileInterface` 经 `AssetService::openRaw` 读取 raw 文档/图片/字体，
     找不到回退 `UiConfig.root`（已实现）；detach 后不再访问资产服务；
   - 文档 reload、纹理释放与字体列表（UI-002，已实现）：
     `hbn.ui.ui service reloads documents and clears runtime listeners` 覆盖路径/
     内存文档重载、handle 稳定、监听器清理与 `onLocaleChanged`；
     `hbn.ui.ui service reloads documents from the active language pack` 覆盖同
     address 语言包 RML 覆盖及切回基础包；
     `hbn.ui.ui raw image follows the active language pack` 覆盖 `hbn_lang_pack`
     构建的 raw 图片经 UI FileInterface 在 base/language/base 间切换。
4. 音频/Timeline：
   - `AudioSource` GUID 解析当前语言包（AUDIO-001，已实现）；
   - `AudioSystem::handleLocaleChanged` 停止 voice、卸载系统 clip 缓存，已有 slot
     不因 `playOnAwake` 自动重启；`hbn.audio.audio system reloads clips after active
     language pack changes` 覆盖 base → language → base WAV 切换（已实现）；
   - Timeline 时间恢复、事件/时长报告（TIMELINE-001，已实现）：
     `hbn.timeline.timeline reloads localized assets and restores player time`
     覆盖 en 语言包音频 clip 时间/时长调整、fr 事件 ID 不匹配 strict 拒绝，以及
     ja 缺少 Timeline 时回退基础 Timeline + active 音频资源。
   - 切换编排（RUNTIME-001，已实现）：
     `hbn.app.localization runtime switches packs and restores state on failure`
     覆盖 pause/reload/resume 顺序、active pack + locale 切换、UI reload 失败回滚，
     以及未安装语言的错误与状态更新。
   - 上述 audio、Timeline、runtime 三个测试共同构成 TEST-003 验收（已实现）。
5. 安装器：
   - 本地目录安装；
   - 本地 HTTP 服务器逐文件下载；
   - SHA-256 失败拒绝；
   - 临时目录原子安装；
   - 下载完成自动切换。
6. 编辑器：
   - 面板 Strings 模型往返、校验、保存、Undo/Redo、RML 用量扫描；
   - `tools/check_l10n_coverage.py` 检查 `tr()`/`trId()` 静态字面量均有文案，
     覆盖跨行拼接、转义/raw 字符串、`": "` 前缀与动态调用跳过；
   - 编辑器 UI 文案表加载、前缀状态翻译、设置文件与缺失回退（`hbn.editor.l10n.*`，已实现）；
   - CJK 字体缺失回退。
7. 打包：
   - `hbn.lang_pack.*` 已覆盖基础包 fixture + en 语言包的 Raw/Text/Texture
     资源、address/GUID/type parity、force 覆盖、缺失源与非法 translation table；
   - 已覆盖 `locale.json`/`l10n.json`/`files.json`/`languages.json` 内容与非法输入；
   - 中文基础包、字符串/Timeline 完整校验和 `hbn_packager` 的
     `package.json`/最终 `languages.json` 由 PKG-001 补齐；
   - `hbn_min`、模块关闭矩阵、无新增警告。

## 17. 风险与限制

- `AssetService` 多 Package 是核心资产层改动，必须保留单 Package 行为和现有测试。
- 语言包 address/GUID 一致性依赖 Parcel `.parcelmeta` 与 pack 配置，构建工具必须强校验。
- `reloadDocuments` 保留文档 handle，但会清空运行时监听器；游戏必须在
  `UiConfig::onLocaleChanged` 中重新注册点击/委托回调并重建动态行。
- 动态切换不保留脚本状态；实体/组件/Transform 不受影响。
- 本地化语音时长不一致只做报告/回退，不做运行时时间拉伸。
- 远程 CDN 尚未提供；先支持可配置 URL 和本地 HTTP 测试。
- Windows 先支持 HTTP；macOS/Linux 需要补传输后端。
- 编辑器文案量大，按 `editor/main.cpp` → Sprite/VFX → C# Tools 分步覆盖。

## 18. 配置项

| 配置 | 默认 | 说明 |
|---|---|---|
| `HBN_ENABLE_LOCALIZATION` | ON | 构建 `hbn_l10n` 与运行时文本支持 |
| `HBN_BUILD_LANG_PACK` | OFF | 构建 `hbn_lang_pack` host tool |
| `--language=<tag>` | `zh-Hans` | 运行时初始语言 |
| `--editor-language=<tag>` | 系统语言 → `en`/`zh-Hans` | 编辑器 UI 语言；覆盖设置文件 |
| `--editor-l10n=<path>` | `editor/l10n/<tag>.json` | 编辑器文案表路径 |
| `--editor-font=<path>` | 内置候选 → 系统 CJK 字体 | 编辑器 CJK 字体路径 |
| `--localization-root=<path>` | `<source-root>/localization` | 编辑器本地化项目目录 |
| `editor-settings.ini` | 工作目录 | 编辑器持久化 `editor-language` |
| `--preview-language=<tag>` | `zh-Hans` | 编辑器内容预览语言 |
| `remoteManifest` | 空 | 远程 `languages.json` URL；空表示仅本地 |
| `languages/` | 包目录/用户数据 | 已安装语言包扫描目录 |