# 07 动画、相机与时间线

## 1. 动画模块事实

- 库：`AnimancerPro/AnimancerCpp`，命名空间 `anim::`，核心仅依赖 glm。
- 能力：Clip 播放、过渡、层混合、状态机、混合器、事件、根运动、人形重定向、Jobs/IK。
- 输出：`Pose` 与骨骼调色板 `std::vector<Mat4>`（glm 列主序）。
- 上传辅助：`anim::ISkinningUploader`、`anim::transposePalette`（列主序 -> 行主序）。
- CRT：库内强制 `/MTd`，父工程必须覆盖为 `/MD`。

## 2. 引擎侧设计（M5 已落地部分）

```cpp
struct hbn::AnimationLayer {
    std::int32_t clipIndex = 0;       // player.clips 索引
    float time = 0.0f;
    float speed = 1.0f;
    float weight = 1.0f;
    float targetWeight = 1.0f;
    float fadeSpeed = 0.0f;           // weight 单位/秒；0 表示直接使用 weight
    bool additive = false;
    std::vector<float> boneMask;      // 按 skeleton 骨序；空表示全骨
};

struct hbn::AnimationPlayer {
    std::vector<asset::AssetGuid> clips;
    std::vector<AnimationLayer> layers;
    std::int32_t clipIndex = 0;
    float speed = 1.0f;
    float time = 0.0f;
    float fadeDuration = 0.0f;        // clipIndex 变化时的交叉淡化秒数
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedSpeed;
    AnimationFadeCurve fadeCurve = nullptr; // [0,1] -> [0,1]；null 为线性
    AnimationSequenceMode sequenceMode = AnimationSequenceMode::Single;
    bool playing = true;              // 时间推进开关；仍会采样当前姿态
    bool applyRootMotion = false;     // 提取并消费根骨 delta
};

enum class hbn::AnimationStateTrigger : std::uint8_t { End, Marker };

struct hbn::AnimationStateTransition {
    std::int32_t from = 0;            // player.clips / state 索引
    std::int32_t to = 0;
    AnimationStateTrigger trigger = AnimationStateTrigger::End;
    std::uint64_t marker = 0;         // Marker 触发时的 fnv1a64 哈希
    float fadeDuration = 0.0f;
    AnimationFadeMode fadeMode = AnimationFadeMode::FixedSpeed;
    AnimationFadeCurve fadeCurve = nullptr;
};

struct hbn::AnimationStateMachine {
    std::vector<AnimationStateTransition> transitions; // 第一条匹配项生效
    std::int32_t state = 0;
    bool enabled = true;
};
```

可选 `AnimationLOD` 按视点距离把实体分为 full/half/low/cull 四档；未设置
`AnimatorSystem::setViewPosition()` 时保持 full。低速率档按
`(frame + entity 稳定相位) % stride` 错峰跳过采样并把 `dt` 累计到下次更新，
事件/根运动/morph 使用累计区间推进，跳过
帧保留上一帧 joint 姿态；reduced/skipped 帧不执行 IK。`AnimationLOD` 通过
scene metadata v5、Prefab、deferred 与实例化保存；原生 Inspector 与 C# Tools 面板均可编辑。

`hbn::scene::AnimatorSystem` 处理 `AnimationPlayer + SkinBinding` 实体：

1. 根据 `SkinBinding.joints` 查对应实体，读取 `Name`、`Parent`、`LocalTransform`，
   按 binding 顺序构造 HBN `animation::Skeleton`；父节点不在 binding 或顺序靠后时
   该骨 parent 置 -1，保证采样顺序与 `.ab` boneIndex 一致。
2. 按 `clips[clipIndex]` 取 Clip。可直接 `decodeClip`/`setClip`，或
   `setAssetService` 后按 GUID 从 `AssetService` 以 RawFile 加载 `.ab` 字节并缓存。
3. 推进 `time`（`clip.looping` 决定循环/截断），调用 `AnimationClip::sample`
   得到每骨局部 TRS。
4. 将 Pose 写回每根 joint 的 `LocalTransform`。随后调用
   `hbn::render::updateLocalToWorld`，渲染侧 `EcsBridge` 用 joint world 与
   `SkinBinding.inverseBindMatrices` 生成 palette。
