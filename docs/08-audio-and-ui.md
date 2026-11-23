# 08 音频与 UI

## 1. 音频后端

| 项 | 决定 |
|---|---|
| 库 | openal-soft（vcpkg 端口已存在），DLL 动态链接 |
| 许可证 | LGPL-2.0；必须可替换 DLL，随包附 `THIRD_PARTY_NOTICES` |
| 设备 | 默认设备；`hbn_audio` 提供设备枚举与热切换（后置） |
| 扩展 | EFX（混响/低通）、HRTF（可选开启） |
| 解码 | WAV：`dr_wav`；OGG Vorbis：`stb_vorbis`（均为单头、宽松许可，vendored 到 `third_party/`） |
| 后置 | FFmpeg（Opus/VP9 视频音轨）、硬件解码、Dolby 等 |

## 2. 组件

| 组件 | 字段 |
|---|---|
| `hbn::AudioSource` | `AssetGuid clip; float volume; float pitch; bool loop; bool spatial; float minDistance; float maxDistance; AudioBus bus; bool playOnAwake` |
| `hbn::AudioListener` | tag（beta 只支持一个监听器） |
| `hbn::AudioBusConfig` | ctx 服务配置：Master/Music/SFX/Voice 增益 |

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
- 语音上限默认 64；超出按优先级/距离虚拟化（不创建 AL source）。
- 距离衰减：线性/对数/指数三种曲线，默认对数；空间化用 AL_SOURCE_RELATIVE + 位置/速度。
- 遮挡：beta 用距离 + 预置低通；射线遮挡依赖物理（后置）。
- 流式：长音频用双缓冲队列，由 `Streaming` 线程解码，主线程只切 buffer。
- 总线：引擎侧把 Bus 增益乘到 source gain；Master 用 listener gain。EFX slot 按环境切换。

## 4. 资产

- beta：Parcel `RawFileAsset` + 引擎 sidecar `*.audioclip.json`（循环点、采样率、总线、音量）。
- 后置：向 Parcel 增加 `AudioClipAsset` 与导入器（WAV/OGG/Opus 元数据、压缩设置）。
- 路径：`LoadAssetAsync<RawFileAsset>` -> 解码 -> `AudioClipHandle` 缓存（按 guid）。

## 5. UI（RmlUi）

### 5.1 依赖与分工

| 项 | 说明 |
|---|---|
| RmlUi | 6.3（vcpkg），MIT；需要 FreeType 字体支持 |
| insys_ui_rmlui | 复用 insys 的 `FileInterface`、`SystemInterface`、`RmlUiInputAdapter`、`RmlUiEventSink` |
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
    virtual void dispatchInput(const InputSnapshot&) = 0;
    virtual void setScale(float dpiScale) = 0;
};
```

- 文档在主线程加载/布局；RmlUi 上下文更新在 `UiLayoutSystem`（LateUpdate）。
- 渲染在 UI pass：遍历文档，提交几何批次、字体纹理、scissor；与 3D 场景共享 view。
- 输入：`InputSystem` 产出快照 -> `RmlUiInputAdapter` -> 焦点文档；捕获键盘时阻断游戏输入。
- DPI：平台上报 scale，UI 逻辑像素与物理像素分离。
- 字体：Parcel RawFileAsset（ttf/otf）；字体 fallback 链按语言配置。
- 本地化：JSON 表（key -> 文案）+ RmlUi 数据绑定；缺 key 显示原文并记录一次警告。
- 世界空间 UI、视频纹理、字幕后置（字幕在视频后置时一并做）。

### 5.3 验收

1. 中文/英文混排正常，字体 fallback 生效。
2. 1920x1080 与 3840x2160 下布局比例正确。
3. 鼠标/键盘/手柄导航与焦点切换正确，输入可被 UI 捕获。
4. 10 个文档同时显示，UI pass < 0.8ms。
5. 音频：3D 定位左右声像正确；总线增益与静音生效；连续播放 1 小时无泄漏。
