# 10 编辑器

## 1. 形态

- 单进程 ImGui 编辑器（RmlUi 只用于运行时 UI）；与运行时共享 `hbn::World` 类型与模块，但 **PIE 使用独立 World**。
- 依赖：`imgui` + `imgui_docking`（本地已有）；gizmo 使用 vendored ImGuizmo（MIT）或自研最小实现。
- 编辑器作为可选模块 `hbn_editor`，发布运行时构建可关闭。
- 编辑器 Localization 页签：`LocalizationProject` 读写 `localization/catalog.json`/`<locale>.json`，提供 key 表格、校验、RML `data-l10n` 用量扫描、原子保存与 Undo/Redo；目录默认 `<source-root>/localization`，可用 `--localization-root` 覆盖。
- Resources 页签（EDITOR-004）：读取/保存 `localization/resources.json`，列出基础 address、类型、默认/分语言源文件和校验状态；图片/音频可预览；Build 直接调用 `hbn_lang_pack`，同时显示可复制的 CLI 命令，输出/错误进入编辑器控制台。`--lang-pack`/`--language-output` 可覆盖构建工具与输出目录。
- 编辑器 UI 文案：`editor/l10n/zh-Hans.json` + `hbn::editor::tr()`；启动语言按 `--editor-language` → 工作目录 `editor-settings.ini` → 系统语言解析，缺表/缺 key 回退英文；CJK 字体按 `--editor-font` → 内置候选 → 系统字体加载，失败回退英文。
- 当前已落地 `EditorConsole`（有界日志/过滤）、Console 命令输入/历史/Run/Dry run、
  JSONL `Run batch`（`{"cmd","args"}` 逐条执行、失败行、Continue on error、Dry run batch）
  和 `ScriptBuildPanel`（编译按钮模型、watch、
  build output/error），以及 `hobi_editor` ImGui 窗口壳：显示脚本编译按钮、状态和
  build output/error。层级列表（名称/父子深度/点击选择）和可编辑 LocalTransform 检查器
  （位置/旋转/缩放、数值校验和四元数归一化，支持 LocalTransform 组件增删，以及 Name/Layer/Disabled 元数据、Script 组件类/启用状态与 properties（含属性增删）、MeshRenderer（含材质 GUID/submesh slot 覆盖预览）/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/RigidBody2D/Collider2D/Joint2D/WheeledVehicle2D/WheeledVehicle/Ragdoll/Animation/Morph/VfxEmitter（含曲线端点、softDistance、排序与播放参数）属性，并从已加载类型列表快速选择 Script 类、按类型增删 Camera/Light/MeshRenderer/Script/Audio/Decal/Probe/Fog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/RigidBody2D/Collider2D/Joint2D/WheeledVehicle2D/WheeledVehicle/Ragdoll/Animation/Morph 组件）、`EditorCommandStack` 快照式编辑 Undo/Redo，以及窗口键盘/文本到
  ImGui 的输入路由、`EditorViewportCamera` 轨道/缩放/聚焦选中，以及
  `EditorPieSession` 的独立 play World 快照（依赖 Parcel SceneWriter/SceneLoader）已接入 ImGui 壳；
  无 Parcel 时 Play 返回明确错误。PIE 激活时脚本在 play World 中运行（可选
  `--script-class` 挂载到 Player，`--script-assembly` 预载程序集），Transform 改动直接反映到
  预览；停止 PIE 清除脚本 World 指针。编辑器已切为右侧面板 + 左侧 3D 视图；配置 `--assets-root` 后加载 manifest 中的材质/网格，带
  `MeshRenderer` 且已加载资产的实体直接绘制真实网格并应用实例材质；`MeshRenderer` 资产未解析时保留 RenderScene 立方体代理；没有 `MeshRenderer`/`SpriteRenderer` 的空实体不再绘制代理网格，选中时只显示 AABB/gizmo；选中实际网格时叠加橙色 AABB 线框，视口显示 20×20 地面网格和实体/GO/opaque 统计，平移/缩放实时同步；检查器可读写 MeshRenderer（mesh GUID/阴影/排序/光照层，支持
  从资产浏览器选中 MeshAsset 回填）以及 Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/RigidBody2D/Collider2D/Joint2D/WheeledVehicle2D（含 wheel 引用/锚点/轴/悬挂/限位/电机）/WheeledVehicle（含每轮转向/刹车/悬挂/轮胎与引擎/差速器/防倾杆调参）/Ragdoll/Animation/Morph 的核心参数，以及 Mesh Collider 的 Double Sided、CompoundCollider parts 文本编辑/增删与材质/层设置；GPU 场景点选已接入，编辑器面板全部由 ImGui 绘制。
  层级按 Parent/Children 深度优先展示（无 Children 顺序时按 PersistentId），支持大小写不敏感过滤（保留匹配项祖先作为上下文）、树节点折叠/展开、[on]/[off] 启用切换与 Expand all/Collapse all、同父级 Up/Down 排序和拖拽改父级/拖到空白处回到根级，并通过环检测拒绝非法层级；Shift/Ctrl+点击行或视口对象可累加/移除选择，Multi 开关启用后普通点击也可切换，Ctrl+A 全选；所有选中对象显示独立 AABB 线框；Delete/Duplicate 对全部选择生效，多选 gizmo 位于选择中心并对全部选择做平移/旋转/缩放，检查器编辑主选择；当前视口支持 View camera 按选中 Camera 的世界朝向对齐并同步 FOV；鼠标
  右键（或 W/E/R 下左键）拖拽轨道/滚轮缩放，并对所有预览对象做 GPU 场景点选（CPU 回退）同步层级选择；选中实体显示世界坐标 X/Y/Z 变换 gizmo，W/E/R 切换移动/旋转/缩放，拖拽轴手柄沿轴操作并作为一个 Undo 步骤提交；New scene 清空场景并重建 Scene/Player 根；Add/Delete/Duplicate 通过
   `EditorEntityOps` 和 CommandBuffer 增删/浅拷贝实体（Delete 递归删除子节点；增删/浅拷贝/重挂/组件/变换编辑均可 Undo/Redo，PIE 激活时暂停）。
