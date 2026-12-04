# 26 Sprite 资产管线

本文说明 `.spritesheet` 源格式、Sprite Editor 操作、运行时 draw mode 与当前限制。
实现细节和验收背景见 `docs/06-assets-and-scene.md`、`docs/10-editor.md` 与
`docs/17-testing-and-perf.md`。

## 1. 管线概览

```
.spritesheet JSON + 纹理源
        |
        | Parcel SpriteSheetImporter
        v
每个 entry 一个 SpriteAsset（地址 source#id）
  + atlas.mode != none 时生成 page TextureAsset
        |
        | RenderAssetRegistry::addSpriteAsync
        v
SpriteView + SpriteRenderer
        |
        | SpriteResolveSystem + buildSpriteGeometry
        v
RenderScene::sprites -> ECS / HDRP Sprite pass
```

- 编辑器在 `hobi_editor` 中打开源纹理或 `.spritesheet`，修改后写回源 JSON；
  Parcel 再 cook 为运行时资产。
- `.spritesheet` v8 `bones` + `skin` + `physicsShapes` 由 Parcel importer v6
  cook 为 SpriteAsset v6；v6 `atlas.mode` 仍由同一 importer 消费：`none` 保持原 sheet，
  `single`/`multi` 生成 page `TextureAsset` 并把 SpriteAsset 的
  `texture`/`rect` 改为 page 纹理和 page rect。
- 运行时仍逐个加载 `SpriteAsset`，同一 sheet 的子 Sprite 可独立挂到
  `SpriteRenderer`；`source_texture`/`source_rect` 只用于调试和后续骨骼/物理。

## 2. `.spritesheet` v8

### 2.1 示例

```json
{
  "version": 8,
  "texture": "hero.png",
  "pixelsPerUnit": 100,
  "atlas": {"mode": "multi", "maxSize": 2048, "padding": 2},
  "secondaryTextures": [
    {"name": "_NormalMap", "texture": "hero_n.png"}
  ],
  "sprites": [
    {
      "id": "frame_a",
      "name": "A",
      "rect": [0, 0, 32, 32],
      "pivot": [0.5, 0.5],
      "alignment": "custom",
      "border": [4, 4, 4, 4],
      "outline": [[0.1, 0.1], [0.9, 0.1], [0.9, 0.9], [0.1, 0.9]],
      "physicsShape": [[0.1, 0.1], [0.9, 0.1], [0.9, 0.9], [0.1, 0.9]],
      "physicsShapes": [
        [[0.1, 0.1], [0.45, 0.1], [0.45, 0.45]],
        [[0.55, 0.55], [0.9, 0.55], [0.9, 0.9]]
      ],
      "bones": [
        {"id": "root", "name": "Root", "position": [16, 16], "rotation": -90, "length": 12},
        {"id": "tip", "name": "Tip", "parent": "root", "position": [12, 0], "rotation": 20, "length": 8}
      ],
      "skin": {
        "columns": 1,
        "rows": 1,
        "weights": [
          [{"bone": "root", "weight": 1}],
          [{"bone": "tip", "weight": 1}],
          [{"bone": "root", "weight": 1}],
          [{"bone": "tip", "weight": 1}]
        ]
      }
    }
  ]
}
```

### 2.2 顶层字段

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `version` | integer | 1（无字段时） | 1-8；保存总是写 8 |
| `texture` | string | 必填 | 项目内纹理路径，必须是非空字符串 |
| `pixelsPerUnit` | number | 100 | 必须大于 0 |
| `atlas` | object | `{mode: "none", maxSize: 2048, padding: 2}` | 见下表 |

| `secondaryTextures` | array | 空 | 最多 8 项，name 在 sheet 内唯一 |
| `sprites` | array | 必填 | 每个元素一个 Sprite，id/name 在 sheet 内唯一 |

`atlas`：

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `mode` | string | `none` | `none`/`single`/`multi`；v5 无该字段按 `none` |
| `maxSize` | integer | 2048 | 16-16384，页宽/高上限 |
| `padding` | integer | 2 | 0-64，且 `padding * 2 < maxSize` |

`mode=none` 不做 atlas cook；`single` 要求全部 sprite 落在一页，溢出时报错；
`multi` 生成多页。无论 mode 为何，编辑器 Pack 仍会生成 authoring 分页预览。

