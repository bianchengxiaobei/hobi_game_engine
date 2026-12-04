# 24 动画高级能力规划（IK / 混合树 / 人形重定向 / 压缩流式 / LOD）

> 状态：规划中（2026-12-01）
> 关联：`docs/07`、`docs/13` M5、`docs/17`、`docs/06`、`docs/16`
> 结论：AnimancerCpp 已经提供 IK、人形重定向、Mixer/PlayableGraph；`hobi_new`
> 缺的是引擎侧接入；动画压缩/流式/LOD 在库和引擎两边都没有。本文只做规划，
> **不改变 beta 范围**，各项工作必须可以独立开关与降级。

## 1. 目标与边界

### 1.1 目标

- 在不替换现有 `hbn::AnimationPlayer` / `hbn::scene::AnimatorSystem` 的前提下，
  按需补齐四类高级能力：
  1. 混合树（1D 线性、2D 方向/笛卡尔）与可选的动画图；
  2. IK（脚部、手部、注视）；
  3. 人形重定向（优先离线烘焙，运行时为可选项）；
  4. 动画压缩/流式与动画 LOD。
- 每项能力都能单独启用；关闭时行为与当前版本一致。
- 无 AnimancerCpp 时 `hbn_animation` 继续以 stub 编译，新增接口返回明确错误。
- 公共头不出现第三方类型；glm 只允许留在 `hbn_animation` 内部，组件引用用
  `PersistentId`/`AssetGuid`；组件保持可序列化、可被编辑器与 Prefab 复制。

### 1.2 非目标

- 不把 `AnimationPlayer` 重写为 AnimancerCpp 的 `HobiAnimator`，也不把
  `PlayableGraph` 作为引擎公共 API 暴露。
- 不实现 Unity `RuntimeAnimatorController`、Unity Editor 或 Unity 资产格式兼容。
- 不承诺逐行移植 Unity `FullBodySolve`。
- beta 阶段不把动画求值移到 worker；worker 只允许做纯数据解码/解压。
- 不为此把 `hbn_scene` 硬依赖到 `hbn_physics`；地面查询通过可注入接口完成。

### 1.3 当前 beta 范围

`docs/00` 的 beta 动画范围只要求 anim 运行时、palette -> ecs_deform 桥和 GPU
skin/morph；`docs/07:253` 明确控制器后置，beta 使用 `AnimationPlayer.clips`。
因此本文所有工作包默认都是 **M5 之后的增强项**，不阻塞 beta。

## 2. 现状

### 2.1 库侧能力

AnimancerCpp 已通过 `HBN_ANIM_ROOT` 接入（`cmake/SiblingModules.cmake:102-111`，
`build/full-debug` 缓存中可见），库内已有：

| 能力 | 库内位置 | 说明 |
|---|---|---|
| 两骨 IK | `include/anim/jobs/TwoBoneIK.h` | `TwoBoneIKJob`，作用于 `Pose` + `Skeleton` |
| 人形 IK/注视 | `include/anim/avatar/HumanoidIK.h` | 脚/手 goal、twist、look-at、完整 Humanoid 姿态桥接 |
| 人形重定向 | `include/anim/avatar/HumanoidAvatar.h`、`MuscleSpace.h`、`hobi/RetargetClipState.h` | 肌肉空间、跨骨架 local pose 重定向、`RetargetClipState` |
| 混合器 | `include/anim/hobi/MixerStates.h` | Manual / Linear / Directional / Cartesian |
| Playable 图 | `include/anim/graph/PlayableGraph.h` | 节点、句柄、图求值 |
| 根运动/Job | `include/anim/skeleton/RootMotion.h`、`jobs/*` | 根运动、Damping、Lean、线程池调度 |

库**没有**动画压缩/量化/流式/LOD；`AnimancerCpp/docs/17-功能范围与验收.md:160`
明确拒绝 Unity `m_Compressed`，`docs/18:53` 把压缩、量化、热重载、AssetBundle
列为非目标。

### 2.2 引擎侧现状

| 能力 | 现状 | 证据 |
|---|---|---|
| Clip 解码/采样 | 只支持 `BoneLocal`；`Sampler` 按实体/Clip 缓存 | `include/hbn/animation/animation.hpp:61-112` |
| Humanoid clip | 解码后不能建 sampler/采样，直接报错 | `src/animation/animation.cpp:307,367` |
| 过渡/序列/层/状态机/事件/根运动 | 已落地 | `include/hbn/scene/components.hpp:420-461`、`src/scene/animator.cpp` |
| 混合树 | 无；只有 crossfade 与 layer blending | `docs/07` §2、`docs/13` M5 |
| IK | 无 | 全仓库无引擎侧 IK 组件 |
| 人形重定向 | 无 | 同上 |
| 压缩/流式/LOD | 无；`AssetService` 只做 RawFile 加载 | `docs/17:120-126` |

### 2.3 序列化与资产约束

- 场景里的 `AnimationPlayerComponent` 由 Parcel 定义，只保存 `clips`
  （`parcel/scene/components.hpp:181-186`）；`time/clipIndex/layers` 等是运行时
  状态，不写入场景（`docs/07:118-120`）。
- 因此不能简单往 `hbn::AnimationPlayer` 加字段就自动持久化。新增配置应沿用
  `VfxEmitter` 的做法，写入场景 envelope 的版本化 metadata section，覆盖场景、
  Prefab、`instantiateDeferred`、`writeCell` 和编辑器存档；旧场景按 legacy
  格式解码（`docs/06:198-203`，实现参考 `src/scene/scene_writer.cpp:1019-1031`、
  `src/scene/scene_loader.cpp:1204-1211`）。
- `AnimationRig`/`AnimationBlendTree`/`AnimationIK`/`AnimationLOD` 建议都走这条
  路径，不修改 Parcel schema。
- C# 组件生成器已支持扁平标量和 `Collider2D.points` 的固定 256 点 bridge；
  其他带 `std::vector` 的混合树/IK 配置仍不能直接生成 C# 组件，C# 参数入口
  需要单独的 host API 或后续扩展生成器。

### 2.4 新增组件的通用接入点

任何新配置组件都必须同时过：

- `src/scene/scene_format.*` 的 metadata encode/decode（带版本）；
- `src/scene/scene_loader.cpp` 的 applyMetadata/instantiate；
- `src/scene/scene_writer.cpp` 的收集；
- `src/scene/prefab.cpp` 的 copy/count/remap；
- `src/editor/editor_inspector.cpp` 的读写、增删与 Undo；
- `tests/unit/scene`、`tests/unit/editor` 的 roundtrip；
- 无 AnimancerCpp 构建的 stub 行为。

## 3. 建议决策

