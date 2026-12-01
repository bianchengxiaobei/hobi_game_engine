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
- `.spritesheet` 的 v4 `bones` 和 v5 `atlas` 目前是作者数据；Parcel importer
  接受但尚不 cook 到 `SpriteAsset`，运行时也不消费。
- 运行时仍逐个加载 `SpriteAsset`，同一 sheet 的子 Sprite 可独立挂到
  `SpriteRenderer`。

## 2. `.spritesheet` v5

### 2.1 示例

```json
{
  "version": 5,
  "texture": "hero.png",
  "pixelsPerUnit": 100,
  "atlas": {"maxSize": 2048, "padding": 2},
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
      "bones": [
        {"id": "root", "name": "Root", "position": [16, 16], "rotation": -90, "length": 12},
        {"id": "tip", "name": "Tip", "parent": "root", "position": [12, 0], "rotation": 20, "length": 8}
      ]
    }
  ]
}
```

### 2.2 顶层字段

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `version` | integer | 1（无字段时） | 1-5；保存总是写 5 |
| `texture` | string | 必填 | 项目内纹理路径，必须是非空字符串 |
| `pixelsPerUnit` | number | 100 | 必须大于 0 |
| `atlas` | object | `{maxSize: 2048, padding: 2}` | 见下表；仅作者数据 |
| `secondaryTextures` | array | 空 | 最多 8 项，name 在 sheet 内唯一 |
| `sprites` | array | 必填 | 每个元素一个 Sprite，id/name 在 sheet 内唯一 |

`atlas`：

| 字段 | 类型 | 默认 | 约束 |
|---|---|---|---|
| `maxSize` | integer | 2048 | 16-16384，页宽/高上限 |
| `padding` | integer | 2 | 0-64，且 `padding * 2 < maxSize` |

`secondaryTextures[]`：

| 字段 | 类型 | 约束 |
|---|---|---|
| `name` | string | 1-128 字符；不能是 `_MainTex`/`_AlphaTex`；同一 sheet 唯一 |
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
| `bones` | array | 空 | 最多 256 根；见下节；仅作者数据 |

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

### 2.5 版本兼容

| 版本 | 新增 |
|---|---|
| v1（无 `version`） | 基础 sheet/rect/pivot/border |
| v2 | `outline`、`physicsShape` |
| v3 | 文档级 `secondaryTextures` |
| v4 | per-sprite `bones` |
| v5 | `atlas` 设置 |

读取 v1-v5；保存总是 v5；未知字段被忽略。Parcel `SpriteAsset` serializer 当前
为 v3，继续可读 v1/v2 payload。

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
- Bones 面板维护子骨骼层级；Atlas 面板设置 maxSize/padding、Pack，并显示分页
  rect 预览。
- Apply 固化当前编辑，Revert 回到最近应用/打开状态，Undo/Redo 覆盖编辑历史，
  Save 写 `.spritesheet` v5。
- 切片、轮廓、骨骼、Atlas 等操作均作为 Undo 步骤；失败通过状态栏/错误文本显示。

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

各模式：

| 模式 | 几何 | 说明 |
|---|---|---|
| Simple | 1 个 quad | 不使用 border，按 size/pivot 拉伸整张 rect |
| Sliced | 最多 9 个 quad | border 按源像素/PPU 换算为目标 border，并 clamp 到目标尺寸；角保持源尺寸比例，边/中心拉伸 |
| Tiled Continuous | 边/中心重复 | 按源块尺寸重复，最后一块裁切；角不重复 |
| Tiled Adaptive | 边/中心重复 | 按目标区域均分为 ceil 数量的等宽/等高块，再重复源块 |

限制：单次几何最多 4096 个 quad，超出后截断；源 rect 的 width/height 必须大于 0。
Sliced/Tiled 使用 `border`，但 border 全 0 时退化为一个 quad。

## 5. 当前限制

- Parcel importer 为 v3：接受 v1-v5 源，但不 cook `bones`/`atlas`；
  `atlas` 只做页布局，不生成 atlas 纹理、不重映射 UV，也不改变运行时 SpriteAsset。
- 骨骼只在 Sprite Editor 中预览/编辑，没有运行时蒙皮、动画或骨骼驱动。
- 内置 unlit sprite shader 只采样主纹理；`SpriteView::secondaryTextures` 可由
  自定义材质/shader 消费，尚未接入内置绑定。
- `outline` 目前是作者数据，运行时渲染/物理不使用；物理使用 `physicsShape`。
- 物理是“平面 MeshShape”方案，不是独立 2D 物理求解器；Sprite Mask 的运行时
  遮罩渲染不在当前范围。
- Atlas 不处理旋转、多源纹理、重复帧或裁边；同尺寸按 width 再按 id 决定顺序。
- HDRP 的 sprite 路径是降级适配层；ECS/HDRP 共用几何 builder，但 HDRP 截图
  包含自身 cube/compositor，因此使用独立 golden。

## 6. 回归验证

相关工作只跑 sprite/editor 相关测试，不要求每次跑全部 GPU smoke：

```powershell
# ECS D3D11 + Vulkan，共享 tests/golden/hbn_render_sprite_nine_slice.png
ctest --test-dir build/render-smoke -C Release `
  -R "^hbn\.render\.sprite_nine_slice_(d3d11|vulkan)$" --output-on-failure

# HDRP D3D11，匹配 tests/golden/hbn_hdrp_sprite_d3d11.png
# CTest 已注入 HBN_INPUT_ROOT；直接运行 exe 时需手动设置
ctest --test-dir build/hdrp-adapter -C Release `
  -R "^hbn\.render\.hdrp_smoke_d3d11$" --output-on-failure

# 编辑器/格式/几何
ctest --test-dir build/render-smoke -C Release `
  -R "^hbn\.(editor|scene)\.sprite" --output-on-failure
```

ECS 两种后端必须生成同一张 sprite 截图；HDRP 运行同一 `buildSpriteGeometry`
输出并检查自身 golden。失败时保留实际截图、diff 信息和 CTest 输出。
