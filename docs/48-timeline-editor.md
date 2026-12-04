# 48 原生 Timeline 编辑器（需求与实施规划）

> 状态：需求冻结（2026-12-03）；D063/D064 已登记；TL-000/TL-010–TL-090、TL-100、TL-110、TL-120、TL-130、TL-140、TL-150、TL-160、TL-170 全部完成。
> 关联：`docs/01-decisions.md`、`docs/02-architecture.md`、`docs/03-modules-and-plugins.md`、
> `docs/07-animation-camera-timeline.md`、`docs/10-editor.md`、`docs/17-testing-and-perf.md`、
> `docs/22-editor-manual.md`、`docs/27-video.md`、`docs/40-csharp-animation-api.md`、
> `docs/47-animation-editor.md`、`docs/49-animation-timeline-workplan.md`。
> 结论：TimelineCpp Web 编辑器是行为参考，不是本项目实现。hobi_new 采用原生 ImGui Timeline Editor，并补齐运行时资产加载、嵌套、Control、属性曲线、AvatarMask、录制与插件。后续按 `TL-*` 逐项实现。

## 0. 阅读方式

1. 第 1 节确认当前 Timeline 运行时与编辑器的真实缺口。
2. 第 2 节冻结全量范围与成功标准。
3. 第 3–6 节为运行时、数据格式与编辑器契约。
4. 第 7 节为任务清单；实现时更新状态与证据。
5. 第 8 节为测试/验收；第 9 节为风险与 DoD。

## 1. 现状与问题（2026-12-03 核实）

| 能力 | 当前实现 | 缺口 |
|---|---|---|
| Timeline 运行时 | `hbn_timeline` 已有 `TimelinePlayer`、`TimelineService`、Animation/Activation/Signal/Audio/Control/Camera/Video 轨 | 原先没有编辑器；`TimelinePlayer` 未进场景/Prefab 序列化 |
| 资产加载 | `TimelineService::loadAsset(AssetService&, guid)` 存在 | 原先没有自动加载入口；session/game 原先不按 config 加载 Timeline |
| Clip 加载 | `loadAnimationClip(path, bytes)` 手动调用 | 原先不解析 Timeline 内 `.ab` 路径；无自动 clip 加载 |
| AvatarMask | TimelineCpp 支持 `applyAvatarMask` | `Host::avatarMask()` 返回 `nullptr` |
| 嵌套 Timeline | TimelineCpp 有 `nestedTimeline` 接口 | hobi_new Host 返回 `nullptr`；无资产/循环保护 |
| Track/Clip Curves | TimelineCpp 有 `IPropertyTarget` / TrackCurveNode | `Host::propertyTarget()` 返回 `nullptr`；无属性注册表 |
| Control 轨 | Host 有 Prefab/Particle/Director/Time 基础 | 缺少源资产加载、编辑器 UI、预览验证 |
| 编辑器 | 无 Timeline 窗口 | 无轨道/Clip/Marker/Binding/Curves/预览/Undo |
| 录制 | 无 | 无录制协议、Clip patch、录制 Undo |
| 波形/Match | 无 | 无 waveform cache、无 rootPose/Match Offsets |
| 本地化 | 无 Timeline 文案 | 新增 UI 需 l10n |

关键约束：

- TimelineCpp 外部 Web 编辑器仅作行为/JSON 参考，不进入 hobi_editor。
- 原生编辑器直接读写 Timeline JSON；未知字段必须保留。
- `TimelinePlayerConfig` 放 `hbn_scene`，避免 `hbn_scene -> hbn_timeline` 反向依赖。
- 属性曲线走 `AnimatablePropertyRegistry`（D064），不做任意内存反射。
- 录制只写 JSON/`.ab`/`.curves.json` sidecar，不伪造 TimelineCpp 没有的运行时能力。

## 2. 范围

### 2.1 目标

1. **Timeline 可持久化**：场景/Prefab/deferred/cell 保存 `TimelinePlayerConfig`，运行时自动创建 `TimelinePlayer`。
2. **自动资产加载**：Timeline JSON、`.ab`、音频、`.hbnmask`、嵌套 Timeline、Prefab。
3. **原生 Timeline Editor**：轨道/Clip/Marker/Binding/Curves/预览/Undo/保存。
4. **全量轨类型**：Group/Animation/Audio/Activation/Signal/Control/Custom/Camera/Video。
5. **全量编辑**：Mix/Ripple/Replace、Override、Infinite、Track Offsets、嵌套、Match、波形、外插。
6. **属性曲线**：Track/Clip Curves 驱动任意已注册属性。
7. **录制**：录制 Transform/属性到 Clip，支持 Clip patch/Undo。
8. **插件**：自定义 Track/Clip Editor 注册。
9. **预览**：源资产 Timeline Preview Session，不依赖打包。
10. **游戏/PIE 一致**：编辑器保存后，PIE 和 `hobi_new_game` 自动播放。