以下编号是本文的局部编号，已迁入 `docs/01-decisions.md`（D057–D060）；保留本表用于追溯对应关系。

| 编号 | 决策 | 理由 |
|---|---|---|
| D-AN1 | 保持 `AnimationPlayer` + `AnimatorSystem` 的现有数据模型与求值流程，不引入 `HobiAnimator`/PlayableGraph | 现有过渡/层/状态机/事件/根运动已有单测；重写风险高，收益低 |
| D-AN2 | 新配置组件走 scene envelope metadata，不改 Parcel 组件 schema | 与 VfxEmitter 一致，覆盖场景/Prefab/编辑器且向后兼容 |
| D-AN3 | 求值顺序固定为：基础选择 -> 混合树采样 -> crossfade -> 层 -> 根运动 -> IK -> 写 joint -> morph -> 事件 | 保持现有语义；IK 只改最终姿态，不污染根运动与事件 |
| D-AN4 | 混合树 v1 只作用于基础层，要求循环 Clip；不与 `AnimationStateMachine`/`sequenceMode` 同时启用 | 避免状态机/序列与权重混合的语义纠缠；先覆盖移动/转向 |
| D-AN5 | 根运动与事件只取混合树中权重最高的 Clip；morph 按权重混合 | 避免根运动重复/平均和事件重复派发；规则可测试 |
| D-AN6 | 人形重定向优先离线烘焙为 BoneLocal `.ab`；运行时 humanoid/retarget 仅作为可选项 | 引擎资产管线是 glTF/Blender；同骨架不需要 HumanoidAvatar（`AnimancerCpp/docs/18:57`） |
| D-AN7 | 动画压缩不修改 AnimancerCpp `.ab` 格式；新增引擎侧压缩容器/离线量化，运行时解码回 `.ab` | 避免改 sibling 仓库与 pin；可独立验证压缩误差 |
| D-AN8 | 动画流式复用 `AssetService` 句柄，新增 Clip 缓存/引用计数/预算；不改变组件里的 GUID 列表 | 现有 `pendingClips/missingClips` 已为此预留统计 |
| D-AN9 | 动画 LOD v1 只做时间节流，不做骨骼子集 LOD | 时间节流不破坏 skin palette/骨骼索引；骨骼 LOD 需单独评估 |
| D-AN10 | IK 地面查询通过 `AnimatorSystem::setGroundQuery()` 注入；`hbn_scene` 不直接依赖 `hbn_physics` | 保持模块边界；游戏/编辑器可注入 Jolt 或 AABB 实现 |
| D-AN11 | 动画图 v1 不暴露 `PlayableGraph`；需要时先做引擎自有节点图，`PlayableGraph` 仅作内部后端候选 | 避免公共 API/序列化绑定 anim 类型 |

## 4. 求值顺序与线程

### 4.1 目标顺序

```text
状态机/序列选择（沿用现有规则）
  -> 基础 Pose：单 Clip 或混合树
  -> clipIndex 变化时的 crossfade
  -> layers（override/additive）
  -> 根运动提取/剥离（使用 raw pose）
  -> 计算 skeleton world（scratch buffer）
  -> IK（脚/手/注视）
  -> 写 joint LocalTransform
  -> morph（基础 + 层）
  -> 事件入队
  -> 状态机/序列推进
```

关键约束：

- `cache->previousPose` 必须保存 **IK 之前的 raw pose**；否则下一帧根运动会把
  IK 位移当成根运动累加。
- IK 只修改写回用的 pose，不修改 owner 的 `LocalTransform`/`CharacterController`
  根运动状态。
- 混合树的 `player.time` 以混合树长度为基准推进；事件和根运动取权重最高的
  sample，权重相同按 `samples` 索引稳定选择。
- 层、morph、LOD 的既有语义不能因混合树/IK 改变。

### 4.2 坐标空间

- 混合树在局部 pose 空间完成。
- IK 需要世界空间：`AnimatorSystem` 在写回前用 scratch buffer 从 owner 世界
  变换和 skeleton 局部姿态计算骨骼世界矩阵。
- owner 的世界变换来源需要与 `hbn::render::updateLocalToWorld` 的顺序一致；
  WP0 先确认当前调度顺序，避免使用上一帧 `LocalToWorld` 造成目标滞后。
- IK 目标支持 `PersistentId` 实体或世界坐标；实体目标解析失败时按权重 0 处理并
  计入统计。

### 4.3 线程

- beta 阶段全部在主线程；`hbn_scene` 不出现 worker。
- 压缩/流式解码可以放 worker，但只传 `std::span<const std::byte>`/纯数据结构，
  不传 entt registry、World、组件。
- 新增统计字段用于确认主线程耗时。

## 5. 工作包

工作量按单人、含测试、不含资产制作估算。

### WP0 求值管线与坐标空间（0.5 周）

**目标**：在不改变现有行为的前提下，为混合树/IK 划出稳定的求值阶段。

交付：

- 梳理并固定 `AnimatorSystem::update` 的阶段边界；把 raw pose、layered pose、
  IK pose、previous pose 分开缓存。
- 增加 skeleton world scratch buffer 与 owner world 解析（或明确复用上一帧
  `LocalToWorld` 的条件）。
- 增加 `AnimatorStats` 字段：`blendTreeSamples`、`ikChains`、`ikFailures`、
  `lodFull/lodReduced/lodSkipped`；`AnimationLOD` 已接入 scene metadata v5、
  Prefab、deferred 与实例化。
- 不改变现有 22 个 animator 单测结果。

验收：

- `.\tools\run-tests.ps1 -Mode anim` 全绿。
- 现有 animated golden 无变化。
- [x] 新增测试证明 IK 之前的 previous pose 不受 IK 影响（root-motion 用例覆盖）。

### WP0.5 Animator ECS/热路径优化（0.5-1 周，已完成第一批）

**现状**：`AnimatorSystem` 已经使用 `registry.view<AnimationPlayer>()` 遍历；每个
实体的 `SkeletonCache` 放在 `std::unordered_map<entt::entity, SkeletonCache>` 中，
不在 ECS storage 里。现有 1000x8 基准在 bench 预算内，因此不做大规模数据布局
重写，只处理确定性的热路径开销。

已完成第一批：

- `AnimationClip*` 按 `(guid, clipGeneration)` 缓存在 `SkeletonCache`，避免每帧
  对每个实体重复 `loadClip` 查表；`setClip`/`clearClips` 通过 generation 失效。
- `layerSamples`、`firedMarkers` 移入 `SkeletonCache` scratch，按层索引复用，
  减少每帧 vector 分配。
- `skeletons` 哈希表按 animator 数量 `reserve`，避免扩容。
- 新增缓存失效单测；当前 animator 组 34 个用例通过。