5. 遍历 `AnimationClip::events()`，把跨过的 marker 以 `AnimationEvent{entity, clip,
   nameHash, normalizedTime, time}` 入队 `entt::dispatcher`；`fnv1a64` 与 Animancer
   `hashString` 一致，名称哈希可在脚本侧比较。
6. `applyRootMotion` 时用 `animation::extractRootMotion` 计算根骨世界 delta，并把
   顶层根骨局部 TRS 还原到 bind pose，避免根运动在 skin 上重复应用。无
   `CharacterController` 时 delta 累加到 owner `LocalTransform`；有该组件时改为
   累加 `rootMotionTranslation/rootMotionRotation`，由下一次 `PhysicsWorld::step`
   带碰撞/重力消费，并写回角色 `LocalTransform`。循环 Clip 回绕时按「上一帧→端点 +
   完整循环 + 起点→新时间」分段累计，跳过首尾姿态跳变；支持正向/反向及一帧跨多循环。
   `useGravity` 开启时根运动的垂直分量不直接驱动角色，由角色控制器重力/地面逻辑处理。
7. `clipIndex` 切到不同 Clip 且有效 fade 时长 > 0 时启动 crossfade：源 Clip 从
   上一帧 `time` 继续推进，目标 Clip 从 `time` 开始；每骨 translation/scale 线性
   插值、rotation slerp，进度可经 `fadeCurve` 重映射。`fadeMode` 对齐 Animancer
   公式：`FromStart/NormalizedFromStart` 将目标 `time` 置 0；Normalized 模式把
   `fadeDuration` 乘以目标 Clip 时长；因为 HBN 当前是「源满权重 -> 目标零权重」
   两态淡化，FixedSpeed 与 FixedDuration、NormalizedSpeed 与 NormalizedDuration
   在数值上相同。过渡期间 morph 权重由目标 Clip 驱动；过渡中再次切换会从当前
   目标 Clip 重新开始淡化。
8. 非循环 Clip 到达端点时入队一次 `AnimationEventKind::End`（`name = 0`，
   `normalizedTime = 1/0`，`time = duration/0`）；普通 marker 的 kind 为 `Marker`。
9. `sequenceMode` 为 `Once/Loop` 时，当前非循环 Clip 结束后自动切到
   `clips[clipIndex + 1]`：`Once` 播到最后一个 Clip 停止，`Loop` 在最后一个
   Clip 结束后回到索引 0；切换沿用 `fadeDuration/fadeMode/fadeCurve`，并在下一帧
   从 time 0 开始。序列内部 Clip 的 End 被抑制，只在序列边界（最后一个 Clip）
   派发 End，对齐 `ClipTransitionSequence`；自然循环的中间 Clip 会停留，序列
   不会越过它。
10. `layers` 对 skin 与 morph-only 实体都推进 `time`/权重，并按数组顺序处理。
    有 `SkinBinding` 时在基础 Pose 与根运动之后叠加：override 层对
    translation/scale 线性插值、rotation slerp；`additive=true` 时按相对 identity
    的增量累积（translation 相加、scale 乘 `1 + (v-1)*w`、rotation 乘增量 quat）。
    `boneMask` 按 skeleton 骨序给出每骨权重，空数组表示全骨，只作用于骨骼。
    morph 层在基础 morph 之后按同一层序应用：override 为
    `base + (value-base)*weight`，additive 为 `base + value*weight`，只影响该层
    Clip 实际绑定的 target。层每帧记录 morph delta，权重降到 0 或层被移除时恢复
    基础权重，避免残留。
    层 `time` 按自身 `speed` 独立推进，权重为 0 时仍推进但不采样。
    `fadeSpeed > 0` 时 `weight` 以该速度（单位/秒）向 `targetWeight` 靠拢，到达后
    清零；`fadeSpeed == 0` 时直接使用 `weight`。层权重按 dt 推进，不依赖基础 Clip
    的 `playing` 状态。层不参与基础 Clip 的 root motion、marker/End 事件，且
    `applyRootMotion` 时顶层根骨会写回 bind pose，因此层对根骨的修改不生效。
11. `AnimationStateMachine.enabled` 时以 `state` 作为 `player.clips` 索引并接管
    播放：每帧顶部同步 `player.clipIndex/time/playing`；基础 Clip 结束触发第一条
    `End` 转移，基础 Clip 跨过的 marker 按时间顺序触发 `Marker` 转移（哈希匹配），
    marker 优先于同一帧的 End。转移设置目标 state/clip、time 0、playing 及转移的
    `fadeDuration/fadeMode/fadeCurve`；End 事件仍照常派发，状态机优先于
    `sequenceMode`。无效 state/target 计入 `failed`。

