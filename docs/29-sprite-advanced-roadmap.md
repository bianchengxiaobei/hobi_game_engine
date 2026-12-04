# 29 Sprite 深化路线图

本文规划 Sprite 深化：Atlas cook/UV、secondary texture 绑定、骨骼蒙皮动画、
Sprite Mask、独立 2D 物理与 PlanarLight。**S1/S2/S3/S4A/S4B/S5 已落地**
（`.spritesheet` v8、Parcel importer v6、SpriteAsset v6、RGBA8 page texture 与
page-pixel UV；secondary slot/`_AlphaTex` 与双后端 shader；bones/skin 控制网格与
CPU 蒙皮）；S4A Sprite Mask 已落地；S4B Box2D 2D 物理核心、编辑器面板和 C#
`Physics2D` API 已落地；S5 PlanarLight 已完成双后端与 Parcel/Scene/Prefab/Editor/
C#/打包链路。P4/P5 的作者数据、布局预览、简单/9-slice/tiled 渲染和双后端截图回归
继续作为基线。

## 1. 总顺序

建议按以下顺序推进，避免同时修改数据格式、Parcel cook 和两个渲染后端：

```
S1 Atlas texture + UV remap + Parcel cook
        |
S2 Secondary texture 内置 shader 绑定
        |
S3 Sprite bones + skin weights + animation
        |
S4A Sprite Mask stencil
S4B Independent 2D physics
        |
S5 PlanarLight 2D lighting
```

S4A/S4B 可在 S1 后并行；S3 依赖 S1 的 page rect/UV 语义，但权重格式可先独立设计。
S5 在 sprite 排序/layer/normal 语义上依赖 S2/S3/S4A，完整计划见
`docs/34-planar-light.md`。每个阶段独立提交 Parcel、Hobi 和渲染器仓库，不把跨仓库
改动混在一个提交里。

## 2. S1：Atlas 纹理生成、UV 重映射、Parcel cook（已落地）

### 2.1 目标

把现在的 authoring layout 变成可运行的 atlas：

- 生成一张或多张 atlas 纹理。
- 每个 SpriteAsset 引用正确的 page texture 和 page-pixel rect。
- 运行时 `SpriteView`/UV 自动使用 page rect，不再直接引用原始 sheet 纹理。
- 无 atlas 的 sheet 保持现有行为。

### 2.2 数据与 cook

当前 `.spritesheet` v6：

```json
"atlas": {
  "mode": "multi",
  "maxSize": 2048,
  "padding": 2
}
```

- `mode` 默认 `none`，避免既有 v5 sheet 自动改变运行时资产。
- v6 保存时显式写 `mode`；v5 的 atlas 块继续只作为作者布局。
- 规则保持现有 deterministic shelf packer：按高度/宽度/id 排序，多页，整数像素，
  padding 不参与 sprite rect；单 sprite 超过 `maxSize - 2 * padding` 时失败。
- Hobi 与 Parcel 各自保留一份无 UI 的 packer；同输入必须产生相同 page/rect。
- S1 已选择 page 宽度为 `maxSize`、高度为实际 shelf 内容高度；第一版 RGBA8
  未压缩，原 sheet 只保留为 metadata，不进运行时依赖。

`Parcel SpriteAsset` 已升 v4：

- `texture` 为运行时 texture GUID：`none` 时为原 sheet，否则为 atlas page。
- `rect` 为 page-pixel rect；`pivot`、`pixels_per_unit`、`border`、`outline`、
  `physics_shape` 保持原义。
- `source_texture` 保存原 sheet GUID，`source_rect` 保存原 sprite rect，
  `atlas_page` 保存 0-based page index；这三项是 metadata，不被
  `CollectReferences` 收集。
- 每个 page 生成一个独立 `TextureAsset`（RGBA8、透明 padding、完整 mip 链）。
- 依赖：SpriteAsset 依赖 page texture 和 secondary textures；原 sheet texture
  不作为运行时 Sprite 依赖。
