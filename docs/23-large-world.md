# 23 大世界：地形 / 水 / 植被 / HLOD / 世界分区（规划）

状态：**规划中（2026-11-30），未实现**。本文覆盖 `docs/16-post-beta-backlog.md`
第 3-6 项，并给出可执行的阶段拆分、模块边界、数据格式、验收与风险。
实现前先完成第 8 节的待决项；任何推翻 `docs/01-decisions.md` 的选择都必须新增决策记录。

## 1. 目标与范围

### 1.1 目标

以单人可维护为前提，先做「可玩的大世界垂直切片」，再逐项补齐：

- **世界规模**：4 km × 4 km 连续世界，128 m 流式单元格，约 32 × 32 = 1024 cells；
  运行时同时活跃 25-49 cells。
- **流式**：相机/玩家移动时异步加载、激活、卸载 cell；主线程 streaming 更新
  p95 ≤ 2 ms，cell 切换不产生 > 10 ms 的帧尖峰；退出无资产/实体泄漏。
- **世界生产**：`hbn_world_bake --partition` 从单场景按实体 bounds 自动切 cell，
  跨 cell 引用重写，输出确定、可重复（D032，LW1）。
- **纹理驻留**：轻量 mip 驻留 + 显存预算提前到 LW3（D032），双端实现；
  完整 per-mip IO/虚拟纹理后置。
- **地形**：heightfield 分块、4 级 LOD、无缝拼接、Jolt heightfield 碰撞、
  可绘制 splat 层；编辑器可刷高度/斜坡/层权重。
- **植被**：按密度图确定性散布、分块合批/LOD、距离剔除、风参数预留；
  编辑器可绘制密度。
- **水**：水体 volume、水面网格、深浅色/岸边融合；高级反射/折射按渲染器能力分阶段。
- **HLOD**：离线烘焙合并代理，未加载或远距离 cell 用代理渲染，加载完成后无缝切换。
- **编辑器**：世界分区面板、cell 编辑/保存、地形/植被/水编辑、HLOD 烘焙、PIE 流式预览。
- **渲染后端**：ecs-graphics 与 hdrp-bgfx 都支持大世界；Tier 1 双端一致，
  Tier 2 按能力矩阵双端实现并各跑 golden（D031）。
- **打包**：`.hbnworld` + cell 场景 + 地形/植被/水/HLOD 资产可打进 Parcel 包，
  打包产物可独立运行。
- **模块禁用矩阵**：大世界模块全部关闭时，现有单场景 runtime / PIE / 打包行为不变；
  `hbn_min` 不依赖任何大世界模块。

### 1.2 本里程碑非目标

- 导航网格/AI、网络同步、海洋大尺度模拟、地形 GPU 虚拟纹理、植被生态模拟。
- 光追、Nanite 类虚拟几何、Mesh Shader、DDGI（`docs/00` §3.3 已列为非目标）。
- 完整多视口、HDR 输出；属于 `docs/16` 第 12 项。完整 per-mip IO/虚拟纹理后置；
  轻量 mip 驻留/显存预算已由 D032 纳入 LW3，不再是可选项。
- 运行时地形雕刻/植被编辑（编辑器改资产，运行时只读）。
- 运行时玩家存档/增量存档；本里程碑只做编辑器 cell 保存与场景写回。
- 世界坐标重定基（origin rebasing）/超大世界（> 10 km）；4 km 目标在 float32 下安全，
  超过 10 km 时单独立项（D-LW10）。

### 1.3 验收基线

1. 示例世界 `world/open_world`：4 km 地形 + 4 个植被层 + 3 个水体 + 100+ cell。
2. 相机沿 2 km 路线移动：cell 异步加载/卸载，无 > 10 ms 帧尖峰，无泄漏；
   连续 10 次 PIE 进入/退出无实体残留。
3. cell 反复加载 1000 次：`PersistentId` 稳定、资产零泄漏、物理 body 零残留。
4. 地形边界接缝截图通过；HLOD 代理与原 cell 在切换距离内视觉一致（golden/容差）。
5. 关闭 streaming/terrain/vegetation/water 任一模块，剩余构建与单场景测试通过。
6. 打包产物在干净目录启动，加载示例世界并运行 5 分钟不崩溃、无持续内存增长。
7. ecs-graphics D3D11/Vulkan + hdrp-bgfx D3D11 双后端矩阵：Tier 1 全部通过；
   Tier 2 缺失能力时按文档化 fallback 通过；hdrp-bgfx Vulkan 验证通过后纳入矩阵。
8. 单场景 partition 可重复生成 32×32 cells；纹理 mip 驻留/上传预算达标。

## 2. 现状与约束

### 2.1 可直接复用的基础

| 能力 | 现状 |
|---|---|
| 资产异步/预算 | `AssetService` 已封装 Parcel 异步加载、优先级、帧预算、泄漏报告（`docs/06` §2） |
| 场景 | `SceneLoader` 已映射 22 类组件；`SceneWriter` 支持原子保存与版本迁移（`docs/06` §4-7） |
| 实体 ID | `PersistentId` u64；`SceneLoader` 沿用 Parcel `SceneEntityId`，加载后推进分配器（`src/scene/scene_loader.cpp:834-975`） |
| 实例化 | `Prefab::instantiateDeferred` 已支持通过 `CommandBuffer` 延迟创建并重映射引用（`include/hbn/scene/prefab.hpp:57-60`） |
| 渲染 | ECS 批处理、GPU compaction、GPU skin/morph、Hi-Z 遮挡、1M 静态基准（`docs/05`） |
| LOD 类型 | `hbg::ecs` LOD 组件经 `hbn::components` 导出；`hbn::render::LODSystem` 在 `updateLocalToWorld` 后刷新 LODRange/组参考点（`include/hbn/render/lod_system.hpp`） |
| 物理 | Jolt 刚体/角色/约束/车辆/布娃娃/Mesh 碰撞；**无 heightfield**（`docs/13` 物理节） |
| 编辑器 | 层级/检查器/视口/gizmo/PIE/Undo/Prefab/资产/打包；单 World（`docs/10`） |

### 2.2 必须遵守的约束

- 同一运行上下文只有一个 `hbn::World`；cell 是实体集合，不是独立 World
  （PIE 仍用独立 World）。
- 实体/组件结构变更只能经 `CommandBuffer`，EndFrame flush；worker 不得出现 entt 类型。
- 模块只通过公共接口交互；新增模块用 `hbn_module_add`，必须能在其他模块关闭时降级。
- 场景权威格式仍是 Parcel SceneAsset（D016/D023）；不链接 `parcel_hbg`（D025）。
- 渲染后端按 D029 二选一；大世界渲染按 D031 双后端支持，允许为大世界特性修改
  ecs-graphics fork（D002 冻结范围修订，D029 的 VFX 跳过逻辑不变）。
- 地形/水/植被/HLOD 的高级 shader/RT 能力不能由插件注册 pass（`docs/03` §5.2），
  必须走两套渲染器各自的扩展，并由能力矩阵降级。

### 2.3 关键差距

1. **没有流式服务**：`SceneLoader` 一次性实例化整个场景，没有 cell 状态、预算、卸载。
2. **跨场景 ID 冲突**：多个 cell 场景的 Parcel `SceneEntityId` 独立编号，直接加载会冲突
   （`SceneLoader` 对重复 ID 直接失败，`src/scene/scene_loader.cpp:842-846`）。
3. **LOD/HLOD 已接线，双端 golden 未完成**：`LODSystem` 刷新 LOD；
   `HlodProxySystem` + SceneResolve + EcsBridge/RenderSubmit 可绘制代理；打包路径
   按 GUID 加载，本地路径解码 cooked mesh；双端 golden 仍待补。
4. **地形/植被/水数据格式与工具不完整**；Parcel 只有 Mesh/Scene/Raw 等基础资产；
   `.hbnveg`、密度图解码、确定性散布、prototype 合并网格与距离 LOD、species mesh
   异步加载、streaming cell provider、双端 golden、编辑器密度/viewport 笔刷已落地；
   水体 `.hbnwater`、cell provider/runtime、编辑器与 D032 驻留已落地，双端 golden
   仍受外部渲染器初始化问题阻塞。
5. **两套渲染器的大世界 pass**：`RenderAssetRegistry` 的程序化材质已支持
   lit/unlit、透明、baseColor/normal 贴图、metallic/roughness/normalScale；
   Tier 1 用标准材质，Tier 2 地形 splat 已通过双端 external pass + sink 落地，
   场景光接入与法线贴图美术验证待补。
6. **编辑器是单世界**：没有 cell 隔离编辑、世界分区面板、地形/植被/水工具。
7. **没有自动 cell 分区**：单场景 4 km 世界无法直接生成 1024 个 cell 场景；需要
   bounds 切分、跨 cell 引用重写与 alwaysLoaded 规则（D032）。
8. **纹理驻留**：D032 轻量 mip 驻留已落地（见 §6.8），Parcel/程序化 mip chain
   按距离、预算和 LRU 选择驻留 mip；完整 per-mip IO/虚拟纹理仍未实现。

## 3. 总体架构

### 3.1 模块划分

| 模块 | 职责 | 关键依赖 | 默认集成 |
|---|---|---|---|
| `hbn_streaming` | 世界分区资产、cell 状态机、流式加载/卸载、预算、源、HLOD 代理运行时 | core, world, asset, scene | `HBN_ENABLE_STREAMING` |
| `hbn_terrain` | `.hbnterrain`/heightfield/splat 解码、分块网格/LOD/skirt、CPU 高度采样、程序化 mesh 注册、chunk cache、MeshRenderer 与 heightfield 碰撞接线；后续 GPU 卸载 | core, asset, world, scene（当前）；后续 streaming；physics 可选消费 | 当前常驻（解码+网格+采样+渲染/碰撞接线） |
| `hbn_vegetation` | `.hbnveg`/密度图、确定性散布、异步 species mesh、prototype 合并、距离 LOD/剔除、100k 预算、gameplay 碰撞、运行时组合 | core, asset, streaming（runtime）；world private；terrain 可选高度采样 | `HBN_ENABLE_VEGETATION`（默认 ON） |
| `hbn_water` | 水体 volume、水面网格、材质参数、岸边/深度数据 | core, world, asset, scene, streaming, terrain | `HBN_ENABLE_WATER` |
| `hbn_scene`（扩展） | `instantiateDeferred`、ID namespace、可选组件桥 | 现有依赖 | 现有 |
| `hbn_asset`（扩展） | 纹理 mip 驻留/显存预算、cell 资产与 partition 输出 | 现有依赖 | 现有 |
| `hbn_render`（扩展） | 双后端世界能力矩阵、地形/水/植被材质映射、纹理 mip 上传、HLOD/植被渲染路径 | 现有依赖 | 现有 |
| `hbn_physics`（扩展） | Jolt heightfield 碰撞 | 现有依赖 | 现有 |
| `hbn_editor`（扩展） | 世界分区/地形/植被/水/HLOD 面板与 cell 编辑 | 上述模块可选 | 现有 |

依赖方向：

```
editor
  ├── streaming ── terrain ── vegetation
  │        │          └────── water
  │        └── scene ── asset ── world ── core
  ├── render（ecs-graphics / hdrp-bgfx 双后端映射）
  └── physics
```

- 模块之间只通过 `registry.ctx()` 服务和公共头交互。
- `hbn_streaming` 不反向依赖 terrain/vegetation/water；三者实现
  `ICellContentProvider` 并注册到 streaming。
- terrain/vegetation/water 只产出与后端无关的 mesh/material 描述；
  `hbn_asset`/`hbn_render` 负责映射到 ecs-graphics 与 hdrp-bgfx。
- HLOD 运行时放在 `hbn_streaming`（与 cell 激活强耦合）；离线烘焙放 host tool。

### 3.2 运行时数据流

```
.hbnworld (Parcel RawFileAsset)
        │ 加载/解析
        v
WorldPartition（cells、bounds、scene/terrain/veg/water/hlod 引用）
        │
StreamingService ── 源/优先级/预算/状态机 ──> Parcel AssetService（异步）
        │                                         │
        │  cell ready                             │ SceneAsset
        v                                         v
SceneLoader::instantiateDeferred ── CommandBuffer ──> hbn::World
        │
        ├── TerrainSystem（heightfield chunk、mesh、Jolt heightfield）
        ├── VegetationSystem（密度采样、分块合批）
        ├── WaterSystem（volume/surface）
        └── HlodSystem（未加载 cell 的代理）
```

纹理/材质注册到 `RenderAssetRegistry` 时登记 `TextureResidencyService`；
cell 激活与距离变化按预算上传/驱逐 mip（D032）。

### 3.3 帧阶段