- 调试绘制：edit/Prefab/Cell/PIE World 各自持有 `DebugDraw`，视口绘制世界坐标轴、选中实体 AABB 和场景 Camera 视锥；`View -> Debug Draw` 可关闭，渲染前由 `RenderDevice` 通过 external debug pass 合成。
- Sprite：`SpriteAsset` 可从资产浏览器拖入场景生成带 `Name`/`LocalTransform`/`SpriteRenderer`
  的实体；Inspector 可编辑 sprite GUID、color、flip、alpha clip/cutoff、sorting layer/order、
  renderer priority、light layer mask、阴影、`size`、draw mode（Simple/Sliced/Tiled）、
  tile mode（Continuous/Adaptive）、sort point（Center/Pivot）与 mask interaction
  （None/Inside/Outside），并从选中 `SpriteAsset` 回填 GUID；Inspector 同时显示所选
  sprite 的 9-slice border 数值和 L/B/R/T 预览线。SpriteMask 组件可编辑 sprite GUID、
  alpha cutoff、front/back range 与 enabled；存在 mask source 时该实体不直接显示。视口
  preview 通过 `RenderAssetRegistry::addSpriteAsync` 加载纹理，并用共享
  `hbn::scene::buildSpriteGeometry` 生成与运行时相同的 9-slice/tiled quads，写入
  `RenderScene::sprites`，与运行时共用 sorting/UV/alpha clip 语义。
- SpriteSheet / Sprite Editor：Parcel `.spritesheet` 导入为多个 `SpriteAsset`，地址为
  `source#id`，资产浏览器按 sheet 分组显示，并可对 `TextureAsset`/`.spritesheet` 双击或右键
  “Open Sprite Editor”。独立 `Sprite Editor` 窗口提供纹理画布（缩放/平移/网格/选中高亮）、
  rect 创建/移动/缩放/复制/删除、pivot 拖拽、alignment 预设、border 四边编辑、名称唯一性校验、
  Grid By Cell Size/Grid By Cell Count 切片、Apply/Revert、Undo/Redo，以及 `.spritesheet`
  保存。Polygon 工具提供 Outline/Physics 两种闭合轮廓：画布点击添加顶点、拖拽移动、
  右键或面板按钮删除，`Use rect` 生成矩形物理形状，`Clear` 清空；轮廓使用 sprite
  局部归一化坐标并随 `.spritesheet` v7 保存。Secondary Textures 面板可添加/删除
  最多 8 个 name + texture path 条目，名字唯一；拒绝 `_MainTex`，允许唯一
  `_AlphaTex` 作为内置 alpha mask。
  Bones 面板按 sprite 维护最多 256 根骨骼，可添加根/子骨骼、编辑 name/parent/
  local position/rotation/length、删除叶节点；画布绘制骨骼并支持 Bone 工具拖拽
  head、右键删除。Skin 面板设置控制网格 columns/rows、Auto weight/Clear，
  显示控制点数量和每点影响数；权重保存为 top-left 行主序控制网格。
  Atlas 面板可配置 mode/page max size/padding、Pack 并预览分页 rect；mode
  控制 Parcel cook。Secondary Texture/Bone/Skin/Atlas 编辑均随
  Undo/Redo/Apply/Revert 保存。
  `hbn::editor::SpriteSheetDocument`/`EditorSpriteEditor` 保持纯 C++，JSON 往返、
  切片、模型编辑和命令历史可单测。完整操作说明和 `.spritesheet` v7 字段见
  `docs/26-sprite-pipeline.md`。