后续可选（有明确收益再做）：

- 把 `SkeletonCache` 放进 engine-owned runtime component（不参与 Parcel/场景
  序列化），用 EnTT storage 替代 `unordered_map`。
- `morphTargetNames` 用脏标记/版本号替代每帧字符串数组比较。
- joint `LocalTransform*` 按帧缓存（需处理 registry 结构变化）。
- 将 `view<AnimationPlayer>` 拆成 skinned / morph-only / base 三组 view，减少
  `try_get` 可选组件查询。

### WP1 混合树（2-3 周）

**目标**：基础层支持 1D/2D 参数化混合，覆盖移动、转向和速度渐变。

建议组件（引擎侧，envelope metadata 序列化）：

```cpp
enum class AnimationBlendMode : std::uint8_t { Linear1D, Directional2D, Cartesian2D };

struct AnimationBlendSample {
    std::int32_t clipIndex = 0;  // 指向 AnimationPlayer.clips
    float x = 0.0f;
    float y = 0.0f;
};

struct AnimationBlendTree {
    bool enabled = false;
    AnimationBlendMode mode = AnimationBlendMode::Linear1D;
    float parameterX = 0.0f;
    float parameterY = 0.0f;
    bool synchronizePhase = true;
    std::vector<AnimationBlendSample> samples;
};
```

实现要点：

- 1D：按 `parameterX` 在相邻阈值间线性插值，权重归一化；越界钳制到端点。
- 2D：Directional 按参数方向在相邻 sample 角度间插值；Cartesian 使用最近 4 个
  sample 的距离权重（v1 非双线性）；两者都输出归一化权重，权重为 0 的 sample
  不采样。
- `synchronizePhase=true` 时以混合树长度（sample 最大时长）为基准，各 sample
  按归一化相位采样；要求所有 sample 循环，否则返回明确错误。
- 混合 pose 复用现有 `blendPose`（TRS 插值/slerp）；morph 按同一组权重混合。
- 事件与根运动取最大权重 sample；根运动仍按现有循环分段逻辑处理。
- 混合树启用时禁用 `AnimationStateMachine` 与 `sequenceMode`，并在统计/错误中
  明确说明，避免隐式行为。

交付：

- `hbn_animation` 内新增 1D/2D 权重函数与单测（阈值、端点、归一化、零权重）。
- `AnimatorSystem` 接入混合树采样、morph 混合、事件/根运动规则。
- 场景 metadata 编解码、Prefab 复制、编辑器 Inspector、资产/Clip 列表校验。
- `hbn.animator.*` 新增：1D 50/50、三 Clip 2D、相位同步、事件/根运动取主导
  sample、混合树与状态机互斥错误。
- 扩展 `hbn.animator.bench_1000`：4 个 Clip 的 1D/2D 混合场景。

验收：

- 1000 个 8 骨实例在 4 Clip 混合下仍在 2.0ms 动画预算内（以实测为准，不达标则
  默认关闭或降低 sample 数）。
- 场景/Prefab 保存重开、编辑器 Undo/Redo、`instantiateDeferred` 保持一致。

当前进度（2026-12-01，WP1.2 组合）：

- `AnimationBlendMode`、`AnimationBlendSample`、`AnimationBlendTree` 已加入
  `include/hbn/scene/components.hpp`；`AnimationPlayer` 结构不变。
- `AnimatorSystem` 支持 Linear1D：阈值排序、端点钳制、相位同步、双 Clip 混合、
  dominant 事件、树时间循环推进，以及 `blendTreeSamples`/
  `blendTreeDominantSwitches` 统计。
- layers：层采样提取为 `Impl::sampleLayers`，混合树可继续叠加 override/additive
  layer 与 boneMask。
- root motion：缓存 dominant 的前后 Pose，按 dominant 时间与循环分段提取；
  支持 owner `LocalTransform` 和 `CharacterController` 两条路径，写回时剥离顶层
  根骨。
- 持久化：scene envelope metadata 升到 v3，新增 blend tree 与 IK section；
  v1/v2 与 prefab-only 旧数据仍可读。`SceneData::animationBlendTrees()` 与
  `animationIKs()` 暴露记录，SceneWriter/SceneLoader、Prefab 子集、Prefab
  实例化与 deferred、cell 目标重映射、HLOD 跳过均已接线。
- 编辑器：Inspector 支持添加/删除 `AnimationBlendTree`，编辑 enabled/mode/
  parameterX/Y/synchronizePhase 与 `clip x y` sample 列表。
- morph：基础混合树按 sample 权重累加 morph property，再按现有 override/
  additive layer 规则叠加；同步 `MorphWeights` 与 `BlendShapeWeights`。
- 2D：Directional 按参数方向在相邻 sample 角度间插值；Cartesian 使用最近 4 个
  sample 的距离权重（v1 非双线性）。两者复用同一套 pose/morph/事件/root motion。
- v1 限制：仅 `SkinBinding` 实体；`AnimationStateMachine`、非 Single
  `sequenceMode`、`synchronizePhase=false` 仍明确报错。
- 单测：animator 组 8 条混合树用例（35 个总用例）通过；scene/Prefab/deferred
  往返与编辑器 Inspector 编辑各 1 条新增用例通过。
- 待完成：逐 Clip 加载缓存、3D/骨骼遮罩混合。

真实资产验证：本机存在
`E:\Soft\Epic Games\UE_4.27\Engine\Content\FbxEditorAutomation\AnimatedCharacter.fbx`
（Take 001、18 骨），但运行时只走 Animancer `.ab`/glTF，仓库不内置 FBX 导入链；
该 UE 资产不提交到仓库。已用外部 Blender 3.2 headless 导入并导出 GLB，再经
AnimancerCpp `anim_pack` 生成 18 骨、1 个 2.54167s clip 的 `.ab` 与 skeleton JSON：
`anim_validate --strict` 为 0 errors/0 warnings。手工 18 骨 avatar 映射后，
`hbn_anim_retarget` 以 30fps 烘焙 78 个样本，验证 max translation/rotation/scale
为 0/0.0395647°/0；输出 394,694 bytes，`--validate` 与 `anim_validate` 均通过。
该 retargeted `.ab` 默认 `hbn_anim_compress --epsilon 0.001` 成功
（394,694 → 12,214 bytes，max error 0.000892401），decompress 后再次校验通过。
原始 Take001 直接压缩时默认 epsilon 曾因最大误差 0.00102425 略超差而拒绝；
现在 `compressFile` 在 verify 超差时以 0.9 倍 epsilon 自动重试（最多 4 次），
原始 Take001 默认 `--epsilon 0.001` 实测第 2 次成功：29,518 → 11,710 bytes，
effective epsilon 0.0009、max error 0.000897169；`--no-adaptive-epsilon` 可关闭。
已用 `hbn_render_smoke --scene=humanoid --humanoid-clip=... --humanoid-skeleton=...`
验证 retargeted `.ab`，并用 GLB 导出的临时 `Take001.mesh.bin` 验证实际 787 顶点
角色网格；该 render_smoke 路径仍是开发期兜底。