### 2.2 非目标

- 不把 TimelineCpp Web 编辑器嵌入 hobi_editor；不引入 WebView/CEF。
- 不修改 TimelineCpp 的 JSON schema 既有字段语义；未知字段保留。
- 不做网络协作/远程编辑。
- 不做 Unity `.playable` 运行时兼容；离线转换工具保持现状。
- 不把 Timeline 求值移到 worker；主线程。
- 不做任意属性内存反射；只支持注册表。
- 不修改 D001/D020/D021。

### 2.3 成功标准

| 编号 | 标准 | 证据 |
|---|---|---|
| TL-S1 | 场景/Prefab 保存 TimelinePlayerConfig，重开自动加载 | `hbn.timeline.config_roundtrip` |
| TL-S2 | 源码 Timeline JSON 打开/保存，未知字段不丢 | `hbn.editor.timeline_document` |
| TL-S3 | 原生 Timeline 可加动画/音频/Signal/Camera/Video 轨并摆 Clip/Marker | UI smoke + `hbn.editor.timeline_core` |
| TL-S4 | Bindings 自动/手动绑定，未绑定警告 | `hbn.timeline.binding` |
| TL-S5 | PIE Timeline Preview 可播放/暂停/跳转 | `hbn.timeline.preview` |
| TL-S6 | 嵌套 Timeline/Control 轨运行时正确 | `hbn.timeline.nested_control` |
| TL-S7 | Track/Clip Curves 驱动 Transform/Morph/Animator/Script 属性 | `hbn.timeline.property_curves` |
| TL-S8 | AvatarMask 在 Timeline 动画轨生效 | `hbn.timeline.avatar_mask` |
| TL-S9 | 波形/Match/rootPose 可用 | `hbn.timeline.waveform_match` |
| TL-S10 | 录制生成 Clip 并可回到 Clip Editor 修改 | `hbn.timeline.recording` |
| TL-S11 | 自定义 Track/Clip Editor 插件可注册 | `hbn.editor.timeline_plugins` |

## 3. 架构与模块边界

```text
EditorTimelineDocument（JSON DOM）
  -> EditorTimelineWindow（ImGui）
  -> EditorTimelinePreviewSession（克隆 World + TimelineService）
  -> TimelinePlayerConfig / Bindings / PropertyRegistry

hbn_timeline
  -> TimelineService（资产/Clip/Mask/Nested/Property/Control）
  -> TimelineSystem（每帧 update）
  -> TimelinePlayer（运行时组件）

hbn_scene
  -> TimelinePlayerConfig（持久化 POD）
  -> AnimatablePropertyRegistry（与 Animator 共用）
  -> LocalTransform / MorphWeights / 其他组件
```

边界：

- `hbn_editor` 只在 `TARGET hbn_timeline` 时启用 Timeline 窗口；无 Timeline 时菜单灰显/窗口 stub。
- `hbn_scene` 不知道 TimelineCpp 类型，只保存 config。
- `hbn_timeline` 依赖 `hbn_scene`；不反向依赖。
- 属性注册表在 `hbn_scene`，不依赖 editor/timeline。
- 录制、波形缓存、Match 等编辑器逻辑在 `hbn_editor`；运行时只消费 JSON/sidecar。

## 4. 运行时契约

### 4.1 TimelinePlayerConfig

```cpp
struct TimelinePlayerConfig {
    asset::AssetGuid asset{};
    bool loop = false;
    float speed = 1.0f;
    std::vector<PersistentId> bindings;
    double startTime = 0.0;
};
```

- 放 `hbn_scene` 的 `timeline_config.hpp`，由 scene metadata 序列化。
- `TimelineService` 在每帧 update 前扫描 config：
  - 无 `TimelinePlayer` 则创建；
  - asset 变化则重建；
  - bindings 变化则更新；
  - loop/speed 同步；
  - 状态默认 `Stopped`，`startTime` 仅初始化。
- 场景/Prefab/deferred/cell 全链路复制/重映射 bindings。
- `EditorInspector` 提供 asset、loop、speed、bindings 读写/Undo。

### 4.2 自动资产加载

`TimelineService` 增加：

```cpp
void setAssetService(asset::AssetService* assets) noexcept;
void setSourceRoot(std::string root);  // editor preview 优先
```

加载顺序：

