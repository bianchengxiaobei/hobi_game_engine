# 22 编辑器手册

本文是 `hobi_editor` 的日常使用入口；实现细节、验收项与内部结构见
`docs/10-editor.md`。

## 1. 启动

```powershell
.\build\win-release\editor\Release\hobi_editor.exe `
  --assets-root=<package-root> `
  --package=<package-name>
```

可选参数：

- `--project=<dir|hobi.project.json>`：目录自动追加 `hobi.project.json`；加载后读取 scene、Assets source/cooked/database、package 输出、脚本和 packager/game 路径，显式参数仍优先。未配置项目 toolchain 时读取编辑器同目录或项目根 `hobi_toolchain.json`；`renderer` 仅接受 `ecs`/`hdrp`/`stub`，`scripting.bootstrap` 与 `scripting.runtimeConfig` 必须同时配置。
- `--scene-file=<path>`：启动加载 `.hbnscene`。
- `--world-file=<path>`：启动加载 `.hbnworld`，在 Panels/World 页签显示 cell 列表。
- `--plugin=<path>`（可重复）、`--plugin-manifest=<path>`、`--no-plugins`：启动加载动态插件；PIE 继承启用列表。
- `--script-assembly=`、`--script-runtime-config=`、`--script-bootstrap=`：脚本。
- `--editor-ui-assembly=`、`--editor-ui-host-assembly=`、`--editor-ui-runtime-config=`：C# Tools 程序集；默认读取可执行文件同目录的 `Hobi.Editor.UI.dll`、`Hobi.Editor.UI.Bootstrap.dll` 和 `Hobi.Editor.UI.Bootstrap.runtimeconfig.json`。`--editor-ui-runtime-config` 指定 bootstrap 的 runtime config。
- `--packager=`、`--game-exe=`、`--package-output=`：Package 面板。
- `--editor-language=<tag>`、`--editor-l10n=<path>`：编辑器 UI 语言与文案表；默认按系统语言并读取 `editor-settings.ini`。
- `--editor-font=<path>`：编辑器 CJK 字体；缺省按内置候选、系统字体顺序查找。
- `--localization-root=<path>`：本地化项目目录；默认 `<source-root>/localization`。
- `--frames=`、`--width=`、`--height=`：有界启动/冒烟。
- `--save-scene-on-exit`：退出时保存当前场景。

## 2. 界面

