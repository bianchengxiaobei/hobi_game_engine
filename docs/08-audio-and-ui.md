# 08 音频与 UI

## 1. 音频后端

| 项 | 决定 |
|---|---|
| 库 | openal-soft（vcpkg 端口已存在），DLL 动态链接 |
| 许可证 | LGPL-2.0；必须可替换 DLL，随包附 `THIRD_PARTY_NOTICES` |
| 设备 | 默认设备；`hbn_audio` 提供设备枚举与热切换（后置） |
| 扩展 | EFX（per-bus 混响/低通、listener AABB environment zone）、HRTF（可选开启） |
| 解码 | WAV：内置 RIFF PCM/float；OGG Vorbis：内置 `stb_vorbis` 增量解码 |
| 后置 | FFmpeg（Opus/VP9 视频音轨）、硬件解码、Dolby 等 |

### 1.1 当前实现

- `hbn_audio` 已接入 openal-soft：默认设备/context、listener 位置朝向、3D source、
  loop/pitch/gain、reference/max distance；设备打开失败时保留逻辑 voice，便于
  headless 测试。
- WAV 解码为内存 float PCM（8/16/24/32-bit PCM 与 32-bit float），OGG Vorbis
  由内置 `stb_vorbis` 解码；OpenAL 使用 float32 buffer；
  `AudioService::loadWav(AssetService&, location)` 可直接消费 Parcel RawFileAsset。
- `AudioService::consumeTimelineEvent()` 消费 Schedule/SetTime/Pause/Resume/Stop/
  Speed/Volume/Pan/SpatialBlend，并按 `(player,target,clip)` 维护 voice。
- `AudioBus`（Master/Music/Sfx/Voice）支持独立增益；voice 有效增益为
  `volume * masterGain * (bus != Master ? busGain : 1)`，`setVoicePosition()`/
  `setVoiceSpatial()` 支持运行时移动与空间化切换。
- `AudioSystem` 驱动 ECS `AudioSource`/`AudioListener`：按 `Parent` +
  `LocalTransform` 解析世界位置/朝向，`playOnAwake` 启动，持续同步 voice 位置、
  音量、pitch 与 spatial，支持 clip GUID resolver/`AssetService` 自动加载、
  source 总线与语音上限；候选按 `priority` 降序、监听器距离升序启动，超出上限
  时按 `priority` 抢占低优先级 voice（`preempted`），否则计入 `virtualized`；
  实体销毁或组件移除会停止并回收 voice。`AudioSystem::handleLocaleChanged()`
  在 active 语言包切换后停止所有 voice、卸载系统解析的 clip 缓存，并保持已有
  `AudioSource` slot 不因 `playOnAwake` 自动重启；`clearClipCache()` 可单独清理
  缓存（调用方需先停止相关 voice）。
- `hobi_new_game` 在 Update 阶段接入 `AudioSystem`，`AssetScene` 暴露
  `AssetService` 作为 GUID 解析后端；游戏主循环把 `SceneOcclusionQuery` 包装为
  `AudioSystem::setOcclusionResolver()`，headless 无设备时仍保持逻辑 voice。
- `AudioService::playStream()` 把已解码 clip 通过 3 个 OpenAL queue buffer
  分块播放；`playFileStream()` 以 UTF-8 WAV/OGG 路径打开文件；
  `playMemoryStream()` 处理内存 WAV/OGG；`playAssetStream()` 打开
  `AssetService::openRaw()` 的 raw range reader 后在后台 `StreamDecoder` 线程按
  `chunkFrames` 解码，`update()` 只负责把解码块入队。WAV 直接从 package range
  读取 data chunk；OGG 因 stb_vorbis 需要完整流，仍物化一次后解码。格式按
  `OggS` magic 选择 WAV 或 OGG。
  `AudioStreamInfo` 暴露 `kind`、`source`、采样率/声道、时长、已解码帧、
  chunk 数、队列深度与完成状态。