- 多页时每个 Sprite 指向自己的 page，不能假设一个 sheet 只有一张纹理。

### 2.3 运行时与编辑器

- `RenderAssetRegistry` 从 SpriteAsset 的 page texture 注册 image；`SpriteView.rect`
  使用 page rect，`uvRect` 由 page 尺寸计算。
- `SpriteResolveSystem` 仍只生成普通 `hbg::render::Sprite`，不增加 runtime atlas
  pass；这是本阶段最重要的验收点。
- border/pivot 不因 atlas 改变；物理/骨骼使用 `source_rect` 和原始 PPU。
- Sprite Editor 的 Atlas 面板已增加 `mode`、Pack 预览；预览仍只显示 page 布局
  rect/padding，实际 page 纹理由 Parcel cook 生成。
- 编辑器与 Parcel 各自调用同规则 packer；同输入必须可重复得到相同 page/rect。

### 2.4 验收与测试

- Parcel 单测：单页/多页、page 像素、透明 padding、page rect 重映射、source
  metadata、`single` 溢出失败和 mode `none` fallback。
- Hobi scene 单测：`SpriteView.rect` 经 page 尺寸换算 UV；渲染几何代码未改，
  继续复用现有 ECS/HDRP sprite golden，不新增 atlas 专用 smoke。
- 运行时只加载 page texture；原 sheet texture 不作为 SpriteAsset 依赖。
- page 第一版 RGBA8 未压缩；显存/压缩与裁边后置。

## 3. S2：内置 sprite shader 的 secondary texture 绑定（已落地）

### 3.1 目标

让 `SpriteView::secondaryTextures` 不只存在于数据层，而能被内置 sprite pass
采样；自定义材质可继续扩展。

### 3.2 分两步

**S2a 数据/API 管道**

- `Sprite` 增加最多 8 个 secondary image index，按名称稳定排序并带
  `secondaryMask`；或引入 `SpriteMaterial` 索引。第一版建议直接扩展
  `hbg::render::Sprite`，避免先做完整材质系统。
- `RenderAssetRegistry` 将 secondary texture 注册为 scene images；
  `SpriteResolveSystem` 把 image index 写到每个 sprite。
- 缺失纹理/超上限只记录一次错误，不阻塞主 sprite。

**S2b 内置 shader 语义**

- ECS/HDRP sprite pass 绑定 8 个 sampler `s_secondary0..7`；`secondaryMask`
  通过 vertex attribute 传给 shader，不使用逐 draw uniform。
- 第一版只定义明确的内置语义：`_AlphaTex` 作为 alpha/不透明度 mask；
  `_NormalMap` 等保留给自定义 sprite material，不在 unlit pass 假实现光照。
- 名称到 slot 的映射由 asset registry 完成；shader 不解析字符串。
- 若需要任意 name/property，后续增加 `SpriteMaterialAsset`，而不是把 8 个路径
  硬编码进 shader。

### 3.3 验收

- 无 secondary 的 sprite 输出与当前 golden 完全一致。
- 带 `_AlphaTex` 的 sprite 在 ECS D3D11/Vulkan 与 HDRP D3D11 做截图回归。
- 缺失/非法名称错误可诊断；最多 8 个，`_MainTex` 仍保留，`_AlphaTex` 由 S2
  起允许作为唯一内置 alpha mask。
- 不改现有 `SpriteAsset` 主纹理路径；secondary 只增加 image bindings。

### 3.4 落地结果

- `_AlphaTex` 固定 slot 0，其他名称按 stable name sort 使用 slot 1-7；缺失或
  超限只告警一次并跳过，主 sprite 继续加载。
- ECS/HDRP sprite pass 已绑定 `s_secondary0..7`；mask 在 vertex attribute 中，
  不要求逐 sprite uniform。无 secondary 的 batch 仍合并。