- **顶部菜单**：File/Edit/View/Play/Tools/Help；包含场景、Undo/Redo、面板显隐、Reset layout、PIE 和脚本工具。
- **顶部工具栏**：脚本编译/热重载、PIE、gizmo 模式与坐标空间、多选、Undo/Redo、视口相机控制、状态和统计。
- **布局**：Viewport、Panels 与 Inspector 都是独立 ImGui 窗口，可拖拽标题栏、停靠、拆分、浮动或关闭；布局自动保存到工作目录的 `editor-layout.ini`，`View -> Reset layout` 恢复默认。编辑器语言保存在工作目录的 `editor-settings.ini`，首次启动跟随系统语言（中文需要 CJK 字体）。
- **Viewport**：渲染场景、相机导航（右键拖拽或 W/E/R 下左键拖拽旋转、滚轮上滚放大/下滚缩小、F 聚焦）、选择、gizmo、框选、拖放资产。HBG/ecs-graphics 构建中 Viewport 渲染到独立纹理，因此可以像其他面板一样停靠/拖拽，输入与拾取按窗口内容区域映射。
- **Hierarchy tab**：场景树、过滤、折叠/展开、启用状态、排序、拖拽改父级。
- **Scene tab**：场景路径与 New/Save/Load、Prefab 创建/实例化/保存/加载/编辑/Apply/Revert/Rebuild/Refresh，以及 Package 输出与打包。
- **Assets tab**：Parcel manifest、过滤、依赖树、Mesh/Prefab 拖入场景与 `Add asset`；同时扫描 `.vfx.json` effect asset，选中时显示 effect 摘要/解析错误；拖入或 Add 会创建带 assetPath 的 VfxEmitter，也可在 Inspector 中一键填入 assetPath。
- **Import tab**：source 列表/状态/筛选、import settings 来源、typed settings 编辑与 Reset、规则、依赖与反向依赖、last import；支持 Reimport selected/Reimport + dependents/Apply rules/Sync package/Reveal；Watch source root 启用 debounce watcher，变更后同步 import、reload manifest，并覆盖已拷贝的 image/material/sprite。
- **Variants tab**：项目 variants/groups draft 的新增、删除、复制、group 成员顺序编辑与 Save project；资产浏览器显示 variantCount，右键 `Variants...` 打开；加载 `<assets-root>/asset_catalog.json` 后可按 asset/group 预览 `AssetVariantService` 切换；未保存 draft 与 import job 状态分开显示。
- **Console tab**：脚本编译与热重载状态、日志、backend/frame/实体/网格统计；命令输入/历史/补全/过滤、`Run`、`Dry run` 与写命令 Undo；可粘贴 JSONL 执行 `Run batch`（`{"cmd","args"}`，支持失败行、Continue on error 与 Dry run batch）；可运行 `gpu.capture`，无 RenderDoc 时返回明确错误。
- **Plugins tab**：插件列表/状态/API/实体/组件字节/系统计数与实体/类型/字节/系统/资产配额、看门狗预算、按类型分配快照、DLL hostRefs/stickyRef/loaded 状态、启用、加载、卸载、热重载和错误显示；detach 崩溃的插件显示为 `(quarantined)`，保留 DLL 与泄漏明细并禁止重载；重载会销毁该插件创建的实体，先 Unload 再重新构建 DLL 可避免 Windows 文件锁。异常/SEH/线程违规/超配额/看门狗超时的插件会标记 `Failed` 并在下一帧停止系统，PIE 不再加载该插件；PIE 使用独立运行 World 的插件实例，停止时 detach 但不 FreeLibrary。
- **World tab**：`--world-file` 加载的 cell 列表、slot/坐标/bounds/scene/terrain/HLOD/alwaysLoaded/pinned；选中 cell 后可 Open/Save/Close 独立编辑。未打包 `.hbns` 直接读写源文件；打包 `.prca` 优先使用同名 sibling `.hbns`，否则在 `--assets-root` 就绪时经 AssetService 读取，Save 写到 sibling `.hbns`，需重新 cook/打包。PIE 播放时按 viewport 相机流送本地 `.hbns` 或（asset root 就绪时）打包 `.prca` cell，并可 Pin/Unpin、Force load/unload 选中 cell；Streaming Debug 区显示状态计数、预算、loadedBytes 和最后错误。
- **Inspector**：实体元数据、组件检查器、Script 属性、材质槽。顶部列出当前实体已挂载的组件（可逐项 `Remove`）；每个组件折叠标题右侧有 attach toggle（勾选即添加、取消即移除），未挂载时标题灰显；展开的已挂载 section 底部也有红色 `Remove <组件>`；`Add component` 后自动展开并滚动到对应 section。
- **Localization tab**：读取/保存 `localization/catalog.json` 与 `<locale>.json`；按 key 显示各语言、缺失/多余/占位符不一致和 RML `data-l10n` 使用状态，支持搜索、添加/删除/重命名、复制默认语言、应用/还原、保存与 Undo/Redo。
- **Input tab**：显示 action/map/binding、当前路径与 override 状态；Reload/Save 重载并原子写 `user/input/bindings.json`，Rebind 捕获键盘/鼠标路径并立即保存，Reset 恢复默认；项目 `input.cooked`/`input.asset` 与 `input.overrides` 由 `hobi.project.json` 解析。
- **C# Tools tab**：默认与 Panels 同组；`Hobi.Editor.UI` 通过 nethost/bootstrap 生成声明式 JSON 模型，C++ 解析后绘制 ImGui，内容在独立子窗口内滚动。当前原型显示选择、实体数、frame、Focus/Add/Duplicate 按钮、实体 Name/Disabled 控件与 `Apply entity changes`、Position/Rotation/Scale 三行 vec3 控件与 `Apply transform`、Components 区域（Attached 列表、Remove 下拉/按钮、Add 下拉/按钮）、以及前 64 个实体的可选列表（点击列表项通过 `hierarchy-<PersistentId>` 命令选中实体），顶部状态行显示 “C# editor UI ready/reloaded”。`Apply entity changes` 写回名称/禁用状态并保留 layer；`Apply transform` 写回 LocalTransform 并进入 Undo；`MeshRenderer` 区域可编辑 mesh/materials/submesh slots、阴影、排序与 light layer，并可用 Mesh 行的 `Pick...`（弹窗内可搜索 address/path/type）或 `Append selected MaterialAsset` 从资产浏览器回填，`Apply MeshRenderer` 复用现有组件写回并进入 Undo；`SpriteRenderer` 区域可编辑 sprite/color/flip/alpha clip/mask interaction/sorting/shadow/size/draw/tile/sort point，并可用 Sprite 行的 `Pick...` 回填，`Apply SpriteRenderer` 复用现有组件写回并进入 Undo；`Camera` 区域可编辑投影、FOV/clip、mag、priority/culling/clear color，`Light` 区域可编辑类型/颜色/强度/范围/锥角/阴影/layer，`AudioSource` 区域可通过 RawFile 资产选择 clip 并编辑 bus/priority/volume/pitch/loop/awake/spatial/distance/rolloff，`AudioListener` 区域可切换 enabled，`AudioReverbZone` 区域可编辑 enabled/preset/priority/transition/half extents，`Decal` 区域可选择 albedo 并编辑 position/rotation/size/color/opacity/layer/channel mask，`ReflectionProbe` 区域可选择 image 并编辑 position/rotation/box extents/blend distance/intensity，`LocalFog` 区域可编辑 shape/falloff/center/rotation/size/albedo/mean free path/anisotropy/fade/mask，`Morph` 区域显示 target names 并编辑 weights，`Animation` 区域编辑 playing/root motion/clip index/speed/time/fade/sequence；`Animation BlendTree` 区域编辑 enabled/sync/mode/parameters/samples；`Animation IK` 区域编辑 rig bones、foot/hand/look-at target 与权重；`Animation LOD` 区域编辑 enabled、full/half/low/cull 距离与 max update stride；`CompoundCollider` 区域编辑 trigger/friction/restitution/layer/mask/parts；`VideoPlayer` 区域编辑路径/clip、播放/静音/字幕、volume/speed、render/aspect/surface 与排序；`Script` 区域编辑 class/enabled、动态属性值并可添加/删除属性；`SpriteMask` 区域编辑 sprite/cutoff/front/back range/enabled；`NavAgent` 区域编辑 type/radius/height/speed/stopping/avoidance/area mask/enabled；`NavMeshVolume` 区域编辑 center/extents/area/source/enabled；`BehaviorTree` 区域编辑 enabled/tick interval 并显示 blackboard；`RigidBody` 区域可编辑 motion/mass/drag/gravity/constraints/interpolation，`Collider` 区域可编辑 shape/size/center/trigger/double sided/friction/restitution/layer/mask，`VfxEmitter` 区域可编辑 effect/asset path、发射/生命周期/速度/重力/尺寸/持续时间、粒子上限/seed、颜色与曲线、soft/unlit/播放、GPU desc 与排序，并可用 `Use selected VFX asset` 回填资产路径，`RigidBody2D`/`Collider2D`/`Joint2D` 区域分别编辑 2D 运动、碰撞体（shape/size/offset/points/friction 等）与关节（connected/kind/anchor/axis/limit/motor/spring），`Joint2D` 的 connected 使用层级实体下拉选择，`Joint` 区域同样通过实体下拉选择 connected，并编辑 Fixed/Hinge/Distance、anchor/axis 与距离/角度限制，`CharacterController` 区域编辑半径/高度/质量/最大推力/坡度/mask/重力，`WheeledVehicle` 区域通过实体下拉选择 chassis，并编辑 up/forward、引擎/差速/防倾杆、torque curve 与 wheels，`Ragdoll` 区域编辑 active/gravity/layer/mask，并为每根骨骼提供 entity/parent 层级下拉和 anchor/radius/half-height/mass 行，可用 `Generate from hierarchy` 生成骨骼，`Apply Camera`/`Apply Light`/`Apply AudioSource`/`Apply RigidBody`/`Apply Collider`/`Apply VfxEmitter`/`Apply RigidBody2D`/`Apply Collider2D`/`Apply Joint2D`/`Apply Joint`/`Apply CharacterController`/`Apply WheeledVehicle`/`Apply Ragdoll`/`Apply AudioListener`/`Apply AudioReverbZone`/`Apply Decal`/`Apply ReflectionProbe`/`Apply LocalFog`/`Apply Morph`/`Apply Animation`/`Apply AnimationBlendTree`/`Apply Animation IK`/`Apply AnimationLOD`/`Apply CompoundCollider`/`Apply VideoPlayer`/`Apply Script`/`Apply Script Properties`/`Apply SpriteMask`/`Apply NavAgent`/`Apply NavMeshVolume`/`Apply BehaviorTree` 复用现有组件写回并进入 Undo；Add/Remove component 复用现有组件检查器逻辑并进入 Undo。输入框编辑在面板刷新前保留，选择实体或执行修改后重新从场景读取。修改 `managed/Hobi.Editor.UI` 后构建 managed target：`cmake --build build\render-smoke --config Release --target hobi_editor_csharp_ui_assets`；编辑器检测到新 DLL 后自动重载，无需重启。修改 `Hobi.Editor.UI.Bootstrap` 仍需重启。
- **ImGui Debug**：`F1` 切换 hdrp-bgfx 调试面板。