| 阶段 | 新增内容 |
|---|---|
| BeginFrame | `AssetService::update`（现有）；`StreamingSystem` 更新源、距离、请求、预算 |
| Update（前置） | `StreamingSystem` 提交 ready cell 的命令；内容 provider 创建/销毁实体 |
| Update | 现有 Timeline/Script/Animator/SceneResolve；新 cell 实体下一帧完成解析 |
| PostTransform | `LODSystem`（通用）、terrain/vegetation/HLOD 的 LOD 选择 |
| Render | 现有 RenderSubmit；地形/植被/水/HLOD 都走普通 `RenderScene` 物体 |
| EndFrame | `CommandBuffer::flush`；cell 激活完成事件；统计 |

cell 从 ready 到可见有 1 帧延迟（EndFrame flush + 下一帧 SceneResolve），这是可接受的；
不允许在系统遍历中直接创建实体。

### 3.4 Cell 状态机

| 状态 | 进入条件 | 主线程工作 | 退出 |
|---|---|---|---|
| `Unloaded` | 初始/卸载完成 | 无 | `Queued` |
| `Queued` | 距离/优先级命中 | 申请 Parcel 异步加载 | `Loading` |
| `Loading` | 资产请求已发出 | 轮询 `AssetService::state` | `Ready` / `Failed` |
| `Ready` | 场景字节/资产就绪 | 按预算排队实例化命令 | `Committing` |
| `Committing` | 命令已入队 | 等 EndFrame flush | `Active` |
| `Active` | 实体已存在 | provider 更新；LOD/物理/音频正常 | `Evicting` |
| `Evicting` | 超出卸载半径/预算 | 排队销毁、释放句柄 | `Unloaded` |
| `Failed` | 资产/解码失败 | 记录错误、保留 HLOD、退避重试 | `Queued` / `Unloaded` |

规则：

- 加载/卸载都有滞回：`loadRadius` < `unloadRadius`，避免边界抖动。
- `pin`（玩家所在 cell、Timeline/脚本显式固定）优先于距离，且不参与预算淘汰。
- 每帧最多发起 N 个请求、实例化 M 个实体、卸载 K 个 cell；默认 N=1、M=512、K=1。
- 失败重试最多 3 次，退避 0.5/1/2 秒；持续失败只保留 HLOD 并上报统计。
- cell 卸载前派发 `CellDeactivating`，让脚本/音频/Timeline 清理外部引用；实体销毁后派发
  `CellUnloaded`。

### 3.5 线程模型

| 线程 | 工作 |
|---|---|
| Main | cell 状态机、实体创建/销毁命令、组件写入、地形高度采样、LOD 选择 |
| Parcel worker / OperationScheduler | SceneAsset 解码、RawFile 读取（沿用 Parcel 现有线程模型，不接触 entt） |
| Terrain job workers（`hbn::jobs`） | chunk 网格/LOD 的顶点与索引并行生成；主线程调用并 join，只处理 POD 顶点/索引数组 |
| Vegetation worker | 密度采样、实例变换/合批数据生成 |
| HLOD 烘焙 | 离线 host tool，进程外执行 |

worker 只输出 POD/字节缓冲；主线程负责创建实体、注册资产、提交 GPU 资源。
`SceneData`/entt 类型不得出现在 worker。

### 3.6 双后端渲染策略（D031）

大世界渲染按 D031 在 ecs-graphics 与 hdrp-bgfx 都是一等公民。分两层实现，避免
Tier 1 被自定义 pass 阻塞，同时给 Tier 2 明确的双端验收：

| 特性 | Tier 1 双端基线 | Tier 2 双端增强 | 能力/降级 |
|---|---|---|---|
| 地形 | 每 chunk baked albedo/normal atlas + 标准 PBR 材质 | 4 层 splat shader + 权重贴图 | `terrainSplat`；缺失用 baked atlas |
| 水 | 水面网格 + 标准透明材质 + 法线/流动贴图 | 平面反射、折射、水下雾 | `waterReflection`/`waterRefraction`；缺失用无反射 |
| 植被 | 32 m 合并 chunk 网格 + 标准材质 | 风 shader、GPU instancing、交叉淡入 | `vegetationWind`/`vegetationInstancing`；缺失用静态合批 |
| HLOD | 合并代理 mesh + 标准材质 | impostor atlas、交叉淡入 | `hlodImpostor`；缺失用 mesh 代理 |
| 纹理驻留 | mip 级上传 + 每 cell 显存预算/淘汰（D032） | per-mip IO / 虚拟纹理（后置） | `textureMipStreaming`；缺失全 mip 上传 |

规则：

- 引擎侧资产/材质描述与后端无关；`hbn_asset` 分别映射到 ecs-graphics 与 hdrp-bgfx。
- Tier 1 先扩展 `hbn_asset::ProceduralMaterialDesc`（lit、albedo/normal/roughness/
  metallic 纹理、透明）并双端映射，避免地形/水被迫依赖后端专属字段。
- 纹理驻留按 D032 进 LW3：`hbn_asset` 保留 Parcel/程序化 mip chain 并执行
  距离/预算/LRU 选择，`RenderAssetRegistry` 以选中 mip 递增 image revision，
  ecs-graphics 与 hdrp-bgfx 走现有纹理更新路径重建，不引入后端专属资产格式。
- `RenderDevice::worldCapabilities()` 暴露 Tier 2 能力；系统按能力选路径，缺失时降级
  并记录一次日志。
- Tier 1 不新增自定义 pass；Tier 2 的 shader/pass 必须在两套后端实现，并各自跑
  golden（ecs-graphics D3D11/Vulkan + hdrp-bgfx D3D11；hdrp Vulkan 验证后纳入）。
  Tier 2 不允许只做单端；能力降级只用于硬件/后端能力不足，不作为省工作量的理由。
- 双端 golden 各自维护；不要求 ecs-graphics 与 hdrp-bgfx 像素一致，只要求同一资产/
  同一特性可用且回退明确。
- `EcsDrawSource` 不向 hdrp 移植；大世界基线用合并 chunk/代理控制对象数，保证两套
  后端在相同资产下可比。
- 修改 ecs-graphics fork 只用于大世界特性，补丁记录到 `patches/`；D002 冻结范围内
  的非大世界改动仍不得顺手修改。

## 4. 实体 ID 策略（D-LW1：核心已落地）

多个 cell 场景直接加载会与现有 `PersistentId` 冲突。建议采用 **cell 槽位命名空间**：

```
PersistentId = (cellSlot << 48) | localId
cellSlot   : 16 bit，0 保留给全局/持久实体；1..65535 由 world manifest 分配
localId    : 48 bit，来自 Parcel SceneEntityId
```

- cellSlot 在 `.hbnworld` 中显式保存，增删 cell 不改变已有 slot。
- 全局实体仍走现有低地址分配器；分配器上限设为 `2^48-1`，避免侵入 cell 命名空间。
- 同一 cell 重新加载得到相同 `PersistentId`，脚本/存档/外部引用稳定。
- `SceneLoader` 新增 `SceneLoadOptions{ uint16_t cellSlot = 0 }`；
  写入 `PersistentId` 时套用命名空间，引用重映射用 `sourceId -> namespacedId`。
- `SceneWriter` 新增按 cellSlot 过滤/剥离命名空间，保证 cell 场景写回原 ID。
- 跨 cell 引用：authoring 时写（cellSlot, sourceId）；当前 `SceneLoader` 只重映射
  同 cell 引用，跨 cell 引用保留 source ID，由 streaming 解析器替换为 namespaced ID；
  目标 cell 未加载时 `lookup` 返回空，脚本必须容忍 `Exists == false`。

备选方案：每次加载重新分配运行时 ID + `(cellGuid, sourceId)` 映射表。实现更简单，但
重载后 ID 变化，存档/脚本外部引用需要额外间接层；不推荐作为首选。

### 4.1 世界尺寸与坐标精度（待决 D-LW10）

- 4 km 世界在 float32 下约 0.5 mm 精度，不需要 origin rebasing；本计划按 4 km 设计。
- 10-20 km 以上会出现明显抖动/深度精度问题，需要相机相对渲染或 origin rebasing；
  这会同时影响 streaming、physics、audio、UI、脚本坐标，不能后补。
- 若未来目标超过 10 km，先新增 D-LW10 并做一次坐标精度 spike，再扩展本计划。

### 4.2 当前实现（2026-11-30）

已落地：

- `include/hbn/core/cell_id.hpp`：`makeCellEntityId` / `toCellEntityId` /
  `cellSlotOf` / `cellLocalIdOf`；16 位槽位 + 48 位本地 ID。
- `hbn::scene::SceneLoadOptions{ cellSlot }` 与 `SceneLoader::instantiate` 重载；
  同一场景可加载到多个 slot，同 cell 的 Joint/WheeledVehicle/Ragdoll/SkinBinding
  引用会重映射；重复 slot 在创建实体前失败。
- `CommandBuffer::createWithId`：流式 cell 需要保留的 ID 可由调用方指定；flush 时
  重复 ID 跳过。
- `hbn_streaming` 骨架（`HBN_ENABLE_STREAMING` 默认 OFF）：
  `WorldPartition` 坐标↔slot、origin/cell bounds/范围查询；`CellState` 合法迁移；
  `planStreaming` 按 load/unload 半径与滞回计算加载/卸载集合。
- `.hbnworld` schema 1 解析：`parseWorldManifest`（Parcel JSON，未知字段忽略，
  校验 schema/grid/slot/streaming/bounds）与 `buildWorldPartition`；无 Parcel 时
  解析返回明确错误，模块仍可用内存版 `WorldPartition`。
- `StreamingService` 同步 MVP：按相机计划加载/卸载 cell、`alwaysLoaded` 常驻、
  失败重试状态、`unloadAll`；通过 `CellSceneProvider` 解耦场景来源。
- `StreamingService::updateAsync` + `AssetCellSceneSource`：AssetService 请求/轮询/
  释放 cell scene；同步 provider 保留给测试与离线工具。Ready 文档经
  `SceneLoader::instantiateDeferred` 排队，命令缓冲 flush 后 cell 才转为 Active。
- `SceneLoader::instantiateDeferred`：先在 staging World 解码（staging 由命令持有到
  flush），再向目标 CommandBuffer 为每个实体排一个 `createWithId`（init 内把组件 move
  到目标），层级/IK 单独回填，并回传创建的实体 ID；EndFrame 后可见。
- `SceneWriter::writeCell/saveCell`：按 cell 过滤实体、剥离槽位前缀、重映射同 cell
  引用；跨 cell 引用明确报错，slot 0 世界实体单独保存。
- cell 生命周期事件：`CellLoadStarted`/`CellLoaded`/`CellUnloaded`/`CellFailed`
  经 `World::events()` 在 EndFrame 派发；Tracy zone `streaming/update` 与
  `streaming/update_async` 已接入。
- `hbn_streaming_bench`（tests/perf）：4×4 cell 相机往返，输出 update/flush/commit
  p50/p95/max 与请求/卸载/推迟计数；CTest `hbn.streaming.bench_stream` 以
  commit p95 + flush p95 为粗门限（Debug 200ms、Release/RelWithDebInfo 16ms）。
- `ICellContentProvider` 注册：`onCellActivating/onCellActive/onCellDeactivating`
  可经 `CommandBuffer` 注入地形/植被等 sidecar 内容，provider 生命周期由调用方持有。
- `bakeWorldPartition`：按顶层实体 XZ 位置分配 cell，后代跟随根；生成确定性
  cell-local ID、每个 cell 的 `SceneData` 与 `WorldManifest`。跨 cell 组件引用
  默认保留完整槽位 ID，并把涉及的 cell 标为 `alwaysLoaded`；
  `CrossCellReferencePolicy::Error` 可改为报错。
- `hbn_world_bake --partition`：读取 `.hbns`，输出 cell `.hbns` 与
  `<name>.hbnworld`；`serializeWorldManifest` 生成可重新解析的 JSON。
  `hbn_world_bake --partition --scene=world.hbns --output=bake --grid=32,32`；
  `hbn_world_bake --demo --grid=2,2 --cell-size=100 --name=demo --output=bake`
  生成每 cell 一个 transform 实体的最小示例，用于 runtime/packager 闭环；
  `--cross-cell=always-loaded|error` 选择跨 cell 引用策略；
  `--unassigned-cell`、`--max-entities-per-cell` 控制未分配/超大实体报告；
  `--max-entities-per-cell` 未指定时取 `streaming.maxInstancesPerFrame`。
- `WorldBakeResult::issues`：`UnassignedEntity`（超出网格并回退到指定 cell）、
  `OversizedCell`（超过实体上限）；烘焙继续，CLI 打印 warning。
- `hbn_world_bake --package=<name>`：把 cell 编码为 Parcel SceneAsset，
  PrefabSource/VFX emitter 元数据另存 RawFileAsset sidecar；经 `parcel::pack` 输出
  `<output>/package/<target>/<name>/<version>`，并把 manifest 复制进包；
  `AssetCellSceneSource` 加载 SceneAsset 后应用 `sceneMetadata` sidecar。