正式运行时资产路径已接到 `hobi_new_game`：`AssetScene` 通过 `AssetService` 加载
Parcel MeshAsset/MaterialAsset/TextureAsset，SceneAsset（或 `.hbnscene` payload）
经 `SceneLoader` 实例化，`AnimationPlayer` 的 RawFile GUID 由 `AnimatorSystem`
加载并驱动 `SkinBinding`；resolver 结果通过 `EcsBridge` 渲染，场景玩家不再只
渲染 fallback mesh。`hbn_sample_pack --humanoid` 生成包含纹理材质、蒙皮网格、
RawFile `.ab`、`AnimationClipAsset` 和 SceneAsset 的测试包；新增
`hbn.asset.humanoid_pack_create`、`hbn.integration.game_humanoid_assets`、
`hbn.integration.game_humanoid_parcel_animation`、`game_humanoid_render/pixels`
覆盖加载、动画采样、根实体 Player 转移和截图。实际 GLB 经 Parcel glTF importer
已验证产出 13 个 MeshAsset、11 个 MaterialAsset、SceneAsset 和 AnimationClipAsset；
用 `hbn_asset_scene_smoke --scene-asset=source/AnimatedCharacter.glb` 实测通过
AssetService/SceneLoader 加载，解析出 13 个可渲染对象、24 个 mesh view、11 个材质。
`AssetScene` 在激活时读取 `AnimationClipAsset`，按 `SkinBinding.joints` 顺序转换为
BoneLocal Clip 并使用派生 GUID 注入 `AnimatorSystem`；实际 GLB headless 实测
13 个 animator/采样通过（`motion=12.7853`），D3D12 `--render --screenshot`
640x360 也已实测通过。复现命令：
`hobi_new_game --headless --frames=30 --assets-root=<package-root> --package=hbn_humanoid --scene-asset=source/AnimatedCharacter.glb --expect-animation-samples=1 --expect-animation-motion=0.001`。
离线 `.ab` cook 工具仍待做，不再是运行时阻塞项。

### WP1.5 动画图（可选，后置，2-3 周）

**目标**：只有“节点 + 过渡条件”的复杂控制器确实无法用混合树 + 现有状态机表达
时才做；v1 不把 `anim::PlayableGraph` 暴露为引擎 API。

- 优先方案：引擎自有 `AnimationGraph` 组件/metadata，节点为 Clip/混合树，边为
  过渡条件（End/Marker/参数/时间），由 `AnimatorSystem` 求值；公共头不出现 anim
  类型。
- 备选方案：把 `anim::PlayableGraph` 包装在 `hbn_animation` 内部，仅作为求值
  后端；不跨 DLL、不暴露句柄、不进入场景格式。
- 与现有状态机/混合树的关系、是否支持子图/嵌套图在实现前单独评审。
- 测试：节点/边校验、过渡条件、循环、参数变化、与 layers 的组合。

### WP7 可选高级项（不排期）

- 动画图：按 WP1.5 的进入条件评审；当前状态机 + 混合树已覆盖现有演示。
- C# 动画参数 API：需要玩法确认要暴露哪些参数（speed/state/blend tree），以及
  ABI 尾部追加策略；当前只暴露组件与 C# Tools Inspector 字段。
- 动画 LOD 与渲染 LOD 共用距离策略：需要渲染 LOD 组件的稳定距离源与质量门槛；
  当前动画 LOD 不替代渲染 LOD。
- 以上三项没有实际玩法需求前不实现，避免扩大公共 API 和跨后端改动。

### WP2 IK（2-4 周）

**目标**：脚部贴地、手部目标、注视目标；不破坏根运动与物理角色控制。

建议组件：

```cpp
enum class AnimationIKSpace : std::uint8_t { World, Entity };

struct AnimationIKTarget {
    AnimationIKSpace space = AnimationIKSpace::Entity;
    PersistentId entity{};
    Vec3 position{};
    Quat rotation{};
    float positionWeight = 1.0f;
    float rotationWeight = 0.0f;
};

struct AnimationFootIK {
    bool enabled = true;
    AnimationIKTarget left{};
    AnimationIKTarget right{};
    bool useGroundQuery = true;
    std::uint32_t groundLayerMask = 0xffffffffU;
    float maxStepHeight = 0.5f;
    float footOffset = 0.05f;
    float hipOffset = 0.0f;
    float weight = 1.0f;
};

struct AnimationHandIK {
    bool enabled = true;
    AnimationIKTarget left{};
    AnimationIKTarget right{};
    float weight = 1.0f;
};

struct AnimationLookAtIK {
    bool enabled = true;
    AnimationIKTarget target{};
    float bodyWeight = 0.0f;
    float headWeight = 1.0f;
    float eyesWeight = 0.0f;
    float clampWeight = 0.5f;
    float maxYawDegrees = 90.0f;
    float maxPitchDegrees = 60.0f;
};
```

骨骼角色映射建议单独提供，避免每个 IK 组件重复填骨名：

```cpp
enum class AnimationBoneRole : std::uint8_t {
    Hips, Spine, Chest, Neck, Head,
    LeftUpperArm, LeftLowerArm, LeftHand,
    RightUpperArm, RightLowerArm, RightHand,
    LeftUpperLeg, LeftLowerLeg, LeftFoot,
    RightUpperLeg, RightLowerLeg, RightFoot,
    LeftEye, RightEye,
};

struct AnimationBoneBinding {
    AnimationBoneRole role = AnimationBoneRole::Hips;
    std::string bone;
};

struct AnimationRig {
    std::vector<AnimationBoneBinding> bones;
};
```

实现要点：

- 通用两骨 IK：在 `hbn_animation` 内包装 `anim::TwoBoneIKJob` 或等价几何求解，
  暴露 `solveTwoBoneIK(Pose&, const Skeleton&, top, mid, low, target, weight)`，
  公共头只用 `hbn` 数学类型。
- 脚部：从脚/踝骨骼向地面做查询；命中点加 `footOffset` 作为目标；`rotationWeight`
  可选把脚部 +Y 对齐地面法线。`hipOffset` 正值为髋部下沉，只改 pose，不改
  owner/根运动。
- 手部：两骨链（上臂/前臂/手）目标；无目标时权重 0。
- 注视：优先使用 HumanoidAvatar 的 look-at 桥接；没有 avatar 时对
  Hips/Spine/Chest/Neck/Head 做带角度限制的增量旋转，眼球角色可继续修正。
  `clampWeight` 按 Unity 语义在未钳制与钳制方向间插值。