- 普通 ECS D3D11/Vulkan 与 HDRP D3D11 golden 保持 0-diff；新增
  `hbn_render_sprite_alpha.png` 与 `hbn_hdrp_sprite_alpha_d3d11.png` 覆盖
  `_AlphaTex`。渲染器改动记录在 `patches/0006-sprite-secondary-textures.md`。

## 4. S3：Sprite 骨骼蒙皮与动画消费（已落地）

### 4.1 关键事实

当前 bones 只有层级/rest transform，没有顶点权重；只有骨骼不能变形 sprite。
因此 S3 的核心不是“把 bones 塞进 SpriteAsset”，而是定义 **可控权重**。

### 4.2 数据设计

建议 `.spritesheet` v7 增加 per-sprite `skin`：

```json
"skin": {
  "columns": 4,
  "rows": 4,
  "weights": [
    [{"bone": "root", "weight": 1.0}, {"bone": "spine", "weight": 0.0}],
    ...
  ]
}
```

- `weights` 是与 `(columns+1) * (rows+1)` 对应的控制网格；每点最多 4 个骨骼权重，
  归一化后总和为 1。
- 控制网格用于把 Simple/Sliced/Tiled 生成 quad 的顶点映射到权重；不要求用户为
  动态生成的每个顶点手工刷权重。
- 第一版建议 16x16 上限；编辑器提供自动权重（最近骨骼/双骨平滑）和权重笔刷
  后置。
- `bones` 的 rest pose 继续作为 bind pose；缺失 skin 时保持静态 sprite。

### 4.3 Cook 与运行时

- Parcel `SpriteAsset` v5 增加 bones + skin；保持 v1-v4 可读。
- `SpriteView` 暴露 bones、bone names、skin lattice、rest pose。
- 新增 `SpriteSkinSystem`（或扩展 `SpriteResolveSystem` 的可选阶段）：
  - 用现有 `hbn_animation` 的 Skeleton/Sampler 按 `AnimationPlayer` 采样骨骼；
  - 计算 bone bind/inverse-bind 和当前矩阵；
  - 对生成几何的控制点做线性混合蒙皮，再生成最终 quad；
  - 物理碰撞默认使用 rest `physicsShape`；启用 `SkinBinding` 时，
    `SpriteResolveSystem` 可用同一 CPU skin lattice 变形碰撞轮廓，使
    `MeshCollision` 跟随当前动画；无 skin/无匹配 joint 时回退 rest 轮廓。
- 先做 CPU 蒙皮；顶点数受 `kMaxSpriteGeometryQuads` 限制。GPU palette/skin 路径
  在性能数据证明需要后再加，避免同时改两个后端 shader。
- 骨骼动画复用现有 `AnimationPlayer`/`AnimationClip` 的 bone name 匹配；如果
  Sprite 动画需要独立时间线，再加 `SpriteAnimationPlayer`，不混用 SkinBinding。

### 4.4 编辑器与验收

- Sprite Editor 增加 Skin 面板：列/行、自动权重、权重热图/笔刷（笔刷可后置），
  与 Bones/Undo/Apply/Revert 一致。
- 单测：2 骨/4 骨弯曲、权重归一化、无 skin fallback、缺失 bone 错误。
- 动画用例：clip 改变骨骼后 quad 顶点位置变化，编辑器预览与 runtime 一致。
- ECS/HDRP golden：静态 atlas/sliced sprite 与骨骼弯曲 sprite 各一张。
- 性能：1000 个 8 骨 sprite 的 CPU 蒙皮预算单独测量；不足再评估 GPU。

### 4.5 落地结果

- `.spritesheet` v8、Parcel importer v6、`SpriteAsset` v6 和 schema 已加入
  per-sprite `bones` + `skin`；控制网格上限 16x16、每点最多 4 个归一化权重，
  旧 v6/v4 无 skin 时继续走静态 sprite。