- `hbn_packager --world=<dir|manifest>`：校验 manifest/cell slot/scene 引用及
  local `.hbns` 解码；世界不在 `--assets` 内时复制到 `assets/world/`，并在
  `package.json` 写入 `world` 路径，`run.bat` 自动传 `--world-file`。
- `LODSystem`：新增 `include/hbn/render/lod_system.hpp`，在
  `updateLocalToWorld` 完成后刷新 `LODRange` 与 `LODGroupWorldReferencePoint`；
  `HBN_HAS_HBG` 缺失时 no-op。
- HLOD：新增 `include/hbn/streaming/hlod.hpp` 的 `.hbnhlod` 解析/序列化、
  `selectHlodProxies` 距离/状态过滤与 LOD 选择；`hbn_world_bake --hlod`
  为每个 cell 输出 bounds proxy sidecar。传入 `--hlod-mesh-dir` 时收集静态
  `MeshRenderer`（排除蒙皮/morph/脚本/动画/Disabled），按 material 合并顶点/索引为
  单个 mesh，输出 `.prca` 与 `proxy:"mesh"` cluster。`WorldRuntime` 本地读取
  `.hbnhlod`，打包世界从 AssetService 读取 RawFileAsset `.prca`，每帧更新
  `hlodProxies()`（Active cell 隐藏）。`HlodProxySystem` 为可见 cluster 创建
  `MeshRenderer` 代理实体，按 LOD 更新代理 mesh；传入 AssetService 时按 GUID
  自动加载 mesh/material，并可从本地 `<world>/cooked/meshes` 解码代理 mesh；
  缺失或不可用时回退共享 cube。game world + render 模式在 PostTransform 调
  `updateLocalToWorld`/resolve，
  并通过 `EcsBridge`/`RenderSubmitSystem` 提交；双端 golden 仍未完成。
- `WorldRuntime`：拥有 manifest、partition、streaming source/service；本地
  `.hbns` 或打包 `.prca`（需 AssetService）均由 `update(world, position)` 驱动，
  game 用 `--world`/`--world-file` 和 `--world-position=x,y,z` 接入。
- `--manifest-cache`：`serializeWorldManifestBinary` / `parseWorldManifestBinary`
  输出 `<name>.hbnworldc`；`parseWorldManifestAny` 按 magic 自动识别 JSON/二进制。
- 模块矩阵：`hbn.contract.streaming_matrix` 校验 `HBN_ENABLE_STREAMING`、
  `hbn_streaming` target 与 `modules.json` 一致；`hbn_min` 仍只链接 core。
- `WorldPartitionPanel`：headless 面板模型加载 JSON/二进制 manifest，列出 cell
  的 slot/坐标/bounds/scene/terrain/HLOD/alwaysLoaded/pinned，并从
  `StreamingService` 刷新状态。`hobi_editor --world-file=<path>` 在 Panels/World
  页签显示列表；列表状态只读，选中 cell 后可进入独立 World 编辑。
- `StreamingService::setPinned`：pin 的 cell 忽略相机距离并绕过卸载预算；
  `forceLoad`/`forceUnload` 为下一次 update 的一次性覆盖，force unload 在该次
  update 优先于 pin。
- `WorldPartitionCellEditor`：把 cell 场景按 manifest 路径打开到独立 World，
  实体按 cellSlot 命名空间化；保存走 `SceneWriter::writeCell`。未打包 `.hbns`
  直接读写原文件；打包 `.prca` 优先使用同名 sibling `.hbns`，否则经
  `AssetService` 读取 cooked SceneAsset，保存写到 sibling `.hbns` 源路径，需重新
  cook/打包。编辑器 World 页签提供 Open/Save/Close。
- `LocalCellSceneSource`：编辑器 PIE 从 manifest 目录读取本地 `.hbns` cell；
  manifest 的 cell 为 `.prca` 且 asset root 已初始化时改用
  `AssetCellSceneSource`。两者共用 `loadRadius*cellSize`/`unloadRadius*cellSize`
  配置的 `updateAsync`，停止 PIE 时卸载并清空面板运行时状态。
- 编辑器 World 页签在 PIE streaming 期间提供 pin/unpin 与 force load/unload；
  force unload 会先取消 pin，避免下一帧被 pin 重新加载。
- `StreamingService::stats()` / `lastError()` / `config()`：编辑器 Streaming
  Debug 显示 active/queued/loading/committing/failed/evicting、pin/force 队列、
  请求/卸载/失败计数、每帧预算、loadedBytes 和最后错误。本地 `.hbns` 源报告
  场景+metadata 文件字节；打包源在加载时缓存场景重新编码后的 payload 字节
  （解码后的 SceneAsset 不保留原始文件字节），并加上 metadata 字节。
  `update`/`update_async` 及每 cell activate/evict 均有 Tracy zone。
- 测试：`hbn.core.cell_entity_ids_*`、`hbn.scene.scene_loader_namespaces_*`、
  `hbn.scene.scene_loader_queues_deferred_instantiation`、
  `hbn.world.command_buffer_creates_entities_with_caller_provided_ids`、
   `hbn.streaming.*`，含真实 Parcel 包 + `AssetService` 的
   `hbn.streaming.asset_cell_source_streams_a_packaged_scene`、provider 生命周期
   测试、manifest schema 0→1 迁移/序列化、二进制 manifest cache、partition
    确定性/引用重映射、跨 cell alwaysLoaded 引用解析、未分配/超大实体报告、
    World Partition 面板模型、pin/force load/unload、cell editor 打开/保存
   （`.hbns` 与 `.prca`/AssetService）、
   本地 `.hbns` 流送、Streaming Debug 计数/错误/loadedBytes（含打包场景 payload
   字节）、CLI 文件输出与 Parcel 包经 `AssetService` 加载（含 PrefabSource
   sidecar），以及 4×4 cell 1024 帧移动/卸载无泄漏测试；world package
   manifest/cell 引用校验、WorldRuntime 本地/打包流送测试、`--demo` 多 cell
   bake 测试，以及 `.hbnhlod` 解析/选择、`--hlod` sidecar、`--hlod-mesh-dir`
   静态网格合并、打包 HLOD 读取、Runtime HLOD 选择、`HlodProxySystem` 显隐/LOD
   切换与本地/打包代理 mesh/material 自动加载测试；另有 `hbn_terrain_tests`
   覆盖 `.hbnterrain` 解析/回环、R16/R32 高度图、RGBA8 splat、chunk/LOD/skirt、
   `TerrainService` 采样/LOD 滞回、descriptor+payload 装配置、文件/包内地址解析、
   程序化 mesh 注册/移除、chunk cache 预算、`MeshRenderer` 实体 LOD 切换与
   `HeightFieldCollider` 自动填充；`hbn_terrain_render_smoke` 覆盖 atlas 槽位复用与
   GPU release，`hbn_terrain_lod_render_smoke` 覆盖双端混合 LOD 接缝及 LOD 反转，
   `hbn_terrain_character_render_smoke` 让 CharacterController 实际走上
   `HeightFieldCollider` 并做双端 golden；`hbn_terrain_splat_render_smoke`
   覆盖 Tier 2 四层 albedo/权重贴图 external pass 的 D3D11/Vulkan golden；
   `hbn_asset_tests` 覆盖 mip 距离选择、
   每帧/每 cell 预算、full-mip fallback 与 registry 选中 mip 应用；
   `hbn_physics_tests` 覆盖 Jolt `HeightFieldShape` 射线、刚体落地、角色移动/
   layer mask 与实体移除；`hbn_vegetation_tests` 覆盖 `.hbnveg` 回环、密度图
   解码、确定性散布、坡度/高度过滤、实例预算、chunk 归属、prototype 合并/LOD
   stride、species mesh GUID 解码、内存/文件/异步包密度加载、streaming provider
   生命周期、cell renderer 放置/chunk 注册、material 分组、渲染系统 LOD 切换、
   逐实例 LOD、非法 species lodDistances 拒绝、距离剔除、每帧 mesh 构建预算与
   instanced 100k 实例预算；
   `hbn_vegetation_render_smoke` 覆盖双端 D3D11
   近/远 LOD 与 cell 边界 golden。

仍未完成：水体 W1 双端 golden/编辑器与示例世界；完成前
`HBN_ENABLE_STREAMING` 保持 OFF。

## 5. 数据格式

### 5.1 `.hbnworld`（世界清单）

Parcel `RawFileAsset`/`TextAsset`，JSON v1，引擎侧解析（无新依赖）。示例：

```json
{
  "schema": 1,
  "name": "open_world",
  "origin": [0, 0, 0],
  "cellSize": 128.0,
  "grid": [32, 32],
  "terrainChunkSize": 64.0,
  "settings": {
    "pipeline": "<guid>",
    "frame": "<guid>",
    "postProcess": "<guid>",
    "shadow": "<guid>",
    "volumetricFog": "<guid>",
    "water": "world/open/water_settings"
  },
  "streaming": {
    "loadRadius": 2,
    "unloadRadius": 3,
    "hlodRadius": 12,
    "maxActiveCells": 49,
    "maxRequestsPerFrame": 1,
    "maxInstancesPerFrame": 128,
    "maxUnloadEntitiesPerUpdate": 128,
    "budgetMs": 2.0
  },
  "cells": [
    {
      "id": "cell_0_0",
      "slot": 1,
      "bounds": [0, 0, 0, 128, 512, 128],
      "scene": "world/open/cell_0_0",
      "sceneMetadata": "world/open/meta/cell_0_0",
      "terrain": "world/open/terrain_0_0",
      "vegetation": ["world/open/veg_0_0"],
      "water": ["world/open/water_0_0"],
      "hlod": "world/open/hlod_0_0",
      "alwaysLoaded": false
    }
  ]
}
```

规则：

- `slot` 唯一且稳定；0 保留。
- `scene`/资产字段用 Parcel 地址；运行时经 `AssetService` 解析为 GUID/句柄。
- `sceneMetadata` 可选，指向 RawFileAsset 形式的引擎元数据 sidecar。
- 世界级 settings 只加载一次；cell 场景不再各自携带 settings。
- 版本迁移用 `registerWorldMigration(from, to)`，与场景迁移链分离。
- 编辑器写 JSON；运行时可直接读；`--manifest-cache` 另写 `.hbnworldc`，内容等价。
- `.hbnworldc` 二进制版本为 3（新增世界级 `settings.water` 引用）；版本 2 缓存仍可
  读取，版本 1 会被拒绝，需要重新生成。
- 当前 `parseWorldManifest` 已实现 schema 1 校验；`buildWorldPartition` 按 `slot`
  反推 cell 坐标并填充运行时分区。`bounds` 已解析保留，暂不作为加载依据。
- `streaming.maxInstancesPerFrame` 接入 `StreamingServiceConfig::maxCommitEntitiesPerUpdate`：
  配置了时间预算时，它是**单 cell 内每个 slice 的实体上限**，也是 EndFrame flush 的
  实际上限；建议 ≤128，超过 128 的 cell 会自动分片（deferred 次数增加）。未配置
  时间预算时保留整 cell 准入语义（一次更新至少推进一个 cell）。超预算的 cell 保持
  `Loading`，已提交的片段先 flush，剩余实体在后续更新继续。
- `streaming.budgetMs` 接入 `StreamingServiceConfig::maxCommitMsPerUpdate`：`updateAsync`
  用 `SceneLoader::beginDeferred`/`SceneDeferredCommit` 在单个 cell 内按实体/时间切片
  decode+queue；每次至少推进一个实体，所有实体完成后再统一回填 Parent/Children。
  服务层预算覆盖 source poll、beginDeferred/staging prepare、decode 与命令排队；单次
  poll/prepare/queue 不可中断，因此首帧仍可能超过预算。`SceneDeferredCommit::commit`
  内部的 maxMs 只限制 decode，队列写入在该限制之外；EndFrame flush 不计入服务层预算。
  未配置时间预算时保持“后续 cell 让行”的旧行为。
- `StreamingStats` 额外报告 `maxCommitMs`（自 `reset` 以来的提交耗时峰值）、
  `residentCells`（Active/Loading/Committing）、`oversizedCommits`（实体总数超过
  `maxCommitEntitiesPerUpdate`、需要分片的 cell 数）；Tracy 输出
  `Streaming/max_commit_ms`/`Streaming/oversized_commits`；`pendingUnloadEntities`
  报告仍等待 destroy 排队的 Evicting 实体数。
- `SceneLoader::instantiateDeferred` 与流式路径共用 `SceneDeferredCommit`：staging 实体
  按 slice 懒创建；基础组件（Name/Transform/Layer/Disabled）在 flush 时由记录直接写入
  目标，只有解码出的内容组件才从 staging move，组件 chunk 按实体顺序解码；
  `instantiateDeferred` 等价于一次提交全部实体。