`glm` 只允许出现在 `hbn_animation` 内部；公共头与组件中不得出现 glm 类型。
`AnimationPlayer` 的
`clipIndex/speed/time/fadeDuration/fadeMode/fadeCurve/sequenceMode/layers/playing/applyRootMotion`
以及 `AnimationStateMachine.state` 是运行时状态，不写入 Parcel 场景文档；
重新加载场景从第一个 Clip、time 0 开始。
`AnimatorStats` 额外暴露
`transitionsStarted/transitionsCompleted/sequenceAdvances/stateTransitions/layersSampled/layerBonesBlended/layerWeightFades/layerClipsSkipped/endEventsFired`
供测试与状态机观测。

## 3. 调色板与动态 skin

Sprite skin 复用同一 `AnimationPlayer`/`AnimationClip` 和 `SkinBinding.joints`：
joint entity 的 `Name` 先按 sprite bone name、再按 bone id 匹配；Animator 写入
joint 的 `LocalTransform` 后，`SpriteResolveSystem` 用 asset rest bones 作为
bind pose，在 CPU 上把控制网格变形为每个 sprite quad 的最终四角。它不要求
mesh `SkinBinding.inverseBindMatrices`，也不进入 GPU palette 路径；joint
transform 单位必须与 sprite target 一致。无匹配 joint 时该骨骼保持 bind pose。


现有 `EcsBridge` 不要求应用写动态 `asset::Skin`：每个渲染槽从 `SkinBinding`
解析 joint 实体，读取 `LocalToWorld` 并在每帧生成 skin matrices。因此 M5 只需
在渲染提取前把动画 Pose 写入 joint `LocalTransform`，再更新 `LocalToWorld`：

1. `AnimatorSystem::update` 写 joint `LocalTransform`。
2. `hbn::render::updateLocalToWorld` 更新层级 world 矩阵（在 `PreTransform`）。
3. `EcsBridge` 生成 palette -> `EcsBatchDrawSource` 上传 GPU/CPU 蒙皮。

`AnimatorSystem` 已按实体缓存 bind Skeleton（binding joints 变化时重建），
避免每帧从已动画的 `LocalTransform` 反推绑定姿态。`AnimationClip::Sampler`
按实体/Clip 缓存 anim skeleton 与采样 Pose，绑定变化时随 SkeletonCache 重建，
消除每帧字符串与矩阵分配；Clip 表使用 16 字节 GUID 哈希。`hbn.animator.bench_1000`
以 1000 个 8 骨蒙皮实例验证 `AnimatorSystem::update` 中位 0.48–0.65ms
（Release，预算 2.0ms）。palette 偏移与 `AnimatorRuntime` 池后置。

Morph：`.ab` 的非骨骼 `PropertyChannel` 通过 `AnimationClip::properties()` 暴露
path/attribute 哈希，`sampleProperty()` 按曲线时间求值。`SceneResolveSystem` 从
mesh morph target 名写入 `MorphWeights.targetNames`；`AnimatorSystem` 把属性哈希
绑定到目标名（也支持 `morph.<name>`、`blendShape.<name>`、`morph.<index>`），
按 Clip GUID 缓存绑定；`targetNames`、权重数量或 Clip 版本变化时重建，支持多个
morph target 的动态改名/增删。基础 morph 在 crossfade 时对源/目标属性通道按
`fadeWeight` 插值：target-only 值从 0 进入，source-only 值淡出到 0；随后按
`layers` 顺序做 override/additive 混合。层权重为 0 或移除时从记录的 delta 恢复
基础权重。
`AnimatorSystem` 更新 `MorphWeights.weights`，并同步前 8 个权重到
`hbg::ecs::BlendShapeWeights`。实体可以只有 `AnimationPlayer + MorphWeights`
（无 `SkinBinding`）：仍推进时间、派发事件、混合基础/层 morph，但不采样 Pose。
`SceneResolveSystem` 为有 morph target 的已解析 renderer 补 `MorphWeights`：缺失
或权重数量不匹配时导入 mesh 的 glTF 默认 `morphWeights`（为空则填 0），场景中
显式且等长的权重优先；同时写入 `BlendShapeWeights`（最多 8 个）。
`AnimatorStats.sampled` 对 skin 与 morph-only 实例各计一次，`bonesWritten` 仅累计
skin joint 写入，`morphChannelsApplied` 统计 base/source/layer 实际采样的属性通道。