- Sprite Editor 扩展底座：`SpriteEditorDataProvider` 抽象出文档读写、sprite rect、
  apply/revert 与按 id 取子 provider；`SpriteSheetDataProvider` 同时实现
  `SpriteSecondaryTextureDataProvider`、`SpriteBoneDataProvider`
  （id `bones`）和 `SpriteAtlasDataProvider`（id `atlas`）。Skin 面板直接通过
  `EditorSpriteEditor` 的 skin 编辑接口保存；独立 skin provider 尚未抽出。`SpriteEditorModule`/`SpriteEditorModuleRegistry`
  提供模块注册、依赖数据校验、激活/停用与 apply/revert 生命周期，测试可用自定义
  module 注册，不依赖 ImGui。绘制和现有内置工具仍由编辑器窗口负责。
- 默认 Sprite 资产：Assets 面板 `Create Sprite` 菜单生成
  Square/Circle/Capsule/Hexagon Flat-Top/9-Sliced、Static Sprite、Dynamic Sprite、
  Sprite Mask 的 `.tga` + `.spritesheet` v7 源资产；自动写入匹配的 outline/physics
  shape，9-Sliced 写 16px border，Sprite Mask 不写 physics shape。Static/Dynamic/
  Mask 是源资产模板；运行时 SpriteMask 与 2D 物理组件/Inspector 已接入，Dynamic
  模板仍需手动添加 `RigidBody2D`/`Collider2D`（或让 Collider2D 使用 Sprite 形状）；
  同名文件自动追加数字后缀而不覆盖。