- deferred 提交的组件转移列表与 `SceneLoader::instantiate` 对齐（含 `SpriteMask`）；
  回归 `deferred instantiation preserves sprite masks`。
- 驱逐 cell 的实体销毁可由 `streaming.maxUnloadEntitiesPerUpdate`（接入
  `StreamingServiceConfig::maxUnloadEntitiesPerUpdate`）按帧切分（manifest 默认
  `128`；直接配置服务时 `0` 保持一次性排队）；cell 在全部实体排入 destroy 前保持
  `Evicting`，避免 512 实体 cell 卸载时产生单个 EndFrame 尖峰。
- `world_bake` 未显式设置 `--max-entities-per-cell` 时，用
  `streaming.maxInstancesPerFrame` 作为每 cell 上限并输出 `OversizedCell` 警告，
  让烘焙期就发现超出运行时预算的 cell。
- `streaming.maxActiveCells` 已接入 `StreamingServiceConfig::maxActiveCells`：按相机
  到 cell bounds 的 XZ 距离保留最近的 N 个驻留 cell（Active/Loading/Committing），
  超出集合的驻留 cell 即使仍在 `unloadRadius` 内也会被卸载，避免移动时旧 cell 占满
  预算；`alwaysLoaded`/pin/forceLoad 为强制项，可超过上限。`0` 仅在直接配置服务时
  表示不限制（manifest 校验仍要求正数）。

### 5.2 cell 场景

- 每个 cell 一个 Parcel SceneAsset，包含该 cell 的静态/动态实体（MeshRenderer、
  Light、AudioSource、Script、Prefab 实例等）。
- 不含地形/植被/水实体；这些由 provider 从专用资产生成。
- 场景实体 ID 在 cell 内唯一即可；运行时由 `SceneLoadOptions.cellSlot` 命名空间化。
- 世界 manifest 的 `settings` 取代 cell 场景的 settings 引用。
- `SceneWriter::encodeAsset` 只编码 Parcel 标准组件；引擎专有的
  PrefabSource/VFX emitter 由 `SceneWriter::encodeMetadata` 写入 RawFileAsset
  sidecar，manifest 以 `sceneMetadata` 引用，`AssetCellSceneSource` 加载后调用
  `SceneLoader::applyMetadata` 合并。

### 5.3 地形资产

`.hbnterrain` JSON + 原始负载：

```json
{
  "schema": 1,
  "chunkSize": 64.0,
  "resolution": 129,
  "heightScale": 300.0,
  "heightmap": { "address": "world/open/terrain_0_0_height", "format": "r16" },
  "splat": { "address": "world/open/terrain_0_0_splat", "format": "rgba8" },
  "layers": [
    { "material": "<guid>", "tiling": 8.0 },
    { "material": "<guid>", "tiling": 16.0 },
    { "material": "<guid>", "tiling": 8.0 },
    { "material": "<guid>", "tiling": 4.0 }
  ],
  "lodLevels": 4,
  "collision": { "layer": 1, "mask": 4294967295 }
}
```

- heightmap 为 R16/R32 RawFileAsset；splat 为 RGBA8（最多 4 层）。
- 运行时 heightfield 与网格分开：碰撞用 heightfield，渲染用分块网格。
- MVP 地形层贴图使用 baked atlas + 轻量 mip 驻留（D032）；完整 per-mip IO/虚拟纹理
  接入后再替换为 chunk 级流式贴图。
- 编辑器修改后写回原始负载；HLOD 不代理地形本身（地形有自己的 LOD）。

### 5.4 植被资产

`.hbnveg` JSON + 密度图（R8/RGBA8）：

```json
{
  "schema": 1,
  "cell": "cell_0_0",
  "seed": 12345,
  "layers": [
    {
      "density": { "address": "world/open/veg_0_0_density", "format": "r8" },
      "species": [
        {
          "mesh": "<guid>",
          "material": "<guid>",
          "densityPerSquareMeter": 0.2,
          "scale": [0.8, 1.3],
          "maxSlopeDegrees": 35.0,
          "heightRange": [0.0, 250.0],
          "lodDistances": [40.0, 120.0],
          "wind": { "strength": 0.5, "speed": 1.0 },
          "gameplay": { "enabled": true, "colliderRadius": 0.45, "colliderHeight": 3.0 }
        }
      ]
    }
  ]
}
```

- 摆放确定性：`hash(cellSlot, layer, seed, index)` + 密度图采样；相同输入永远相同结果。
- `wind.strength`/`wind.speed` 是乘到 `VegetationRenderConfig` 全局风参数上的系数；
  缺省为 1。当前由 instanced CPU 摆动消费，shader 风接入后复用同一数据。
- 分块（建议 32 m）合批为合并网格（MVP）；后续可切 GPU instancing。
- `gameplay.enabled` 的树/岩石会生成独立静态 `RigidBody`/`Collider` 实体；视觉仍在合批 chunk 中，草不生成碰撞。

### 5.5 水体

- **MVP 不新增 Parcel 组件**：Parcel `DecodeScene` 对未知 chunk 会中止
  （`docs/06` §5），水体 volume 由 world manifest 的 `water` sidecar 资产提供，
  cell 场景只放普通实体。
- 后续若 Parcel 支持未知类型透传，再经 `SceneComponentBridge` 注册 type 23 组件，
  让水体直接随 cell 场景保存；这条路径不作为 MVP 依赖。
- 字段：bounds/extents、surfaceHeight、depth、shallow/deep color、flow、foam、
  reflection/refraction 开关、render layer。
- 世界级 `WaterSettings`（材质、反射分辨率、默认参数）由 world manifest 的
  `settings.water` 提供；cell sidecar 的 `settings` 覆盖世界默认值，volume 显式字段
  再覆盖 sidecar。`WaterRuntime` 加载一次并把默认值传给每个 cell provider。

### 5.6 HLOD 资产

`.hbnhlod` JSON：

```json
{
  "schema": 1,
  "cell": "cell_0_0",
  "clusters": [
    {
      "bounds": [0, 0, 0, 64, 128, 64],
      "lods": [
        { "mesh": "<guid>", "material": "<guid>", "maxDistance": 600.0 },
        { "mesh": "<guid>", "material": "<guid>", "maxDistance": 1200.0 }
      ]
    }
  ]
}
```

- 烘焙输入：cell 场景的静态 opaque MeshRenderer；排除蒙皮/morph/脚本/透明（或单独层）。
- 合并按材质；可选 meshoptimizer 简化（新增私有依赖，需更新 `deps.lock.json`）。
- MVP 只做合并代理，不做 impostor；impostor 后置。
- 代理无物理/脚本/音频，只参与渲染和剔除。
- 当前已实现解析/序列化、选择逻辑、bounds proxy、`--hlod-mesh-dir` 静态网格
  合并（`"proxy": "mesh"`）、按 GUID 的 AssetService 加载与本地 cooked mesh
  加载。impostor 待补。

### 5.7 打包

- `hbn_packager --world=<dir|manifest>`：校验 manifest、重复/越界 slot、
  scene/metadata 及 terrain/vegetation/water/hlod 引用；local `.hbns` 会解码，
  packaged `.prca` 要求存在于 world 根或 `cooked/`。
- 世界不在 `--assets` 内时复制到 `assets/world/`，`package.json` 记录 `world`
  路径；`run.bat` 自动追加 `--world-file=%~dp0assets/world/<manifest>`。
- game 支持 `--world=<path>`/`--world-file=<path>`、可选
  `--world-position=x,y,z` 与 `--expect-world-cells=N`；本地 `.hbns` 无需 Parcel
  资产，打包 `.prca` 需 `--assets-root` 初始化 AssetService。
- `--package` 时 HLOD 以 RawFileAsset `.prca` 打入 `world/hlod/`，manifest 指向
  打包地址；合并代理 mesh 走 `CollectMesh` 的 `meshes/` collector。
- 资产缺失/版本不匹配/重复 slot 在打包期失败，不拖到运行时。

## 6. 模块设计

### 6.1 `hbn_streaming`

当前已落地 `WorldPartition`/`CellState`/`StreamingPlan`、`.hbnworld` 解析、
同步/异步 `StreamingService`、`AssetCellSceneSource` 与
`SceneLoader::instantiateDeferred`、`ICellContentProvider` 注册、pin 与一次性
force load/unload、`WorldPartitionPanel`、`WorldPartitionCellEditor`、
`LocalCellSceneSource`、`StreamingStats`（状态/计数/最后错误，见 §4.2）；
`StreamingSource` 与 loadedBytes/Tracy 仍是完整运行时目标 API，provider 的实际
签名使用 `CellDesc`。

公共头建议：

```cpp
namespace hbn::streaming {

struct CellId { std::string name; std::uint16_t slot = 0; };
enum class CellState : std::uint8_t { Unloaded, Queued, Loading, Ready,
                                      Committing, Active, Evicting, Failed };

struct StreamingSource {
    Vec3 position{};
    Vec3 forward{0, 0, 1};
    float loadRadius = 256.0f;
    float pinRadius = 128.0f;
    int priority = 0;
    bool enabled = true;
};

struct StreamingStats {
    std::uint32_t activeCells = 0;
    std::uint32_t queuedCells = 0;
    std::uint32_t loadingCells = 0;
    std::uint32_t failedCells = 0;
    std::uint64_t loadedBytes = 0;
    double lastUpdateMs = 0.0;
    double maxUpdateMs = 0.0;
    std::uint64_t evictions = 0;
};

class ICellContentProvider {
  public:
    virtual ~ICellContentProvider() = default;
    virtual void onCellActivating(World&, const CellId&, CommandBuffer&) = 0;
    virtual void onCellActive(World&, const CellId&) {}
    virtual void onCellDeactivating(World&, const CellId&, CommandBuffer&) = 0;
};

class StreamingService {
  public:
    bool loadWorld(const WorldPartition&, std::string* error = nullptr);
    void unloadWorld();
    void addSource(StreamingSource source);
    void updateSources(std::span<const StreamingSource> sources);
    void pin(const CellId&);
    void unpin(const CellId&);
    void registerProvider(std::string name, ICellContentProvider* provider);
    void update(World&, asset::AssetService&, double deltaSeconds);
    const WorldPartition& partition() const noexcept;
    std::span<const CellInfo> cells() const noexcept;
    const StreamingStats& stats() const noexcept;
};

} // namespace hbn::streaming
```

- `StreamingSystem` 只在 `HBN_ENABLE_STREAMING` 时注册；关闭时服务为 Null。
- 事件通过 `entt::dispatcher`：`CellLoadStarted`/`CellLoaded`/`CellUnloaded`/`CellFailed`。
- 计数器进 Tracy zone `streaming/update`、`streaming/activate`、`streaming/evict`。
- `CellInfo` 暴露 state、bounds、distance、pinned、loadedBytes、lastError，供编辑器/诊断。

### 6.2 `hbn_scene` 扩展

0. `CommandBuffer::createWithId(PersistentId, parent, init)`（或等价的 loading scope）：
   cell 实体必须使用预分配的 namespaced ID，不能走 `create()` 的全局分配器；
   ID 仍由 `PersistentIdIndex` 绑定，EndFrame flush 后生效。
1. `SceneLoader::instantiateDeferred(scene, world, commands, options, error, stats, created)`：
   - staging World 解码后排队，复用 Prefab 的克隆/引用重映射逻辑；
   - 支持 `cellSlot`、父节点、根变换、ID 命名空间，并回传创建实体 ID；
   - 所有 `PersistentId` 字段（Parent/Children、Skin joints、Joint connected、
     WheeledVehicle chassis、Ragdoll bones、Script Entity 属性）统一重映射。
2. `SceneComponentBridge` 注册表（后续，依赖 Parcel 未知 chunk 透传）：
   - `registerSceneComponentBridge(typeId, decodeFn)`，让可选模块映射 type 23+；
   - `hbn_scene` 不依赖 terrain/water/vegetation；未注册类型按现有防御逻辑跳过。
   - MVP 的 terrain/vegetation/water 数据全部走 sidecar 资产，不依赖该桥。
3. `SceneWriter` cell 子集（已实现）：
   - `writeCell/saveCell(world, cellSlot, ...)` 只写该 cell 的实体并剥离槽位前缀；
   - 同 cell 的 Parent/Joint/WheeledVehicle/Ragdoll/Skin 引用重映射，跨 cell 引用报错；
   - 世界级实体（slot 0）用 `cellSlot = 0` 单独保存。
4. 世界清单解析/迁移放在 `hbn_streaming`，不放进 `hbn_scene`。

### 6.3 `hbn_terrain`