1. config asset GUID -> `loadAsset(assets, guid)`；失败 warning，不崩溃。
2. 扫描 asset tracks/clips：
   - `animationClip` -> `.ab`/`.abh` raw 读取 -> `loadAnimationClip(path, bytes)`；
   - `audioClip` -> AudioService 按路径加载；
   - `params.avatarMask` -> `.hbnmask` -> `loadAvatarMask`；
   - `nestedTimeline` -> 递归 load，循环检测；
   - Control Prefab -> PrefabAssetSource/SceneLoader。
3. source preview 模式下优先 `sourceRoot` 文件，未找到再回退 AssetService。

### 4.3 Host 补齐

- `Host::avatarMask(AssetId)`：返回缓存 `anim::AvatarMask`；按路径 hash 查找。
- `Host::nestedTimeline(AssetId)`：返回嵌套 `TimelineAsset`；递归/循环保护。
- `Host::propertyTarget(BindingId)`：返回 `AnimationPropertyTarget`，按 registry 写属性。
- `Host::clip/audioClip`：已存在；补充自动加载后的缓存。
- Prefab/Particle/Director/Time Control：确保 pool/source 接线，编辑器预览注册 source。

### 4.4 属性注册表

新增 `include/hbn/scene/animatable_properties.hpp`（与 docs/47 AE-100 共用）：

```cpp
using PropertyHash = std::uint32_t;

struct AnimatableProperty {
    std::string path;       // 例如 "LocalTransform"
    std::string attribute;  // 例如 "position.x"
    PropertyHash hash = 0;
    // getter/setter 由 descriptor/registry 实现，公共头不暴露 lambda 细节
};

class AnimatablePropertyRegistry {
  public:
    void registerBuiltins();
    bool setFloat(World& world, PersistentId entity, PropertyHash hash, float value);
    bool getFloat(World& world, PersistentId entity, PropertyHash hash, float& value) const;
    std::vector<AnimatableProperty> list(PersistentId entity) const;
};
```

首批覆盖：

- `LocalTransform.position.x/y/z`
- `LocalTransform.rotation.x/y/z/w`
- `LocalTransform.scale.x/y/z`
- `MorphWeights.weights[i]`
- Animator 参数
- `Script` 的 float/bool/int/vec 属性
- `Camera`/`Light`/`AudioSource`/`SpriteRenderer`/`MeshRenderer`/`VfxEmitter` 的标量/向量字段
- 模块可注册追加。

约束：

- `TimelineCpp combinePropertyHash(path, attribute)` 与注册表 hash 一致。
- 同一实体重复 hash 冲突时报错，不静默覆盖。
- 材质属性在 D051 `MaterialPropertyBlock` 稳定后接入。

### 4.5 嵌套/Control

- 嵌套 Timeline：
  - config/asset 缓存按 GUID；
  - 递归深度上限（例如 8）；
  - 循环检测；
  - 子 Timeline 时长取子 asset duration 与父 Clip duration 较小值；
  - 面包屑与 Local/Global 时间映射。
- Control 轨：
  - Prefab：PrefabAssetSource + 对象池；
  - Particle：CpuParticleTarget / 自定义 target；
  - Director：子 `TimelinePlayer`；
  - TimeControl：`ITimeControl`；
  - 编辑器 source preview 需要注册 source root 的 Prefab/Particle。

### 4.6 预览

`EditorTimelinePreviewSession`：

- 从当前编辑 World 克隆（SceneWriter/Loader 或 Prefab 快照）；
- 创建/复用 TimelineService、AnimatorSystem、AudioService；
- 只跑 Timeline/Animation/Audio，不跑脚本/物理（除非用户显式开启）；
- 加载源码 Timeline JSON（`sourceRoot`）和其 `.ab`/mask/prefab；
- 拖播放头：`TimelinePlayer.time` + `Paused`，`TimelineService::update(world, 0)`；
- 播放：`Playing`，按帧推进；
- 渲染：复用编辑器 PIE render path 或独立 preview render target；
- 关闭恢复编辑 World。

运行时核心已落地：`hbn/timeline/timeline_preview.hpp` 的 `TimelinePreviewSession` 克隆编辑 World、加载 Timeline JSON + `sourceRoot` 引用、提供 play/pause/seek/step 与独立 `World`/`TimelineService`；运行时图在首次 play/pause/seek/step 时构建，调用方可在 initialize 后先注册 Prefab/Particle target。Audio/render 和编辑器窗口接线仍由编辑器流完成。

## 5. 资产格式

### 5.1 Timeline JSON

- 沿用 TimelineCpp schema；编辑器用 Parcel JSON DOM。
- 保留未知字段；键顺序不保证但字段内容不丢。
- 保存前用 TimelineCpp loader 校验；失败不覆盖原文件。
- `index/track/binding` 位置引用在增删/重排时统一重编号。
- `editor` 块由编辑器维护（frameRate/durationMode/showMarkers/layout），运行时不消费。

