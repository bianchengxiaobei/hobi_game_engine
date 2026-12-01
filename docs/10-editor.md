# 10 编辑器

## 1. 形态

- 单进程 ImGui 编辑器（RmlUi 只用于运行时 UI）；与运行时共享 `hbn::World` 类型与模块，但 **PIE 使用独立 World**。
- 依赖：`imgui` + `imgui_docking`（本地已有）；gizmo 使用 vendored ImGuizmo（MIT）或自研最小实现。
- 编辑器作为可选模块 `hbn_editor`，发布运行时构建可关闭。
- 当前已落地 `EditorConsole`（有界日志/过滤）和 `ScriptBuildPanel`（编译按钮模型、watch、
  build output/error），以及 `hobi_editor` ImGui 窗口壳：显示脚本编译按钮、状态和
  build output/error。层级列表（名称/父子深度/点击选择）和可编辑 LocalTransform 检查器
  （位置/旋转/缩放、数值校验和四元数归一化，支持 LocalTransform 组件增删，以及 Name/Layer/Disabled 元数据、Script 组件类/启用状态与 properties（含属性增删）、MeshRenderer（含材质 GUID/submesh slot 覆盖预览）/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/WheeledVehicle/Ragdoll/Animation/Morph/VfxEmitter（含曲线端点、softDistance、排序与播放参数）属性，并从已加载类型列表快速选择 Script 类、按类型增删 Camera/Light/MeshRenderer/Script/Audio/Decal/Probe/Fog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/WheeledVehicle/Ragdoll/Animation/Morph 组件）、`EditorCommandStack` 快照式编辑 Undo/Redo，以及窗口键盘/文本到
  ImGui 的输入路由、`EditorViewportCamera` 轨道/缩放/聚焦选中，以及
  `EditorPieSession` 的独立 play World 快照（依赖 Parcel SceneWriter/SceneLoader）已接入 ImGui 壳；
  无 Parcel 时 Play 返回明确错误。PIE 激活时脚本在 play World 中运行（可选
  `--script-class` 挂载到 Player，`--script-assembly` 预载程序集），Transform 改动直接反映到
  预览；停止 PIE 清除脚本 World 指针。编辑器已切为右侧面板 + 左侧 3D 视图；配置 `--assets-root` 后加载 manifest 中的材质/网格，带
  `MeshRenderer` 且已加载资产的实体直接绘制真实网格并应用实例材质；`MeshRenderer` 资产未解析时保留 RenderScene 立方体代理；没有 `MeshRenderer`/`SpriteRenderer` 的空实体不再绘制代理网格，选中时只显示 AABB/gizmo；选中实际网格时叠加橙色 AABB 线框，视口显示 20×20 地面网格和实体/GO/opaque 统计，平移/缩放实时同步；检查器可读写 MeshRenderer（mesh GUID/阴影/排序/光照层，支持
  从资产浏览器选中 MeshAsset 回填）以及 Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/WheeledVehicle（含每轮转向/刹车/悬挂/轮胎与引擎/差速器/防倾杆调参）/Ragdoll/Animation/Morph 的核心参数，以及 Mesh Collider 的 Double Sided、CompoundCollider parts 文本编辑/增删与材质/层设置；GPU 场景点选已接入，编辑器面板全部由 ImGui 绘制。
  层级按 Parent/Children 深度优先展示（无 Children 顺序时按 PersistentId），支持大小写不敏感过滤（保留匹配项祖先作为上下文）、树节点折叠/展开、[on]/[off] 启用切换与 Expand all/Collapse all、同父级 Up/Down 排序和拖拽改父级/拖到空白处回到根级，并通过环检测拒绝非法层级；Shift/Ctrl+点击行或视口对象可累加/移除选择，Multi 开关启用后普通点击也可切换，Ctrl+A 全选；所有选中对象显示独立 AABB 线框；Delete/Duplicate 对全部选择生效，多选 gizmo 位于选择中心并对全部选择做平移/旋转/缩放，检查器编辑主选择；当前视口支持 View camera 按选中 Camera 的世界朝向对齐并同步 FOV；鼠标
  右键（或 W/E/R 下左键）拖拽轨道/滚轮缩放，并对所有预览对象做 GPU 场景点选（CPU 回退）同步层级选择；选中实体显示世界坐标 X/Y/Z 变换 gizmo，W/E/R 切换移动/旋转/缩放，拖拽轴手柄沿轴操作并作为一个 Undo 步骤提交；New scene 清空场景并重建 Scene/Player 根；Add/Delete/Duplicate 通过
  `EditorEntityOps` 和 CommandBuffer 增删/浅拷贝实体（Delete 递归删除子节点；增删/浅拷贝/重挂/组件/变换编辑均可 Undo/Redo，PIE 激活时暂停）。