- ImGui 壳：编辑器初始化 `hbg::DebugUI`，启用 `ImGuiConfigFlags_DockingEnable`；主菜单栏、工具栏、Hierarchy/Scene/Assets/Console 页签、Viewport、Inspector 与 Profiler 全部由 ImGui 绘制并可停靠，布局保存到 `editor-layout.ini`，`View -> Reset layout` 重建默认布局；F1 仍可打开 hdrp-bgfx 调试面板。Profiler 窗口显示多帧连续 scope 时间线、CPU/GPU/内存/Draw call 曲线与选中帧热点表，支持 Fit/Latest/Pause/Clear/过滤；工具栏 `Capture GPU frame`（`Ctrl+F11`，也见 `Tools` 菜单）在 RenderDoc 可用时捕获下一帧，缺失时禁用并显示原因。HBG/ecs-graphics 构建中，Viewport 通过 `RenderDevice::setViewportRenderTarget` 渲染到独立 RGBA8 纹理，并用 `DebugUI::setExternalTexture` 在 ImGui 中显示；缩放/停靠时按窗口内容区域重建渲染目标。该路径依赖 ecs-graphics checkout 中的 `ForwardRenderer::setBackbufferTarget`、`PostProcessChain::addFinalPass` 目标纹理参数和 `DebugUI::setExternalTexture`。HDRP 回退构建仍使用整窗渲染，不创建可停靠 Viewport。
- C# 声明式 UI 原型：`Hobi.Editor.UI.Bootstrap` 通过 nethost 加载，并在可回收 `AssemblyLoadContext` 中从字节加载 `Hobi.Editor.UI`；`EditorUi.BuildModel` 返回 UTF-8 JSON，编辑器解析 `title/sections/rows` 并绘制 ImGui。`C# Tools` 与 Panels 同组停靠，内容在独立子窗口内滚动，按钮复用现有 editor action id；`selectable` 行使用 `hierarchy-<PersistentId>` 命令，经 `EditorUiStore::clickElement` 复用现有 hierarchy 委托选择实体；`input`/`checkbox`/`vec2`/`vec3`/`select`/`entity`/`hidden` 行把控件值保存在 `EditorUiStore`，首次同步后保留用户编辑，面板/实体变更刷新时清除缓存并在下一帧重新读取。C# context 通过 `attachedComponents`/`addComponentTypes` 暴露已挂载与可用组件；`apply-entity-csharp` 读取 `entity-name`/`entity-disabled` 并经 `EditorInspector::applyMetadata` 写回实体（保留 layer），`apply-csharp-transform` 读取 `csharp-position/rotation/scale-*` 并经 `EditorInspector::apply` 写回 LocalTransform（进入 Undo），`apply-csharp-mesh-renderer` 把 `csharp-mesh-*`/`csharp-mesh-sorting-*`/`csharp-mesh-light-layer` 复制到现有 MeshRenderer 字段后复用 `apply-mesh-renderer`（含 Undo），`apply-csharp-sprite-renderer` 同理复用 `apply-sprite-renderer`；`asset` 行的 `Pick...` 弹出带搜索框（按 address/path/type 不区分大小写过滤）且按 `assetType` 过滤的资产列表并回填 GUID，`csharp-mesh-material-from-asset` 追加资产浏览器当前 Material 选择，`apply-csharp-camera`/`apply-csharp-light` 分别把 Camera/Light 字段复制到现有 `camera-*`/`light-*` 后复用 `apply-camera`/`apply-light`（含 Undo），`AudioSource` 的 `apply-csharp-audio-source` 同样把 clip/bus/priority/volume/pitch/loop/awake/spatial/distance/rolloff 复制到 `audio-*` 后复用 `apply-audio-source`（含 Undo），`apply-csharp-rigidbody`/`apply-csharp-collider` 把运动/质量/阻尼/重力/约束/插值与形状/尺寸/中心/trigger/摩擦/弹性/layer/mask 复制到 `rb-*`/`collider-*` 后复用 `apply-rigidbody`/`apply-collider`（含 Undo），`apply-csharp-vfx-emitter` 把效果/资产路径、发射/生命周期/速度/重力/尺寸/持续时间、粒子上限/seed、颜色与曲线、soft/unlit/播放、GPU desc 与排序复制到 `vfx-*` 后复用 `apply-vfx-emitter`（含 Undo），`csharp-vfx-from-asset` 从资产浏览器当前 VfxEffectAsset 回填路径，`entity` 行用层级实体下拉写回 PersistentId（`Joint2D` 的 connected 使用），`apply-csharp-rigidbody2d`/`apply-csharp-collider2d`/`apply-csharp-joint2d` 把 2D 运动/碰撞体/关节字段复制到 `rb2-*`/`collider2-*`/`joint2-*` 后复用对应 `apply-*2d`（含 Undo），`apply-csharp-joint` 把 connected/kind/anchors/axis/limits 复制到 `joint-*` 后复用 `apply-joint`（含 Undo），`apply-csharp-character-controller` 把 radius/height/mass/strength/slope/mask/gravity 复制到 `character-*` 后复用 `apply-character-controller`（含 Undo），`apply-csharp-wheeled-vehicle` 把 chassis/up/forward/引擎/差速/防倾杆/torque curve/wheels 复制到 `vehicle-*` 后复用 `apply-wheeled-vehicle`（含 Undo），`apply-csharp-ragdoll` 读取隐藏的 bone count 和每根骨骼的 entity/parent/anchor/radius/half-height/mass，格式化为 `ragdoll-bones` 后复用 `apply-ragdoll`（含 Undo），C# 的 Generate from hierarchy 直接复用 `generate-ragdoll`，`apply-csharp-audio-listener`/`apply-csharp-audio-reverb` 把 enabled/preset/priority/transition/half extents 复制到 `listener-*`/`reverb-*` 后复用 `apply-audio-listener`/`apply-audio-reverb`（含 Undo），`apply-csharp-decal` 把 albedo/position/rotation/size/color/opacity/layer/channel 复制到 `decal-*` 后复用 `apply-decal`（含 Undo），`apply-csharp-reflection-probe` 把 image/position/rotation/box extents/blend distance/intensity 复制到 `probe-*` 后复用 `apply-reflection-probe`（含 Undo），`apply-csharp-local-fog` 把 shape/falloff/center/rotation/size/albedo/mean free path/anisotropy/distance fade/mask 复制到 `fog-*` 后复用 `apply-local-fog`（含 Undo），`apply-csharp-morph` 把 weights 复制到 `morph-weights` 后复用 `apply-morph`（含 Undo），`apply-csharp-animation` 把 playing/root motion/clip index/speed/time/fade duration/fade mode/sequence mode 复制到 `animation-*` 后复用 `apply-animation`（含 Undo），`apply-csharp-blend-tree` 把 enabled/sync/mode/parameters/samples 复制到 `blend-tree-*` 后复用 `apply-blend-tree`（含 Undo），`apply-csharp-animation-ik` 把 rig/foot/hand/look-at 的 present、targets、weights 与地面参数复制到 `ik-*` 后复用 `apply-animation-ik`（含 Undo），`apply-csharp-animation-lod` 把 enabled/full/half/low/cull/stride 复制到 `lod-*` 后复用 `apply-animation-lod`（含 Undo），`apply-csharp-compound` 把 trigger/friction/restitution/layer/mask/parts 复制到 `compound-*` 后复用 `apply-compound`（含 Undo），`apply-csharp-video-player` 把 asset/subtitle/clip、播放标志、volume/speed、render/aspect/surface、排序与后处理复制到 `video-*` 后复用 `apply-video-player`（含 Undo），`apply-csharp-script` 把 class/enabled 复制到 `script-*` 后复用 `apply-script`，`apply-csharp-script-properties` 按序号复制 `csharp-script-prop-*` 后复用 `apply-script-properties`，新增/删除属性复用 `add-script-property`/`remove-script-property`（均含 Undo），`apply-csharp-sprite-mask` 把 sprite/cutoff/front/back/enabled 复制到 `sprite-mask-*` 后复用 `apply-sprite-mask`（含 Undo），`apply-csharp-navagent` 把 type/radius/height/speed/stopping/avoidance/area mask/enabled 复制到 `navagent-*` 后复用 `apply-navagent`（含 Undo），`apply-csharp-navvolume` 把 center/extents/area/source/enabled 复制到 `navvolume-*` 后复用 `apply-navvolume`（含 Undo），`apply-csharp-behavior-tree` 把 enabled/tick interval 复制到 `bt-*` 后复用 `apply-behavior-tree`（blackboard 保留），`csharp-add-component`/`csharp-remove-component` 复用 `EditorInspector::addComponent/removeComponent` 与现有 Undo 快照。编辑器每 250ms 轮询 UI 程序集时间戳，构建成功后自动卸载旧 ALC 并加载新程序集；加载失败保留旧 UI 并在面板/日志显示错误。Bootstrap 自身变更仍需重启编辑器。
- 项目启动：`hobi_editor --project <dir|hobi.project.json>`（也支持
  `--project=<dir|file>`）读取项目的 scene、Assets/cooked、package 输出、脚本路径和
  packager/game；项目未配置 toolchain 时读取编辑器同目录或项目根目录的
  `hobi_toolchain.json`。窗口标题显示项目与场景，日志记录
  `editor project loaded`/`editor toolchain loaded`/`editor scene loaded` 或明确失败原因。
  toolchain 的 `renderer` 仅允许 `ecs`/`hdrp`/`stub`，`scripting.bootstrap` 与
  `scripting.runtimeConfig` 必须同时配置，否则加载失败。