- Hobi `SpriteView` 暴露 bones/skin；`SpriteResolveSystem` 用 asset rest pose
  作为 bind pose，按 `SkinBinding.joints` 的 `Name` 匹配 bone name/id，在 CPU
  上对生成 quad 做线性混合蒙皮；无匹配 joint 或无 skin 时保持静态路径。
- ECS/HDRP 的 `Sprite` 增加可选四角 world-space 顶点；无 skin 时仍走原
  world/pivot/size 路径，普通 golden 保持 0-diff。
- 新增 `hbn.render.sprite_skin_d3d11/vulkan` 与
  `hbn.render.hdrp_sprite_skin_d3d11`；单元测试覆盖 2 骨/4 骨、无 skin fallback
  和自动权重/JSON 往返。渲染器改动记录在
  `patches/0007-sprite-custom-vertices.md`。
- 权重热图和笔刷已接入 Sprite Editor（选择骨骼后按纹理像素半径绘制，走
  Undo/Apply）；1000 个 8 骨 sprite 的 CPU 蒙皮基准已补
  `hbn.sprite_skin.bench_1000`，动画 clip 驱动 joint 的专用 golden 仍受渲染器
  回归环境限制。当前仍以 16x16 控制网格和 CPU 路径落地。
- 动画碰撞已接：`buildSpriteSkinnedCollisionMesh` 用渲染同款 lattice 变形
  rest collision contour，保留索引/topology；`SpriteResolveSystem` 在
  `SkinBinding` 命中时写回 `MeshCollision`，`Physics2DWorld` 的 shape hash
  重建 fixture 时保留动态刚体速度。无 skin 或 joint 未命中继续使用 rest 形状。
  `flipX`/`flipY` 同时镜像 bind 位置与变形后的 lattice，保证蒙皮/碰撞与
  非蒙皮翻转一致。

## 5. S4：Sprite Mask 与独立 2D 物理

### 5.1 S4A Sprite Mask

数据/接口：

- `SpriteMask` 组件：sprite GUID、alpha cutoff、front/back range、enabled。
- `SpriteRenderer` 增加 `maskInteraction`：None / VisibleInside / VisibleOutside。
- `RenderScene::Sprite` 增加 mask 模式/深度/cutoff；渲染器增加 stencil mask pass，
  在 sprite pass 前写 stencil，再按 interaction 测试；最多嵌套层数先定 4。
- Mask source 不直接显示；mask 本身可以复用 sprite 的 texture/UV。
- Editor Inspector、SceneWriter/Loader/Prefab/C# 映射和 golden 是完成条件。
- ECS/HDRP 都需要；如果渲染器 API 需要 patch，按仓库单独提交。

### 5.1.1 S4A 落地结果

- `SpriteMask` 组件与 `SpriteRenderer.maskInteraction` 已接入 SceneWriter/
  Loader/Prefab/Editor/C# 生成组件；Parcel `SpriteRendererComponent` 扩展 v2、新增
  `SpriteMaskComponent`（type 28），旧 sprite renderer payload 默认 None。
- 匹配规则：同一 sorting layer，sprite order 在 `mask.order - backRange ..
  mask.order + frontRange` 内；最多 4 个 active mask，按 sorting key 稳定排序。
  Mask entity 同时有 SpriteRenderer 时复用其尺寸/flip/drawMode/sorting。
- 渲染：Sprite pass 在存在 mask source 时清空 stencil；source alpha clip 通过后
  `INCRSAT`，普通 sprite 用 LEQUAL/GREATER 测试累计深度。多个匹配 mask 为交集；
  mask source 不显示。无 mask 的 scene 保持只读 depth/stencil 与 0-diff。
- 新增 `hbn.render.sprite_mask_d3d11/vulkan` 与
  `hbn.render.hdrp_sprite_mask_d3d11`；renderer 改动见
  `patches/0008-sprite-mask-stencil.md`。
- mask source 与普通 sprite 共用 CPU skin 四角顶点/bounds；未做：软粒子 depth、
  自定义 mask material、超过 4 层；
  S4B 独立 2D 物理见下节。