`secondaryTextures[]`：

| 字段 | 类型 | 约束 |
|---|---|---|
| `name` | string | 1-128 字符；不能是 `_MainTex`；`_AlphaTex` 为内置 alpha mask；同一 sheet 唯一 |
| `texture` | string | 非空项目内纹理路径 |

### 2.3 Sprite entry

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `id` | string | 必填 | 1-128 字符，仅字母/数字/`.`/`_`/`-`；稳定子资产 id |
| `name` | string | 同 `id` | 非空，sheet 内唯一 |
| `rect` | `[x,y,w,h]` | 必填 | 左上原点、像素单位；`w/h > 0`，必须落在纹理内 |
| `pivot` | `[x,y]` | `[0.5,0.5]` | 0-1，原点左下；仅 `alignment=custom` 时使用 |
| `alignment` | string/int | `custom` | `center`、`top-left` 等，或 0-9；非 custom 时覆盖 pivot |
| `border` | `[l,b,r,t]` | `[0,0,0,0]` | 像素；非负，左右/上下之和不超过 rect |
| `outline` | `[[x,y],...]` | 空 | 归一化 sprite-local 点，`[0,1]`，左上原点；最多 4096 点 |
| `physicsShape` | `[[x,y],...]` | 空 | 同上；为空时平面碰撞回退到整张 rect |
| `physicsShapes` | `[[[x,y],...],...]` | 空 | 最多 64 条断开轮廓；存在时覆盖 `physicsShape`，每条至少 3 点 |
| `bones` | array | 空 | 最多 256 根；见下节；rest pose 同时作为 skin bind pose |
| `skin` | object | 空 | CPU 控制网格；见 2.5；无 skin 保持静态 |

`bones[]`：

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `id` | string | 必填 | 与 sprite id 相同的字符集；同一 sprite 内唯一 |
| `name` | string | 同 `id` | 1-128 字符；同一 sprite 内唯一 |
| `parent` | string | 空 | 父骨骼 id；空表示根；不能自引用或成环 |
| `position` | `[x,y]` | `[0,0]` | sprite 像素；根相对 rect 左上角，子相对父 head |
| `rotation` | number | 0 | 相对父骨骼的顺时针角度，单位度 |
| `length` | number | 1 | sprite 像素，必须大于 0 |

### 2.4 坐标约定

- `rect`、`border`、骨骼 `position/length` 使用 sprite 像素；rect 原点为纹理
  左上角。
- `pivot` 使用 `[0,1]`，原点左下，与 Parcel `SpriteAsset` 一致。
- `outline`/`physicsShape` 使用 `[0,1]`、左上原点、x 向右、y 向下；轮廓自动
  从末点连回首点。
- `border` 顺序是 `left, bottom, right, top`。Sliced/Tiled 的左右边按左边、
  右边处理，上下边按 bottom/top 处理。
- 骨骼 rotation 的顺时针方向在左上原点、y 向下的 sprite 空间求解；子骨骼
  head 随父骨骼旋转。
- Skin 控制点同样使用左上原点、行主序；渲染 target 的 pivot/y 翻转不改变源
  权重顺序，CPU 蒙皮时再按 flipX/flipY 采样。

### 2.5 Skin 控制网格

```json
"skin": {
  "columns": 1,
  "rows": 1,
  "weights": [
    [{"bone": "root", "weight": 1.0}],
    [{"bone": "root", "weight": 0.75}, {"bone": "tip", "weight": 0.25}],
    [{"bone": "root", "weight": 1.0}],
    [{"bone": "tip", "weight": 1.0}]
  ]
}
```

- `columns`/`rows` 为 1-16 个 cell；`weights` 必须恰好有
  `(columns+1)*(rows+1)` 项，按 top-left 行主序排列。
- 每个控制点 1-4 个 `{bone, weight}`，`bone` 必须是本 sprite 的骨骼 id，
  `weight > 0` 且总和在 1e-4 内为 1；Parcel/Hobi 加载都会校验。
- 控制点覆盖完整 sprite target rect；运行时把 Simple/Sliced/Tiled 生成的每个
  quad 顶点映射到网格并做双线性采样。