- Sprite：`SpriteAsset` 可从资产浏览器拖入场景生成带 `Name`/`LocalTransform`/`SpriteRenderer`
  的实体；Inspector 可编辑 sprite GUID、color、flip、alpha clip/cutoff、sorting layer/order、
  renderer priority、light layer mask、阴影、`size`、draw mode（Simple/Sliced/Tiled）、
  tile mode（Continuous/Adaptive）与 sort point（Center/Pivot），并从选中 `SpriteAsset`
  回填 GUID；Inspector 同时显示所选 sprite 的 9-slice border 数值和 L/B/R/T 预览线。视口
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
  局部归一化坐标并随 `.spritesheet` v5 保存。Secondary Textures 面板可添加/删除
  最多 8 个 name + texture path 条目，名字唯一并拒绝 `_MainTex`/`_AlphaTex`。
  Bones 面板按 sprite 维护最多 256 根骨骼，可添加根/子骨骼、编辑 name/parent/
  local position/rotation/length、删除叶节点；画布绘制骨骼并支持 Bone 工具拖拽
  head、右键删除。Atlas 面板可配置 page max size/padding、Pack 并预览分页 rect。
  Secondary Texture/Bone/Atlas 编辑均随 Undo/Redo/Apply/Revert 保存。
  `hbn::editor::SpriteSheetDocument`/`EditorSpriteEditor` 保持纯 C++，JSON 往返、
  切片、模型编辑和命令历史可单测。完整操作说明和 `.spritesheet` v5 字段见
  `docs/26-sprite-pipeline.md`。
- Sprite Editor 扩展底座：`SpriteEditorDataProvider` 抽象出文档读写、sprite rect、
  apply/revert 与按 id 取子 provider；`SpriteSheetDataProvider` 同时实现
  `SpriteSecondaryTextureDataProvider`、`SpriteBoneDataProvider`
  （id `bones`）和 `SpriteAtlasDataProvider`（id `atlas`）。`SpriteEditorModule`/`SpriteEditorModuleRegistry`
  提供模块注册、依赖数据校验、激活/停用与 apply/revert 生命周期，测试可用自定义
  module 注册，不依赖 ImGui。绘制和现有内置工具仍由编辑器窗口负责。
- 默认 Sprite 资产：Assets 面板 `Create Sprite` 菜单生成
  Square/Circle/Capsule/Hexagon Flat-Top/9-Sliced、Static Sprite、Dynamic Sprite、
  Sprite Mask 的 `.tga` + `.spritesheet` v5 源资产；自动写入匹配的 outline/physics
  shape，9-Sliced 写 16px border，Sprite Mask 不写 physics shape。Static/Dynamic/
  Mask 当前是源资产模板，2D 物理对象和运行时遮罩接入留到后续里程碑；同名文件
  自动追加数字后缀而不覆盖。
- ImGui 壳：编辑器初始化 `hbg::DebugUI`，启用 `ImGuiConfigFlags_DockingEnable`；主菜单栏、工具栏、Hierarchy/Scene/Assets/Console 页签、Viewport 与 Inspector 全部由 ImGui 绘制并可停靠，布局保存到 `editor-layout.ini`，`View -> Reset layout` 重建默认布局；F1 仍可打开 hdrp-bgfx 调试面板。HBG/ecs-graphics 构建中，Viewport 通过 `RenderDevice::setViewportRenderTarget` 渲染到独立 RGBA8 纹理，并用 `DebugUI::setExternalTexture` 在 ImGui 中显示；缩放/停靠时按窗口内容区域重建渲染目标。该路径依赖 ecs-graphics checkout 中的 `ForwardRenderer::setBackbufferTarget`、`PostProcessChain::addFinalPass` 目标纹理参数和 `DebugUI::setExternalTexture`。HDRP 回退构建仍使用整窗渲染，不创建可停靠 Viewport。
- C# 声明式 UI 原型：`Hobi.Editor.UI` 通过 nethost 加载，`EditorUi.Build(IntPtr, IntPtr, int)` 返回 UTF-8 JSON；编辑器解析 `title/sections/rows` 并绘制 ImGui。`C# Tools` 与 Panels 同组停靠，按钮复用现有 editor action id；当前每次编辑 C# 后需重启编辑器，未实现热重载。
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
  `.vfx.json`，选中后显示 effect 名称/发射率/寿命/粒子上限/时长或解析错误，并可用
  `Use selected VFX asset` 填入相对 assetPath，或直接 Add/drag 到场景生成带
  `assetPath` 的 VfxEmitter。