### 5.2 S4B 独立 2D 物理

#### 5.2.1 S4B 核心落地结果

- 依赖与模块：vcpkg Box2D 3.1.1（MIT），`HBN_ENABLE_PHYSICS2D` 默认 ON，
  `hbn_physics2d` 私有链接；关闭时不进入 `hbn_full`，保留 Jolt planar 兼容路径。
- 组件：`RigidBody2D`（Static/Kinematic/Dynamic、mass/gravity/damping/
  fixedRotation/enabled）、`Collider2D`（Box/Circle/Capsule/Polygon/Edge/Sprite、
  offset/points/trigger/friction/restitution/layer/mask/oneWay）、`Joint2D`
  （Distance/Revolute/Prismatic/Weld、limits/motor/spring）。
- 数据：Parcel 类型 29/30/31；Scene/Prefab 往返和 `connected` 重映射已完成；
  `Collider2DComponent.points` 上限 256。
- Sprite 形状：`Collider2DShape::Sprite`（或只有 RigidBody2D 的 SpriteRenderer）
  复用 `SpriteResolveSystem` 的 `MeshCollision` 烘焙；每个三角形生成 Box2D
  polygon fixture，缺失时回退 rect；PPU/pivot/flip 与渲染一致。
- 运行时：`Physics2DWorld` 固定步长、body hash 重建、Dynamic Transform 写回、
  平面 mesh 相邻三角形合并为凸多边形 fixture（最多 8 顶点）、Polygon
  collider 支持凹形/超过 8 点的耳切与凸块合并、
  层掩码、运行时层碰撞矩阵、运行时车辆装配、sensor begin 事件、raycast、
  Distance/Revolute/Prismatic/Weld。
- 测试：Parcel codec；Hobi 动态落地、polygon、layer mask、sensor、joint、
  baked sprite mesh；scene/prefab 往返；C# `Physics2D` host callback、runtime
  joint 和 2D 组件桥单测；game headless 与 editor PIE 初始化/退出。
- 编辑器：`RigidBody2D`/`Collider2D`/`Joint2D`/`WheeledVehicle2D` Inspector 读写、
  增删和 ImGui
  字段已接入，Undo/Apply 走现有快照路径。
- C#：`Physics2D.Raycast`、`AddForce`/`AddImpulse`/`SetLinearVelocity`、
  `TryGetLinearVelocity`、层碰撞矩阵、车辆装配、runtime joint（含 Wheel）、
  `ContactCount`/`TryGetContact`；
  `RigidBody2D`/`Collider2D`/`Joint2D`/`WheeledVehicle2D` 组件通过
  `Entity.Get/TryGet/Set/Has` 读写，`Collider2D` polygon 使用固定 256 点 bridge，
  `WheeledVehicle2D` 使用固定 32 wheel bridge；持续接触和
  `OnCollision*/OnTrigger*` 2D 回调（含 `NormalImpulse`）；`Character2D` capsule mover 和运动平台
  携带已接；game 与 editor PIE 已接线。

S4B 的自动 alpha 轮廓提取、多轮廓安装和更紧凑的离线凸分解已落地；运行时/场景/编辑器车辆
装配、C# 车辆组件桥、车辆/关节完整视口调试、单向平台和层碰撞矩阵已支持。实现
说明见 `docs/31-physics2d.md`。

## 5.3 S5：PlanarLight 2D 光照（已落地）

- 数据：`PlanarLight`/`PlanarShadowCaster`/`PlanarLightSettings` 组件，
  `SpriteRenderer.lit`/`normalMapStrength`，Parcel type 33/34/35 与
  SpriteRenderer extension v3。
- 渲染：Point/Freeform/Sprite/Global、4 blend style、Sprite/Point cookie、
  `_NormalMap`、投影/self/软阴影、体积光/体积阴影；先按排序后的 lit sprite 计算
  lighting run，再执行 normal/shadow/light/style/sprite-lit/volume pass。