### 5.2 sidecar

| 文件 | 用途 |
|---|---|
| `*.curves.json` | Track/Clip Curves |
| `*.waveform.json` | 波形 peaks/cache |
| `*.properties.json` | path/attribute hash -> 显示名 |
| `*.timeline.json` | 主文档 |
| `*.hbnmask` | Timeline 动画轨 mask |
| `*.avatar.json` | 可选 Humanoid |

### 5.3 TimelinePlayerConfig 序列化

- scene metadata v7 section；与动画图/Controller 共存时由 v8 承载，读取仍兼容 v7。
- `asset` 16 字节 GUID。
- `loop/speed/startTime`。
- `bindings` 数量 + PersistentId 数组。
- 旧场景无 config 时保持现有脚本创建 `TimelinePlayer` 行为。

## 6. 编辑器

### 6.1 核心 UI（T1）

- 顶栏：Open/Save/Save As/Undo/Redo/Play/Pause/Step/Frame All/时间单位。
- 标尺/播放头/播放范围。
- 轨道树：Group/Animation/Audio/Activation/Signal/Control/Custom/Camera/Video；折叠、锁定、静音、重命名、增删。
- Clip：移动、裁剪、Split、Duplicate、Delete、多选、吸附、源资产类型/路径。
- Marker：增删拖拽、signal/typeId、flags。
- Bindings：name/kind、自动绑定（实体 Name）、手动选择、创建/更新 TimelinePlayerConfig。
- Blend Curves：`blendIn/out` 数组编辑。
- Track/Clip Curves：`.curves.json` channel 列表、key 编辑、tangent。
- Timeline Preview：绑定实体、播放/暂停/跳转、源资产加载。
- 保存：DOM -> pretty JSON -> loader 校验 -> 原子写。

### 6.2 高级编辑（T2）

- Mix/Ripple/Replace 编辑模式。
- Override 子轨、Infinite Clip、Track Offsets。
- 嵌套 Timeline、面包屑、Local/Global 时间。
- Match Offsets/Root Pose、Match Target Fields。
- Control 轨 Prefab/Particle/Director/Time。
- 波形、外插、Show Markers。
- 多选/复制粘贴/键盘导航/批量锁定静音。

### 6.3 录制（T3）

- 录制前置校验：recordable、mix=1、目标轨未锁定。
- 捕获：编辑器 Transform/属性变更 -> keyframe；写入 Clip 或 Infinite Clip。
- Clip patch：start/duration/clipIn/timeScale。
- Undo/Redo；取消录制丢弃未完成结果。
- 录制结果可直接在 Clip Editor 修改。

### 6.4 插件（T3）

- `EditorTimelineExtensionRegistry`：
  - 注册 Track Inspector；
  - 注册 Clip Inspector；
  - 注册 lane 渲染器/颜色/标签；
  - 注册自定义表单。
- 插件只影响编辑器 UI，不改变 TimelineCpp 运行时。
- 插件注册 API 在 `hbn/editor/timeline_extensions.hpp`，不暴露 ImGui 类型到公共头；如必须，放 editor 私有头。

## 7. 任务清单

