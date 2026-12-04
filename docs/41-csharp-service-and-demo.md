# 41 C# 服务补全与垂直切片验收

## 0. 状态与范围

- 状态：P5/P6 骨架实现，依赖 `docs/36` 的 P0–P4；外部渲染/场景树修复后补全运行验证。
- 目标：补齐「做游戏还需要」的服务 API，并用一个只用 C# 脚本驱动的切片验收。
- 非目标：网络、服务器、完整玩家存档格式、音频中间件、复杂材质/Shader 脚本 API。
- 本册优先级低于实体/输入/UI/动画；不阻塞 P1–P4。

## 1. 现状

| 服务 | 当前 | 证据 |
|---|---|---|
| Audio | 只有 `Audio.Play(clip, loop)` | `managed/Hobi.Scripting/Audio.cs` |
| AudioService | 已有 3D、bus、reverb、low-pass、listener、streaming、遮挡 | `include/hbn/audio/audio.hpp` |
| Assets | 只有 `Exists` | `managed/Hobi.Scripting/Assets.cs` |
| AssetService | 已有 load/loadAsync/openRaw/find/release | `include/hbn/asset/asset.hpp` |
| 场景写回 | 原生 `SceneWriter` 可用 | `include/hbn/scene/scene_writer.hpp` |
| 脚本 State 存档 | 未进场景格式 | `ScriptState.blob` 只在运行期 |
| 本地化 | 原生 `LocalizationService` 可用 | `include/hbn/l10n/localization.hpp` |
| MeshRenderer/Light/AudioSource | 未生成 C# 组件 | `tools/scripting_components.json` |
| 打包 | `hbn_packager` 已支持脚本 DLL | `docs/10`、`tools/packager` |

## 2. 音频 API

### 2.1 C# 表面

```csharp
public enum AudioBus : byte { Master = 0, Music = 1, Sfx = 2, Voice = 3 }

public readonly struct AudioPlaySettings
{
    public AudioBus Bus { get; init; }
    public Vector3 Position { get; init; }
    public float Volume { get; init; }
    public float Pitch { get; init; }
    public bool Loop { get; init; }
    public bool Spatial { get; init; }
    public float MinDistance { get; init; }
    public float MaxDistance { get; init; }
}

public readonly struct AudioVoice
{
    public uint Id { get; }
    public bool IsValid { get; }
}

public static class Audio
{
    // 兼容旧 API
    public static bool Play(string clip, bool loop = false);

    public static AudioVoice PlayVoice(string clip, AudioPlaySettings settings);
    public static bool Stop(AudioVoice voice, float fadeSeconds = 0.0f);
    public static bool SetVoiceVolume(AudioVoice voice, float volume);
    public static bool SetVoicePitch(AudioVoice voice, float pitch);
    public static bool SetBusGain(AudioBus bus, float gain);
    public static float GetBusGain(AudioBus bus);
    public static bool SetListener(Vector3 position, Quaternion rotation);
}
```

- `clip` 是宿主注册的音频 clip 名称/地址；找不到返回无效 voice/0。
- `AudioVoice` 是运行时句柄；voice 停止/回收后所有操作返回 false。
- `Spatial=true` 时使用 `Position/MaxDistance`；`false` 使用 2D。
- 音量/增益 clamp 到 `[0, 4]`，非法值 warning；不抛异常。
- `SetListener` 只在没有 ECS `AudioListener` 时使用；两者同时存在时以 ECS 为准并 warning。
- 音频服务不可用（无设备）时 `Play`/`PlayVoice` 返回 false/无效句柄，不影响脚本继续跑。

### 2.2 实现要点

- 扩展 `ScriptAudioPlay` 参数；保留旧 `Play(clip, loop)` 的 2D/默认 bus 语义。
- voice 句柄用 u32 + generation 或内部 map，防止旧句柄误操作；C# 只存句柄。
- 所有调用主线程；流式播放/解码仍在 AudioService 内部。
- 测试覆盖：2D/3D、loop、stop/fade、voice/bus 音量、无效句柄、无设备降级。

## 3. 资产 API

```csharp
public static class Assets
{
    public static bool Exists(string address);
    public static bool TryResolveGuid(string address, out Guid128 guid);
    public static string? ResolveAddress(Guid128 guid); // 可选，资产表有地址时

    public static bool LoadPrefab(string address);      // 预热/校验，不实例化
    public static bool LoadAudioClip(string address);   // 注册到 AudioService
    public static bool LoadScene(string address);       // 预热/校验，不切换
}
```

- 资产地址必须相对项目/资产根；绝对路径拒绝。
- `LoadPrefab`/`LoadScene` 只做加载/解码校验，不创建实体；真正实例化用
  `Prefab.Instantiate`/`Scene.Load`。