## 3. 快捷键

| 按键 | 功能 |
|---|---|
| `W` / `E` / `R` | 移动 / 旋转 / 缩放 gizmo |
| `Q` | 选择模式（隐藏 gizmo，支持框选） |
| `F` | 聚焦选中对象 |
| `L` | 切换局部/世界坐标 |
| `Delete` | 删除选中 |
| `Ctrl+D` | 复制选中 |
| `Ctrl+Z` / `Ctrl+Shift+Z` / `Ctrl+Y` | Undo / Redo |
| `Ctrl+A` | 全选 |
| `Ctrl+S` / `Ctrl+O` | 保存 / 打开场景 |
| `F5` / `Shift+F5` | Play / Stop PIE |
| `Esc` | 停止 PIE |
| `F1` | 切换 hdrp-bgfx 调试面板（Editor Debug/Docking 停靠层始终可用） |
| `Ctrl+F11` | 请求捕获下一帧 GPU（RenderDoc；不可用时忽略并提示） |
| `Shift` 拖拽 | 按当前 gizmo 步长吸附 |

Shift/Ctrl 点击层级行或视口对象可累加/移除选择；Multi 开关启用后普通点击也可切换。

## 4. 场景编辑

1. 在 Hierarchy 选择实体；Inspector 修改 Name/Layer/Disabled、LocalTransform 和组件。
2. 用 `W/E/R` 在视口拖拽轴手柄；一次拖拽作为一个 Undo 步骤。
3. 添加/删除组件：Inspector 组件区选择类型后 Add/Remove；CharacterController 可配置半径/高度/质量/最大推力/坡度/层掩码/重力；Joint 可配置目标实体、Fixed/Hinge/Distance、锚点、轴和距离/角度限制；Collider shape 0=Box/1=Sphere/2=Capsule/3=Mesh/4=ConvexHull；选择 Mesh 时可设置 Double Sided (1/0)，Mesh/ConvexHull 由 SceneResolve 生成 MeshCollision（凸包退化时物理侧回退 Box）；Collider 与 CompoundCollider 互斥，CompoundCollider 支持 trigger/friction/restitution/layer/mask 以及 parts 文本（每 part 10 个数：shape 0=Box/1=Sphere/2=Capsule、center xyz、rotation xyz（度）、size xyz，用 `;` 分隔），并可用 Add Part/Remove Last Part 增删；ConvexHull part 由离线 `hbn_convex_decomposer` 生成并通过运行时 `applyConvexDecomposition` 装载，不在编辑器 parts 文本中编辑；WheeledVehicle 可配置底盘实体、up/forward、最大俯仰横滚角、引擎扭矩/怠速/最高 RPM、扭矩曲线、差速器左右分配、防倾杆刚度和轮组（新格式每轮 14 个数：位置 xyz、半径、宽度、悬挂 min/max、是否转向、最大转向角/刹车扭矩/手刹扭矩/悬挂频率/悬挂阻尼/轮胎摩擦；旧的 8 数格式仍可读）；Ragdoll 可配置 active/重力、layer/mask 和骨骼列表（每骨 8 个数：entity、parent、anchor xyz、半径、半高、质量），并可点 `Generate from hierarchy` 从选中子树生成骨骼与锚点。
4. Script 属性：选择带 `Script` 的实体，在 Script 区编辑/增删 `ScriptProperty`。
5. New scene 清空场景并重建 `Scene`/`Player` 根；View camera 按选中 Camera 对齐视口。
6. 多选时 gizmo 位于选择中心，对全部选择生效；所有选中对象显示 AABB 线框。