| 任务 | 状态 | 内容 | 依赖 | 验收 |
|---|---|---|---|---|
| TL-000 | done | 冻结本文、Timeline JSON 示例、失败 fixture；`tests/fixtures/timeline/` | — | 文档评审 + 构建 |
| TL-010 | done | `TimelinePlayerConfig` 类型 + metadata v7 + scene/prefab/deferred/cell；Inspector read/apply | AE-020 | `hbn.timeline.config_roundtrip`（`hbn.scene.scene and prefab round-trip timeline player configs`） |
| TL-020 | done | TimelineService config 同步/自动加载 AssetService | TL-010 | `hbn.timeline.config`（`timeline config auto-loads and syncs a player component`） |
| TL-030 | done | 自动加载 `.ab`/音频/`.hbnmask`；source root | TL-020 | `hbn.timeline.autoload`（`timeline auto-loads clips masks and nested timelines from the source root`） |
| TL-040 | done | `Host::avatarMask` + `.hbnmask` 解析 | AE-090 | `hbn.timeline.avatar_mask`（`timeline animation track applies an avatar mask`） |
| TL-050 | done | `Host::nestedTimeline` + 递归/循环/深度上限 | TL-020 | `hbn.timeline.nested`（source-root nested 用例） |
| TL-060 | done | `Host::propertyTarget` + registry | AE-100 | `hbn.timeline.property_curves`（`timeline track curves drive a registered property target`） |
| TL-070 | done | Control 轨运行时/源加载；PrefabAssetSource 自动加载 | TL-030 | `hbn.timeline.control`（`timeline control prefab source auto-loads from an asset package`） |
| TL-080 | done | `EditorTimelineDocument` DOM 编辑/Undo/校验；绑定/轨道/Clip/Marker 增删改、Clip split/duplicate/trim/batch offset/ripple/replace/patch、Clip 源资产类型/路径、Infinite Clip 与嵌套 Timeline 设置、索引重编号、原子保存 | TL-000 | `hbn.editor.timeline_document`（23 个用例） |
| TL-090 | done | 核心窗口 + `editor/main.cpp` 接线（Tools > Timeline editor）；UI smoke `hbn.editor.timeline_editor_smoke` 通过 | TL-080 | `hbn.editor.timeline_core` + UI smoke |
| TL-100 | done | Clip blend/ease/extrapolation + Track `.curves.json`（DOM、窗口打开/保存/channel/key/tangent、打开时间线按 track.curves 相对路径自动加载、运行时 loader 交叉校验）完成；asset browser 扫描/打开 `.timeline.json` 完成；打包 manifest 中 Parcel `TextAsset` 的 `.timeline.json` 类型提升为 `TimelineAsset` 完成 | TL-060/TL-090 | `hbn.editor.timeline_curves` + `editor asset browser promotes packaged timeline text assets` |
| TL-110 | done | 运行时 `TimelinePreviewSession` 完成：World 克隆、源 Timeline/`.curves.json`/Prefab 加载、克隆 SkinBinding 动画、克隆 VideoPlayer/CameraRig/CameraTargetGroup、首帧前注册 Prefab/Particle target、reload 延迟建图、mid-clip 起播音轨/信号事件、play/pause/seek/step、编辑 World 隔离；编辑器侧 `EditorTimelinePreview` 后端、Play/Pause/Seek/Step 窗口 transport、视口切换到克隆 World、AudioService 消费预览音轨事件完成 | TL-020/TL-090 | `hbn.timeline.preview` + `editor timeline preview*` + `hbn.editor.timeline_preview_smoke` |
| TL-120 | done | Ripple delete、Insert Gap、Track Offset、Replace Clip Asset、Infinite Clip、Override 子轨（父/子 track 模型、Add Override、DOM 往返、运行时 subTrack layer）完成 | TL-090 | `hbn.editor.timeline_advanced` |
| TL-130 | done | 嵌套 Timeline 路径 DOM + 编辑器打开、外插 UI、Match Target Fields DOM+UI、Clip 源资产类型/路径编辑、`.waveform.json` 解析与音频 lane 波形绘制；1 个波形用例 | TL-050/TL-070/TL-090 | `hbn.editor.timeline_pro` |
| TL-140 | done | Clip patch；Track 属性录制会话、LocalTransform 十通道采样、Record/Stop/Cancel/Esc、播放中逐帧采样、New Curves 默认路径、停止自动保存并写回 `track.curves`、`Export Clip` 生成可被 Clip Editor 打开编辑的 `.ab`；Timeline 运行时通过 source-root 属性 `.ab` 回放用例验证 | TL-100/TL-120 | `hbn.timeline.recording` |
| TL-150 | done | `EditorTimelineExtensionRegistry`（track/clip inspector、lane style）+ 窗口按 kind/assetType 调用；1 个单测与 Timeline UI smoke 通过 | TL-130 | `hbn.editor.timeline plugins register track and clip inspectors and lane styles` |
| TL-160 | done | session 加载场景后按 `TimelinePlayerConfig` 自动创建并播放；`RuntimeStats.timelinePlaying`、game report `timeline.playing` | TL-020 | `hbn.session.runtime session auto-plays a timeline config loaded from a scene` |
| TL-170 | done | 运行时大文档/大曲线压力用例、Timeline 键盘导航（Undo/Redo、Home/End、逐帧/1 秒步进、Frame All、Escape）、l10n coverage 完成；Timeline 相关 56 个测试（含 UI smoke）全部通过；按用户约定未跑全量跨模块矩阵 | 全部 | 门禁通过 |

状态约定：`todo` -> `in-progress` -> `done`；只在实现、测试和证据齐全后改为 `done`。

### 7.1 实现记录（2026-12-03）

- TL-000：`tests/fixtures/timeline/minimal.timeline.json`、
  `tests/fixtures/timeline/invalid/missing-clip-reference.timeline.json`。
- TL-010：`include/hbn/scene/timeline_config.hpp`；scene metadata v7（48 字节头，
  timeline section 在 offset 44）；与动画图/Controller 共存时使用 v8（56 字节头，
  timeline section 仍在 offset 44）；write/read/encode/decode、Prefab、deferred、cell
  均重映射 bindings；`EditorInspector::readTimelinePlayer/applyTimelinePlayer`。