- 启动示例：`hobi_editor --script-project=... --script-output-dir=...`
  `--script-runtime-config=... --script-bootstrap=... --script-watch`；PIE 冒烟可用
  `--script-assembly=... --script-class=... --pie --frames=N`。打包面板用
  `--packager=... --game-exe=... --assets-root=... --package=... --package-output=...`
  配置；场景文件用
  `--scene-file=path` 启动加载，路径输入框可编辑，Save scene/Load scene 或 Ctrl+S/Ctrl+O 使用当前输入路径；
  `--save-scene` 在退出时保存，无路径时界面给出明确错误。Sprite Editor 通过
  `--source-root=path` 解析项目内 `.spritesheet`/纹理源文件；`--sprite-editor-sheet=path`
  直接打开指定 sheet，`--sprite-editor-demo` 打开 4×4 演示，
  `--sprite-editor-screenshot=path` 在启动后写出一帧界面截图（供 UI smoke 使用）。
- Watch scripts 按钮/--script-watch 启动轮询热重载，编译输出进入日志，成功后刷新脚本类型列表。
- 场景保存/加载使用 `EditorSceneSnapshot`（SceneWriter 编码 + SceneLoader 解码），保留
  实体 PersistentId、组件、`PrefabSource` 元数据和 Children 同父级顺序；加载会清空当前 World、重置 Undo 历史与过滤、重选根节点并刷新预览。

- VFX 预览：编辑器和 PIE 视口每帧在 asset preview registry 上运行一次
  `hbn::vfx::VfxSystem`，通过 `VfxSystem::setCameraBasis` 使用视口相机方向，
  把 emitter 生成的 billboard sprite 复制进编辑器 `RenderScene`；不在 Inspector
  或点击回调里重复步进模拟。VFX 图像随 preview registry 的 image offset 映射，
  PIE 启停时重置 VFX runtime。预览使用编辑器 `--assets-root` 设置 VFX asset
  root，并把 `RenderDevice` 传入 update；hdrp 后端可直接创建 `.vfxb` GPU 实例，
  ecs 后端仍走便携 sprite 路径。Inspector 的 assetPath 支持 `.vfxb` 与
  `.vfx.json`，后者按便携 effect asset 加载；Assets 面板会扫描 asset root 下的
  `.vfx.json`，选中后显示 effect 名称/发射率/寿命/粒子上限/时长、可选 GPU
  companion 路径或解析错误，并可用
  `Use selected VFX asset` 填入相对 assetPath，或直接 Add/drag 到场景生成带
  `assetPath` 的 VfxEmitter。`Save as VFX asset` 把当前 VfxEmitter 的完整 effect
  写到 `<assets-root>/effects/<sanitized-name>.vfx.json`，并把 emitter 的
  `assetPath` 更新为这个相对路径；原 emitter 的 `.vfxb` 或 `.vfx.json`
  companion 会保留到新资产的 `gpuAsset`。Assets 面板的 `VFX Editor`（或
  `.vfx.json` 的双击/右键菜单）打开独立 VFX Asset Editor：编辑 effect 字段、
  GPU companion 与全部生命周期曲线，带 CPU 粒子预览、校验、Save/Revert/Reload。
  曲线支持图形化 key 拖拽/点击新增/右键删除，编辑支持 Undo/Redo（Ctrl+Z / Ctrl+Y）；
  支持 New 空白 effect、Save As、Copy JSON；曲线提供 `0->1` / `1->0` / 常量 / 清空预设，
  颜色提供 white/fade-out 预设；关闭/新建窗口时若有未保存修改会弹出 Save/Discard/Cancel 确认。
  `Preview in Viewport` 在隔离 World 中创建临时 emitter，把当前 effect 同步到主 Viewport：
  有 `.vfxb` companion 时走 GPU 后端，否则走 CPU sprite fallback，关闭编辑器时自动回收；
  VFX 窗口预览区直接显示主 Viewport texture（无 Viewport texture 时回退 CPU 预览）；
  `isolate` 可临时隐藏主 Viewport 场景物体，只观察预览 VFX；GPU Companion
  输入框会显示解析后的路径，缺失时以错误色提示。保存后的资产可用
  `Assign to Selection` 直接写回当前选中 VfxEmitter 的 `assetPath`/effect；
  `Reload GPU` 可热重载 `.vfxb` companion；`Audit Asset Root` 扫描 asset root 下
  所有 `.vfx.json`，汇总解析错误和缺失 companion。