- 资产解码、`HeightField` 采样、chunk 网格/LOD/裙边生成、`TerrainService`。
  `buildTerrainChunkMesh` 已生成 CPU 顶点/索引，LOD 步长 `1 << lod`，边界裙边向下延伸。
  `TerrainService` 保留解码后的 splat map（`splatMap()`），供 atlas/编辑器使用。
  `configureTerrainService` 支持 descriptor + heightmap/splat raw payload；
  `loadTerrainService` 支持文件相对/绝对地址，以及 `AssetService::openRaw`
  包内读取；裸文件名相对 descriptor，含 `/` 的地址视为包根。
- `TerrainChunk` 组件：chunk 坐标、LOD、heightmap 句柄、脏标记。
- `registerTerrainChunkMesh`/`registerTerrainChunkLods` 将 chunk 网格经
  `RenderAssetRegistry::addProceduralMesh` 注册；`TerrainChunkRenderCache`
  按 `maxMeshBuildsPerUpdate` 延迟构建 LOD，并按距离/滞回暴露 `activeMesh`。
  `skirtDepth <= 0` 时由 `terrainSeamSkirtDepth` 按 LOD 相对细网格的最大插值
  误差自动生成裙边深度，覆盖相邻 chunk 的 LOD 高度裂缝。
  `TerrainChunkRenderSystem` 经 `CommandBuffer` 创建/更新带 `MeshRenderer` 的
  chunk 实体并切换 LOD。`RenderAssetRegistry::removeProceduralMesh` 可移除未被
  render object/view 引用的 mesh 并压缩 scene；cache 移除时经
  `queueProceduralMeshRemoval` 排队，`RenderAssetRegistry::update` 在引用消失后
  释放，下一帧渲染器按 `meshIds`/`assetRevision` 对比并销毁旧 vertex/index/skin/
  wireframe buffer；HDRP 的 `MaterialSystem::sync()` 也会同步材质/decal 并失效
  bindless 资源。待移除项计入 `deferredReleases`。
- `buildTerrainAtlas` 将最多 4 层 RGBA8 albedo/normal 按 splat 权重双线性混合并
  tiling，输出 chunk atlas；`registerTerrainAtlasMaterial` 注册场景 image 和
  lit/normal 程序化材质，供 Tier 1 chunk 使用（`hbn_terrain_tests`）。
  `TerrainChunkRenderCache::initializeAtlas` 按 `maxActiveChunks` 建立固定
  atlas/image/material 槽位；`addChunk` 自动烘焙并用 `updateProceduralImage`
  覆盖复用槽位，`removeChunk` 只释放槽位，避免每 chunk 泄漏。
  `hbn_terrain_render_smoke` 先渲染红色 atlas，再移除 chunk 并用同槽位烘焙绿色
  atlas，校验最终中心像素变绿；同时读取 `MaterialSystemStats`，断言 `meshReleases`
  与 `textureReleases` 在 chunk 移除/槽位复用后增加。ecs-graphics D3D11/Vulkan
  与 hdrp-bgfx D3D11 均通过，确认初始上传、GPU buffer 释放与
  `imageRevisions` 驱动的 GPU 重传。
  `hbn_terrain_lod_render_smoke` 用两个相邻 chunk 验证混合 LOD：左 LOD0/右 LOD1
  渲染红/绿 atlas，再把 LOD 相机移到右侧并断言 LOD 反转为左 1/右 0；每次沿
  `x=100` 接缝投影 89 个采样点并扫描 5x5 像素窗口，双端均无 clear color 漏出。
  切换后的帧还对比 `tests/golden/hbn_terrain_lod.png`（容差 4、允许 0.5% 像素差异），
  ECS D3D11/Vulkan 与 HDRP D3D11 共用该 golden。
  `hbn_terrain_character_render_smoke` 用 `TerrainChunkRenderSystem` 的
  `HeightFieldCollider` 和带 `CharacterController` 的 cube 实体，物理步进 180 帧
  后断言角色 grounded、沿地形前进且高度贴合，再渲染并对比后端对应 golden。
- **渲染（双端，D031）**：
  - Tier 1：每 chunk 烘焙 albedo/normal atlas + 标准 PBR 材质，ecs-graphics 与
    hdrp-bgfx 共用；先跑通地形与流式，不新增自定义 pass。
  - Tier 2：`TerrainSplatSink` + 双端 `External Terrain Splat` pass，提交 4 层
    tiled albedo 和 RGBA8 权重贴图；嵌入 DXBC/SPIR-V shader，D3D11/Vulkan
    golden 已通过。当前使用固定方向光近似并混合四层法线贴图，场景光接入后续补齐。
- **物理扩展**：`HeightFieldCollider`（归一化高度、offset/scale、layer/mask、
  revision）由 `TerrainChunkRenderSystem` 在 chunk 实体上自动填充；physics 创建
  Jolt `HeightFieldShape`，实体销毁后 sync 移除 body。高度/`revision` 改变时重建。
  `hbn_physics_tests` 覆盖 heightfield 射线层 mask、刚体落地与角色 mask 行走。
- terrain 对 physics 为可选依赖：physics 关闭时仍生成渲染网格与高度采样，
  不写碰撞组件；契约测试覆盖降级构建。
- `TerrainService::sampleHeight(worldPos)` 与 `sampleHeightWorld` 已供植被/水/
  编辑器使用；CPU 采样 O(1)。
- `TerrainEditor` 提供 Raise/Lower/Smooth/Flatten/Slope/Splat 笔刷：
  按世界半径/强度/硬度在高度图或 RGBA8 splat 上编辑，`beginStroke/endStroke`
  只对受影响 texel 区域做快照（上限 200 条 Undo），支持 Redo、raw R16/R32
  heightmap 与 splat payload 回写，并可 `applyTo(TerrainService)`；editor World
  页签已接载入/笔刷参数/Paint/Undo/Save 与 viewport ground-plane 绘制。
- `TerrainHeightSampler` 组合多个 chunk service，按世界 XZ 查找所属 chunk；
  `loadTerrainHeightChunk` 支持本地/包内 `.hbnterrain`。session、game 与 editor PIE
  在启动时按 world manifest 的 `cell.terrain` 加载并作为 vegetation runtime 的高度
  采样器；缺失/损坏的 terrain 资产降级为 0 高度。
- LOD 选择：`selectTerrainLod` 按距离阈值与滞回带选 4 级；
  `TerrainChunkRenderCache` 按每帧预算懒构建并切换 active mesh。
- 加载/卸载：cache 限制 active chunk 数、按预算生成/注册 LOD；
  `TerrainChunkRenderSystem` 创建/更新实体，移除 chunk 时销毁实体、释放 CPU
  缓存并把 registry mesh 放入延迟队列；下一帧 `RenderAssetRegistry::update`
  在 render object/view 引用消失后压缩 scene 并触发 GPU 释放。

### 6.4 `hbn_vegetation`

已落地 `.hbnveg` schema 1 解析/序列化、R8/RGBA8（alpha）密度图双线性采样、
按 `cellSlot/layer/species/seed` 的 jittered-grid 确定性散布、坡度/高度范围过滤、
32 m chunk 分桶与实例预算；`hbn_vegetation_tests` 覆盖 JSON 回环、密度解码、
同种子确定性、密度/高度/坡度过滤、预算和 chunk 归属。
`VegetationChunkRenderSystem` 已支持按 chunk/LOD 合并 prototype mesh、按距离选
LOD（带滞回）、超距离 `Disabled` 剔除、每帧 mesh 构建预算，并通过
`RenderAssetRegistry` 注册程序化 mesh、经命令缓冲创建/更新 `MeshRenderer` 实体。
`buildVegetationPrototypes` 已能把 `.hbnveg` 中 species mesh GUID 解析为
`RenderAssetRegistry` 里已注册 mesh 的 CPU 顶点/索引。`loadVegetation` 支持
内存 descriptor、文件和 AssetService 包内地址，按层读取并解码密度 payload；
`VegetationAsyncLoader` 已支持 descriptor/密度异步 request/poll/release，
不驱动 AssetService 更新循环。`VegetationCellContentProvider` 实现
`streaming::ICellContentProvider`，按 `cell.vegetation` 异步加载，并在
ready/deactivating 回调中交付 `VegetationData`。`VegetationCellRenderer` 用
partition cell bounds 与高度采样生成 placement，按 asset 分配全局 layer base，
注册 prototypes 与 chunk；卸载时移除 chunk。`VegetationChunkRenderSystem` 按
prototype material 分组，每组独立 mesh/entity；无 material 回退默认材质。
`VegetationPrototypeLoader` 在 species mesh/material 缺失时通过 AssetService 异步加载，
ready 后注册到 `RenderAssetRegistry`，`VegetationCellRenderer` 将 cell 保持 pending
直到 prototype 就绪。`VegetationRuntime` 组合 loader/provider/renderer/render system，
并已接入 session、game 与 editor PIE。渲染系统按最近 chunk 优先执行全局
`maxVisibleInstances` 预算，cell 重载使用稳定 key，layer base 在最后一个引用卸载后回收。
species 的 `gameplay` 可生成独立静态 `RigidBody`/`Collider` 实体，合批 mesh 仍只负责视觉。
`VegetationDensityEditor` 提供密度笔刷、橡皮、统计、Undo/Redo 与 raw 密度图保存；
编辑器 World 页支持 UV 坐标绘制和 viewport 绘制：左键拖拽把地面命中点按
world origin/extent 映射到密度图，显示笔刷半径/中心光标，可切换橡皮。
`hardness=0` 为软边、`hardness=1` 为硬边。
`hbn_vegetation_render_smoke`
覆盖近 chunk LOD0、远 chunk LOD1、32 m cell 边界和两种材质；ecs-graphics D3D11
与 hdrp-bgfx D3D11 分别使用 `tests/golden/hbn_vegetation_render_d3d11.png` 和
`hbn_vegetation_render_hdrp_d3d11.png`，ecs-graphics Vulkan 复用 D3D11 golden，
并新增 `--instanced` 的 D3D11/Vulkan smoke 验证逐实例提交。
`VegetationRenderConfig::instancing` 启用 Tier 2 逐实例路径：species prototype
按 LOD 注册一次共享 mesh，每个可见实例创建一个 `MeshRenderer` 实体，由 ECS
batch builder 在 GPU 合批；每个实例按自身到相机的 XZ 距离和 species 的
`lodDistances` 独立选 LOD（为空时回退到 `VegetationRenderConfig::lodDistances`，
带滞回），仍受最近 chunk 优先和 `maxVisibleInstances` 预算。
`lodFadeSeconds` 开启 LOD dither 淡入：系统写入渲染器无关的 `RenderLodFade`，
`EcsBridge` 在提取前镜像为 `unity_LODFade`；合并 chunk 与 instanced 路径都支持。
instanced 路径的 `wind` 用确定性 CPU 变换摆动整株实例，并乘以 species 的
`wind.strength`/`wind.speed`；shader 风变体仍待 ecs-graphics/hdrp-bgfx 的
自定义 shader 接口；HDRP fallback 继续走合并 chunk。

- 密度图解码、确定性采样、坡向/高度过滤、分块合批。
- `VegetationChunk` 组件：cell、layer、bounds、LOD、instance 统计。
- MVP：每 32 m 分块生成合并网格（按 species/material 分组），每个 LOD 一个 mesh；
  避免 10 万级独立实体。gameplay 树/岩石生成独立静态碰撞实体，视觉仍在合并网格。
- 双端：Tier 1 合并网格 + 标准材质，ecs-graphics 与 hdrp-bgfx 共用；
  Tier 2 风/GPU instancing/淡入两套后端都实现或按能力降级。
- 合批有顶点/内存预算；远景按距离降低密度；超预算时优先保近处和 gameplay 实例。
- 风：Tier 1 静态；Tier 2 instanced 路径已接确定性 CPU 变换摆动；shader 风变体
  仍待双端自定义 shader 接口。
- LOD/淡入：按距离切换 mesh；`lodFadeSeconds` 通过 `unity_LODFade` dither 淡入，
  instanced 与合并 chunk 路径共用。
- 编辑器：密度画笔、橡皮、密度统计、Undo（density 区域快照）。
- 与 HLOD：远景植被可以合并进 cell 的 HLOD；MVP 先由植被自己的 LOD 处理。

### 6.5 `hbn_water`

- `WaterVolume` 组件（或 cell 资产中的 volume 描述）：bounds、surfaceHeight、depth、
  颜色、flow、foam、反射/折射开关。
- `WaterSystem`：生成水面网格（网格裁剪到 volume/terrain 边界）、更新材质参数、
  计算岸边深度；透明物体走现有 RenderScene 透明队列。
- 渲染分阶段（双端，D031）：
  - **W1（MVP）**：水面网格 + 标准透明材质 + 深浅色/岸边融合；ecs-graphics 与
    hdrp-bgfx 共用，不依赖额外 RT。
  - **W2（双端）**：平面反射（受控的额外 view/RT，不作为完整多视口）；
    两套后端都实现，缺失时降级为无反射。
  - **W3（双端）**：折射/水下雾/泡沫/流动贴图；两套后端都实现或明确 capability 降级。