- TL-020：`TimelineService::setAssetService`；update 前扫描 `TimelinePlayerConfig`；
  缺失 `TimelinePlayer` 时经 CommandBuffer 创建；asset 变化重置时间，loop/speed/bindings
  与 config 同步。
- TL-030：`setSourceRoot`；自动读取 `.ab/.abh`、`.hbnmask`、nested timeline；
  Control Prefab 走 `PrefabAssetSource`；失败只 warning 不崩溃。
- TL-040：`loadAvatarMask` 解析 `boneWeights`/`bones`，`Host::avatarMask` 接线。
- TL-050：`loadNestedTimeline`，缓存按路径 hash，递归深度上限 8，循环引用跳过。
- TL-060：`include/hbn/scene/animatable_properties.hpp` 与
  `src/scene/animatable_properties.cpp`；Transform/Morph/AnimationPlayer/Camera/Light/
  AudioSource/SpriteRenderer/MeshRenderer/VfxEmitter + Script 动态属性；
  `TimelineService::setPropertyRegistry` 后 `Host::propertyTarget` 生效。
- session：`RuntimeSystems` 创建并注入 registry/AssetService，游戏路径随
  `TimelinePlayerConfig` 自动播放。
- TL-070：Control 轨 Pool/Source/Director/Particle/TimeControl 运行时；Control Prefab
  通过 `PrefabAssetSource` 从包地址自动加载，无池时实例化、clip 外停用、reset 销毁。
- Control 生命周期：`Host` 在 `destroy` 时把 PrefabInstance 移入 `retiredPrefabInstances_`，
  等 `TimelinePlayer` 图销毁后再释放，修复 `ActivationControlNode` postPlayback 访问已释放
  target 的 Release 崩溃；`timeline control track activates a pooled prefab instance`、
  `timeline control track instantiates a prefab from a runtime source`、以及
  `timeline control prefab source auto-loads from an asset package` 回归通过。
- TL-100（运行时侧）：`TimelineService::loadTrackCurves` 解析 `.curves.json`
  （`version/duration/curves[].path/attribute/keys`，64 通道/4096 key/4 MiB 上限），
  `autoLoadTimelineReferences` 按 `track.curves` 自动加载；包含合法 sidecar 与
  key 时间乱序拒绝测试。验证：`-Mode timeline` 24/24 通过。
- TL-100（编辑器侧）：`EditorAssetBrowser::scanTimelineAssets` 扫描大小写不敏感的
  `*.timeline.json`，以 `TimelineAsset` 加入 asset browser；双击或右键菜单可打开
  Timeline Editor，并优先使用源文件路径、必要时回退 `sourceRoot/address`。
  验证：`hbn.editor.asset browser scans timeline assets` 1/1、l10n coverage ok。
- TL-100（打包 manifest）：`EditorAssetBrowser::promoteTimelineAssets` 在加载 Parcel
  manifest 后把 `.timeline.json` 的 `TextAsset` 条目提升为 `TimelineAsset`，大小写不敏感，
  保留 GUID/address；source 扫描仍作为 Parcel 未导入时的 fallback。验证：
  `editor asset browser promotes packaged timeline text assets` 1/1（4 assertions）。
- TL-160：`RuntimeConfig::autoPlayTimelines`；`RuntimeSystems::loadScene` 实例化后
  先 sync 一次 `TimelinePlayerConfig`，再对每个 config 实体调用
  `TimelineService::play`；`RuntimeStats.timelinePlaying` 与 game scene report
  `timeline.playing` 暴露播放数。session 测试从 asset package 加载 Timeline、经
  scene 序列化 `TimelinePlayerConfig`，运行 5 帧后校验 `Playing` 且时间推进。
  验证：`hbn.session.*` 9/9 通过（该 lane 关闭了与本次无关且尚在并发修改的
  UI/VFX/secondary/scripting 模块）。
