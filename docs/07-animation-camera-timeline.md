# 07 动画、相机与时间线

## 1. 动画模块事实

- 库：`AnimancerPro/AnimancerCpp`，命名空间 `anim::`，核心仅依赖 glm。
- 能力：Clip 播放、过渡、层混合、状态机、混合器、事件、根运动、人形重定向、Jobs/IK。
- 输出：`Pose` 与骨骼调色板 `std::vector<Mat4>`（glm 列主序）。
- 上传辅助：`anim::ISkinningUploader`、`anim::transposePalette`（列主序 -> 行主序）。
- CRT：库内强制 `/MTd`，父工程必须覆盖为 `/MD`。

## 2. 引擎侧设计

```cpp
struct hbn::Animator {
    uint32_t slot = UINT32_MAX;       // AnimatorRuntime 池索引
    AssetGuid controller;             // 控制器资产（后置）；beta 用 clip 列表
};

class AnimatorRuntime {
    anim::Skeleton skeleton;
    anim::HobiAnimator animator;
    std::vector<glm::mat4> palette;   // 双缓冲
    std::vector<glm::mat4> previousPalette;
    uint32_t skinHandle = UINT32_MAX; // 动态 asset::Skin
};
```

`glm` 只允许出现在 `hbn_animation` 内部；写入动态 skin 前转换为 `hbn::Mat4`，
公共头与组件中不得出现 glm 类型。当前 `hbn_animation` 已提供 Clip 解码与
BoneLocal `Skeleton`/`Pose` 采样，Animator 池与动态 skin 仍待接入。

- 每个实体一个 `AnimatorRuntime`（池化，按 slot 索引），不把重状态放进组件。
- 动画资产（`.ab`）由 Parcel 作为 `AnimationClipAsset` 打包；加载后解码为 `anim::Clip` 缓存。
- 骨骼与蒙皮来自网格资产（`asset::Mesh.hasSkin` / `asset::Skin`）。

## 3. 调色板上传（D024）

渲染侧 `ecs_graphics` 的绘制源要求每个绘制项带 `asset::Skin`，并在每帧把
`skin.matrices` 复制进 `DeformationLayout`。因此：

1. `AnimatorSystem` 每帧求值得到 palette（列主序）。
2. 转置为行主序后写入该实例专属的动态 `asset::Skin::matrices`（boneCount × 64B）。
3. 设置实体的 `hbg::ecs::SkinAssetHandle` 指向该动态 skin。
4. 渲染侧 `extractDirty` -> `EcsBatchDrawSource` 自动完成 skin matrix 上传与 GPU/CPU 蒙皮。

beta 先按「每动画实例一份 skin」实现；若实例数很大，再评估给绘制项增加 palette 偏移
（需要改 fork 渲染器，届时按 D002 记录改动）。

Morph：写入 `hbg::ecs::BlendShapeWeights`（数量与 mesh morph target 一致）。

## 4. 更新顺序

| 顺序 | 步骤 | 线程 |
|---|---|---|
| 1 | 脚本/状态机设置参数、触发过渡 | Main |
| 2 | `animator.update(dt)` 求值 + 调色板 | Main（beta）；大场景可移 worker |
| 3 | 消费根运动（引擎决定是否应用） | Main |
| 4 | 写动态 skin / morph 权重 | Main |
| 5 | MotionSystem 更新 PreviousLocalToWorld | Main |
| 6 | 渲染提取与上传 | Main/渲染线程 |

事件（脚步、命中）在动画求值后同步派发到 `entt::dispatcher`，脚本在下一帧读取。

## 5. CineRig 相机

- 库：`com.unity.cinemachine/CineRig`，命名空间 `cinerig`，自带数学后端（native 或 glm）。
- 适配器：
  - `hbn::camera::EntityWorld : cinerig::IEntityWorld`：`EntityId` 即 `PersistentId`，读写
    `LocalTransform`/`Parent` 层级；`trySetTransform` 支持虚拟相机回写。
  - `hbn::camera::CameraOutput : cinerig::ICameraOutput`：把 `AppliedCamera` 写入
    `RenderService` 的 `ViewState`（位置/朝向/视场/裁剪/纵横比）。
  - `hbn::camera::NullPhysics : cinerig::IPhysicsWorld`：射线返回 miss；Deoccluder 等碰撞效果关闭。
- 虚拟相机实体：`hbn::CameraRig{virtualCameraId}`；brain 管理器由 `CameraService` 持有。
- `CameraRigSystem` 在 LateUpdate 执行一次 `CameraSystem::Update`，保证跟随目标已更新。

## 6. Timeline

- 库：`TimelineCpp`（静态库 `timeline`），依赖 `anim`，提供 TimelineRootNode、轨道、Clip、
  信号、激活、Control、Playable、Group 与自定义轨道；含 `NullHost`。
- 引擎实现：
  - `hbn::timeline::Host`：资产解析（clip/timeline 资产）、音频轨触发、激活轨道作用于实体、
    信号派发到 `entt::dispatcher`。
  - `TimelinePlayer` 组件持有播放器 slot；`TimelineSystem` 在 Update 最前执行。
  - beta 支持轨道：Animation、Activation、Signal、Audio、Control；Video 轨道后置。
- 时间源：游戏时钟（暂停/缩放），音频 DSP 不反向驱动时间线。

## 7. 资产

| 资产 | 来源 | Parcel 类型 | 运行时 |
|---|---|---|---|
| 动画 Clip | `.anim` / glTF -> `.ab` | AnimationClipAsset | `anim::Clip` |
| 骨架 | `skeleton.json` | AnimationClipAsset 附带 | `anim::Skeleton` |
| Timeline | JSON（TimelineCpp 格式） | RawFile/自定义 | `timeline::TimelineAsset` |
| 控制器 | 后置 | - | beta 用代码配置 |

## 8. 测试与验收

1. 单骨骼/多骨骼/稀疏影响（>4）三类蒙皮 golden 截图与 ecs-graphics reference 一致。
2. 动画过渡与事件：单元测试校验事件触发帧与次数。
3. 根运动：开关两种模式下位移正确。
4. CineRig：两个虚拟相机按优先级/混合时间切换，输出与参考实现一致。
5. Timeline：动画 + 信号 + 音频三类轨道在指定帧触发，暂停/缩放行为正确。
6. 1000 个动画实例在预算内（GPU skin）。