- 物理：MVP 不做浮力；后续可选 `Buoyancy`（Jolt 水面查询）。
- 编辑器：创建/编辑 volume、参数、预览；与地形高度联动。World 页签的
  `EditorWaterPanel` 已支持 sidecar load/save、volume 增删和中心/范围/水面/
  颜色/flow/foam/反射折射字段；viewport 已绘制 volume 代理线框、选中深度线和
  名称，Alt+拖拽可移动 volume，Ctrl+拖拽在地形表面新建 volume；
  `snap surface to terrain` 对移动/新建的水面高度做地形吸附。
- 已落地：`.hbnwater` schema 1（settings/volumes、bounds 或 center+extents）、本地/
  AssetService 包内加载、`WaterSystem` 世界空间水面网格（按 terrain 高度裁剪 dry
  quad）、浅深色/岸边 alpha 纹理、程序化透明材质与 MeshRenderer 接线；
  `WaterCellContentProvider` 随流式 cell 激活/卸载，session/game 已由
  `WaterRuntime` 组合。世界级 settings 从 manifest `settings.water` 加载并作为
  cell sidecar 默认值；编辑器 volume 面板已完成，双端 golden 与反射/折射仍后置。

### 6.6 HLOD

- `HlodAssetProvider` 拥有 manifest 中每个 `cell.hlod` 的加载状态：本地路径与
  AssetService 打包地址共用同一套解析/错误路径；初始化可按需或 eager 加载，
  `update(partition, camera, hlodRadius)` 按 cell XZ 距离在预算内加载并驱逐半径外
  资产，`shutdown()` 释放全部并允许重新初始化。`WorldRuntime` 通过 provider
  生成每帧 `hlodProxies()`，不再在 initialize 内直接持有 HLOD map。
- 运行时在 `hbn_streaming` 内：
  - 每个 cell/cluster 的代理实体在 HLOD 半径内加载；MVP 每 cell 一个 proxy 资产，
    HLOD 半径内 cell 很多时再合并为区域共享 proxy；
  - cell `Active` 时隐藏代理，`Loading/Unloaded` 时显示；
  - 代理 LOD 按距离选择，滞回 + 可选淡入；
  - 代理使用专用 `Layer`，不参与物理/音频/脚本。
  - Tier 1 合并代理 mesh + 标准材质，ecs-graphics 与 hdrp-bgfx 共用；
    Tier 2 impostor atlas 两套后端都实现或按能力降级。
- 离线烘焙 `hbn_world_bake`：
  - 读取 cell 场景 + mesh 资产，按材质合并，简化（可选 meshoptimizer），输出
    `.hbnhlod` + 代理 mesh；
  - 确定性输出（固定顺序、固定种子），便于 CI 比较；
  - 烘焙失败/超预算给明确错误，不阻塞打包以外的流程。
- 编辑器：Bake 按钮、进度、结果统计、代理预览开关。

### 6.7 编辑器

| 面板 | 内容 |
|---|---|
| World Partition | cell 网格/列表、状态、bounds、pin、force load/unload、世界设置 |
| Cell Editor | 打开 `.hbns` cell 到独立 World；`.prca` 经 AssetService 读取并保存 sibling `.hbns` 源场景 |
| Terrain | 高度/平滑/压平/坡度笔刷、splat 绘制、半径/强度/衰减、Undo |
| Vegetation | 密度笔刷、橡皮、species 选择、密度统计、Undo |
| Water | 创建/编辑 volume、参数、地形联动预览 |
| HLOD | 烘焙设置、进度、结果、代理预览 |
| Streaming Debug | 活跃/排队/失败 cell、预算、最后错误、本地/打包 loadedBytes、Tracy zone 已接 |

- PIE：本地 `.hbns` world 在 play World 启动 streaming（按 viewport 相机位置），
  打包 `.prca` world 在 asset root 初始化后走 `AssetCellSceneSource`；停止时卸载
  全部 cell、清空状态。10 次 PIE 无泄漏、无实体残留仍待验收。
- 编辑模式：默认不启动 runtime streaming；打开 cell 时用独立 World 编辑，
  避免与当前场景实体混在一起；世界 manifest 单独保存。
- Undo：地形高度/植被密度用区域快照（不是全图），上限 200 条；cell 结构编辑沿用
  `EditorSceneSnapshot`。
- 资产浏览器增加 `.hbnworld`/`.hbnterrain`/`.hbnveg`/`.hbnhlod` 类型与依赖显示。

### 6.8 纹理驻留与轻量流送（D032）

已实现 **轻量 mip 驻留**（LW3），不做 per-mip IO/虚拟纹理：

- `hbn_asset::TextureResidencyService` 记录每级 mip 字节数、usage、cell、importance；
  目标 mip 支持直接指定、按视距和按屏幕占比计算，并带重要性缩放。
- 每帧按字节 + 估算上传时间预算排队；超预算的细化请求保留到下一帧；
  缩小 mip 的驱逐优先执行。总显存和每 cell 预算按 LRU 降 mip。
- `RenderAssetRegistry` 保留完整 mip chain：Parcel `TextureAsset` 的每级 mip 都
  物化，程序化 RGBA8 图按 2x2 box filter 生成 mip 链。当前选中的 mip 写入
  `RenderScene::ImageAsset` 并递增 revision，由 ecs-graphics / hdrp-bgfx 现有的
  image update 路径在主线程重建纹理；两侧共享同一套选择与预算逻辑。
- 地形 atlas 以 `TextureUsage::TerrainAtlas` 注册，`TerrainChunkRenderCache`
  按到 chunk 中心距离设置目标 mip，并以 chunk key 作为 cell；registry 在
  `update()` 末尾应用驻留上传。`atlasImages()` 暴露 albedo/normal GUID 供调试与测试。
- 默认预算：每帧 2 MB / 0.5 ms（`uploadBytesPerMs` 可调），总显存 512 MB，
  每 cell 64 MB；均可在 `TextureResidencyConfig` 调整。缺少 mip streaming 时
  `mipStreamingSupported=false` 强制全 mip 并累计 `fullMipFallbacks` 统计。
- 水面已接入：`WaterSystem` 按 volume 距离设置 `TextureUsage::Water` 贴图目标 mip，
  以 cell slot 作为 cell。植被已接入：`VegetationChunkRenderSystem` 把物种材质
  引用的 baseColor/normal 等贴图标记为 `TextureUsage::Vegetation`，按最近可见
  chunk 距离设置目标 mip，并以该 chunk key 作为 cell。per-mip IO（RawAssetReader
  分段读取）与虚拟纹理后置。当前实现以“选中 mip 作为基础层重建纹理”完成驻留，
  不做 partial mip update。

## 7. 里程碑与任务

估算为单人周，包含测试但不含跨里程碑缓冲。编辑器任务尽量与各阶段并行。

### LW0 预研与决策（1-2 周）

- [ ] Spike：同一 World 加载 4 个 cell 场景，验证 ID 冲突与 `instantiateDeferred` 方案。
- [ ] Spike：129×129 heightfield 程序化网格 + Jolt heightfield 碰撞 + 1 个水面，
      测主线程生成/上传耗时。
- [ ] Spike：10k 合并植被网格 vs 10k 独立实体的内存/帧时间对比。
- [ ] 双后端 spike：ecs-graphics 与 hdrp-bgfx 各跑一次 Tier 1（baked atlas/透明水/
      合并植被/HLOD）与 Tier 2 可行性（splat/反射/风/impostor），记录耗时、画质、改动面。
- [ ] Spike：mip 驻留上传/显存预算；partition tool 对 4×4 cell 的确定性输出与
      跨 cell 引用重写。
- [ ] 在 D031 下划出 ecs-graphics fork 允许改动的最小范围、补丁与回滚方案。
- [ ] 确认剩余待决项（D-LW1..D-LW8、D-LW10、D-LW12）；D-LW9/D-LW11 已由 D032
      决定提前（分区进 LW1，纹理驻留进 LW3）。
- 退出：spike demo 可运行，关键耗时/内存有数字，决策有记录。

### LW1 流式与分区核心（4-5 周）

- [x] 新增 `hbn_streaming` 模块骨架、CMake 选项（默认 OFF）与单元测试。
- [x] `WorldPartition` 内存数据结构、`CellState`、`StreamingPlan`。
- [x] 禁用矩阵与模块契约测试：`hbn.contract.streaming_matrix` 校验 ON/OFF
      target 与 `modules.json` 一致；`hbn.contract.modules`、`hbn_min` 保持通过。
- [x] `.hbnworld` schema 1 解析/校验；`buildWorldPartition`。
- [x] `registerWorldMigration` schema 迁移链；0→1 测试。
- [x] 二进制 manifest 缓存：`serializeWorldManifestBinary` /
      `parseWorldManifestBinary` / `parseWorldManifestAny`，CLI `--manifest-cache`。
- [x] `bakeWorldPartition` 核心：按顶层实体 XZ 位置切 cell、后代跟随、确定性
      cell-local ID、Parent/Joint/WheeledVehicle/Ragdoll/Skin 重映射、manifest 生成。
- [x] `hbn_world_bake --partition` CLI：输出 cell `.hbns` 与 `.hbnworld`。
- [x] cell SceneAsset/Parcel 打包：`SceneWriter::encodeAsset` +
      `hbn_world_bake --package`，CLI 包经 `AssetService` 加载测试。
- [x] cell 场景 PrefabSource/VFX emitter 元数据 sidecar 与 `sceneMetadata` 加载。
- [x] 跨 cell 组件引用：默认保留槽位 ID 并把两侧 cell 标为 alwaysLoaded；
      `Error` 策略保留；同 World 实例化测试验证引用可解析。
- [x] 未分配（超出网格）/超大实体报告：`WorldBakeIssue`、指定
      `unassignedCell`、`maxEntitiesPerCell`；CLI 打印 warning。
- [x] `CellId` 槽位命名空间；`CommandBuffer::createWithId`；`SceneLoadOptions.cellSlot`；
      同 cell 引用重映射与测试。
- [x] `SceneLoader::instantiateDeferred`；`CommandBuffer::createWithId`。
- [x] `SceneWriter::writeCell/saveCell` 过滤、槽位剥离与同 cell 引用重映射。
- [x] 同步 `StreamingService` MVP：状态机、滞回、每帧加载/卸载预算、
      `alwaysLoaded`、失败重试、`CellSceneProvider`。
- [x] 异步 `AssetCellSceneSource` + `updateAsync` 请求/轮询/释放；
      Ready 文档经 deferred commit，flush 后转 Active；真实 Parcel 包集成测试。
- [x] cell 生命周期事件：`CellLoadStarted/CellLoaded/CellUnloaded/CellFailed`。
- [x] Tracy zone：`streaming/update`、`streaming/update_async`。
- [x] `ICellContentProvider` 注册与 cell 激活/停用回调。
- [x] 集成测试：4×4 cube cell 世界，相机移动、加载/卸载、1024 帧无泄漏。
- [x] 重载/卸载边界：1000 次 cell 重载 ID 稳定且实体归零；flush 前卸载会
      丢弃已排队的 create/destroy，World 不残留实体；跨 slice 的父/子层级在最后
      一片完成后正确回填。
- 退出：p95 streaming ≤ 2 ms；cell 重载 ID 稳定；模块关闭时单场景不受影响。

### LW2 HLOD 与通用 LOD（2-3 周）

- [x] 通用 `LODSystem`：包装 `hbg::ecs` LOD 组件，刷新 LODRange/组参考点；
      由 `hbn::render::updateLocalToWorld` 在 PostTransform 后调用。
- [x] `.hbnhlod` schema/解析/序列化与 `selectHlodProxies` 距离、状态、LOD 选择。
- [x] `hbn_world_bake --hlod`：每 cell 输出 bounds proxy；`--hlod-mesh-dir`
      收集静态 MeshRenderer、按 material 合并 mesh 并写 `.prca`。
- [x] 静态网格收集排除蒙皮/morph/脚本/动画/Disabled；单 LOD 合并代理。
- [x] 合并代理 mesh/material 按 GUID 从 AssetService 自动加载并注册；
      本地 world 可从 `cooked/meshes` 解码代理 mesh；不可用时回退共享 cube。
- [x] `WorldRuntime` 加载本地与打包 `.hbnhlod`，每帧产出 `hlodProxies()`；
      Active cell 隐藏，LOD 按距离选择。
- [x] `HlodProxySystem` 创建 HLOD 代理实体（bounds cube/MeshRenderer），
      按选择结果切换 `Disabled` 与代理 mesh LOD，shutdown 销毁；`resolve()` 接
      SceneResolve。
- [x] game world + render 模式接入 `EcsBridge`/`RenderSubmitSystem`，
      PostTransform 调 `updateLocalToWorld` 与 SceneResolve；代理走 ECS 绘制。