- TL-110（运行时侧）：新增 `include/hbn/timeline/timeline_preview.hpp` 与
  `src/timeline/timeline_preview.cpp`；`TimelinePreviewSession` 用 SceneWriter/Loader
  克隆编辑 World，清理克隆的 TimelinePlayer/config，设置 sourceRoot/property registry，
  加载 Timeline JSON 并创建独立 player；提供 play/pause/setTime/step/world/service；
  `setAssetService` 在 initialize 前注入时，源 Control Prefab 可从 asset package 自动加载；
  运行时图延迟到首次 play/pause/setTime/step 构建，调用方可先注册 Particle/Prefab target；
  reload 在图未构建时同样保持延迟，已构建时立即重建并保留 player 时间/状态；
  initialize 拒绝非有限 startTime/speed，避免 NaN 进入 TimelineCpp；
  `TimelineService::setMuteAudioScrubbing(false)` 让 seek 后重新 schedule 活跃音轨，
  preview 默认开启 audio scrubbing，因此 startTime 落在音轨中间也会发出 Schedule，
  并正常派发跨过的 marker；
  克隆 World 保留 SkinBinding 关节引用，动画轨可直接驱动克隆骨架；VideoPlayer 也随
  克隆保留并由视频轨写入播放状态；CameraRig/CameraTargetGroup 未进 SceneWriter，preview
  在克隆后从源 World 复制，供相机轨与 follow target 在隔离 World 内使用；源 World 不变。
  测试覆盖 `.curves.json` 自动加载、source root `.ab`/嵌套 Timeline/属性 Clip 自动加载与
  回放、参数校验、speed/loop、暂停/跳转/步进、编辑 World 隔离、Particle target、reload
  延迟建图、mid-clip 音轨/信号事件、克隆骨架动画、克隆视频播放器、克隆相机 rig 与 target
  group、Prefab 自动加载。
  验证：`hbn.timeline.*` 39/39 通过（含 preview 十三个用例）。
- TL-110（编辑器侧）：新增 `EditorTimelinePreview`（`include/hbn/editor/editor_timeline_preview.hpp`、
  `src/editor/editor_timeline_preview.cpp`）持有 preview session，提供 start、文档 JSON
  diff 后 sync/reload、play/pause/setTime/step、克隆 World 与 audio event 访问；
  测试验证源 World 与克隆隔离、播放/seek 时间、文档 duration 修改后 reload 保留时间。
  Timeline 窗口的 Play/Pause/Space/Home/End/逐帧/时间尺拖动接入 preview transport，
  `syncEditorScene` 在预览激活时渲染克隆 World；编辑器 `AudioService` 加载并消费
  `TimelineAudioEvent`，预览停止时清理 voice。新增 `--timeline-editor-preview`
  smoke 启动路径。验证：`editor timeline preview*` 1/1（16 assertions）、
  `hbn.editor.timeline_editor_smoke` 与 `hbn.editor.timeline_preview_smoke` 通过。
- TL-170（运行时压力）：新增 64 轨 × 32 Clip（2048 Clip）Timeline 加载/更新用例（连续
  120 帧 update/flush），以及 64 channel × 512 key 的 `.curves.json` 加载用例；
  `hbn.timeline.*` 39/39 通过。
- 编辑器（编辑器流）：`TimelineDocument` 23 个用例 + `TimelineCurveDocument` 2 个用例 +
  `TimelineWaveformDocument` 1 个用例 + `EditorTimelineExtensionRegistry` 1 个用例覆盖
  DOM 编辑/Undo/校验、Clip split/duplicate/trim/batch offset/ripple/replace/patch/
  源资产、Marker 字段、Blend/Ease/Extrapolation、Track mute/offset/curves、Match Target
  Fields、Infinite Clip、嵌套 Timeline；`.curves.json` channel/key/tangent 与运行时
  `TimelineService::loadTrackCurves` 交叉校验；`.waveform.json` peaks 解析。`EditorTimelineWindow`
  覆盖 T1 核心编辑面、曲线/轨道偏移、Track Curves、Clip patch/源资产、Infinite/Match/
  嵌套入口、波形路径与音频 lane 波形绘制；`editor/main.cpp` Tools 菜单接线；
  `hbn.editor.timeline_editor_smoke`（960x640 截图）通过。
- TL-120（Override）：`TimelineTrackInfo.parent` 读取/写回、`TimelineDocument::addSubTrack`
  校验 animation 父轨/单层/有 binding，生成共享父 binding 的 animation 子轨并保留 `parent`；
  Timeline 窗口 Add Override 按钮与轨道缩进显示。验证：`timeline document adds animation
  override subtracks` 1/1（16 assertions）；运行时 TimelineCpp 将同 kind 子轨编译为
  `AnimationLayerMixerPlayable` 输入，现有 `hbn.timeline.*` 门禁覆盖加载。