- 地面查询接口放在 `hbn_scene`：

```cpp
struct AnimationGroundHit {
    bool hit = false;
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
};

class AnimationGroundQuery {
  public:
    virtual ~AnimationGroundQuery() = default;
    virtual bool raycast(Vec3 origin, Vec3 direction, float maxDistance,
                         std::uint32_t layerMask, PersistentId ignore,
                         AnimationGroundHit* hit) const = 0;
};
```

游戏/编辑器注入 Jolt 或 AABB 实现；`AnimatorSystem` 只持有指针，不依赖
`hbn_physics`。

交付：

- 上述组件、`AnimationRig` 角色解析与缓存、envelope metadata、Prefab/编辑器。
- 通用两骨 IK + 脚/手/注视求值；地面查询注入点。
- 单测：可达/不可达链、权重 0/1、地面命中/未命中、脚步高度限制、髋部偏移、
  look-at 角度钳制、IK 不改变根运动/事件、无 ground query 时回退。
- 可选视觉验收：斜坡站立/行走截图（需要渲染改动时再走 `-Mode render`）。

验收：

- 100 个带脚 IK 的角色在预算内；关闭 IK 时结果与 WP1 完全一致。
- 无 AnimancerCpp 构建返回明确错误，不崩溃。

当前进度（2026-12-01）：

- `hbn_animation` 新增 `solveTwoBoneIK()`：pose 空间连续 top->mid->low 链，
  目标不可达时钳制到最近可达点；`weight<=0` 为 no-op；非法链/姿态返回错误。
- 组件：`AnimationRig`/`AnimationBoneBinding`/`AnimationIKTarget`/
  `AnimationFootIK`/`AnimationHandIK`/`AnimationLookAtIK` 已加入
  `components.hpp`。
- `AnimatorSystem` 已接入手部/脚部两骨 IK：`World` 与实体目标、positionWeight、
  手/脚总权重、脚部 ground query 注入、无 query 时回退显式目标；统计新增
  `ikChains`/`ikFailures`。IK 在 layers 后、写回/morph 前执行，不修改 raw
  previous pose 或根运动。
- 脚部 v2：ground hit 的 `rotationWeight` 把脚部 +Y 对齐地面法线；显式目标使用
  `target.rotation`。`hipOffset` 正值为 Hips 下沉，按脚 IK 权重写入 pose，不影响
  owner/根运动。
- look-at v2：以 Head 局部 +Z 为 forward，按目标方向计算 yaw/pitch；`clampWeight`
  在原始方向与 `maxYawDegrees`/`maxPitchDegrees` 钳制方向间插值，
  `bodyWeight` 按 Hips/Spine/Chest/Neck 权重分摊躯干旋转，`headWeight` 修正头部
  残差，`eyesWeight` 用 `LeftEye`/`RightEye` 角色做最终眼球朝向。
- IK 诊断与预算：`AnimationIKIssue` 提供 ground query 缺失/未命中、目标缺失、
  非法姿态/旋转、求解失败、预算跳过的明确状态；`AnimatorStats` 增加 ground
  query/hit/miss、缺失 query、目标 miss 与预算跳过计数。
  `setIKChainBudget()` 按 update 限制已求解链数，0 为不限制。
- IK 持久化：scene metadata 升到 v3，`SceneAnimationIKRecord` 编码 rig/脚/手/
  look-at；SceneWriter/SceneLoader、`instantiateDeferred`、Prefab 子集与实例化、
  cell 目标重映射均已接线，v1/v2 metadata 仍可读。
- 编辑器：Inspector 可添加/删除 `AnimationRig`/`AnimationFootIK`/
  `AnimationHandIK`/`AnimationLookAtIK`，编辑 rig role:bone、target
  space/id/position/rotation/weight、脚/手权重与 look-at 限制；Apply 走 undo
  snapshot。
- 根运动回归：root-motion 用例增加带 hipOffset 的 IK 实体，确认
  `previousPose` 保存 IK 前 raw pose，owner 位移不会被 IK 污染。
- 单测：animation 组新增 2 条两骨链用例；animator 组新增手部 world/entity
  目标、脚部 ground/fallback/rotation/hipOffset、look-at clamp/body/eyes、IK
  budget 用例；scene 组扩展 IK metadata/Prefab/实例化往返；editor 组新增 IK
  Inspector 用例。当前 animation 6、animator 44、scene 39 条通过；editor IK
  Inspector 2 条通过。
- 预算实测：`hbn.animator.bench_ik_100` 使用 100 个 11 骨角色、每帧 200 条脚
  IK 链 + ground query；Release 参考 p10 1.20ms、median 1.36ms、p95 2.48ms，
  `ik-chains=200`、`ik-ground=200`、失败 0。`hbn.animator.bench_blend_1000`
  使用 1000 个 8 骨角色、Linear1D 双 Clip，每帧 2000 sample；参考 p10
  4.27ms、median 5.22ms、p95 8.30ms。
- 待完成：斜坡站立/行走截图视觉验收（可选，需渲染改动时再跑 `-Mode render`）。

### WP3 人形重定向（2-4 周，条件项；第一批已落地）

**推荐路线：离线烘焙。** 如果只是把 Unity Humanoid 或不同比例骨架的动画用到
目标角色，优先在导入/打包阶段把动画烘焙成目标骨架的 BoneLocal `.ab`：

```text
源 skeleton + 源 avatar + HumanoidClip/BoneLocalClip
  -> anim::sampleClip / retargetHumanoidLocalPose
  -> 目标 skeleton + 目标 avatar
  -> 目标 BoneLocal .ab + skeleton.json + manifest
```

- 使用离线 host tool（可链接 `anim_converter_core`，不进入运行时）：
  `AvatarLoader`/`AvatarBuilder` 读取 `.avatar.json`，`retargetHumanoidLocalPose`
  逐帧重定向，`encodeClip` 写 `.ab`。
- 运行时仍只播放 BoneLocal，不需要 avatar/retarget 代码，现有
  `AnimatorSystem`/渲染路径不变。

**已落地（`tools/anim_retarget`）：**

- 新 CLI `hbn_anim_retarget`，CMake 选项 `HBN_BUILD_ANIM_RETARGET`；链接
  `anim_converter_core`，不进入引擎运行时。
- 输入源 `.ab` 或 `.anim`、源/目标 skeleton 与 `.avatar.json`；输出目标骨架
  BoneLocal `.ab`。
- 采样点固定为 `0..length`，步数 `ceil(length * fps)`；保留 length/looping/
  event markers/property curves，`averageSpeed` 按 `targetHips/sourceHips` 缩放。