- `LoadAudioClip` 把 clip 注册到宿主 `AudioService`，之后 `Audio.Play` 可用。
- 资产缺失/解码失败返回 false，错误进入 `lastError`。
- 不向脚本暴露 `AssetHandle`/`std::shared_ptr`；句柄由宿主管理。

## 4. 场景写回与存档

### 4.1 范围

P5 只做「场景写回」：

```csharp
public static class Save
{
    public static bool SaveScene(string path);   // 当前 World -> .hbnscene
    public static bool SceneDirty { get; }       // 可选：是否有运行时生成实体
}
```

- 走原生 `SceneWriter::write/encode/save`；路径相对项目/资产根。
- 保存实体、组件、层级、PrefabSource、场景 settings；不保存脚本运行期 `State`
  （`ScriptState.blob` 不在 Parcel 场景 payload 中）。
- 文档必须明确限制：需要完整玩家存档时，后续新增 `.hbnsave` 容器（场景 + 脚本
  State + 运行时全局状态），不在 P5 承诺。

### 4.2 待决

- 是否允许脚本覆盖当前场景文件（默认为 true，但只在显式路径下）。
- 运行时实体是否默认写入；默认写入，文档提示「临时实体需先销毁或标记」。
- 完整存档格式：另开文档，不在本册。

## 5. 本地化 API

```csharp
public static class L10n
{
    public static string CurrentLocale { get; }
    public static string Tr(string key);
    public static bool TryGet(string key, out string text);
    public static bool SetLocale(string locale);
}
```

- `Tr` 走 `LocalizationService::translate`，缺失 key 返回 key 本身（与 UI 一致）。
- `SetLocale` 只切换本地化服务；UI 重载由 `UiService::reloadDocuments` 负责，
  运行时组合层负责调用；脚本不直接操作 RmlUi。
- `CurrentLocale` 是 BCP-47 标签（如 `zh-Hans`）。
- 无本地化服务时 `Tr` 返回 key，`SetLocale` 返回 false。
- 测试覆盖：fallback、缺失 key、切 locale 后 UI 文案刷新。

## 6. 可视/音频组件专用 API（可选 P5）

3D `MeshRenderer` 含 `std::vector<AssetGuid>`，不能走通用 POD 生成器；但运行时生成
可视实体需要它。P5 提供最小专用 API：

```csharp
public static class MeshRendererApi
{
    public static bool Has(Entity entity);
    public static bool SetMesh(Entity entity, Guid128 mesh);
    public static bool SetMaterial(Entity entity, int index, Guid128 material);
    public static bool ClearMaterials(Entity entity);
    public static int MaterialCount(Entity entity);
}
```

- `Light`/`AudioSource` 若无动态容器，可加入 `tools/scripting_components.json` 生成；
  若含非 POD 字段则按 `MeshRendererApi` 模式做专用 API。
- 可视实体仍优先用 Prefab 实例化；专用 API 用于换装/换材质/动态生成。
- 不暴露 Shader/材质参数；需要时后续开材质 API。

## 7. 垂直切片

### 7.1 目标

新增 `examples/csharp-slice`（或扩展现有 `hello-cube`，实施时二选一）：

1. C# 启动脚本创建/实例化一个角色 Prefab；
2. 输入驱动移动（`Input.GetAxis`/`Character2D` 或 `Character`）；
3. UI HUD 显示状态，按钮点击触发动作；
4. 播放一个动画（有资源时）；
5. 触发场景切换/重载；
6. 不写 C++ 游戏逻辑，只保留引擎启动代码。

### 7.2 资产

- 复用 `examples/hello-cube` 的 Parcel Mesh/Material/WAV/RML，新增一个
  `.hbnprefab`（用编辑器或 `hobi_cli prefab` 提取）。
- 动画：优先复用 `tests/fixtures` 的测试 Clip；若没有可直接打包的动画资产，
  P6 先验收无动画切片，动画在 `-Mode anim` 的单测/集成中单独验收。
- UI：新增/复用 `hello-cube.rml`，提供 `hud` 文本、`start` 按钮、`quit` 按钮。

### 7.3 脚本职责

```csharp
public sealed class SliceBootstrap : ScriptBehaviour
{
    public override void OnCreate()
    {
        // 1. Ui.BindData / Ui.FindDocument
        // 2. Prefab.Instantiate("slice/player.hbnprefab")
        // 3. Scripts.Attach(player, "Game.PlayerController")
    }
}

public sealed class PlayerController : ScriptBehaviour
{
    public override void OnUpdate(float dt)
    {
        // Input.GetAxis2D("Move") + Character2D.Move + Animator.Play
    }
}
```

### 7.4 验收