- `playPcmStream()` 接收已解码 float32 interleaved PCM（`AudioStreamKind::Pcm`）；
  `pushPcm()` 入有界队列，`setPcmStreamPaused()`/`setPcmStreamTime()`/
  `pcmStreamTime()` 提供暂停、seek 与逻辑时钟。无设备时仍保留 voice 并按时钟
  消费；`AudioDeviceConfig::openDevice=false` 可强制 headless。
- `AudioDeviceConfig` 可在初始化时请求 HRTF（默认关闭）/EFX（默认开启）；
  `deviceInfo()` 报告 `hrtfRequested/hrtfAvailable/hrtfEnabled/hrtfSpecifier` 与
  `efxRequested/efxAvailable/auxiliarySends`。EFX 可用时为每个总线建立 reverb
  effect slot，`setBusReverb()` 配置 Music/Sfx/Voice/Master，空间 source 通过
  `AL_AUXILIARY_SEND_FILTER` 发送到对应 slot；无 EFX 时只保存逻辑设置。
- `AudioReverbPreset` 提供 Off/Generic/Room/Hall/Cave/Outdoor；
  `setBusReverbPreset(bus, preset, transitionSeconds)` 在 `update(deltaSeconds)`
  中插值 decay/density/diffusion/gain，完成后再切换 enabled；`AudioSystem::update`
  新增带 `deltaSeconds` 的重载，游戏主循环传入帧 dt。`busReverb()` 返回当前值，
  `busReverbTransitioning()` 可查询过渡状态。
- `AudioLowPassSettings` 提供 enabled/gain/gainHighFrequency；`setBusLowPass()`
  为每个总线维护共享 `AL_FILTER_LOWPASS`，通过 `AL_DIRECT_FILTER` 应用到该总线
  source，并可与 reverb aux send 同时使用；无 EFX 时只保存逻辑设置。
- `AudioOcclusionSettings` 与 `setVoiceOcclusion()` 提供逐 voice 的遮挡量、
  额外增益和低通参数；遮挡低通使用逐 voice `AL_FILTER_LOWPASS`，并与 per-bus
  low-pass 的 gain/HF 相乘。`AudioSystem::setOcclusionResolver()` 在 source 启用
  `AudioSource::occlusionEnabled` 且为空间声源时回调，返回 0（无遮挡）到 1
  （全遮挡）；`AudioSystem` 按 source 的 `occlusionGain`/
  `occlusionLowPassGain`/`occlusionLowPassGainHighFrequency` 插值，
  `AudioSystemStats::occludedSources` 统计数量。调用方可将
  `scene::SceneOcclusionQuery::raycast()` 包装为 resolver；没有 resolver 时不启用
  射线遮挡。
- `AudioEnvironmentZone` 定义 listener AABB zone（center/halfExtents/preset/
  priority/transitionSeconds）；`setEnvironmentZones()` 选择监听器所在 zone，
  overlap 时高 priority 优先，进入/离开时按 zone 的 transitionSeconds 插值
  reverb；环境 reverb 通过第二个 EFX auxiliary send 与 per-bus reverb 叠加。
  设备不足两个 send 时只更新逻辑设置；`activeEnvironmentZone()`/
  `environmentReverb()`/`environmentReverbTransitioning()` 可查询，
  `clearEnvironmentZones()` 淡出。
- Parcel 原生组件：`AudioSourceComponent` 保留基础播放字段，
  `AudioSourceMixComponent` 携带 bus/priority/occlusion 参数，
  `AudioReverbZoneComponent` 携带 zone 的 halfExtents/preset/priority/transition/
  enabled。`SceneWriter` 写这三个原生组件；`SceneLoader` 在实例化后把
  `AudioSourceMixComponent` 合并到 `AudioSource`，并直接映射 reverb zone。
  旧的 `HBN.Audio.*` Script 属性仍作为 legacy fallback 读取，但 native 组件存在时
  优先，避免旧数据覆盖原生字段。
- AssetService 新增 `openRaw()` / `RawAssetReader`：archive raw 通过
  `parcel::runtime::RawFileReader` 按 bundle 逻辑 range 读取，不创建 Provider 或复制
  完整 raw payload；非 archive raw 物化一次后提供 range 读取。`playAssetStream()`
  的 WAV 路径直接读取 package range，OGG 保留整段物化 fallback；`loadWav(assets)`
  也通过同一 reader 读取全量后解码。后台 Streaming 线程已接入。