- `--human-scale` 覆盖自动比例；`--root-mode hips|mass-center`；`--fps` 默认 30。
- 默认写入后重新 decode 并按固定帧重采样，逐骨比较 translation/rotation/scale；
  任一样本超差即失败。
- `--skeleton-output` 输出目标骨架 JSON（version 1）；`--manifest` 输出版本化
  重定向清单，记录源/目标文件 hash、fps/humanScale/rootMode、样本/骨骼数与
  验证误差。清单只记录文件名与 FNV-1a hash，不写入绝对路径。
- `--validate <manifest>` 重新校验所有 hash、加载源/目标资产、decode 目标 `.ab`
  并按清单 settings 做固定帧逐骨对比，作为 `anim_validate` 的最小闭环。
- 自动测试 `hbn.anim_retarget.*` 5 条：1.35x 骨架、缺失目标手骨回退、非法 fps、
  文件 roundtrip + decode 验证 + sidecar 可加载 + manifest 校验/坏 hash 拒绝、
  CLI `--help`。文件 roundtrip 使用程序化 20 骨人形与临时 `.ab`，不提交生成物。

```powershell
.\build\render-smoke\tools\anim_retarget\Release\hbn_anim_retarget.exe `
  --source-clip walk.ab --source-skeleton source.skeleton.json `
  --source-avatar source.avatar.json --target-skeleton target.skeleton.json `
  --target-avatar target.avatar.json --output walk.target.ab `
  --skeleton-output walk.target.skeleton.json --manifest walk.target.retarget.json `
  --fps 30

.\build\render-smoke\tools\anim_retarget\Release\hbn_anim_retarget.exe `
  --validate walk.target.retarget.json
```

- 验收：
  - [x] 固定帧对拍源/目标姿态（`retarget file roundtrip verifies output`）。
  - [x] 1.35x 缩放骨架。
  - [x] 缺失骨回退。
  - [x] CLI/file 往返（文件 roundtrip + `--help`；实际 CLI 已手动跑通）。
  - [x] 目标 skeleton JSON 与 hash/report manifest 输出。
  - [x] `anim_validate` 最小闭环：`--validate` 校验 hash、decode 与固定帧对比；
    未调用 Animancer 原始 `anim_validate` 工具。
- 限制：manifest 尚未接入打包/资产数据库；目标 avatar 缺失的映射骨保持目标
  rest；源 `.ab` 若为 HumanoidMuscle，需要可用源 avatar；真实 UE/Unity 资产仍需
  先转 glTF 或提供 .anim + skeleton/avatar。

**可选运行时时路径**（只有动态换 Avatar、运行时加载 Unity Humanoid Clip 或
必须在运行时跨骨架混合时才做）：

- 新增 `HumanoidAvatar` 资产（版本、骨名映射、hipsHeight、preRot/postRot、
  limits、可选 axes）与 skeleton hash。
- `AnimationClip::makeSampler` 增加 avatar 参数；`ClipType::HumanoidMuscle`
  走 `anim::sampleClip(..., avatar, ...)`。
- 跨骨架：`makeRetargetSampler(sourceSkeleton, sourceAvatar, targetSkeleton,
  targetAvatar)`，逐帧 `retargetHumanoidLocalPose`。
- `Sampler` 缓存键从 `(entity, clip)` 扩展为 `(entity, clip, avatar/retarget key)`；
  avatar 或 skeleton 变更时失效。
- 运行时 avatar 解析放在 `hbn_scene`/`hbn_asset`（可用 Parcel JSON），
  `hbn_animation` 只接收 POD 描述并构建内部 `anim::HumanoidAvatar`，公共头不暴露
  glm。

不做的部分：Unity `RuntimeAnimatorController`、Unity Editor 资产、完整
`FullBodySolve` 逐行复刻。

### WP4 动画压缩与流式（3-5 周，后置；压缩第一批已落地）

**动画压缩**：

- 先测量：现有 `.ab` 的磁盘/内存大小、解码时间、1000 实例 residency。
- 不改 AnimancerCpp `.ab` 格式。新增引擎侧容器（暂名 `.abh`）：
  - header：magic/version、源 `.ab` hash、编码方式、chunk 表；
  - 编码：关键帧削减（误差阈值）、时间/平移/旋转/缩放量化、可选无损；
  - 运行时：worker 解码为 `.ab` 字节，再 `AnimationClip::decode`；解码失败回退
    到原始 `.ab` 或明确报错。
- 离线工具：`hbn_anim_compress` 或扩展现有打包工具；输出验证报告（按固定采样
  时间对比原 Clip 的 TRS/property 最大误差）。
- 验收：roundtrip、误差阈值、损坏 payload、版本/hash 不匹配、与原始 `.ab`
  采样对比。

**压缩第一批已落地（`tools/anim_compress`）：**

- 新 CLI `hbn_anim_compress`（`HBN_BUILD_ANIM_COMPRESS`，默认 ON），只处理
  BoneLocal `.ab`，不改 AnimancerCpp `.ab` 格式。
- `.abh` v1 header：magic/version、源 `.ab` 大小与 FNV-1a hash、payload 大小/
  hash、原始/削减 key 数、epsilon；payload 是削减关键帧后的 `.ab` 字节。
  `include/hbn/animation/abh_format.hpp` 是工具与运行时共享的 header 编解码。
- 可选 chunked payload（flag bit 0）：`u32 count` + `(u64 offset,u64 size)` 表，
  `--chunk-size` 控制块大小（默认 16384，0 关闭）；运行时先校验整包 hash，再
  校验/拼接 chunk 后 decode。
- 关键帧削减按候选 key 邻域 7 个采样点检查，保留保留 key 的原始切线；默认
  `--epsilon 0.001`，`--verify` 逐曲线检查最大分量误差。verify 超差时默认以
  0.9 倍 epsilon 自动重试（最多 4 次，`--no-adaptive-epsilon` 关闭），报告
  requested/effective epsilon 与实际 attempts；仍超差才拒绝写出。
- `--decompress` 还原削减后的 `.ab`；`--info` 输出 header/统计。`--no-verify`
  仅用于调试，不建议发布链使用。
- 运行时 `AnimationClip::decode` 自动识别 `HBAH` magic：校验版本/payload hash 后
  解码内嵌 `.ab`；坏 header/hash 返回明确错误。`AnimatorSystem` 的 RawFile 路径
  无需改调用即可读取 `.abh`。
- 测试：`hbn.anim_compress.*` 5 条覆盖削减/roundtrip、非法输入、坏 payload、
  adaptive epsilon、CLI；`hbn.animation.*` 5 条加入 `.abh`/chunked runtime decode
  与坏 hash 拒绝。