- 打包后的 `csharp-slice` 可独立运行，无需编辑器；
- 鼠标/键盘/手柄（有设备）可移动角色；
- UI 按钮可触发开始/重载，文本随状态更新；
- 场景切换不崩溃，脚本实例正确销毁/重建；
- 热重载改脚本后状态保留（State/Transform）；
- 无窗口 headless 3 帧冒烟 + 窗口截图各一条。

## 8. 测试计划

| 测试 | 类型 | 内容 |
|---|---|---|
| `script.audio.voice` | 单测 | PlayVoice/Stop/Volume/Pitch/Bus |
| `script.audio.fallback` | 单测 | 无设备/缺失 clip/无效句柄 |
| `script.assets.load` | 单测 | Prefab/Scene/AudioClip 预热、绝对路径拒绝 |
| `script.l10n` | 单测 | Tr/fallback/SetLocale/缺失 key |
| `script.save.scene` | 集成 | 写回 `.hbnscene`、重新加载、实体/组件保留 |
| `csharp_slice.package` | 集成 | `hbn_packager` 打包后可运行 |
| `csharp_slice.headless` | 集成 | `--headless --frames=3` |
| `csharp_slice.screenshot` | 集成 | 窗口截图 + 报告 |

## 8.5 当前实现（2026-12-04）

- 音频：`Audio.Play` 新增 voice/空间/音量重载，`Stop/SetVolume/SetPitch/SetPosition/SetSpatial`、
  `SetBusGain`、`SetListener`；地址未加载时通过 `AssetService` 自动加载 WAV/OGG。
- 资产：`Assets.Preload/TryGetGuid/GetState`，通过 `assetOp` 统一走 `AssetService`；
  Preload 复用绑定内句柄缓存。
- 本地化：`L10n.Locale/SetLocale/Translate` 走 `l10nOp`；`SetLocale` 优先调用
  `LocalizationRuntime`，由其刷新 UI/Timeline。
- 场景写回：`RuntimeSystems::saveScene` + `Scene.Save(path)`；只写世界/引擎元数据，
  Script State 明确不写入，settings 使用空引用。
- 组件评估：MeshRenderer/Light/AudioSource 继续走生成组件或专用 API；不把渲染大组件
  跨 DLL 传给脚本生成器。
- 垂直切片：`examples/csharp-slice` 由 CLI 模板生成，包含 Player/Cube 脚本、内存 HUD、
  Scene.Reload 和 package/verify 脚本；`hbn.demo.csharp_slice` 覆盖 script build、headless
  report 与窗口截图。DEMO-005 动画资产仍未加入。

## 9. 任务清单

- [x] SVC-001 音频 host 回调/托管 API（voice/音量/总线/listener）。
- [x] SVC-002 资产预热 API（Prefab/Scene/AudioClip、GUID 解析）。
- [x] SVC-003 本地化 `L10n` API + UI 重载编排。
- [x] SVC-004 场景写回 API + 限制文档（Script State 不进场景）。
- [x] SVC-005 MeshRenderer/Light/AudioSource 专用/生成组件评估（结论：专用 API 优先，不把大组件塞进生成器）。
- [x] DEMO-001 新增 `examples/csharp-slice` 项目文件（CLI 模板 + 场景资产）。
- [x] DEMO-002 启动/角色/输入脚本（`SliceGameScript`）。
- [x] DEMO-003 UI HUD + 按钮事件（内存 RML + Reload 按钮）。
- [x] DEMO-004 场景切换/重载（`Scene.Reload`，R 键/HUD 按钮）。
- [x] DEMO-005 动画（`Animator.Has` 时播放；模板暂无动画资产时安全跳过）。
- [x] DEMO-006 打包/headless/截图脚本入口（`package.ps1`、`verify.ps1`、`hbn.demo.csharp_slice` CTest）。
- [x] DOC-001 更新 `docs/20`、`docs/10`、`docs/17`（`docs/21` 已同步 v20）。

## 10. 验收标准

- 音频可播放/停止/调音量/切 bus，无设备时安全降级。
- 资产可预热 Prefab/Scene/AudioClip，并给出可诊断错误。
- 本地化可查 key、切 locale，UI 文案刷新。
- 场景可写回并重新加载，实体/组件/PrefabSource 保留；脚本 State 限制明确。
- 垂直切片只用 C# 完成角色生成/移动/UI/场景切换；打包后可独立运行。
- 不新增未记录依赖；`hbn_min`、模块禁用矩阵、现有动画/UI/CLI 测试不回归。

## 11. 后续

- 完整 `.hbnsave`（脚本 State + 玩家数据 + 版本迁移）另开文档。
- 材质/Shader 参数、音频混音器资产、网络同步不在本规划。
- 如果垂直切片需要 3D 动画资产，优先补资产管线/测试夹具，不在脚本层做假动画。