- 原生 Parcel audio 组件、包级 range streaming 与游戏遮挡接线均已落地。

## 2. 组件

| 组件 | 字段 |
|---|---|
| `hbn::AudioSource` | `AssetGuid clip; AudioBus bus; int32 priority; float volume; float pitch; bool loop; bool spatial; float minDistance; float maxDistance; AudioRolloffMode rolloff; bool playOnAwake; bool occlusionEnabled; float occlusionGain; float occlusionLowPassGain; float occlusionLowPassGainHighFrequency` |
| `hbn::AudioListener` | tag（beta 只支持一个监听器） |
| `hbn::AudioReverbZone` | `Vec3 halfExtents; AudioReverbPreset preset; int32 priority; float transitionSeconds; bool enabled` |
| `hbn::AudioBusConfig` | ctx 服务配置：Master/Music/SFX/Voice 增益 |

`AudioSource::bus`、`priority` 与 occlusion 参数通过原生
`parcel::scene::AudioSourceMixComponent` 随场景往返；`AudioReverbZone` 直接映射
原生 `parcel::scene::AudioReverbZoneComponent`。旧场景的 `HBN.Audio.*` Script
属性仍可读取，但 native 组件存在时优先。`AudioReverbZone` 以实体世界位置为
zone 中心；`AudioSystem` 每帧解析启用的 zone 并发布给 `AudioService`，仅在
zone 集合/变换变化时重建，避免打断过渡。运行时与 prefab 复制已支持。

## 3. 服务与系统

```cpp
struct AudioService {
    virtual AudioClipHandle loadClip(AssetGuid) = 0;
    virtual AudioVoiceId play(const PlayRequest&) = 0;
    virtual void stop(AudioVoiceId, float fadeSeconds = 0.0f) = 0;
    virtual void setBusGain(AudioBus, float) = 0;
    virtual void setListener(const Transform&) = 0;
    virtual AudioStats stats() const = 0;
};
```

- `AudioSystem` 在 Update 阶段提交：位置/速度/增益/播放/停止；DSP 由 openal 内部线程驱动，
  与游戏时钟解耦。
- 当前 `AudioSystem` 语音上限默认 64；超限候选按 `priority`/距离排序，
  可抢占更低优先级 voice（计入 `preempted`），否则不创建 voice 并计入
  `virtualized`。
- 距离衰减：线性/对数/指数三种曲线，默认对数；空间化用 AL_SOURCE_RELATIVE + 位置/速度。
- 遮挡：距离 + per-bus 低通 + listener environment reverb zone 为基线；射线遮挡由
  `AudioSystem::setOcclusionResolver()` 提供，返回遮挡量后对 voice 施加额外增益和
  逐 voice 低通；`hobi_new_game` 已接 `SceneOcclusionQuery`。原生 Parcel
  source mix / reverb zone 组件已接入。
- 流式：clip/file/memory/asset WAV/OGG 都用 3 个 OpenAL queue buffer；文件在
  `update()` 中逐 chunk 读取解码；archive raw WAV 从 package range 读取，非 archive
  raw 与 OGG 使用保留的物化副本。
- 总线：引擎侧把 Bus 增益乘到 source gain；Master 用 listener gain。EFX 可用时
  per-bus reverb slot 通过 source auxiliary send 生效。

## 4. 资产

- beta：Parcel `RawFileAsset` + 引擎 sidecar `*.audioclip.json`（循环点、采样率、总线、音量）。
- 后置：向 Parcel 增加 `AudioClipAsset` 与导入器（WAV/OGG/Opus 元数据、压缩设置）。
- 路径：`AssetService::openRaw` -> WAV package range / OGG 物化 -> 解码 ->
  `StreamDecoder`；`loadWav` 仍可全量解码后按名称缓存。