- 验收：
  - [x] roundtrip、误差阈值、坏 payload/hash、版本/非法 header。
  - [x] 运行时 `AnimationClip::decode` 自动读取 `.abh`。
  - [x] chunk 表与 chunked payload roundtrip。
  - [x] 运行时异步解码、流式 LRU 与每帧 decode 安装预算。
  - [x] verify 超差时自适应 epsilon（原始 Take001 默认成功）。
  - [ ] 时间/TRS 量化。
- 限制：尚无损坏 `.abh` 回退到原 `.ab` 的策略；`.abh` 当前只做关键帧削减和
  chunk 表，未做量化；运行时仍整包拼接 chunk，未按 chunk 单独流式读取。

**动画流式**：

- `AnimatorSystem` 现在按 GUID 加载 RawFile 后长期缓存；第一批 LRU 预算已接入：
  - `setClipCacheBudget(maxBytes, maxClips)`，0 表示不限制；预算按
    `AnimationClip::memoryBytes()` 估算 decoded residency。
  - 每次 update 先扫描所有 `AnimationPlayer.clips` 做引用 pinning，再记录当前帧
    命中；采样结束后只从空闲 Clip 中按 `lastUsedFrame` LRU 淘汰，被当前帧使用或
    player 引用的 Clip 不会被逐出。逐出会 bump `clipGeneration`，使
    sampler/morph/skeleton 缓存失效。
  - 统计新增 `residentClips`、`streamingBytes`、`evictedClips`、`decodeMs`；
    缺失/加载中继续使用 `missingClips/pendingClips`。
  - `AnimationClip::decodeAsync()` 提供 worker 解码；`AnimatorSystem::decodeClipAsync()`
    和 AssetService RawFile ready 路径都会把 bytes 放入 decode worker 队列，
    将 future 挂到 ClipRecord；`update()` 以非阻塞方式轮询并安装结果，完成时累加
    `decodeMs`。`setDecodeWorkerCount()` 可配置 worker 数（默认 1，变更会先 drain
    队列）；`setDecodeBudget()` 限制每次 update 安装的完成结果数（默认 0 不限制，
    超出的 ready future 留到后续帧），跳过量记入 `decodeBudgetSkipped`。跨系统
    外部引用计数尚未接入。
- 验收：第一批覆盖预算淘汰、当前帧驻留与逐出后缓存失效；异步加载/卸载、
  无主线程长卡顿、场景切换无泄漏、重复 GUID 去重仍待验收。

### WP5 动画 LOD（0.5-1 周）

**目标**：按相机距离降低更新频率，保持事件/根运动正确。

建议组件：

```cpp
struct AnimationLOD {
    bool enabled = true;
    float fullRateDistance = 20.0f;
    float halfRateDistance = 40.0f;
    float lowRateDistance = 80.0f;
    float cullDistance = 120.0f;
    std::uint8_t maxUpdateStride = 4;
};
```

实现要点：

- v1 只做时间节流：按 `(frame + entity 稳定相位) % stride` 错峰跳过采样，累计
  `dt`，下次更新时一次推进时间；事件按累计区间派发，根运动按累计区间提取，morph
  一次更新。
- 跳过帧保持上一次 joint 姿态；不改变骨骼数量/索引。
- IK 默认只在 full rate 执行；reduced/skipped 时停用或降低权重，避免脚部滞后。
- 统计 `lodFull/lodReduced/lodSkipped`；编辑器可显示当前 LOD 级别。
- 不用动画 LOD 替代渲染 LOD；渲染 LOD 仍由 `hbg::ecs` 组件驱动。

验收：

- 距离阈值/滞回、更新步长、事件不丢、根运动连续、morph 不残留、关闭 LOD 与
  当前行为逐帧一致。
- 1000 实例场景对比 `AnimatorSystem::update` 中位耗时。

当前进度（2026-12-03，第一批）：

- 已新增 `AnimationLOD`（默认 full 20 / half 40 / low 80 / cull 120、
  `maxUpdateStride=4`）和 `AnimatorSystem::setViewPosition()`/
  `clearViewPosition()`；未设置视点时保持全速率。
- 按 `(frame + entity 稳定相位) % stride` 错峰采样，避免大量远端角色在同一帧集中
  更新；跳过帧把 `dt` 累计到下次采样，事件、根运动、morph 使用累计 `dt` 一次推进；
  跳过帧不写 joint，保留上一帧姿态。
- 带 10% 滞回：进入低速率需越过阈值 1.1 倍，回到高速率需低于阈值 0.9 倍；
  超过 `cullDistance` 时停止采样并清空累计 `dt`，回到范围后可直接恢复。
- reduced/skipped 帧不执行 IK，避免脚部目标滞后；统计
  `lodFull/lodReduced/lodSkipped`；`AnimationLOD` 已接入 scene metadata v5、
  Prefab、deferred 与实例化。
- 单测覆盖 stride 4、实体相位错峰、跨跳过帧 root motion/morph、远端剔除与
  视点恢复、reduced 帧 IK 关闭、跨跳过帧 marker 事件，以及 metadata/Prefab/deferred
  往返与原生/C# Tools Inspector read/apply。`anim` 组 64 条通过（animation 6、
  animator 44、retarget 5、compress 5，含 4 条基准）。
- 1000x8 基准新增 `--lod-realistic`（45% 近距、30% 中距、20% 低距、5% 剔除）：
  关闭 LOD 时 wall-p10 0.60–0.64ms、median 0.75–0.99ms；固定 60 单位 LOD
  wall-p10 0.28–0.31ms、median 0.32–0.50ms；真实分布 wall-p10 0.55ms、
  median 0.83–1.08ms、p95 1.96–2.33ms。试验 15/30/70/120 可降到 median
  0.49–0.50ms，但 15–30 单位角色会提前降频；默认阈值保留 20/40/80/120、stride 4，
  基准支持 `--lod-full/--lod-half/--lod-low/--lod-cull/--lod-stride` 覆盖。
  该规模仍在 CTest 8ms 门限内。
- C# Tools 已新增 `Animation LOD` 面板（enabled、full/half/low/cull、stride、
  Apply AnimationLOD）；session 仍用上一帧 `CameraFrame.position` 注入视点。

### WP6 文档、性能与收尾（已完成第一轮）

- `docs/07` 已补资产表（Mesh/Material/Texture/SceneAsset/RawFile/
  AnimationClipAsset）、`--scene-asset` 和运行时转换；`docs/13` 已补正式人形路径、
  adaptive epsilon 与 64 条 anim 状态。
- `docs/17` 已补 64 条 anim 矩阵、adaptive epsilon、humanoid Parcel fixture、
  D3D11 screenshot/pixel 校验与 1000x8 LOD 性能记录；D-AN 决策已迁入 `docs/01`
  D057–D060。