- 运行时/作者链路：`SpriteResolveSystem` 填 lit/normal，`PlanarLightResolveSystem`
  使用 entt + PersistentId 几何缓存；Scene/Prefab/WorldBake、Editor Inspector/gizmo、
  C# 组件桥和 Parcel 打包依赖均已接入。
- GPU：ECS D3D11/Vulkan 与 HDRP D3D11 的 planar light/styles/layers/cookie/normal/
  shadow/volume/coexist golden 通过。完整字段、limits、任务与性能目标见
  `docs/34-planar-light.md`；双 fork 改动记录在 `patches/0010-planar-light.md`。
- 首版限制：shape path 256 点、target sorting layers 16、每 run 64 run/8 shadow
  light；Skinned shadow caster 使用 rest pose；无 2D 光场景保持原 unlit golden。

## 6. 跨仓库边界

| 改动 | Parcel | Hobi | ecs-graphics | hdrp-bgfx |
|---|---|---|---|---|
| Atlas cook/UV | importer/Asset v4/schema | View/Registry/Editor | 无（仍用 Sprite） | 无 |
| Secondary | 保留 GUID/名称 | Sprite image binding | Sprite struct/pass/shader | 对应 pass/shader |
| Skin | Asset v5/bones/skin | Skin system/editor/animation | 可选四角自定义顶点（无 shader 改动） | 可选四角自定义顶点（无 shader 改动） |
| Mask | SpriteRenderer extension v2 + SpriteMaskComponent type 28 | 组件/场景/Prefab/Editor/C# | stencil pass | stencil pass |
| 2D physics | RigidBody2D/Collider2D/Joint2D 组件（type 29/30/31） | 新模块/场景/Prefab/Editor | 无 | 无 |
| PlanarLight | type 33/34/35；SpriteRenderer extension v3；cookie/normal 引用收集 | 组件/缓存/Scene/Prefab/Editor/C# | Planar run/pass/shader | 对应 planar run/pass/shader |

每个阶段先合 Parcel 数据格式和测试，再合 Hobi consumer，最后合渲染器 patch；
提交只包含本阶段文件。

## 7. 决策项

实现前需要确认：

1. ~~Atlas 是否默认关闭；page 高度固定还是裁剪。~~ 已由 D039 决定：默认关闭；宽度 `maxSize`、高度实际 shelf 内容。
2. ~~secondary 第一版只支持 `_AlphaTex` 内置语义，还是做通用 `SpriteMaterialAsset`。~~
   已按本路线选择 `_AlphaTex` 内置语义；其他名称保留给后续 material。
3. ~~骨骼权重采用控制网格还是逐顶点；是否提供自动权重。~~ 已由 D041
   决定：16x16 控制网格、每点最多 4 骨、编辑器自动权重，CPU 蒙皮。
4. ~~2D 物理采用 Box2D 3.x，还是继续扩展 Jolt planar。~~ 已由 D045 决定：Box2D 3.1.1 独立可选模块。
5. ~~Mask 最大嵌套层数与 stencil bit 分配。~~ 已由 D044 决定：最多 4 层，sprite pass 清 stencil 后用 INCRSAT 计数。

## 8. 测试策略

- 每阶段只跑相关组：Parcel sprite/importer、Hobi sprite/editor、ECS sprite
  golden、HDRP sprite golden；不跑全部 render/vfx/ui smoke。
- 每个渲染改动至少 D3D11/Vulkan ECS 与 HDRP D3D11 截图（如适用）。
- 像素/几何失败保留实际图、diff 和参数；cook 输出记录 hash 以便复现。
- 新增数据格式必须覆盖旧版本读取和缺失字段默认值。

## 9. 文档交付清单

每个阶段先定稿接口/数据文档，再实现；实现后回填实际 API、限制和测试计数。
不要让文档只写规划状态。

### S1 Atlas