## 2. 面板（beta）

| 面板 | 内容 | 依赖 |
|---|---|---|
| 层级 | 实体树、搜索、拖拽改父级、多选、启用/禁用 | World/Name/Parent |
| 检查器 | `entt::meta` 自动生成控件；组件增删；资产引用选择器 | meta/ComponentBinder |
| 视口 | 渲染结果纹理、相机选择、gizmo、网格/线框/统计叠加 | RenderService |
| 资产浏览器 | Parcel manifest 列表、搜索、选择、递归依赖树、MeshAsset 按钮/拖拽添加、`.hbnprefab` 扫描/PrefabAsset 实例化；SpriteSheet 子 Sprite 按 `source#id` 分组；Texture/Sheet 可打开 Sprite Editor；`Create Sprite` 生成默认源资产 | AssetService |
| Sprite Editor | 纹理画布缩放/平移/网格、rect/pivot/border 编辑、Outline/Physics 多边形顶点增删改（凸部分数量、4096 点上限、256 建议、凹凸警告，Outline/Physics 均可从 Alpha 生成并选择 alpha 分量）、Secondary Textures 编辑、Bones 编辑与画布拖拽、Skin 控制网格/Auto weight/Clear/权重热图/权重笔刷、Atlas 模式/设置/Pack/分页预览、Grid 切片、Undo/Redo、Apply/Revert、保存 `.spritesheet` v7；数据 provider/module 扩展接口 | EditorSpriteEditor |
| SpriteRenderer / SpriteMask Inspector | draw mode、size、tile mode、sort point、mask interaction、9-slice border 数值与预览、运行时几何预览；SpriteMask cutoff/range/enabled；mask source 复用 SpriteRenderer CPU skin 顶点 | EditorInspector |
| 2D 物理调试绘制 | `Joint2D` 锚点连线/手柄/选中高亮，PIE runtime joint，`WheeledVehicle2D` wheel 连接线/锚点/悬挂轴；View 菜单可开关 | Editor Viewport |
| RigidBody2D / Collider2D / Joint2D / WheeledVehicle2D Inspector | motion/mass/gravity/damping/fixed rotation；Box/Circle/Capsule/Polygon/Edge/Sprite、size/radius/offset/points、trigger/material/layer/mask/one-way；Distance/Revolute/Prismatic/Weld/Wheel、anchors/limits/motor/spring；wheel entity/anchor/axis/suspension/limit/motor/drive | EditorInspector |
| AnimationLOD Inspector | enabled、full/half/low/cull 距离、max update stride；Add/Remove 与 Undo | EditorInspector |
| Localization | Strings/Resources 页签、key 表格、校验、RML 用量扫描、资源状态/预览、Build 与可复制 CLI | LocalizationProject、hbn_lang_pack |
| 控制台 | 分级日志、过滤、堆栈 | Diagnostics |
| 统计 | 帧时间、draw call、批次数、实例数、内存、资产加载队列 | RenderService/AssetService |
| 打包 | 选择输出目录，调用 `hbn_packager` 并显示结果 | 编辑器 Package 面板已接 |
| 插件（V1/V2） | 插件列表/状态/启停/加载/卸载/热重载/错误、配额、看门狗、泄漏与 DLL 引用状态 | `docs/28`；V3 进程外沙箱需安全评审（`docs/30`） |
| 设置 | 渲染质量、音频设备、脚本项目路径 | 配置 schema |

## 3. PIE（Play In Editor）

1. 进入：克隆编辑 World（实体 + 组件 + 资产引用）到运行 World；启动脚本域；切输入焦点到视口。
2. 运行：编辑器 UI 仍可查看统计，但默认不修改运行 World；断点式暂停可后置。
   PIE 通过 `EditorPieSession` 将 play World 交给 `hbn_session::RuntimeSystems`
   （`enableRender=false`），物理/2D 物理/脚本/动画/音频/时间线/UI 由 `World::runFrame`；
   `EditorPieConfig` 的 navMesh/navAgents 也进入 `ScriptRuntimeBindings`，C# Nav API 在 PIE 可用。
   推进；Nav/AI/Streaming/Video/插件仍由编辑器独立步进，视口渲染仍使用编辑器
   `RenderDevice`。`HBN_ENABLE_PHYSICS2D=OFF` 时只运行 3D。
