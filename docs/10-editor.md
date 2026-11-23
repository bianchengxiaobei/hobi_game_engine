# 10 编辑器

## 1. 形态

- 单进程内嵌 ImGui 编辑器，与运行时共享 `hbn::World` 类型与模块，但 **PIE 使用独立 World**。
- 依赖：`imgui` + `imgui_docking`（本地已有）；gizmo 使用 vendored ImGuizmo（MIT）或自研最小实现。
- 编辑器作为可选模块 `hbn_editor`，发布运行时构建可关闭。

## 2. 面板（beta）

| 面板 | 内容 | 依赖 |
|---|---|---|
| 层级 | 实体树、搜索、拖拽改父级、启用/禁用 | World/Name/Parent |
| 检查器 | `entt::meta` 自动生成控件；组件增删；资产引用选择器 | meta/ComponentBinder |
| 视口 | 渲染结果纹理、相机选择、gizmo、网格/线框/统计叠加 | RenderService |
| 资产浏览器 | Parcel manifest 树、搜索、依赖、拖入场景 | AssetService |
| 控制台 | 分级日志、过滤、堆栈 | Diagnostics |
| 统计 | 帧时间、draw call、批次数、实例数、内存、资产加载队列 | RenderService/AssetService |
| 打包 | 选择场景/平台/输出目录，调用打包工具并显示进度 | Packager |
| 设置 | 渲染质量、音频设备、脚本项目路径 | 配置 schema |

## 3. PIE（Play In Editor）

1. 进入：克隆编辑 World（实体 + 组件 + 资产引用）到运行 World；启动脚本域；切输入焦点到视口。
2. 运行：编辑器 UI 仍可查看统计，但默认不修改运行 World；断点式暂停可后置。
3. 停止：销毁运行 World；恢复编辑 World；脚本域卸载；资产引用还原。
4. 克隆策略：beta 采用深拷贝组件（POD/容器），资产句柄共享；不复制外部资源。
5. 失败：PIE 启动失败保留编辑 World 并弹出错误。

## 4. Undo/Redo

- 命令栈，统一 `EditorCommand{ do(), undo() }`；结构变更经 CommandBuffer 立即 flush（编辑期）。
- 属性编辑合并为一次命令（拖拽结束提交）。
- 支持：变换、组件增删、字段修改、实体创建/销毁、重命名、改父级、Prefab 实例化。
- 上限 200 条；超限丢弃最旧；保存时清空。
- 与 PIE 隔离：PIE 中的修改不进入编辑 Undo 栈。

## 5. 选择与 Gizmo

- 选择：层级点击 + 视口点击（`ForwardRenderer::requestPick` 读回 slot -> `RenderWorld` -> `PersistentId`）。
- Gizmo 模式：移动/旋转/缩放/本地或世界坐标；吸附可配置。
- 多选：beta 支持框选与 Shift 追加；gizmo 作用于中心点。
- 变换写回：修改 `LocalTransform` 并标记 `DirtyTransform`。

## 6. Prefab（beta 基础版）

- 打开 Prefab：切换到独立 World，显示 Prefab 根实体。
- 保存：写回 Prefab 模板（场景子集），刷新主场景实例。
- 实例化：拖入层级或资产浏览器。
- 属性覆盖与嵌套 Prefab 后置。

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

| 快捷键 | 功能 |
|---|---|
| W/E/R | 移动/旋转/缩放 |
| Q | 选择 |
| F | 聚焦选中 |
| Ctrl+Z / Ctrl+Y | Undo/Redo |
| Ctrl+S | 保存场景 |
| Ctrl+O | 打开场景 |
| F5 | 进入 PIE |
| Shift+F5 / Esc | 停止 PIE |
| Ctrl+D | 复制实体 |
| Delete | 删除实体 |

## 10. 验收

1. 新建场景 -> 拖入模型 -> 摆位 -> 加相机/灯 -> 加脚本 -> PIE -> 打包，全流程无命令行。
2. 编辑操作全部可 Undo/Redo，且保存后重开一致。
3. 视口点击选择与层级选择双向同步。
4. PIE 进入/退出 10 次无泄漏、无实体残留。
5. 打包产物可从干净目录启动并运行示例场景。