## 2. 面板（beta）

| 面板 | 内容 | 依赖 |
|---|---|---|
| 层级 | 实体树、搜索、拖拽改父级、多选、启用/禁用 | World/Name/Parent |
| 检查器 | `entt::meta` 自动生成控件；组件增删；资产引用选择器 | meta/ComponentBinder |
| 视口 | 渲染结果纹理、相机选择、gizmo、网格/线框/统计叠加 | RenderService |
| 资产浏览器 | Parcel manifest 列表、搜索、选择、递归依赖树、MeshAsset 按钮/拖拽添加、`.hbnprefab` 扫描/PrefabAsset 实例化；SpriteSheet 子 Sprite 按 `source#id` 分组；Texture/Sheet 可打开 Sprite Editor；`Create Sprite` 生成默认源资产 | AssetService |
| Sprite Editor | 纹理画布缩放/平移/网格、rect/pivot/border 编辑、Outline/Physics 多边形顶点增删改、Secondary Textures 编辑、Bones 编辑与画布拖拽、Atlas 设置/Pack/分页预览、Grid 切片、Undo/Redo、Apply/Revert、保存 `.spritesheet` v5；数据 provider/module 扩展接口 | EditorSpriteEditor |
| SpriteRenderer Inspector | draw mode、size、tile mode、sort point、9-slice border 数值与预览、运行时几何预览 | EditorInspector |
| 控制台 | 分级日志、过滤、堆栈 | Diagnostics |
| 统计 | 帧时间、draw call、批次数、实例数、内存、资产加载队列 | RenderService/AssetService |
| 打包 | 选择输出目录，调用 `hbn_packager` 并显示结果 | 编辑器 Package 面板已接 |
| 插件（规划） | 插件列表/状态/启用/加载/卸载/热重载/错误与泄漏报告 | `docs/28`；未实现 |
| 设置 | 渲染质量、音频设备、脚本项目路径 | 配置 schema |

## 3. PIE（Play In Editor）

1. 进入：克隆编辑 World（实体 + 组件 + 资产引用）到运行 World；启动脚本域；切输入焦点到视口。
2. 运行：编辑器 UI 仍可查看统计，但默认不修改运行 World；断点式暂停可后置。
3. 停止：销毁运行 World；恢复编辑 World；脚本域卸载；资产引用还原。
4. 克隆策略：beta 采用深拷贝组件（POD/容器），资产句柄共享；不复制外部资源。
5. 失败：PIE 启动失败保留编辑 World 并弹出错误。

## 4. Undo/Redo

- 命令栈，统一 `EditorCommand{ undo(), redo() }`；变换使用直接写回命令，结构/组件编辑使用
  `EditorSceneSnapshot` 快照命令（保留 PersistentId）；Prefab 创建/实例化与独立 Prefab World 编辑已接（内存模板/staging World，命令缓冲；切换模式时清空历史）。
  结构变更经 CommandBuffer 立即 flush（编辑期）。
- 支持：变换、Name/Layer/Disabled/Script/MeshRenderer（含材质 GUID/submesh slot 覆盖预览）/Camera/Light/AudioSource/AudioListener/AudioReverbZone/Decal/ReflectionProbe/LocalFog/RigidBody/Collider/CompoundCollider/CharacterController/Joint/WheeledVehicle/Ragdoll/Animation/Morph/VfxEmitter 修改、实体创建/递归删除/浅拷贝/改父级/同父级排序。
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