## 4. 更新顺序

| 顺序 | 步骤 | 线程 |
|---|---|---|
| 1 | 脚本/状态机设置 `AnimationPlayer` 参数 | Main |
| 2 | `AnimatorSystem::update` 采样、事件入队、根运动写 owner | Main（beta）；大场景可移 worker |
| 3 | `world.endFrame` 派发动画事件 | Main |
| 4 | `updateLocalToWorld` 更新层级 world 矩阵 | Main |
| 5 | 属性通道写 `MorphWeights` / `BlendShapeWeights` | Main |
| 6 | 渲染提取与上传 | Main/渲染线程 |

事件（脚步、命中）在动画求值后入队 `entt::dispatcher`，脚本在下一帧读取。

## 5. CineRig 相机

- 库：`com.unity.cinemachine/CineRig`，命名空间 `cinerig`，自带数学后端（native 或 glm）。
- 已实现 `hbn_camera`：`hbn::camera::CameraRig` 组件定义 `enabled/priority`、
  焦距/裁剪/正交/Dutch、clear color 与 culling mask，以及单个
  `followTarget/lookAtTarget`（实体或 `CameraTargetGroup`）+ offset/damping；
  `bodyMode/aimMode` 可在 `Follow`/`ThirdPersonFollow` 与
  `HardLookAt`/`ThirdPersonAim` 之间切换，third-person 参数包含 shoulder offset、
  damping、vertical arm、camera side/distance、aim distance 与 noise cancellation；
  `occlusionEnabled` 等字段通过 `CameraOcclusionQuery` 驱动 CineRig `Deoccluder`。
  `CameraService` 按 `PersistentId` 同步每个 rig，内部 `EntityWorldAdapter` 直接读写
  `LocalTransform`，`CameraOutputAdapter` 接收 CineRig `AppliedCamera`。
  CineRig 路径按模式配置 body/aim；`CameraTargetGroup`
  按 Center/Average 位置模式与 Manual/Average 旋转模式同步成员权重/半径，
  并写回组实体 transform。无 CineRig 的 fallback 也近似求解 third-person
  body/procedural aim，但不做 damping、碰撞与目标组计算。
- CineRig brain 由 service 持有，使用 LateUpdate 的 `manualUpdate(dt, frame)`；
  `setDefaultBlend()` 控制默认 `Cut/Linear/EaseInOut` 混合时长，CineRig 负责
  优先级队列与混合。输出 `CameraFrame` 包含 active camera ID/priority、世界
  位置/朝向、镜头、aspect、clear color、culling mask。`rotation` 已是
  `finalOrientation()`（含 Dutch）；无 CineRig 的 fallback 也按同一规则应用 Dutch。
- `CameraRigSystem::update()` 之后调用 `CameraSyncSystem::setCameraFrame(service.frame())`
  再执行 `CameraSyncSystem::update()`；CineRig 帧写入 `scene.cameras.front()` 与
  `cameraStates()[0]`，ForwardRenderer 因而使用 CineRig 的实际 view。ECS `Camera`
  仍保留为次级视图。
- CineRig 缺失时同一 API 降级为最高优先级启用 rig 直出，不混合。
- `CameraRigSystem` 是 scheduler 友好的 LateUpdate 包装，内部只调用
  `CameraService::update`。
- `scene::CameraPipeline` 固定顺序：`CameraRigSystem` 更新 → 有帧则
  `setCameraFrame`、无帧则 `clearCameraFrame` → `CameraSyncSystem` 写入
  RenderScene；`render_smoke` 已接入该路径（无 rig 时回退 ECS 相机），其他
  游戏/渲染会话仍应使用它或保持同样顺序。`CameraPipeline` 首次 update 时创建
  `SceneOcclusionQuery` 并交给 service，`occlusionEnabled` 的 rig 默认使用
  `Collider` AABB 遮挡查询。

## 6. Timeline

- 库：`TimelineCpp`（静态库 `timeline`），依赖 `anim`，提供 TimelineRootNode、轨道、Clip、
  信号、激活、Control、Playable、Group 与自定义轨道；含 `NullHost`。