- 无 skin、无匹配 joint 或权重无效时保持静态 quad；物理碰撞仍使用 rest
  `physicsShape`，不做动画后碰撞。

### 2.6 版本兼容

| 版本 | 新增 |
|---|---|
| v1（无 `version`） | 基础 sheet/rect/pivot/border |
| v2 | `outline`、`physicsShape` |
| v3 | 文档级 `secondaryTextures` |
| v4 | per-sprite `bones` |
| v5 | `atlas` 设置（仅 authoring） |
| v6 | `atlas.mode`，Parcel 开始 cook atlas page |
| v7 | per-sprite `bones` + `skin`，Parcel cook CPU 蒙皮数据 |
| v8 | per-sprite `physicsShapes` 多碰撞轮廓，Parcel cook 到 SpriteAsset v6 |

读取 v1-v8；保存总是 v8；未知字段被忽略。v5 没有 `mode` 时按 `none`，保持旧
行为。Parcel `SpriteAsset` serializer 为 v6，继续可读 v1-v5 payload；v4 追加
`source_texture`、`source_rect` 和 `atlas_page`，v5 追加 `bones` + `skin`，
v6 追加 `physics_shapes`。无 v5/v6 字段时使用静态 sprite/旧单轮廓。atlas cook 后的 `texture` 是
page texture，`rect` 是 page-pixel rect；原 sheet 坐标保存在 `source_rect`，
且不作为运行时依赖收集。

### 2.7 Secondary runtime 绑定

- `RenderAssetRegistry` 把有效 secondary texture 注册为 scene image；缺失/加载
  失败/超过 8 个只告警一次并跳过，不阻塞主 sprite。
- `_AlphaTex` 固定 slot 0，内置 sprite shader 在 alpha clip 前把其 R 通道乘到
  主纹理 alpha。其他名称按名称稳定排序，使用 slot 1-7；内置 unlit pass 不解释
  这些名称，留给后续自定义 sprite material。
- ECS/HDRP sprite pass 绑定 `s_secondary0..7`，`hbg::render::Sprite` 携带
  `secondaryImageIndices[8]` 与 `secondaryMask`；无 secondary 的 sprite 走原
  路径，输出与旧 golden 一致。

### 2.8 Planar lit sprite

- `SpriteRenderer` 增加 `lit`（默认 true）与 `normalMapStrength`（默认 1.0）；
  Parcel `SpriteRendererComponent` extension v3 追加这两个字段，继续读 v1/v2。
- `SpriteResolveSystem` 写 `Sprite.lit/lightLayerMask/normalMapStrength`，按名称
  精确匹配 `_NormalMap` secondary 并填 `normalImageIndex`；`_normalMap` 大小写不匹配
  或失效 secondary 保持 `-1`。sprite mask source 固定 `lit=false`。
- 渲染器只在存在命中 2D 光与 lit sprite 时创建 planar normal/style/shadow texture；
  `_NormalMap` 参与 normal pass，`_AlphaTex` 仍只做 alpha/mask 通道。无 2D 光时
  继续走原 unlit sprite pass，旧 golden 0-diff。
- PlanarLight 数据、run/排序/layer 规则和双后端 golden 见
  `docs/34-planar-light.md`；normal 资产收集由 Parcel sprite serializer 负责。

## 3. Sprite Editor 操作

### 3.1 打开

- `hobi_editor --source-root=<project>` 后，在 Assets 面板双击或右键
  `TextureAsset`/`.spritesheet`，选择 Open Sprite Editor。
- 直接启动：`--sprite-editor-sheet=<path>` 打开指定 sheet；
  `--sprite-editor-demo` 打开 4x4 演示；
  `--sprite-editor-screenshot=<path>` 在启动后写一帧界面截图，供 smoke 使用。
- 纹理源会在 `--source-root` 下解析；sheet 保存路径显示在工具栏输入框。

### 3.2 画布

- 鼠标滚轮以光标为中心缩放；按住中键拖拽平移；Fit 适配窗口；1:1 复位。
- Grid 开关显示纹理网格；选中 Sprite 显示黄色矩形、pivot 和 border 预览线。
- 工具下拉：Select、Create rect、Outline polygon、Physics polygon、Bone。
- Select：点选 Sprite；拖拽移动；拖拽 8 个 handle 调整 rect；拖拽 pivot 标记
  改 pivot。