- 语言包：`AudioSource` 的基础 GUID 经 `AssetService::findByGuid` 优先 active
  language pack，缺失回退基础包；语言包只替换同 address/GUID 的 raw 音频。
  切换时 `AudioSystem::handleLocaleChanged` 停止 voice、清 clip 缓存，已有 slot
  不因 `playOnAwake` 自动重启，下一次播放使用新语言（见 `docs/33`）。

## 5. UI（RmlUi）

### 5.1 依赖与分工

| 项 | 说明 |
|---|---|
| RmlUi | 6.3（vcpkg），MIT；需要 FreeType 字体支持 |
| insys_ui_rmlui | 编辑器可复用 insys 的 RmlUi 接口；运行时 `hbn_ui` 消费公共 `InputUiFrame`，不暴露 insys |
| 渲染接口 | **引擎自实现** `Rml::RenderInterface`（bgfx 几何/纹理/裁剪/scissor） |
| 编辑器 | 继续使用 ImGui，与 RmlUi 互不复用 |

### 5.2 运行时结构

```cpp
struct hbn::UiDocument {
    AssetGuid rml;
    int32_t layer = 0;       // 渲染顺序
    bool blockInput = true;
    bool visible = true;
};

struct UiService {
    virtual UiDocumentHandle load(AssetGuid rml) = 0;
    virtual void setVisible(UiDocumentHandle, bool) = 0;
    virtual void attachInput(hbn::InputService&) = 0;
    virtual bool pollInput() = 0;
    virtual void setScale(float dpiScale) = 0;
};
```

- 文档在主线程加载/布局；RmlUi 上下文更新在 `UiLayoutSystem`（LateUpdate）。
- 渲染在 UI pass：遍历文档，提交几何批次、字体纹理、scissor；与 3D 场景共享 view。
- 输入：`InputSystem` 产出 `InputUiFrame`（指针/按钮/滚轮/键盘文本/手柄虚拟导航键）->
  `UiService::pollInput` -> 焦点文档；UI 捕获指针/键盘/文本时阻断游戏输入。
- DPI：平台上报 scale，UI 逻辑像素与物理像素分离。
- 字体：Parcel RawFileAsset（ttf/otf）；字体 fallback 链按语言配置。
- 本地化：JSON 表（key -> 文案）+ RmlUi 数据绑定；缺 key 显示原文并记录一次警告。
- 世界空间 UI、视频纹理、字幕后置（字幕在视频后置时一并做）。

已落地（M7 部分）：

- `hbn_ui` 模块：`UiService` 生命周期、文件/内存 RML 文档、可见性、尺寸/DPI、更新与卸载。
  有 GPU 时先 `attachRenderDevice` 再加载文档，字体 atlas 才会生成到纹理。
- `UiService::latestDocument()` 返回最近加载且仍存活的文档；`documentCount()`/`documentAt()`
  暴露加载顺序，`elementExists()` 查询元素。C# 旧 `Ui.SetText/SetVisible` 通过两者保留
  按 element id 的语义，无文档时返回 `false`。
- 引擎侧 `Rml::RenderInterface` 适配：编译/提交几何、RGBA8 字体纹理、scissor、
  premultiplied→straight alpha；`hbn_render::UiRenderer` 将 base/layer 渲染到离屏
  RGBA8 target，按预乘 alpha 合成，最后在 view 4095 提交 UI pass。
- `LoadTexture` 经 RmlUi FileInterface 读文件，由 `bimg::imageParse` 解码为 RGBA8
  后上传；`hbn.ui.render_d3d11` 覆盖 2x2 PNG 解码与 `<img>` 文档绘制。
- 字体：主字体 + fallback 族 + `UiConfig::fonts` 额外字体列表；`loadFonts` 可在
  初始化后追加语言包 raw 字体，缺字体时保留可诊断警告。
- 本地化：平铺 JSON 字符串表、`data-l10n` 属性应用、缺 key 原文回退并只告警一次。
- 语言切换 UI：`reloadDocuments` 保留文档 handle，释放 RmlUi texture/geometry
  与样式/模板缓存后重载路径/内存文档，重新应用本地化并触发 `onLocaleChanged`。