- 已实现 `hbn_timeline`：
  - `TimelinePlayer` 组件保存 asset GUID、`Stopped/Playing/Paused`、time/speed/loop
    与按槽位的 `bindings`；`TimelineService` 加载 Timeline JSON，按实体创建/
    复用 `::timeline::TimelinePlayer`。
  - Host 将每个 binding 槽映射到 `PersistentId`；Animation 轨道从 `SkinBinding`/
    joint 层级建 `anim::Skeleton`，解码 `.ab` 后由 `applyPose` 写 joint
    `LocalTransform`；Activation 通过 `CommandBuffer` 增删 `Disabled`；Signal/
    Audio/Control 写入 service 事件向量并 enqueue `entt::dispatcher`。
  - Control 轨的 `updateTimeControl` 通过 Host `timeControlsInHierarchy()` 接到
    绑定对象的 `ITimeControl`，产生 Start/SetTime/Stop 事件；`searchHierarchy`
    为 true 时按 `Children` 深度优先把子层级 target 一并纳入。
  - `updateDirector` 可驱动子层级带 `TimelinePlayer` 的嵌套 Director：
    play/pause/stop/time/speed 写回该组件；服务按层级深度先更新父 player，被控制
    的嵌套 player 同一帧只 evaluate、不额外累加 `dt`。Prefab Control 使用
    `TimelineService::registerPrefabInstance()` 注册的预实例化对象池，clip 进入时
    激活、退出时停用，图销毁归还；池为空时可用 `registerPrefabSource()` 在运行时
    创建实例，来源负责实际资产加载与销毁；内置 `PrefabAssetSource` 从 Parcel
    场景资产加载并实例化子树。Particle Control 使用
    `registerParticleTarget()` 适配外部粒子运行时，按 clip 时间调用
    simulate/stop/seed；内置 `CpuParticleTarget` 复用 `hbn_vfx::VfxSimulation`，与场景
    `VfxEmitter` 共用曲线/发射/运动实现，不再维护第二套粒子模拟。
  - Audio 事件目前由 `hbn_audio::AudioService::consumeTimelineEvent()` 消费：
    OpenAL 后端按 clip 路径播放 WAV/OGG，处理 schedule/seek/pause/resume/stop/
    speed/volume/pan/spatial blend。服务尚未接入游戏主循环。
  - `TimelineService::setMuteAudioScrubbing(false)` 关闭 seek 静音，让播放头跳到
    音轨中间时重新 schedule；`TimelinePreviewSession` 默认开启 audio scrubbing。
  - 专用相机轨使用 `kind: "custom"`、`typeId: "HBN.CameraTrack"`，绑定目标需有
    `LocalTransform`（镜头参数需 `CameraRig`）。clip 的 `params` 支持
    positionX/Y/Z、rotationX/Y/Z（度）、enabled、priority、fieldOfView/fov、
    nearClip/farClip、orthographic/orthographicSize、dutchDegrees/dutch、
    cullingMask 与 clearR/G/B/A；clip 退出后恢复进入前的 transform/rig。
  - `TimelineSystem::update` 负责播放/暂停/seek/速度；seek 与 Unity 一致不触发
    marker。Video 轨道后置。
  - `TimelineService::loadAsset(AssetService&, baseGuid)` 从 active 语言包读取同
    address/GUID Timeline；`reloadLocalizedAssets`/`handleLocaleChanged` 保存并恢复
    每个 `TimelinePlayer` 的 time/state，`localizationReport()` 报告事件 ID 与
    音频 clip 时长差异，strict 模式拒绝结构不匹配；缺失本地化 Timeline 回退基础
    Timeline。
- 时间源：游戏时钟（暂停/缩放），音频 DSP 不反向驱动时间线。

## 7. 资产