- [x] HLOD cell provider 生命周期：`HlodAssetProvider` 从 manifest 收集
      `cell.hlod`，本地/打包 sidecar 统一加载；`update()` 按 HLOD 半径加载/驱逐，
      `shutdown()` 释放全部资产并可重新 initialize；测试覆盖加载、驱逐、回载与重开。
- [ ] HLOD 双端 golden 与实际渲染回归。
- [ ] 可选 meshoptimizer 私有依赖；更新 `deps.lock.json`/`vcpkg.json`（若采用）。
- [x] 编辑器 Bake 面板：`EditorHlodBakePanel` 生成 `hbn_world_bake --partition`
      命令，后台线程执行并 `poll()` 发布成功/失败、entities/cells 与 manifest 统计；
      World 页签已接 tool/scene/output/grid/cell-size/HLOD mesh dir 与进度条。
      代理预览开关仍待接渲染。
- [x] 批量烘焙确定性：20×10 = 200 cells 的 manifest、每 cell 场景字节与
      `.hbnhlod` sidecar 两次烘焙逐字节一致（`hbn.streaming.world bake is deterministic`）。
- [ ] 测试：代理与原 cell 切换在 ecs-graphics/hdrp-bgfx 双端截图。
- 退出：未加载 cell 无空洞；代理切换无重复绘制；烘焙可重复；双端可渲染。

### LW3 地形（4-5 周）

- [x] `.hbnterrain` 资产、R16/R32 高度图与 RGBA8 splat 解码；含
      heightfield 双线性采样与格式校验（`hbn_terrain_tests`）。
- [x] `configureTerrainService` 从 descriptor + heightmap/splat payload 配置服务
      （`hbn_terrain_tests`）。
- [x] `loadTerrainService` 按 descriptor 相对/绝对地址读取 payload 文件
      （`hbn_terrain_tests`）。
- [x] `loadTerrainService` 经 `AssetService::openRaw` 读取包内 descriptor/payload
      （`hbn_terrain_tests`）。
- [x] `TerrainChunk` 网格生成、4 级 LOD 与 skirt；`terrainSeamSkirtDepth`
      自动覆盖 LOD 插值误差（`hbn_terrain_tests`）。
- [x] LOD 网格经 `RenderAssetRegistry::addProceduralMesh` 注册，调用方按 LOD
      切换 `MeshRenderer`。
- [x] 地形接缝双端渲染测试与 LOD 切换：`hbn_terrain_lod_render_smoke` 用两个相邻
      chunk（左 LOD0/右 LOD1）渲染红/绿 atlas，再反转 LOD；沿 x=100 边界投影采样，
      断言无 clear color 漏出。ecs-graphics D3D11/Vulkan 与 hdrp-bgfx D3D11 通过
      （`hbn.render.terrain_lod_d3d11` / `hbn.render.terrain_lod_vulkan`）。
- [x] `TerrainService::sampleHeight` 与 LOD 滞回选择（`hbn_terrain_tests`）。
- [x] `TerrainHeightSampler` 跨 chunk 世界坐标采样，并从 world manifest 加载
      `cell.terrain`；session/game/editor 的 vegetation runtime 已接入
      （`hbn_terrain_tests` 的 height sampler 用例）。
- [x] `TerrainChunkRenderCache` 限制 active chunk 数、按每帧预算懒构建 LOD，
      `removeChunk` 释放 CPU 缓存（`hbn_terrain_tests`）。
- [x] `TerrainChunkRenderSystem` 经命令缓冲创建/更新 `MeshRenderer` 实体并
      按 cache 切换 LOD（`hbn_terrain_tests`）。
- [x] `RenderAssetRegistry::queueProceduralMeshRemoval` 延迟队列，`update` 在引用
      消失后压缩 registry/scene；重复添加取消待移除（asset/terrain tests）。
- [x] 双端 renderer asset update 的 GPU buffer 实际释放验证：HDRP 补齐 mesh/material
      sync，`hbn_terrain_render_smoke` 断言 mesh/texture release 计数（`patches/0009`）。
- [x] Jolt `HeightFieldShape` 组件/创建、静态 body、射线与刚体落地
      （`hbn_physics_tests`）。
- [x] `TerrainChunkRenderSystem` 自动填充 `HeightFieldCollider`；chunk 实体销毁后
      physics sync 移除 body（`hbn_terrain_tests`/`hbn_physics_tests`）。
- [x] heightfield 角色移动与 layer/mask/射线过滤测试（`hbn_physics_tests`）。
- [x] Tier 1 CPU atlas：splat 权重混合 albedo/normal、tiling 与标准 lit 材质注册
      （`hbn_terrain_tests`）。
- [x] Tier 1 自动接入 chunk cache：固定 atlas 槽位、`updateProceduralImage` 复用、
      `MeshRenderer` 使用 per-chunk atlas 材质（`hbn_terrain_tests`）。
- [x] Tier 1 双端实际 GPU 初始上传/材质渲染：`hbn_terrain_render_smoke` 在
      ecs-graphics D3D11/Vulkan 与 hdrp-bgfx D3D11 通过，并校验中心像素为 atlas 层色
      （`hbn.render.terrain_d3d11` / `hbn.render.terrain_vulkan`）。
- [x] `RenderAssetRegistry` 程序化材质支持 lit/unlit、baseColor/normal 贴图、
      metallic/roughness/normalScale、透明（`hbn_asset_tests`）。
- [x] 程序化 mesh/image/material 经双端 `RenderScene` 上传并渲染出地形 atlas。
- [x] 渲染器 image revision：`updateProceduralImage`/atlas 槽位复用释放旧纹理并
      重建材质句柄；双端 smoke 验证红/绿 atlas 切换（`patches/0008`）。
- [x] 轻量纹理驻留（D032）：`hbn_asset::TextureResidencyService` 管理 Parcel/
      程序化 mip chain，按视距/覆盖率/importance 选 mip，按每帧字节+时间、总显存、
      每 cell 与 LRU 预算排队；`RenderAssetRegistry` 以 image revision 让
      ecs-graphics / hdrp-bgfx 重建选中 mip（`hbn_asset_tests`）。
- [x] 地形 atlas 接入驻留：按 chunk 距离切 mip，chunk key 作为 cell；
      `hbn_terrain_tests` 验证近/远/近往返的 mip 变化。
- [x] 水面材质接入驻留：`WaterSystem` 以 volume 距离设置 `TextureUsage::Water`
      贴图的 mip target，并把生成贴图绑定到 cell；`hbn.water.texture_residency` 验证
      远/近 mip 往返。
- [x] 植被材质接入驻留：`VegetationChunkRenderSystem` 取物种材质引用的
      baseColor/normal 等贴图并标记 `TextureUsage::Vegetation`，按最近可见 chunk
      距离设置 mip，chunk key 作为 cell；`hbn.vegetation.material textures follow
      chunk residency` 验证材质贴图发现、近/远/近 mip 往返与 cell 绑定。
- [ ] 完整 per-mip IO/虚拟纹理仍后置；记录与 `docs/16` 第 12 项的边界。
- [x] Tier 2：4 层 albedo splat + 权重贴图双端 custom pass；
      `hbn.render.terrain_splat_d3d11`/`hbn.render.terrain_splat_vulkan` 共用
      `tests/golden/hbn_terrain_splat_d3d11.png`。场景光接入与法线贴图美术验证待补。
- [x] 编辑器高度/平滑/压平/坡度笔刷、splat 绘制、Undo、保存：
      `hbn::terrain::TerrainEditor` 做区域快照 Undo/Redo、raw payload 回写；
      editor World 页签与 viewport ground-plane 笔刷已接线，待地形表面射线拾取。
- [x] golden：双端地形边界接缝与 LOD 切换：
      `hbn_terrain_lod_render_smoke` 用 `tests/golden/hbn_terrain_lod.png`，
      `--golden-tolerance=4 --golden-max-diff-percent=0.5`；ECS D3D11/Vulkan 与
      HDRP D3D11 共用该 golden。
- [x] golden：地形 + 角色碰撞：
      `hbn_terrain_character_render_smoke` 让角色沿地形行走 180 帧，断言
      grounded/位移/高度贴合后渲染；ECS 与 HDRP 分别使用
      `tests/golden/hbn_terrain_character_d3d11.png` 与
      `tests/golden/hbn_terrain_character_hdrp_d3d11.png`，Vulkan 复用 ECS golden。
- 退出：4 km 地形流式加载；角色可走；编辑器可刷；无接缝；
  纹理显存受预算约束、mip 切换无 > 1 帧卡顿。

### LW4 植被（3-4 周）

- [x] `.hbnveg` 资产、R8/RGBA8 密度图解码、确定性采样、坡度/高度过滤；
      `hbn_vegetation_tests` 覆盖 JSON 回环、同种子确定性、过滤与 32 m chunk 分桶。
- [x] `VegetationChunkRenderSystem` 合并 prototype mesh、按距离 LOD/滞回、
      超距离 `Disabled` 剔除、每帧 mesh 构建预算与 add/remove chunk 生命周期；
      实体经命令缓冲创建/更新，mesh 经 `RenderAssetRegistry` 注册；
      `buildVegetationPrototypes` 从已注册 species mesh GUID 解码 CPU 顶点/索引。
      `loadVegetation` 已支持内存/文件/AssetService 包内同步加载；
      `VegetationAsyncLoader` 已支持 descriptor/密度异步 request/poll/release；
      `VegetationCellContentProvider` 已接 `StreamingService` 生命周期，
      ready/deactivating 回调交付数据。
- [x] `VegetationCellRenderer` 按 partition bounds/高度采样生成 placement，
      分配全局 layer base，注册 prototypes/chunk，卸载时移除。
- [x] 按 prototype material 分组，每组独立 mesh/entity；无 material 回退默认材质。
- [x] `VegetationRuntime` 接入 session/game/editor PIE；`VegetationPrototypeLoader` 异步加载 species mesh/material。
- [x] 编辑器密度面板与 viewport 笔刷（世界坐标映射、光标、橡皮/统计/Undo/保存）。
- [x] 测试：确定性（同种子同结果）、cell 重载、100k 实例预算。
- [x] gameplay 树/岩石独立静态碰撞实体，视觉仍走合并 chunk。
- [x] golden：ecs-graphics D3D11 与 hdrp-bgfx D3D11 近/远 LOD、cell 边界。
- [x] Tier 2 GPU instancing（opt-in `instancing`）：共享 prototype LOD mesh，
      逐实例 ECS 实体由 batch builder 合批；D3D11/Vulkan instanced smoke 通过。
- [x] Tier 2 LOD 淡入：`RenderLodFade` → `unity_LODFade` dither；合并 chunk 与
      instanced 路径均支持。
- [x] Tier 2 风 v1：instanced 路径确定性 CPU 变换摆动；shader 风仍待双端自定义
      shader 变体（能力缺失时走静态合批）。
- [x] ecs-graphics Vulkan vegetation golden：`hbn.render.vegetation_vulkan`。
- 退出：100k 植被在预算内；双端可渲染；无重复/漂浮实例；编辑器可绘制。

### LW5 水（3-4 周）

- [x] `WaterVolume` 数据/组件、cell 生命周期、世界 WaterSettings。
  - [x] `.hbnwater` schema 1、`WaterAsset/WaterSettings/WaterVolume`、本地与包内加载。
  - [x] `WaterCellContentProvider` 随 `StreamingService` 激活/卸载；session/game
        经 `WaterRuntime` 组合。
  - [x] 世界级 WaterSettings 从 world manifest `settings.water` 引用：`WaterRuntime`
        加载 settings-only `.hbnwater`，其字段作为 cell sidecar 默认值；session/game
        已接线。
- [ ] W1 水面网格 + 标准透明材质、岸边深度/颜色、地形联动，双端共用。
  - [x] 世界空间网格按 `TerrainHeightSampler` 裁剪 dry quad；浅深色/alpha 岸边纹理、
        程序化透明材质与 `MeshRenderer` 接线。
  - [ ] 双端 golden 与真实 GPU 回归（受外部 ecs-graphics 初始化崩溃阻塞）。
- [ ] W2/W3 平面反射/折射/水下/泡沫：ecs-graphics 与 hdrp-bgfx 双端实现或能力降级。
- [ ] 编辑器 volume 创建/编辑/预览。
  - [x] `EditorWaterPanel` 侧车 load/save/create、volume 增删与参数编辑；editor
        World 页签已接列表、中心/范围/水面/颜色/flow/foam/开关字段。
  - [x] viewport 代理预览：按 volume 水面范围绘制线框、选中 volume 深度线和名称，
        `preview volumes` 可关闭。
  - [x] viewport Alt+拖拽移动 volume，`snap surface to terrain` 可按地形高度吸附。
  - [x] viewport Ctrl+拖拽拉出 volume，松手创建并选中。
  - [x] 地形表面射线拾取：编辑器对当前 `TerrainEditor` 高度场做射线步进 + 二分，
        无地形或未命中时回退 y=0 ground plane。