- 语言包 UI：RML、图片和字体经 `AssetService::openRaw` 从 active pack 读取；同
  address 覆盖，缺失回退基础包。安装/下载/切换编排由 `hbn_asset`/`hbn_app` 负责，
  UI 不解析 `files.json`。
- `AssetService` 绑定：相对 UI 文件先经 `openRaw` 读取，失败回退 `UiConfig.root`。
- 数据绑定：`bindData` 声明 `hbn` 数据模型变量（文档用 `data-model="hbn"`），
  必须在文档加载前声明；`setData` 更新已有变量并 `DirtyVariable`。文档加载后新增变量
  返回 false。当前支持字符串值，复杂类型后置。
- 输入：`UiInputEvent`（指针/滚轮/键盘/文本）直接路由；`InputService::uiFrame` 汇总
  insys 鼠标/键盘/文本与手柄虚拟导航键（方向/Enter/Escape），`UiService::pollInput`
  消费并暴露 `pointerOverUi` / `textInputFocused` / `capturesPointer|Keyboard|Text`。
- 输入捕获通过 `InputService::setUiCapture` 反馈，键盘/文本捕获时清空 Move/Jump/Fire，
  指针捕获时屏蔽 Fire；无 insys 时 `InputService` 用 stub，UI 仍可手动
  `dispatchInputFrame`。
- File/System interface 在 `hbn_ui` 内实现，不暴露 insys；标准构建可使用 stub。
- 交互：`onClick`/`onClickDelegated`/`onValueChanged` 处理静态点击、动态行点击与
  表单值变化；表单控件支持 `value`/`setValue`，供编辑器检查器读写变换字段。
- 测试：`hbn.ui.*` 13 个单测 + `hbn.ui.render_d3d11`（10 文档）与
  `hbn.ui.render_effects_d3d11`（color matrix/blur/drop-shadow/clip mask/mask-image/box-shadow）
  GPU smoke；两次默认按单通道 <=2、差异像素 <=0.1% 的容差比较 golden。
  `hbn.input.smoke` 验证 UI 键盘帧与捕获屏蔽。
- CSS transform 已按 `SetTransform` 矩阵在 CPU 端应用到 UI 顶点；`hbn` 数据模型已支持
  `bindData`/`setData` 字符串绑定。CSS layer 使用全屏离屏 RGBA8 target，
  `CompositeLayers` 以预乘 alpha 合成；opacity/brightness/color-matrix/blur/
  drop-shadow filter、clip mask、`mask-image` 与 box-shadow 的 `SaveLayerAsTexture` 已接入。
  layer target 共享一张 D24S8 stencil，内容先写入全尺寸 layer，最终 `CompositeLayers`
  再应用 scissor；`mask-image` 通过 `SaveLayerAsMaskImage` 生成 mask filter。
  filter shader 源在 `src/render/shaders/ui_filter.*`，DXBC/SPIR-V 编译结果内嵌于
  `src/render/ui_filter_shaders.hpp`，可用
  `py -3 tools/compile-ui-filter-shaders.py --shaderc <shaderc> --bgfx-include <bgfx>/src` 重建。`hbn.ui.render_d3d11`
  默认显示 10 个文档并输出 GPU 中位数/p95；1080p 10 文档 D3D11 本机中位数约
  `0.75–0.79ms`，仍低于 `0.8ms` 参考预算（p95 受呈现节流影响，未作硬断言）。

### 5.3 验收

1. 中文/英文混排正常，字体 fallback 生效。
2. 1920x1080 与 3840x2160 下布局比例正确。
3. 鼠标/键盘/手柄导航与焦点切换正确，输入可被 UI 捕获。
4. 10 个文档同时显示（1080p），UI pass GPU 中位 < 0.8ms；p95 仅作诊断。
5. 音频：3D 定位左右声像正确；总线增益与静音生效；连续播放 1 小时无泄漏。
6. 语言包：UI 文本/图片/字体与音频从 active pack 生效，缺失资源回退基础包；
   切换后旧 voice 停止且不自动重启。