| 资产 | 来源 | Parcel 类型 | 运行时 |
|---|---|---|---|
| 动画 Clip | `.anim` / glTF -> `.ab`；Parcel glTF `AnimationClipAsset` 在场景激活时按 `SkinBinding` joint 顺序转为 BoneLocal Clip | RawFileAsset（按 GUID 查地址）或 AnimationClipAsset | `hbn::animation::AnimationClip`/`.abh` |
| 骨架 | glTF skeleton / 场景 joint 层级 | 场景 `SkinBinding` + `LocalTransform` | `hbn::animation::Skeleton` |
| 蒙皮网格 | Parcel glTF/FBX MeshAsset | MeshAsset（含 `skinVertices`） | `RenderAssetRegistry::addMesh` |
| 材质/纹理 | MaterialAsset + TextureAsset | 两者均按 GUID 加载，材质异步预取纹理 | `hbg::asset::Material/ImageAsset` |
| 场景 | `.hbnscene` payload 或 Parcel SceneAsset | SceneAsset | `SceneLoader::decode/load` + `AssetScene` |
| Timeline | JSON（TimelineCpp 格式） | RawFile/自定义 | `timeline::TimelineAsset` |
| 控制器 | 1D/2D 混合树、手/脚 IK 核心已落地 | - | beta 用 `AnimationPlayer.clips`；`AnimationBlendTree` 已支持 metadata/Prefab/编辑器，IK 规划与剩余项见 `docs/24-animation-advanced.md` |

`hobi_new_game` 的 `AssetScene` 已按上述路径加载 Mesh/Material/Texture/Scene，
`--scene` 读取 `.hbnscene`，`--scene-asset` 通过 `AssetService::load(Scene)` 读取
Parcel SceneAsset；`AnimationPlayer.clips` 中 `RawFileAsset` 由 `AnimatorSystem`
异步加载并驱动 SkinBinding。没有 SceneAsset 时仍可用 fallback mesh/VFX 路径。
实际 GLB 导入出的 `AnimationClipAsset` 在 `AssetScene::activateScene` 中读取，
按 `SkinBinding.joints` 顺序转换为引擎 BoneLocal Clip 并注入 `AnimatorSystem`；
根实体上的 Player 会复制到蒙皮实体，转换后的 Clip 使用派生 GUID 避免不同骨架
共享。实际 GLB headless 已验证 13 个 animator/采样通过；离线 `.ab` 烘焙工具
仍作为后续 cook 优化项。

## 8. 测试与验收

已通过：

- `hbn.animator.*`：Clip 解码、PropertyChannel 属性求值、BoneLocal 采样写回 joint
  `LocalTransform`、`MorphWeights` 目标名绑定与权重更新、循环/截断、缺失 Clip
  与非法 skeleton 统计、事件入队/去重、根运动 delta 与顶层根骨剥离，以及循环
  正向/反向回绕、一帧跨多循环和关闭 pplyRootMotion 后不再位移；新增
  `clipIndex + fadeDuration` 的 50% 交叉淡化姿态断言、NormalizedFromStart 的
  时长缩放与目标 time 归零、自定义 `fadeCurve` 的二次曲线权重、非循环 Clip
  的 End 事件只触发一次，`sequenceMode=Once/Loop` 的自动推进、跨 Clip
  淡化与序列边界 End 抑制、带 `boneMask` 的 override/additive 层与层权重
  `fadeSpeed` 淡化，以及状态机 End/Marker 转移与跨 Clip 淡化；两骨 IK 的可达/
  不可达钳制、手部 World/Entity 目标、脚部 ground query/无 query 回退与头部
  look-at 的 yaw/pitch 钳制；`AnimationLOD` 覆盖按距离 stride、实体相位错峰、
  累计 `dt`、远端剔除/恢复、root motion/morph 连续、reduced 帧 IK 关闭和跨跳过帧
  marker 事件。
- `hbn.render.animated_d3d11`：运行时编码带属性曲线的 `.ab`，`AnimatorSystem`
  同时驱动 joint 与 morph，校验 5 帧后 `MorphWeights`/`BlendShapeWeights` 到位、
  GPU skin+morph deformation 激活，并匹配 `hbn_render_animated_d3d11.png` golden。
- `hbn.render.animated_morph_d3d11`：无 `SkinBinding` 的 morph-only cube，
  `AnimatorSystem` 仅推进 Clip、采样属性通道并写权重；校验 `BlendShapeWeights`
  经 compute pass 生效，并匹配 `hbn_render_animated_morph_d3d11.png` golden。
- `hbn.render.animated_sparse_d3d11`：8 骨竖向条带，每顶点 8 个线性混合权重
  （>4，走 sparse skin path）；运行时 Clip 驱动全部 joint，校验 8 骨写入、
  GPU deformation 与 `hbn_render_animated_sparse_d3d11.png` golden。网格构造
  对齐 ecs-graphics `ecs_render_smoke` 的 sparse12 场景（ranges + influences），
  HBN golden 使用 8 骨/8 影响。