### 4.1 Console 命令

1. 在 Console 输入框输入 `entity.*`、`component.*` 等命令，`Run` 执行，`Dry run` 只校验。
2. 写命令执行前后拍场景快照，单条命令进入 `EditorCommandStack`，可用 `Ctrl+Z` 撤销。
3. 点击 `Run batch` 打开 JSONL 弹窗；每行一个 `{"cmd":"...","args":{...}}`。成功写命令各自形成
   Undo 步骤；失败显示行号，可勾选 `Continue on error` 或先用 `Dry run batch` 跳过写命令。
4. 场景级操作仍优先使用现有按钮；PIE 活动时结构性写命令暂停。

## 5. PIE

- `F5` 从当前编辑 World 复制独立 play World，脚本在 play World 中 tick。
- `Shift+F5` 或 `Esc` 停止；编辑数据不被 PIE 修改。
- PIE 活动时禁止 New scene、资产插入、Prefab 操作和结构性 Undo；先 Stop。
- 脚本服务不可用时 PIE 会拒绝启动并显示原因。
- PIE 使用项目 `input.cooked`/`input.asset`（缺失时回退内置资产）初始化 headless InputService；WASD、Space 和鼠标左键经同一动作资产映射写入脚本 `Input`，文本输入获得焦点时暂停游戏输入，Stop 后清空脚本输入状态。
- PIE 脚本可通过 `UiDocument` 加载/查找/读写 UI 元素并订阅点击/值变更；数据变量必须在目标文档加载前用 `Ui.BindData` 声明，reload 后可调用 `Ui.RebindAll()` 恢复订阅。