- C# 组件生成物未改；`py -3 tools\gen_csharp.py --check` 保持通过。
- 未做项：时间/TRS 量化、`.abh` 损坏回退原 `.ab`、按 chunk 独立流式读取、
  Parcel `AnimationClipAsset` 的离线 `.ab` cook（运行时激活转换已接入）、动画图、
  C# 动画参数 API、动画 LOD 与渲染 LOD 共用距离策略、跨系统 Clip 引用计数。
- 回退开关：`HBN_BUILD_ANIM_COMPRESS=OFF` 跳过压缩工具；`--no-adaptive-epsilon`
  保持一次 epsilon 验证；不加载 SceneAsset 时 `AssetScene` 保留 fallback mesh；
  `hbn_render_smoke --scene=humanoid --humanoid-mesh` 仅作为开发期临时预览；
  `HBN_ENABLE_ANIMATION=OFF`/无 AnimancerCpp 时 `hbn_animation` stub 必须可构建。

## 6. 里程碑与建议顺序

| 里程碑 | 内容 | 估时 | 进入条件 |
|---|---|---|---|
| M-A 可玩角色 | WP0 + WP1（1D/2D）+ WP2（脚/注视） | 4-6 周 | 有第三人称角色/移动演示需求 |
| M-A+ 动画图 | WP1.5 | 2-3 周 | 状态机 + 混合树无法表达控制器需求 |
| M-B 多骨架资产 | WP3 离线烘焙 | 2-3 周 | 确实存在跨骨架/Unity Humanoid 动画 |
| M-C 规模与包体 | WP4 + WP5 | 3-6 周 | beta 稳定、需要更大场景/包体 |

WP1 的 1D/2D 混合、metadata/编辑器链路已落地；下一步按 M-A 验证 IK 脚/注视，
再决定是否进入动画图或资产烘焙。若当前演示只需 clip + 状态机，则全部后置。

## 7. 测试与命令

| 范围 | 测试 | 命令 |
|---|---|---|
| 动画库/Animator | 权重、混合、IK、LOD、事件/根运动 | `.\tools\run-tests.ps1 -Mode anim` |
| 场景/Prefab/序列化 | metadata、复制、`instantiateDeferred` | `.\tools\run-tests.ps1 -Mode data` 或 `-Mode full` |
| 编辑器 | Inspector、Undo/Redo、组件增删 | `.\tools\run-tests.ps1 -Mode editor` |
| 渲染证据 | IK/混合树截图（仅改渲染路径时） | `.\tools\run-tests.ps1 -Mode render` |
| 正式人形资产 | Parcel Mesh/Material/Texture/Scene + RawFile `.ab`/AnimationClipAsset、动画采样与 motion | `ctest -R "humanoid"`（fixture/pack/game/render/pixels/parcel） |
| 压缩误差 | adaptive epsilon、roundtrip、坏 payload/hash | `ctest -R "hbn.anim_compress"` |
| C# 生成物 | 若改组件 manifest | `py -3 tools\gen_csharp.py --check` |
| 性能 | 1000x8 + realistic LOD 基准 | `.\build\render-smoke\tests\perf\Release\hbn_animator_bench.exe --lod-realistic` |

要求：

- 每个工作包至少新增一个功能单测；性能优化必须有结果回归，不只跑 benchmark。
- 渲染改动按 AGENTS.md 提供 golden/截图证据；纯 pose 逻辑不强制 GPU smoke。
- 无 AnimancerCpp 的 `hbn_min`/stub 构建必须通过。

## 8. 风险

| 风险 | 影响 | 缓解 |
|---|---|---|
| IK 与根运动/物理角色冲突 | 脚部抖动、角色位移错误 | raw pose 与 IK pose 分离；IK 不改 owner/root motion；先关 IK 回归 |
| 混合树与状态机/序列语义冲突 | 行为不可预测 | v1 互斥并有明确错误；后续再设计状态内混合树 |
| Parcel schema 变更 | 旧场景/Prefab 不兼容 | 走 envelope metadata；版本化 section；legacy 解码 |
| 人形资产来源不确定 | WP3 可能白做 | 先确认是否真的跨骨架；默认离线烘焙 |
| 压缩误差/格式耦合 | 动画漂移、`.ab` 升级失效 | 源 hash + 版本；固定采样误差报告；保留原始 `.ab` 回退 |
| LOD 丢事件/根运动 | 脚步事件丢失、位移跳变 | 累计区间处理；事件/根运动单测；先只做时间节流 |
| 主线程耗时上升 | 超出 2.0ms 预算 | 默认关闭高成本特性；bench 对比；按 LOD/权重降级 |

## 9. 待确认

1. 目标资产来源：同骨架 Blender、跨骨架 Blender、还是 Unity Humanoid/Mixamo？
   这决定 WP3 是否进入范围。
2. 2D 已实现 Directional 角度插值 + Cartesian 距离权重；是否需要 3D/骨骼遮罩混合。
3. 是否需要 C# 动画参数入口（当前 C# 没有 AnimationPlayer API）。
4. 压缩目标：只减磁盘/包体，还是也要减运行时内存；可接受的姿态误差阈值。
5. 动画 LOD 的默认距离、是否跟渲染 LOD 共用距离，以及 skipped 帧的事件语义。
6. 是否需要真正的动画图（节点/子图），还是混合树 + 状态机已经足够。

## 10. 总验收清单

- [x] Animator ECS/热路径第一批：Clip 指针 generation 缓存、layer/event scratch
  复用、skeleton cache reserve；缓存失效单测通过，anim 组 35 个用例通过。
- [ ] 关闭所有新特性时，现有 22 个 animator 单测与 animated golden 完全一致。
- [x] 1D/2D 混合树核心：Linear1D、Directional/Cartesian 2D、相位同步、端点/
  未排序阈值、dominant 事件、冲突校验；layers、root motion、morph；8 条单测。
- [ ] 混合树性能数据。
- [x] IK 脚/手/注视有 pose 断言；无地面查询、无目标、不可达链均有明确回退。
- [x] 新组件在场景/Prefab/`instantiateDeferred`/编辑器存档中往返一致；IK
  metadata v3 已支持 scene/Prefab/deferred 与编辑器 Inspector；v1/v2/
  prefab-only 兼容。
- [ ] 无 AnimancerCpp 构建通过，新增接口返回明确错误。
- [ ] 压缩/流式有误差报告、损坏输入测试和主线程预算数据。
- [ ] LOD 不丢事件、不破坏根运动连续性。
- [ ] 文档更新：`docs/07`、`docs/13`、`docs/17` 与本文状态。