3. 停止：`EditorPieSession` 先 detach RuntimeSystems，再销毁运行 World；恢复编辑
   World；脚本域卸载；资产引用还原。`hbn.editor.editor pie can start and stop ten times`
   覆盖 10 次启停泄漏回归。
4. 克隆策略：beta 采用深拷贝组件（POD/容器），资产句柄共享；不复制外部资源。
5. 失败：PIE 启动失败保留编辑 World 并弹出错误。

## 4. Undo/Redo

- 命令栈，统一 `EditorCommand{ undo(), redo() }`；变换使用直接写回命令，结构/组件编辑使用
  `EditorSceneSnapshot` 快照命令（保留 PersistentId）；Prefab 创建/实例化与独立 Prefab World 编辑已接（内存模板/staging World，命令缓冲；切换模式时清空历史）。
  结构变更经 CommandBuffer 立即 flush（编辑期）。
- 支持：变换、Name/Layer/Disabled/Script/MeshRenderer（含材质 GUID/submesh slot 覆盖预览）/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/RigidBody2D/Collider2D/Joint2D/WheeledVehicle2D/WheeledVehicle/Ragdoll/Animation/Morph/VfxEmitter 修改、实体创建/递归删除/浅拷贝/改父级/同父级排序。
- 上限 200 条；超限丢弃最旧；加载场景时清空。
- 与 PIE 隔离：PIE 激活时暂停 Undo/Redo，PIE 中的修改不进入编辑 Undo 栈。

## 5. 选择与 Gizmo

- 选择：层级点击 + 视口 GPU ID 点选（`ForwardRenderer` 对 `RenderScene` 对象录制 pick pass 并回读 slot；无结果时回退到 CPU AABB/三角形拾取）；Q 选择模式下可拖拽框选，屏幕矩形叠加在视口上。
- Gizmo 模式：已接世界/本地坐标 X/Y/Z 移动/旋转/缩放轴拖拽、Q 选择/隐藏 gizmo/框选、W/E/R 切换、L 切换坐标空间和 Shift 吸附（平移 0.5/旋转 15°/缩放 0.1）。
- 多选：Shift/Ctrl+点击或 Multi 开关切换选择；Ctrl+A 全选；gizmo 位于选择中心，平移/旋转/缩放作用于全部选择，检查器编辑主选择，Delete/Duplicate 作用于全部选择；Q 模式下拖拽选框选中相交对象（Shift/Ctrl 累加）。
- 变换写回：修改 `LocalTransform` 并标记 `DirtyTransform`。

## 6. Prefab（beta 基础版）

- `Create prefab` 从当前选择生成内存 Prefab 模板（场景子集）。
- `Instantiate prefab` 通过 CommandBuffer 实例化到当前选择下，并纳入 Undo/Redo。
- `Save prefab`/`Load prefab` 读写 `.hbnprefab`（场景子集 + 根 ID/GUID 头）。
- 资产浏览器扫描 assets root 下的 `.hbnprefab`，选择或拖拽可实例化 PrefabAsset。
- `Edit prefab` 进入独立 Prefab World（staging World）：层级/检查器/视口/gizmo/Undo 都作用于该 World；`Exit prefab` 回到场景，`Save prefab` 写回模板。
- `Apply instance` 把选中实例的现有属性值（Name/组件字段）写回模板；`Revert instance` 用模板值恢复实例。两者都保留实例根节点的 Transform 作为摆放变换，并同步支持组件的增删；`Apply instance` 还会把实例新增子实体追加到模板，并删除实例中已移除的模板实体；`Rebuild instance` 完整重建实例（保留父级、根 Transform 和同级顺序）；嵌套实例内的属性覆盖会按层级匹配 Apply/Revert 到外层模板；`Refresh nested` 按嵌套 `PrefabSource.guid` 扫描 assets root 的 `.hbnprefab` 并重建顶层嵌套实例。`.hbnprefab` 保存嵌套 `PrefabSource`，资产浏览器可在 Prefab World 内拖入嵌套 PrefabAsset。

## 7. 脚本编辑

- beta 提供基础文本编辑（ImGuiColorTextEdit，本地已有）：打开/编辑/保存 `.cs`。
- 保存触发外部编译（`dotnet build`）后热重载；编译错误显示在控制台并可跳转行。
- 完整 IDE 集成后置（可配置外部编辑器）。

## 8. 编辑器与运行时边界