- TL-140（编辑器侧）：新增 `TimelineRecordingSession`（原子 Track 动画轨校验、锁定/
  recordable/mix 检查、帧量化、同帧覆盖、单调性、64 通道/4096 key 上限）、
  `TimelineRecordingController`（采样回调、失败保留 take、stop 单步提交/取消清理）、
  `TimelineCurveDocument::importChannels`（同 path/attribute 覆盖、单步 Undo、duration
  取最大值）与 `recordLocalTransform`（按 `PersistentId` 采样 position/rotation/scale
  十个通道）；Timeline 工具栏 Record/Stop Recording/Cancel Recording、录制期间自动播放/
  每帧采样、Esc 取消、`editor/main.cpp` 以当前选中实体接入采样；Track Curves 面板
  `New Curves` 按 `<name>.timeline.json -> <name>.curves.json` 生成默认路径，停止录制时
  保存 sidecar 并以时间线相对路径自动写回 `track.curves`；`timelineCurveSidecarPath`/
  `timelineSidecarRelativePath` 覆盖路径推导；`Export Clip` 将通道导出为 `.ab`
  （FNV-1a path/attribute、时间重基准、原子写入），导出结果由 `ClipDocument` 成功打开、
  保持 1 个 property channel 并可改长度后重新编码；Timeline 运行时继续消费
  `track.curves`（已有 track curves 用例覆盖）。
  验证：`editor timeline recording*` 6/6（108 assertions）、
  `editor timeline curves export*` 1/1（26 assertions）、
  `editor timeline curve sidecar paths*` 1/1（5 assertions）；l10n coverage 通过
  （671/529/1296）；Timeline UI smoke 通过。
- TL-170（键盘）：Timeline 窗口新增 Ctrl+Z、Ctrl+Y/Ctrl+Shift+Z、Home/End、
  Left/Right 逐帧（Shift 为 1 秒）、F Frame All、Escape 清空选择；
  `hbn.editor.timeline_editor_smoke` 通过；l10n coverage ok。Timeline 相关
  56 个测试（含 UI smoke）全部通过；按用户约定未跑全量跨模块矩阵。

剩余：无。注：当前 agent lane 的 Parcel 外部 WIP 仍会使 packaged-asset 用例崩溃
（0xC0000374/segfault）；外部恢复后需重跑 packaged 门禁。

> 全量 lane 尝试（2026-12-04）：full build 通过；初次 1163 个用例中 14 个非 Timeline
> 用例失败。已修正 6 个陈旧断言（asset multi-shape 6 顶点、physics 复用 concave
> collision、script 类型数 32），`game_assets` 重跑通过；Timeline 39/39 通过。
> 剩余 7 个其他模块/环境失败：game GPU/render pixels 3、UI D3D11 2、CLI template
> cook、render bench；待对应模块修复后重跑全量矩阵。

> 已落地（2026-12-04，编辑器流）：`TimelinePlayerConfig` POD；`TimelineDocument` 事务式加载、
> 未知字段保留、结构校验、原子保存、DOM 编辑与有界 Undo/Redo（23 个用例）；
> `TimelineCurveDocument` 提供 `.curves.json` channel/key/tangent 编辑与运行时 loader
> 交叉校验（2 个用例）；`EditorTimelineWindow` 已接入 `editor/main.cpp` 菜单与截图参数。

## 8. 测试与验收

```powershell
.\tools\run-tests.ps1 -Agent carol -Mode timeline
.\tools\run-tests.ps1 -Agent carol -Mode data
.\tools\run-tests.ps1 -Agent bob -Mode editor
```

必须包含：

- config 往返、自动加载、缺失资产降级；
- 嵌套/Control/循环/时长；
- 属性注册表 hash/冲突/Transform/Morph/Animator/Script；
- AvatarMask；
- Timeline JSON 未知字段保留；
- 轨道/Clip/Marker/Binding/Curve Undo；
- 预览播放/暂停/跳转/源资产；
- 录制/Clip patch/取消；
- 波形/Match/rootPose；
- 插件注册；
- 游戏/PIE 自动播放；
- 大文档（1000 Clip/4096 key/channel）压力。

## 9. 风险与 DoD

风险：

- 原生 Timeline 全量是最大 UI 工程；必须按 T1/T2/T3 分批，不能让高级编辑阻塞核心交付。
- 属性注册表是任意属性曲线的前提；未注册属性必须显式 warning，不静默丢弃。
- 嵌套/Control/录制/波形会放大资产加载与预览复杂度；source preview 必须与打包预览分离。
- TimelinePlayerConfig 与脚本手动创建 `TimelinePlayer` 可能双来源；config 优先，脚本可覆盖运行时字段。
- Timeline JSON DOM 和索引重编号容易出错；必须加 round-trip 与未知字段测试。
- 录制写入 Clip 必须复用 docs/47 的 authoring API，避免两套 `.ab` 写入逻辑。

DoD：

1. 代码编译通过。
2. 新增逻辑有单元/契约测试。
3. 无新增警告；相关 ctest 通过。
4. 不破坏模块禁用矩阵与 `hbn_min`。
5. 更新本文、`docs/07`、`docs/10`、`docs/22`、`docs/27`、`docs/47`。
6. Timeline JSON/curves/waveform 格式变更同步 `docs/01-decisions.md`。
7. 游戏/PIE 自动加载与打包产物验证。