- `hbn.camera.*`：最高优先级 rig 选择、`Cut` 立即切换、2 秒 EaseInOut 混合中点、
  活动 rig priority/镜头/clear color/culling mask/Dutch 输出、实体目标
  follow/lookAt（含 offset、目标移动与无 CineRig fallback）、CineRig 目标组
  加权聚合/成员移动、`ThirdPersonFollow` body 与 `ThirdPersonAim` procedural aim
  在 CineRig/fallback 两条路径上的切换、`CameraOcclusionQuery` 驱动的
  deocclusion、rig/目标组销毁清理与 reset；无 CineRig 的标准链覆盖 fallback
  选择、跟随与 Dutch 朝向；`SceneOcclusionQuery` 覆盖 Collider AABB、层级
  transform、layer/ignore 与 sphere cast。
- `hbn.asset.camera sync`（全量链）：CineRig `CameraFrame` 覆盖为 RenderScene
  首相机，校验透视/正交镜头、aspect、near/far、xmag/ymag、旋转矩阵、priority、
  clear color/culling mask，以及 `clearCameraFrame()` 后回退到 ECS 相机。
- `hbn.asset.camera pipeline`（全量链）：验证 `CameraPipeline` 先更新 rig、再写入
  RenderScene，覆盖帧成为首相机，rig 销毁后清空 override 并回退。
- `hbn.timeline.*`：JSON 的 Animation/Activation/Audio/Signal/Control 轨道、1.5s
  marker 触发、seek 不触发通知、pause 冻结、speed 缩放；解码 `.ab` 后 Pose 写入
  joint `LocalTransform`，Activation 在 `endFrame` 删除 `Disabled`，Control 轨
  驱动绑定 target 的 Start/SetTime/Stop，验证 `searchHierarchy` 递归到孙对象，
  并验证嵌套 `TimelinePlayer` 被父 Control 轨同步到 0.5s；预实例化 prefab 池
  在 clip 进入/退出时切换 `Disabled`，且不创建新实体；运行时 prefab source
  在池为空时创建实例并在图销毁时回收；注册的 particle target 适配器按 clip
  时间收到 simulate/stop/seed；CPU 粒子模拟确定性、`PrefabAssetSource` 从场景
  资产实例化，以及 `HBN.CameraTrack` 写入/恢复相机参数。
- `hbn.asset.humanoid_pack_create` + `hbn.integration.game_humanoid_assets`：
  Parcel Texture/Material/MeshAsset + RawFile `.ab` + SceneAsset 的加载、蒙皮
  动画采样与 D3D11 截图（`game_humanoid_render/pixels`）；
  `hbn.integration.game_humanoid_parcel_animation` 覆盖根实体 Player +
  `AnimationClipAsset` 的运行时转换、骨架映射和
  `--expect-animation-motion`。实际 GLB headless 已读出 13 个 animator/采样
  （`motion=12.7853`），D3D12 `--render --screenshot` 640x360 也已验证。
- `hbn.audio.*`：内存 WAV/OGG 解码、clip/voice 生命周期与 OpenAL 初始化，以及
  Schedule/Volume/Stop Timeline 事件映射。

待完成：

1. 实体目标 Follow/HardLookAt、CineRig target group、procedural body/aim、
   `CameraOcclusionQuery` deocclusion 与 `SceneOcclusionQuery` 物理 provider
   已接入；`render_smoke` 已接入 `CameraPipeline`，游戏与其他渲染会话仍需接入
   （或保持 `CameraRigSystem -> CameraSyncSystem` 的调度顺序）。
2. Timeline：GPU 粒子/VFX 按 D029/D036 在 hdrp-bgfx 与 ecs-graphics 双后端启用；D030 的 hbn_vfx CPU 便携后端两套渲染器共用，B1 hdrp `.vfxb` GPU 路径已接，B2 ecs `.vfxb` 通过共享 VFX runtime 接入（当前 unlit）；原生 Parcel audio 组件与包级 raw range streaming 已落地；`TimelineAudioEvent` 已由
   `hbn_audio::AudioService` 消费，音频总线、ECS `AudioSystem` 与游戏主循环
   接线、CPU 粒子、`PrefabAssetSource` 与专用相机轨已接入；Video 轨道后置。