## 6. 资产与 Prefab

- Asset browser 读取 Parcel manifest；支持大小写不敏感过滤和依赖树。
- MeshAsset 可点击插入或拖到视口地面点；有 Undo 和 drop preview。
- PrefabAsset 可拖入/点击实例化；`.hbnprefab` 由 Prefab 面板创建/保存/加载。
- Edit prefab 进入独立 staging World；Exit 返回场景。Apply/Revert 把实例属性写回/恢复
  模板；嵌套实例按 GUID 层级匹配。
- Refresh nested 从配置的 assets root 解析嵌套模板并重建顶层嵌套实例。

## 7. 材质

- `.hbnmaterial` 无渲染文档由 `MaterialDocument` 拥有：支持全字段、5 个纹理槽/sampler、features、parent、命名 variants、Undo/Redo 与 `.hbnmaterial` 文本/文件保存重开。
- Panels 的 **Material** tab 提供材质编辑：New/Open/Save、字段/surface/advanced、纹理槽与 sampler、parent、variant 添加/删除及 override 编辑；完整 editor UI smoke 待完整渲染 editor 构建恢复。
- 当前限制：UI 不灰显 parent 继承字段，不提供变体复制/纹理变体绑定；保存后 import/hot reload 仍由 Import 面板或外部流程触发；DCC 提取/全局替换目前是 headless API（完整 UI 操作后续补）。
- 父材质变更会通过 source dependency graph 将子材质加入同一重导批次；父环由 Parcel material importer 报错。
- DCC MaterialAsset 可提取为 `.hbnmaterial`；全局替换扫描项目内 `.hbnscene`/`.hbnprefab`（含嵌套 prefab 文件），任一文件解析或写入失败时整体回滚。
- 测试：`hbn.editor.material.*` 覆盖文档→Parcel importer 全流程；`hbn.editor.material_extract.*` 覆盖提取/替换。
- MeshRenderer 检查器可设 mesh、阴影/排序/光照层，以及材质与 submesh 材质覆盖。
- 材质槽选择来自资产浏览器的 MaterialAsset；`mesh-material-add` 添加/替换槽。
- 覆盖材质在预览中克隆 submesh 并缓存，不改 Parcel 资产本体。