- 编辑器系统只在编辑器模式注册（`EditorWorld` 标志），运行时构建不包含。
- 编辑器不得绕过 CommandBuffer/服务直接改 registry 结构。
- 所有编辑操作必须可序列化（便于后续命令日志/自动化测试）。
- 编辑器崩溃隔离：编辑器捕获顶层异常并保存自动快照（后置自动恢复）。

## 9. 快捷键（beta）

| 快捷键 | 功能 | 状态 |
|---|---|---|
| W/E/R | 移动/旋转/缩放 | 已接（基础轴拖拽） |
| Q | 选择/隐藏 gizmo/框选 | 已接 |
| F | 聚焦选中 | 已接 |
| Ctrl+Z / Ctrl+Y | Undo/Redo（输入框聚焦时让给 ImGui） | 已接 |
| Ctrl+S | 保存场景（使用路径输入框） | 已接 |
| Ctrl+O | 打开场景（使用路径输入框） | 已接 |
| F5 | 进入 PIE | 已接 |
| Shift+F5 / Esc | 停止 PIE | 已接 |
| Ctrl+D | 复制实体 | 已接 |
| Delete | 删除实体 | 已接 |
| Shift+拖拽 | Gizmo 吸附（0.5/15°/0.1） | 已接 |
| L | 切换世界/本地坐标 | 已接 |
| Ctrl+A | 全选层级可见实体 | 已接 |

## 10. 打包 CLI

`hbn_packager` 将运行时可执行文件、同目录 DLL、已打包资产和可选 managed 脚本
复制到自包含输出目录，生成 `package.json` 与 `run.bat`：

```powershell
hbn_packager --game=build/win-release/game/Release/hobi_new_game.exe `
  --assets=build/win-release/tests/integration/sample_assets/package/windows/hbn_sample/1.0.0 `
  --output=build/package/hbn_sample --package=hbn_sample `
  --script-assembly=build/win-release/managed-scripting/Hobi.Scripting.TestScripts.dll `
  --script-runtime-config=build/win-release/managed-scripting/Hobi.Scripting.runtimeconfig.json `
  --script-bootstrap=build/win-release/managed-scripting/Hobi.Scripting.dll `
  --script-class=CounterScript --force
```

- 三个 `--script-*` 输入必须同时提供；`--script-class` 会写入 `run.bat`。
- 输出目录非空时必须显式 `--force`；脚本/资产/运行时与输出目录重叠会被拒绝。
- `run.bat` 使用 `%~dp0` 定位资产和脚本，额外参数追加在末尾；输出目录可从任意工作目录启动。
- `--runtime-dir` 可覆盖 DLL 来源目录（默认取游戏 exe 所在目录）。
- 语言包：`--languages=<dir>` 校验并复制有效语言包；`--languages-json` 读取
  输入元数据，最终 `languages.json` 以复制结果重建；`--default-locale`/
  `--remote-manifest`/`--base-url` 控制 `package.json` 的 `locale` 元数据与
  包 URL。语言包构建仍由 `hbn_lang_pack` 或发布脚本完成。

编辑器右侧 `Package` 按钮读取 `package-output` 输入框并调用同一 CLI；配置来自
`--packager`/`--game-exe`/`--assets-root`/`--package`/`--package-output` 及现有脚本参数。
未配置时按钮显示明确错误，打包输出与退出码写入日志/状态。`--assets-root`/`--package`
同时初始化资产浏览器，列出 manifest address/type 并支持过滤和选择；选中 MeshAsset 后
`Add mesh asset` 创建带 `MeshRenderer`/`LocalTransform` 的实体并纳入 Undo；选中资产显示
manifest bundle 依赖树（深度上限 3、循环保护）并可点击跳转到依赖资产；MeshAsset 可拖到视口地面插入，拖拽过程显示落点预览。

## 11. 验收

1. 新建场景 -> 拖入模型 -> 摆位 -> 加相机/灯 -> 加脚本 -> PIE -> 打包，全流程无命令行。
2. 编辑操作全部可 Undo/Redo，且保存后重开一致。
3. 视口点击选择与层级选择双向同步。
4. PIE 进入/退出 10 次无泄漏、无实体残留。
5. 打包产物可从干净目录启动并运行示例场景。
6. Sprite Editor 对 4×4 纹理切成 16 个 Sprite，调整 pivot/border 后保存 `.spritesheet`，
   重新打开后 entry 数量、rect、pivot、alignment、border 保持一致。
7. SpriteRenderer 使用同一带 border 的 Sprite，分别切换 Sliced/Tiled 并修改 size：
   Sliced 的角保持源尺寸、Tiled 连续重复源块；ECS 与 HDRP 截图一致，保存/重开后
   size、drawMode、tileMode、sortPoint 保持一致。
8. Localization Resources 页签可读取/保存 `resources.json`，校验缺失/回退/地址，
   并通过 Build 或复制的 CLI 命令生成语言包。
9. 打包产物包含 `languages/`、根 `languages.json`，`package.json` 的
   `locale.default/available/remoteManifest` 与输入一致。