- Create rect：在画布拖出矩形生成新 Sprite。
- Outline/Physics：左键点空白处添加归一化顶点，拖拽顶点移动，右键顶点删除；
  面板可 Clear、Delete last、`Use rect`（Physics 生成整张 rect 多边形）。
- Bone：左键空白处添加骨骼，拖拽 head 移动；右键骨骼删除。Bones 面板可
  Add bone/Add root，编辑 name/parent/position/rotation/length。

### 3.3 属性与保存

- Properties 编辑 Name、Rect、Pivot、Alignment、Border L/B/R/T。
- Grid slicing 支持 By Cell Size / By Cell Count、spacing、offset、name prefix；
  切片替换现有条目并生成唯一 id/name。
- Secondary Textures 面板最多 8 项，可添加/删除 name + texture path。
- Bones 面板维护子骨骼层级；Skin 面板设置 columns/rows、Auto weight/Clear，
  列出控制点与影响数。Atlas 面板设置 mode/maxSize/padding、Pack，并显示分页
  rect 预览；`mode` 只影响 Parcel cook，不影响编辑器布局预览。
- Apply 固化当前编辑，Revert 回到最近应用/打开状态，Undo/Redo 覆盖编辑历史，
  Save 写 `.spritesheet` v8。
- 切片、轮廓、骨骼、skin、Atlas 等操作均作为 Undo 步骤；失败通过状态栏/错误
  文本显示。

## 4. 运行时 draw mode

`SpriteRenderer` 字段：

- `size`：目标尺寸（world 单位）；x/y 为 0 时使用源尺寸
  `rect.wh / pixelsPerUnit`。
- `drawMode`：`Simple`、`Sliced`、`Tiled`。
- `tileMode`：`Continuous`、`Adaptive`，仅 Tiled 使用。
- `sortPoint`：`Center` / `Pivot`；通过 `customSortPosition` 和
  `sortPosition` 传给 ECS/HDRP Sprite pass。
- `flipX`/`flipY` 会交换对应 border 并翻转 UV。
- `color`、`alphaClip`/`alphaCutoff`、sorting layer/order、renderer priority、
  light layer mask、阴影开关沿用 SpriteRenderer 语义。
- `maskInteraction`：`None`、`VisibleInside`、`VisibleOutside`。只有 scene 中存在
  匹配排序范围的 `SpriteMask` 时才写 stencil test；无匹配 mask 时按普通 sprite 渲染。

各模式：

| 模式 | 几何 | 说明 |
|---|---|---|
| Simple | 1 个 quad | 不使用 border，按 size/pivot 拉伸整张 rect |
| Sliced | 最多 9 个 quad | border 按源像素/PPU 换算为目标 border，并 clamp 到目标尺寸；角保持源尺寸比例，边/中心拉伸 |
| Tiled Continuous | 边/中心重复 | 按源块尺寸重复，最后一块裁切；角不重复 |
| Tiled Adaptive | 边/中心重复 | 按目标区域均分为 ceil 数量的等宽/等高块，再重复源块 |

限制：单次几何最多 4096 个 quad，超出后截断；源 rect 的 width/height 必须大于 0。
Sliced/Tiled 使用 `border`，但 border 全 0 时退化为一个 quad。

## 4.1 Sprite Mask

- `SpriteMask` 实体不直接显示。组件字段：`sprite`（为空时回退到同实体
  `SpriteRenderer.sprite`）、`alphaCutoff`、`frontRange`、`backRange`、`enabled`。
- 若同实体有 `SpriteRenderer`，mask source 复用其 size/flip/drawMode 和
  sorting layer/order；否则按资产的源尺寸、Simple、layer/order 0 生成。mask
  source 与普通 sprite 共用 CPU skin 结果，使用蒙皮后的四角 world 顶点和 bounds。
- 匹配规则：sprite 与 mask 同 sorting layer，且 sprite order 位于
  `[mask.order - backRange, mask.order + frontRange]`。最多 4 个 active mask，
  按 sorting key 稳定排序后截断。
- 渲染：mask source 的 alpha clip 通过后把 sprite-pass stencil 加一；sprite 的
  Inside 要求累计覆盖数不少于匹配数，Outside 要求少于匹配数。多个匹配 mask
  按交集处理；最多 4 层。无 mask source 的 scene 不改变只读 depth/stencil。