- `docs/26-sprite-pipeline.md`：v6 `atlas.mode`、page/UV 语义、atlas 开关和限制。
- `docs/06-assets-and-scene.md`：Parcel importer v4、page TextureAsset、依赖收缩。
- `docs/10-editor.md`：Atlas 面板 Pack/预览和保存行为。
- `docs/17-testing-and-perf.md`：atlas cook 单测、UV 单测；S1 不改渲染器，不新增专用 golden。
- Parcel `docs/04-import-pack.md` + `schemas/parcel.spritesheet.schema.json`：
  v6 字段、SpriteAsset v4、page asset 地址。
- 已追加 ADR D039，记录 page 尺寸/格式/依赖/整数 rect 决策。

### S2 Secondary textures

- `docs/05-rendering.md`：`Sprite` secondary image 接口、shader slot 语义、
  ECS/HDRP pass 行为。
- `docs/26-sprite-pipeline.md`：`_AlphaTex` 内置语义、8 槽上限、缺失纹理降级。
- `docs/17-testing-and-perf.md`：alpha mask golden、0/越界/缺失测试。
- `patches/`：若修改 ecs-graphics/hdrp-bgfx 的 sprite struct/pass/shader，新增
  对应 patch 文档。
- Parcel schema 仅在需要新增 secondary 元数据时更新；GUID/name 现有格式不变。

### S3 Sprite skin

- `docs/26-sprite-pipeline.md`：v7 `skin` 控制网格、权重规则、无 skin fallback。
- `docs/07-animation-camera-timeline.md`：Sprite skin 与 Animator/AnimationPlayer
  的边界、bone name 匹配、性能预算。
- `docs/24-animation-advanced.md`：若复用/扩展其 skin IK/混合能力，补交叉引用。
- `docs/10-editor.md`：Skin 面板、自动权重、Undo/Apply/Revert。
- `docs/17-testing-and-perf.md`：2/4 骨变形、动画 golden、1000 实例预算。
- Parcel schema：SpriteAsset v5 bones/skin 字段和旧版本 fallback。
- 已追加 ADR D041，记录控制网格、4 影响上限与 CPU 蒙皮决策。

### S4A Sprite Mask

- `docs/05-rendering.md`：stencil mask pass、interaction、嵌套上限（已落地）。
- `docs/10-editor.md`：`SpriteMask` 与 `maskInteraction` Inspector（已落地）。
- `docs/26-sprite-pipeline.md`：Mask 数据/cook/运行时行为（已落地）。
- `docs/17-testing-and-perf.md`：Inside/Outside/嵌套和双后端 golden（已落地）。
- `patches/`：两个渲染器的 stencil pass/struct 改动分别记录。

### S4B 独立 2D 物理

- 已新建 `docs/31-physics2d.md`：Box2D 版本、组件、shape、joint、查询、层掩码、
  与 Jolt planar fallback 的边界（`docs/30` 已被 Mod 沙箱占用）。
- `docs/04-ecs-world.md`：`RigidBody2D`/`Collider2D`/`Joint2D` 系统表与组件。
- `docs/11-platform-build-deps.md` + `vcpkg.json`/`deps.lock.json`：Box2D 依赖、
  许可证、模块开关和裁剪矩阵。
- `docs/13-roadmap.md` + `docs/16-post-beta-backlog.md`：里程碑和砍线。
- `docs/17-testing-and-perf.md`：动态落地、Polygon、层掩码、sensor、关节测试。
- `docs/21-script-api.md`：C# `Physics2D` API（已接入）。
- 若确定采用 Box2D 独立模块，追加 ADR（建议 D045）。

### 跨阶段

- 每个阶段完成时更新 `docs/29` 的状态/实际版本号，并同步 README 文档索引。
- 所有新增/修改的 Parcel schema、Hobi 数据格式、渲染器 patch 必须在同一阶段
  文档中给出迁移/兼容说明。
- 测试计数只在测试稳定后回填，避免并行开发期间写入过期数字。