## 8. 打包

- Package 面板读取 `--packager`/`--game-exe`/`--assets-root`/`--package`；
  设置输出目录后 Build。
- 日志显示 packager stdout/stderr 与退出码；生成 `package.json`、`run.bat`、
  运行时 DLL、资产和可选脚本。Packager 已支持 `--input-asset` 把 cooked input
  复制到包内 `input/` 并写入 `package.json`/`run.bat`。
- `asset pack`/`asset sync` 在 cook 输出根生成 schema-1 `asset_catalog.json`
  （按 logical GUID 分组 default/variant，按 GUID/group/LOD 稳定排序），
  `hbn_packager` 随 assets 原样复制到包内。
- 发布演练与符号见 `docs/19-release-rehearsal.md`。

实现状态（2026-12-04）：Input Actions 面板（绑定树、捕获重绑定、覆盖保存）尚未绘制，
属 IN2-035；当前输入重绑定/持久化已在原生 `InputService` 可用，可由 CLI/后续面板复用。

## 9. 已知限制

- 视口点选使用 GPU ID pass（scene pick）；无回读结果时回退 CPU AABB/三角形拾取。
- 编辑器全部面板由 ImGui 绘制（顶部工具栏 + Hierarchy/Scene/Assets/Console/World 页签 + Inspector）；F1 打开 hdrp-bgfx 调试面板。
- 资产真实网格预览依赖 manifest 中存在 MeshAsset/MaterialAsset；`MeshRenderer` 的资产缺失时保留 cube 代理。没有 `MeshRenderer`/`SpriteRenderer` 的空实体不绘制网格，只在选中时显示 AABB/gizmo。
- Cell Editor 对 `.prca` cell 需要 sibling `.hbns` 或 `--assets-root` 初始化 AssetService；AssetService 路径的 Save 写 sibling `.hbns` 源文件，不会原地修改 cooked 包。PIE streaming 对 `.prca` world 同样需要 `--assets-root`。
- 多视口、Timeline/视频预览、材质节点编辑不在 beta 范围。
- 动画图/Clip/Humanoid/AvatarMask 与原生 Timeline 编辑器为后 Beta P1 规划；当前动画仍只有 Inspector 数值字段。需求、数据契约与任务见 `docs/47-animation-editor.md`、`docs/48-timeline-editor.md`、`docs/49-animation-timeline-workplan.md`。