- [ ] golden：双端水面与地形/岸边、透明排序、反射开关。
- 退出：示例水体可运行；双端可渲染；无排序/接缝问题；反射按能力降级。

### LW6 编辑器/打包/硬化（3-4 周）

- [x] World Partition 面板：`WorldPartitionPanel` 数据模型 +
      `hobi_editor --world-file=<path>` 的 Panels/World 页签。
- [x] 运行时 pin/force load/unload：`StreamingService` 同步/异步路径。
- [x] Cell Editor：`.hbns` 独立 World 编辑/保存；`.prca` 经 AssetService 读取，
      保存到 sibling `.hbns` 源路径。
- [x] PIE streaming：viewport 相机驱动 `updateAsync`，本地 `.hbns` 与打包
      `.prca`（asset root 初始化后）均可流送，停止卸载。
- [x] 编辑器 pin/unpin 与 force load/unload 控件（PIE streaming 期间）。
- [x] Streaming Debug：状态计数、预算、pin/force 队列、最后错误、本地/打包
      loadedBytes、Tracy activate/evict zone。

- [x] `hbn_packager --world`：manifest/cell 引用校验、world staging、
      `package.json` world 路径、`run.bat` 自动启动。
- [x] game `--world`/`--world-file` 启动参数与 `WorldRuntime`。
- [x] `hbn_world_bake --demo` 多 cell 示例；本地/打包 game 启动闭环。
- [ ] 完整示例世界 `world/open_world`（4 km 地形/植被/水体/HLOD）。
- [ ] 世界/地形/植被/水/HLOD 文档与快速开始。
- [ ] Partition 工具验收：单场景切 32×32 cells、跨 cell 引用、重复执行幂等。
- [ ] 纹理驻留验收：高 mip 驱逐/回载、显存预算、双端 mip 上传无卡顿。
- [ ] 性能基准：4 km 世界、25 cells、100k 植被、1080p60；显存/内存曲线。
- [x] `tools/run-tests.ps1 -Mode world`（CPU lane：streaming/terrain/vegetation/water
      单测；water renderer 用例仍走 `-Mode render`）；已更新 `AGENTS.md`。
- [ ] 双后端 golden 矩阵：ecs-graphics D3D11/Vulkan + hdrp-bgfx D3D11
      （hdrp Vulkan 验证后纳入）；Tier 2 缺失能力用例。
- [ ] 禁用矩阵、`hbn_min`、三平台编译、CI 接入；ecs-graphics fork 补丁记录。
- [ ] 10 次 PIE、1000 次 cell 循环、5 分钟 soak。
- 退出：第 1.3 节验收全部通过。

总计：约 22-31 周（单人，含 Tier 1 双端测试、自动 partition 与轻量纹理驻留）。
Tier 2 双后端 shader/pass 追加 4-8 周；完整 per-mip IO/虚拟纹理不在本数内；改动
ecs-graphics fork 时按 D031 记录补丁并单独评审。

## 8. 待决项与已定项

> D-LW9（自动分区）与 D-LW11（轻量纹理驻留）已于 2026-11-30 由 D032 决定提前：
> 分区进 LW1，纹理驻留进 LW3；下表保留记录。其余项实现前仍需确认。

| 编号 | 问题 | 推荐/状态 | 影响 |
|---|---|---|---|
| D-LW1 | 流式实体 ID 策略 | **已定（核心落地）**：cell 槽位命名空间（16+48 bit）；`SceneLoadOptions` 与同 cell 引用重映射已实现 | 存档/脚本引用稳定性 |
| D-LW2 | 世界清单格式 | JSON v1 + 可选二进制缓存 | 工具链/解析成本 |
| D-LW3 | HLOD 简化依赖 | meshoptimizer（MIT，私有链接） | 包体/烘焙质量 |
| D-LW4 | 大世界渲染器范围 | 双后端一等公民（D031）：Tier 1 标准材质双端；Tier 2 两套后端都实现 | 工作量翻倍/双端 golden |
| D-LW5 | 地形碰撞 | Jolt heightfield（非 mesh） | 性能/精度 |
| D-LW6 | 植被渲染 | MVP 分块合并网格，后续 GPU instancing | 实例规模/内存 |
| D-LW7 | cell 编辑模型 | 独立 World 编辑 + 保存回 cell | 编辑器复杂度 |
| D-LW8 | 默认 cell/预算 | 128 m cell、loadRadius=2、budget=2 ms | 体验/内存 |
| D-LW9 | cell 生产工作流 | **已定（D032）**：自动 partition tool + 手动 override；进 LW1；不做 OFPA | 作者效率/工具量 |
| D-LW10 | 世界尺寸/坐标精度 | 4 km float32；>10 km 单独立项 origin rebasing | 超大世界可行性 |
| D-LW11 | 纹理驻留排期 | **已定（D032）**：轻量 mip 驻留进 LW3，不等 docs/16 第 12 项；完整 per-mip IO 后置 | 地形画质/显存 |
| D-LW12 | 数据层/OFPA | MVP 不做；需要时按 cell 内 layer 掩码扩展 | 编辑/加载粒度 |

## 9. 测试与基准

### 9.1 单元/契约

- `hbn.streaming.manifest`：解析、重复 slot、缺失 cell、版本迁移、循环引用。
- `hbn.streaming.state`：状态转换、滞回、pin、预算淘汰、失败重试。
- `hbn.streaming.partition`：按 bounds 切 cell、跨 cell 实体、确定性、重复执行幂等。
- `hbn.streaming.ids`：命名空间、全局 ID 不冲突、重载稳定、卸载后 `lookup` 失效。
- `hbn.scene.instantiate_deferred`：全部引用类型重映射、失败回滚。
- `hbn.asset.texture_residency`：目标 mip、LRU/预算、上传去重、双端降级。
- `hbn.terrain.heightfield`：采样、边界、LOD/skirt、碰撞。
- `hbn.vegetation.placement`：确定性、密度/坡度/高度过滤。
- `hbn.water.volume`：bounds、岸边深度、透明参数。
- `hbn.hlod.selection`：距离/滞回/激活切换。
- `hbn.lod.system`：LOD 组件驱动、相机距离、mesh swap 回退。

### 9.2 集成/黄金图

- 4×4 cell 世界：相机路径、加载/卸载、资产零泄漏、物理 body 零残留。
- 单场景 partition 到 32×32 cells：跨 cell 引用、加载/保存往返、重复执行幂等。
- 纹理驻留：远景降 mip、近景回载、显存预算曲线；双端上传。
- 1000 次 cell 加载/卸载：ID 稳定、内存不增长。
- 地形/植被/水/HLOD 在 ecs-graphics 与 hdrp-bgfx 各跑 golden：ecs-graphics
  D3D11/Vulkan + hdrp-bgfx D3D11；Vulkan 容差对比；hdrp Vulkan 验证后纳入；
  Tier 2 缺失能力走降级用例。
- cell 边界接缝、HLOD 切换、LOD 切换双端截图。
- PIE 10 次无残留；打包产物独立启动。

### 9.3 性能

| 指标 | 目标 |
|---|---|
| streaming 主线程更新 | p95 ≤ 2 ms |
| 纹理上传预算 | ≤ 2 MB / ≤ 0.5 ms 每帧（默认） |
| cell 切换帧尖峰 | 无 > 10 ms |
| 活跃 cells | 25-49 |
| 植被实例 | 100k（示例世界） |
| 1080p 帧时间 | 参考机 60 fps |
| cell 循环 | 1000 次零泄漏 |
| 示例世界冷启动 | < 10 s |

## 10. 风险

| 风险 | 等级 | 缓解 |
|---|---|---|
| 双后端渲染器工作量翻倍 | 高 | Tier 1 共用标准路径；Tier 2 分阶段；能力矩阵/双端 golden |
| ecs-graphics fork 大世界补丁漂移 | 高 | 最小改动、`patches/` 记录、双端测试、可回滚 |
| 流式实例化造成主线程尖峰 | 高 | 实体/时间预算已接入；配置时间预算时单 cell 内按 slice decode+queue（每次至少 1 实体），完成前保持 `Loading`；Release 实测 128 提交帧 p95 约 1.9ms，512 约 2.9–3.5ms（首帧含 source poll/prepare）；稳定 ≤2ms 仍建议 ≤128 实体/cell |
| 跨 cell ID/引用破坏存档/脚本 | 高 | D-LW1 先定；引用重映射单测；`Exists` 容忍 |
| cell 卸载后脚本/音频/Timeline 悬挂 | 中 | 事件 + pin + 引用有效性测试 |
| 物理 heightfield 性能/精度 | 中 | 分块、layer/mask、独立基准 |
| HLOD 包体/烘焙时间 | 中 | 简化阈值、按需烘焙、确定性输出 |
| 4 km 地形层贴图显存 | 中 | D032 mip 驻留/每 cell 预算；完整 per-mip IO 后置 |
| 纹理驻留双端 mip 上传复杂 | 中 | 先 GPU mip 驻留；双端能力开关/降级；上传预算压测 |
| 编辑器 cell 编辑复杂度 | 高 | 独立 World + 复用 Prefab 编辑模式，不混入主 World |
| 单人范围超载 | 高 | 垂直切片优先；每阶段有可运行 demo；必要时砍 HLOD/水反射 |

## 11. 与主流引擎大世界方案对比

结论：**骨架是主流方案（cell/分区 + 流式源 + HLOD + 地形分块 + 植被密度 + 水体 +
异步预算 + 编辑器工具），但完整度是“中型引擎的可落地子集”，不是 UE5 级全量方案。**

| 维度 | 主流做法（UE5 / CryEngine / Unity+Addressables 等） | 本计划 |
|---|---|---|
| 空间分区 | 自动按 actor/资源分区、OFPA、数据层 | 128 m cell + manifest；自动 partition tool 进 LW1（D032）；不做 OFPA |
| 流式 | streaming source、优先级、异步预算、per-actor 粒度 | 同骨架；cell 粒度，合并 chunk 控制对象数 |
| HLOD | 自动 HLOD + impostor + 过渡 | 离线合并代理 MVP，impostor Tier 2 |
| 地形 | heightfield chunk/clipmap + splat + 纹理流送 | heightfield chunk/LOD/碰撞；Tier 1 baked atlas + mip 驻留（D032） |
| 植被 | 密度图 + GPU instancing/GPU culling | 密度图 + 合并网格 MVP；GPU instancing Tier 2 |
| 水 | volume + 平面反射/折射/水下 | volume + W1 标准水面；反射/折射 Tier 2 双端 |
| 编辑器 | 单世界内边流式边编辑 | 独立 World 编辑 cell，保存回写（更简单但不如 UE 顺滑） |
| 坐标 | origin rebasing / 大世界坐标 | 4 km float32；>10 km 单独立项 |
| 规模化渲染 | 纹理流送、GPU-driven、虚拟几何 | 合并 mesh/代理 + 现有 ECS batch；不追 Nanite 类方案 |
| 附属流式 | 导航网格 tile、音频 zone、网络 relevancy | 实体/物理/音频随 cell；导航/网络后置 |

因此：

- **4 km 中型开放世界**：本计划足够接近主流，能做完、能测、能打包。
- D032 已把自动分区与轻量纹理驻留提前，主要差距缩小为：完整 per-mip IO/虚拟纹理、
  GPU instancing/GPU-driven、Data Layers/OFPA、origin rebasing、导航/网络流式。
- **对标 UE5 大型开放世界**：上述剩余项仍需后续里程碑；其中 origin rebasing 在
  >10 km 前必须立项，导航/网络流式依赖对应模块。

## 12. 与现有文档的关系

- `docs/16-post-beta-backlog.md` 第 3-6 项：本文是其实施规划；第 12 项只保留
  完整纹理流送/超分/PSO 等，轻量 mip 驻留已按 D032 提前。
- `docs/01-decisions.md`：D031 双后端一等公民；D032 自动分区与轻量纹理驻留提前。
- `docs/05-rendering.md`：新增 §1.1 双后端策略、Tier 1/Tier 2 与能力矩阵。
- `docs/13-roadmap.md`：beta 后新增 LW0-LW6；不改变 beta 里程碑。
- `docs/03-modules-and-plugins.md`：`hbn_streaming` 加入后置模块清单；
  terrain/vegetation/water 模块在实现后补模块表。
- `docs/06-assets-and-scene.md`：新增 `SceneLoadOptions`/cell 保存/组件桥后同步更新。
- `docs/05-rendering.md`：地形 splat/水 pass 双端实现后，同步能力表与双端 golden。
- `docs/10-editor.md`：新增 World Partition/Terrain/Vegetation/Water/HLOD 面板后更新。
- `docs/17-testing-and-perf.md`：新增 world 测试组与基准后更新。