- Parcel：`SpriteRendererComponent` 扩展 v2 增加 `mask_interaction`；新增
  `SpriteMaskComponent`（type 28）保存 sprite/cutoff/range/enabled。旧 v1
  sprite renderer payload 的 mask interaction 为 None。
- 首版限制：不绑定 soft-depth sampler、不支持自定义 mask material；mask 超过
  4 个时按排序截断。

## 5. 当前限制

- Parcel importer 为 v6：接受 v1-v8 源；`atlas.mode=none` 保持原行为，
  `single`/`multi` 生成 RGBA8 page TextureAsset、把 SpriteAsset 的 texture/rect
  重映射到 page，并写 `source_texture/source_rect/atlas_page`；`bones`/`skin`
  写入 SpriteAsset v6。
- Atlas cook 要求 sprite rect 为整数像素；不支持旋转、多源纹理、重复帧、裁边或
  trim。page 宽度为 `maxSize`，高度为实际 shelf 内容高度；第一版不压缩。
- CPU 蒙皮复用 `SkinBinding.joints`：joint entity 的 `Name` 优先按 bone name
  匹配，其次按 bone id；匹配不到时该骨骼保持 bind pose。joint transform 的
  单位必须与 sprite target 一致；不支持把像素空间 joint 自动换算成世界单位。
- 运行时最多对每个输入 quad 生成 4 个最终顶点；单次几何仍受 4096 quad 限制。
  动画后物理和 GPU skin 尚未实现；权重热图/笔刷已在 Sprite Editor 接入。
  `source_rect` 为后续物理/调试保留原始坐标。
- 内置 unlit sprite shader 已接入 `_AlphaTex`：其 R 通道在 alpha clip 前乘到
  主纹理 alpha；其余 secondary 名称保留给自定义 material。PlanarLight 的 lit
  sprite 路径单独读取 `_NormalMap`，不影响 unlit/无 2D 光场景。
- `outline` 目前是作者数据，运行时渲染/物理不使用；物理优先使用
  `physicsShapes`，缺失时回退 `physicsShape`。
- S4B 独立 2D 物理已实现；`Collider2DShape::Sprite` 使用同一物理轮廓
  烘焙 MeshCollision 并转换为 Box2D polygon，Jolt 平面 MeshShape 仅作为未启用
  2D 模块时的兼容路径。
- 同尺寸 sprite 按 width 再按 id 决定顺序；padding 不进入 sprite rect。
- HDRP 的 sprite 路径是降级适配层；ECS/HDRP 共用几何 builder，但 HDRP 截图
  包含自身 cube/compositor，因此使用独立 golden。

后续阶段、数据格式和验收见 `docs/29-sprite-advanced-roadmap.md`；S1 atlas、
S2 secondary、S3 skin、S4A Sprite Mask 与 S4B 独立 2D 物理已落地。

## 6. 回归验证

相关工作只跑 sprite/editor 相关测试，不要求每次跑全部 GPU smoke：

```powershell
# ECS D3D11 + Vulkan；普通/通道 alpha 两组 golden
ctest --test-dir build/render-smoke -C Release `
  -R "^hbn\.render\.sprite_(nine_slice|alpha)_(d3d11|vulkan)$" --output-on-failure

# HDRP D3D11；普通/通道 alpha 两组 golden
# CTest 已注入 HBN_INPUT_ROOT；直接运行 exe 时需手动设置
ctest --test-dir build/hdrp-adapter -C Release `
  -R "^hbn\.render\.hdrp_(smoke|sprite_alpha)_d3d11$" --output-on-failure

# 编辑器/格式/几何；含 atlas page rect -> UV
ctest --test-dir build/render-smoke -C Release `
  -R "^hbn\.(editor|scene)\.sprite" --output-on-failure

# Parcel cook：atlas 单页/多页、page 像素、single 溢出
E:\Learn\Parcel\build\windows-release\bin\Release\parcel_tests.exe "*sprite*"
```

ECS 两种后端必须生成同一张 sprite 截图；HDRP 运行同一 `buildSpriteGeometry`
输出并检查自身 golden。失败时保留实际截图、diff 信息和 CTest 输出。
