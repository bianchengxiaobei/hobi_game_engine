# 44 资产管线：导入设置、依赖图、运行时变体、材质源与 LOD

> 状态：需求与实施规划（2026-12-03）；D050/D051 已登记；AIP-000/010/020/030/035/040/050/060/080/090 已完成，
> AIP-070 的 `asset import/sync` 与 ASSET-002 的 `asset pack/verify` 已完成；AIP-100 的
> 项目模式/数据层/Import 面板/typed controls 已完成，UI smoke 待补；AIP-110 的 watcher/
> debounce/coordinator 与 editor 接线已完成，AIP-120 的 image/material/sprite 覆盖同步已完成；
> AIP-130/200/210/220/230/240/250（`-Mode asset`、`.hbnmaterial` importer、材质文档模型、
> 材质编辑器 UI、parent 重导传播、DCC 提取/全局替换、Phase 2 测试/文档、
> asset_catalog 生成、Parcel variant 地址/report）已实现；AIP-220 的 UI smoke
> 待完整 editor 构建；AIP-430..AIP-670 待实现。
> 后续按本文 `AIP-*` 任务逐项落地；每完成一项更新状态、实现证据与测试命令。
> P2 渲染现代化新增 `.hbnvt`（VT 页表/页 blob）与 `.hbnrt`（RenderTarget）资产；
> 需求、schema 与 import/pack 规则见 `docs/50-rendering-modernization.md`，落地时在本文补 AIP 任务。
> 关联：`docs/01-decisions.md`、`docs/02-architecture.md`、`docs/03-modules-and-plugins.md`、
> `docs/06-assets-and-scene.md`、`docs/10-editor.md`、`docs/16-post-beta-backlog.md`、
> `docs/17-testing-and-perf.md`、`docs/18-preflight-checklist.md`、`docs/22-editor-manual.md`、
> `docs/32-cli-and-ai.md`、`docs/43-debug-tools.md`。
> 上游：`Parcel`（meta/import/pack/runtime）、`ecs-graphics`（MaterialProperty 组件）、
> `hdrp-bgfx`（RenderObject 与 shader）。

## 0. 结论与阅读方式

本文是后 Beta 资产管线的唯一任务清单。目标不是重写 Parcel，而是在 Parcel 的
cook/pack/manifest 之上补齐现代引擎的资产工作流：

1. **导入设置 UI + 规则 + 源码级依赖图 + 重导入**：美术在编辑器里改贴图/材质源后，
   不需要重启或手工打包。
2. **运行时资产变体**：同一个逻辑资产（贴图/材质/Sprite）可在运行时切换多套 cooked 数据；
   按资产独立选择，也支持 group 一起切换。
3. **材质源与材质实例**：`.hbnmaterial` 是材质源；支持 parent/instance 继承、编辑器编辑保存、
   从 DCC 材质一键提取并全局替换引用。
4. **运行时材质参数覆盖**：per-entity 的 baseColor/emissive/alphaCutoff/metallic/smoothness，
   类似 Unity MaterialPropertyBlock / Unreal per-instance custom data。
5. **自动 LOD**：FBX/glTF 导入时用 meshoptimizer 生成 LOD 链，覆盖静态、蒙皮与 morph 网格；
   运行时按相机距离选择 LOD。

执行顺序以第 9 节的任务表和依赖为准；任何接口/行为变更必须同步更新本文与
`docs/01-decisions.md`。

## 1. 现状核实（2026-12-03）

| 能力 | 当前实现 | 缺口 |
|---|---|---|
| 导入设置 | Parcel `.parcelmeta` 保存 importer/settings/sourceHash/settingsHash；`parcel::import::ImportOptions` 已有 `project/source/output/db/target/jobs/force/dry_run` | AIP-030 已提供 source 扫描/状态与原始 meta 读写；AIP-040 已提供规则解析/glob/合并；AIP-100 提供 Import 面板 typed controls |
| 增量导入 | `ImportDB` 按 sourceHash + settingsHash + importerVersion + dependencyOutputHash 跳过 | AIP-035 已合并显式源旧记录；失败源保留旧记录 |
| 依赖数据 | `.parcelmeta.dependencies`、`ImportDBRecord.dependencies`、manifest dependency table | 无源码级反向图/影响集 API；无环/重复/失效的可视化 |
| 打包 | `parcel::pack::RunPack` + `build_db.json` 增量 bundle、collector/address/pack/filter rule | 无 variant 地址/bundle 语义；无 variant 报告 |
| manifest 热切换 | `ResourcePackage::ReloadManifest()`（`parcel/cpp/include/parcel/runtime/resource_package.hpp:141`） | AIP-080 已暴露 `AssetService::reloadManifest`；EditorSimulate 组合重扫 |
| 编辑器快速迭代 | Parcel `PlayMode::EditorSimulate` 直接读松散 `.prca` | AIP-080 已接 Hobi；`AssetService::reloadManifest` 先 `RescanSimulateAssets` 再 reload，新 GUID 可加载 |
| 资产级热替换 | AIP-090 已提供 `RenderAssetRegistry::reloadTexture/reloadMaterial/reloadSprite` | 保持 index/id 稳定，替换后 revision 递增 |
| 运行时变体 | glTF 仅 `KHR_materials_variants` 单次选择；Parcel 无 per-asset variants | 需 `.parcelmeta` v2、variant catalog、runtime alias、on-demand load |
| 材质源 | 只有 importer 生成的 `MaterialAsset`；无 `.hbnmaterial` | 需材质源 importer、parent/instance、编辑器 |
| 材质参数覆盖 | ECS 已有 `MaterialPropertyOverride` / `HDRPMaterialProperty*`；HDRP `RenderObject` 无 override 字段 | 需引擎 `MaterialPropertyBlock` + HDRP 渲染器 patch |
| LOD | 无 MeshAsset LOD；渲染器有 `MeshLODGroupComponent`，Hobi 场景未序列化，HDRP 无对应路径 | 需 MeshAsset v3 index-only LOD + 运行时距离选择 |
| 编辑器预览 | `EditorPreviewAssets` 拷贝 registry 到主 RenderScene；AIP-120 已按 stable id 覆盖已拷贝 image/material | 热重载覆盖已落地；mesh 覆盖后续扩展 |
| 源资产选择 | 编辑器已有 manifest 浏览、依赖树、Mesh/Prefab/Sprite/VFX 操作 | 无 source 文件树、无导入设置、无变体/材质/LOD 面板 |

补充事实：

- Parcel 的 `RunImport` 已由 AIP-035 改为：显式源导入合并旧 DB，未触及记录保留，
  失败源保留旧记录；全量扫描才删除已不存在的 source 记录。
- Parcel `ReloadManifest` 只重读 manifest；AIP-080 新增 `RescanSimulateAssets`，
  Hobi `AssetService::reloadManifest` 在 EditorSimulate 下组合 rescan + reload manifest，
  新增 GUID 不需要重建 AssetService。
- Parcel 当前只编译了 meshoptimizer 的优化器，没有 `simplifier.cpp`
  （`Parcel/third_party/CMakeLists.txt:99`）；自动 LOD 需要补同版本 0.18 的 simplifier。
- ECS 渲染器已有 per-entity 材质属性组件；HDRP 的 `RenderObject` 只有
  material index/mesh index，没有 per-object override。

## 2. 目标、非目标与成功标准

### 2.1 目标

1. 美术在编辑器里修改贴图或材质源并保存后，编辑器/PIE 在 1 秒内看到更新；
   不重启编辑器、不手工执行 pack。
2. 资产浏览器可查看 source 状态（未导入/最新/过期/失败/不支持）、导入规则、
   源码级依赖和反向影响集；可对选中 source 执行 reimport。
3. 同一逻辑资产可声明多个变体（如 `default/low/high` 或 `default/red/blue`），
   运行时按资产独立切换；可用 group 一起切换；变体可被打包运行时使用。
4. 材质可在编辑器内创建、编辑、保存为 `.hbnmaterial`；支持 parent/instance；
   可从 DCC 生成的 `MaterialAsset` 一键提取成材质源并全局替换引用。
5. 实体级材质参数覆盖可在 C++/C# 和场景/Prefab 中设置，两个渲染后端输出一致。
6. FBX/glTF 导入时自动生成 LOD；静态、蒙皮、morph 网格都可用；运行时按距离选择，
   阴影/depth 与主视图一致。
7. 以上能力在 Parcel 缺失、渲染器缺失、编辑器关闭时显式降级；`hbn_min` 不受影响。

### 2.2 非目标

- 不做完整材质节点图/Shader Graph；只做基于现有 MaterialAsset 字段的材质源与实例。
- 不做运行时任意 shader 参数/sampler 覆盖；第一版只支持内置 PBR 标量/颜色属性。
- 不做场景/Prefab/动画/视频等全资产类型的变体；首批只做 Texture/Material/Sprite。
- 不做变体 bundle 拆分（第一版同源共用 bundle；后续作为性能优化）。
- 不做 LOD 顶点内存压缩；第一版 LOD 只减少索引/三角形，顶点/skin/morph 共享。
- 不做流式虚拟纹理、ASTC 平台全套、材质参数动画曲线等后置项。
- 不改变 D001 单 World、D020 CommandBuffer、D021 顺序调度规则。
- 不新增第三方 JSON 库；JSON 继续复用 Parcel 实现。

### 2.3 成功标准

| 编号 | 标准 | 证据 |
|---|---|---|
| S1 | 改贴图保存后 1 秒内编辑器/PIE 更新，无手工 pack | `hbn.integration.asset_hot_reload` + 手工录屏/日志 |
| S2 | 导入设置面板可改 texture/FBX/glTF/shader 设置并触发 reimport | `hbn.editor.asset_import.*` + CLI JSON |
| S3 | 源码级依赖图/反向影响集正确，循环不崩溃 | `hbn.asset_import.dependency graph*` |
| S4 | 同一 logical GUID 的 texture/material/sprite 在运行时切换变体 | `hbn.asset.variant_runtime` |
| S5 | 变体 group 一起切换；缺变体回退 default | `hbn.asset.variant_group` |
| S6 | 变体 on-demand 加载/释放无句柄泄漏 | `hbn.asset.variant_leaks` |
| S7 | `.hbnmaterial` 创建/编辑/继承/保存/reimport 全流程 | `hbn.editor.material_source` |
| S8 | DCC 材质提取后场景+Prefab（含嵌套）引用全局替换，失败回滚 | `hbn.integration.material_extract_replace` |
| S9 | per-entity material property override 双后端像素一致 | ECS D3D11/Vulkan + HDRP D3D11 golden |
| S10 | 静态/蒙皮/morph mesh 自动 LOD，距离切换正确 | `hbn.asset.lod` + 双后端截图 |
| S11 | 无变体/无 override/无 LOD 的旧资产路径保持 0-diff | 现有 asset/scene/render golden |
| S12 | `hbn_min`、模块禁用矩阵、Parcel 缺失 stub 均通过 | 构建/契约测试 |
| S13 | source 扫描给出未导入/最新/过期/失败/不支持状态 | `hbn.asset_import.*` |

## 3. 对比现代游戏引擎

| 维度 | Unity | Unreal | Cocos | 本方案 |
|---|---|---|---|---|
| 资产变体 | AssetBundle variants、Addressables labels | 平台 cook、Primary Asset Bundles/chunk | SpriteAtlas variants 运行时切换 | `.parcelmeta` v2 per-asset variants + group + asset catalog |
| 变体作用域 | 全局/标签 | 全局/主资产 | 每个 atlas | 按资产独立 + 可选 group |
| 变体加载 | Addressables 异步 | 流式/按需 | 运行时切换 | on-demand load/release；bundle 先共用 |
| 材质实例 | Material + Material Instance + MPB | Material Instance + Parameter Collection + per-instance data | 材质实例/属性 | `.hbnmaterial` parent/instance（扁平化）+ `MaterialPropertyBlock` |
| 运行时改参数 | MaterialPropertyBlock | Per-instance custom data | 材质属性 | 引擎 `MaterialPropertyBlock`，ECS/HDRP 双后端 |
| 自动 LOD | LOD Group + 自动 LOD | LOD Group + Simplygon | 手动/工具 | MeshAsset v3 index-only LOD，导入自动生成 |
| 导入设置 | Asset importer + Preset | Import Settings + 平台覆盖 | 导入面板 | `.parcelmeta` + import rules + variant overrides |
| 热重载 | 编辑器 reimport | Live Coding/Material recompile | 编辑器 reimport | Parcel EditorSimulate + manifest reload + registry reload |

差异说明：

- Unity 的 AssetBundle variants 更偏平台/质量全局变体；本方案的 per-asset variants 更接近
  Addressables label + SpriteAtlas variant 的组合。
- Unreal 的 LOD 与材质实例偏向资产内部；本方案把实例在 cook 时扁平化，渲染器保持简单。
- 本方案不把材质节点图放进资产管线；材质源只覆盖 Parcel `MaterialAsset` 已有字段。

## 4. 总体架构与模块边界

```text
Editor / hobi_cli / game
   │
   ├─ hbn_asset_import（新，离线/编辑器侧）
   │    ├─ source 扫描 / .parcelmeta 读写
   │    ├─ import rules / variant 声明
   │    ├─ 源码级依赖图 / 反向影响集
   │    ├─ background import + pack job
   │    └─ asset_catalog.json 生成
   │
   ├─ hbn_asset（runtime）
   │    ├─ AssetService：EditorSimulate / reloadManifest / load by guid
   │    ├─ AssetCatalogService：读 asset_catalog.json
   │    ├─ AssetVariantService：per-asset/group 切换、on-demand load/release
   │    ├─ RenderAssetRegistry：logical→physical alias、reload、remove
   │    └─ MaterialPropertyBlock / LOD 选择的运行时支持
   │
   ├─ hbn_editor
   │    ├─ Import 面板、依赖图
   │    ├─ 材质编辑器/材质实例/DCC 提取
   │    ├─ 变体编辑器/运行时变体预览
   │    └─ LOD 配置 Inspect
   │
   └─ 渲染器
        ├─ ecs-graphics：复用 HDRPMaterialProperty* / MaterialPropertyRegistry
        └─ hdrp-bgfx：RenderObject + shader/instance data 的 override 支持
```

模块约束：

| 归属 | 内容 | 约束 |
|---|---|---|
| `hbn_asset_import` | 导入/规则/依赖图/pack job | 不进入 `hbn_min`；Parcel 缺失时 stub；公共头不暴露 Parcel |
| `hbn_asset` | catalog/variant/reload/registry | 公共头不暴露 Parcel/entt/bgfx；只在主线程接触 RenderScene |
| `hbn_editor` | UI/材质编辑/变体/LOD 面板 | ImGui 只在 editor 私有实现；公共头不包含 ImGui |
| `parcel_import`/`parcel_pack` | 变体 cook/pack | 只做本文列出的有界扩展；不新增第三方依赖 |
| `ecs-graphics`/`hdrp-bgfx` | 材质 override/LOD 消费 | 仅允许本文与 D051 记录的有界改动；既有 golden 0-diff |

线程规则：

- 导入/打包 worker 不访问 entt、World、RenderScene；只读源文件、写 cooked/db/meta。
- manifest reload、registry reload、variant alias 切换、材质覆盖写入只在主线程。
- 文件 watcher 只在主线程 poll；import job 完成后由主线程应用结果。
- 同一项目同一时间只允许一个 import/pack job；写 `.hbn_import.lock` 防止编辑器与 CLI 并发。

## 5. 数据与格式

### 5.1 `.parcelmeta` v2

默认变体保持 v1 顶层字段；非默认变体追加 `variants[]`。`version=2`，旧 v1 仍可读。

```json
{
  "version": 2,
  "sourceGuid": "0123456789abcdef0123456789abcdef",
  "importer": "texture",
  "importerVersion": 3,
  "sourceHash": "sha256:...",
  "defaultVariant": "default",
  "settings": {
    "target": "windows",
    "sRGB": true,
    "generateMips": true,
    "compression": "bc7",
    "compressionQuality": "balanced"
  },
  "settingsHash": "sha256:...",
  "assets": [
    {
      "guid": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
      "type": "TextureAsset",
      "role": "texture",
      "localId": "texture"
    }
  ],
  "dependencies": [],
  "variants": [
    {
      "name": "low",
      "settings": {
        "target": "windows",
        "sRGB": true,
        "generateMips": true,
        "compression": "bc1",
        "compressionQuality": "fast"
      },
      "settingsHash": "sha256:...",
      "assets": [
        {
          "guid": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
          "logicalGuid": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
          "type": "TextureAsset",
          "role": "texture",
          "localId": "texture:variant=low"
        }
      ],
      "dependencies": []
    }
  ]
}
```

规则：

- `defaultVariant` 缺省为 `"default"`；默认变体资产必须存在于顶层 `assets`。
- `variants[].assets[].logicalGuid` 必须指向同 source 的默认变体资产；用于运行时 catalog。
- 变体名项目内同一 source 内唯一，匹配 `[A-Za-z0-9_.-]{1,64}`；`default` 保留。
- 非默认变体资产 GUID 由
  `MakeVariantSubAssetGuid(sourceGuid, role, localId, variant)` 生成；默认变体仍用
  `MakeSubAssetGuid`，保证旧 GUID 不变。
- `ImportDB` 记录按 `(source, variant)` 去重；显式源导入必须合并旧记录。
- 删除变体时删除其 output 记录；默认变体不可删除。
- `settingsHash` 由 Parcel 导入时重算；UI 不手写。

### 5.2 变体地址、bundle 与 catalog

非默认变体地址使用稳定后缀：

```text
默认：Assets/Textures/Hero.png
low ：Assets/Textures/Hero.png#v=low
red ：Assets/Textures/Hero.png#v=red
子资产：Assets/Textures/Hero.png#v=low#texture
```

- `#v=<variant>` 由 Parcel pack 生成；catalog 记录最终 address，运行时不拼字符串。
- 第一版同源所有变体共用 bundle；后续 `AIP-650` 再按变体拆 bundle。
- `asset_catalog.json` 放在 package root（与 `manifest.bytes` 同级），由 `hbn_packager`
  原样复制；EditorSimulate 也读同一文件。

```json
{
  "schema": 1,
  "assets": {
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa": {
      "source": "Assets/Textures/Hero.png",
      "variants": [
        { "name": "default", "guid": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "address": "Assets/Textures/Hero.png" },
        { "name": "low", "guid": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", "address": "Assets/Textures/Hero.png#v=low" }
      ]
    }
  },
  "groups": [
    { "name": "HeroOutfit", "assets": ["aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"] }
  ],
  "meshLods": {
    "cccccccccccccccccccccccccccccccc": [
      { "lod": 1, "maxDistance": 25.0 },
      { "lod": 2, "maxDistance": 50.0 }
    ]
  }
}
```

- `assets` 的 key 是 logical/default GUID。
- `groups` 只存 logical GUID；切换 group 时对每个成员设置同名变体，成员缺该变体则回退 default。
- `meshLods` 只存距离；LOD 网格在 MeshAsset 内，不单独打包。
- catalog 生成失败不阻断导入，但阻断变体运行时并记录明确错误。

### 5.3 `.hbnmaterial` 材质源

`material` importer 支持 `.hbnmaterial`，输出完整 `MaterialAsset`。所有字段可选，缺省用
`MaterialAsset` 默认值；纹理路径相对材质文件或项目根解析。

```json
{
  "schema": 1,
  "name": "Hero Body",
  "parent": "Materials/HeroBody_Base.hbnmaterial",
  "type": "lit",
  "alphaMode": "opaque",
  "doubleSided": false,
  "renderQueue": 2000,
  "baseColor": [1.0, 1.0, 1.0, 1.0],
  "metallic": 0.0,
  "roughness": 0.5,
  "emissive": [0.0, 0.0, 0.0],
  "emissiveStrength": 1.0,
  "normalScale": 1.0,
  "occlusionStrength": 1.0,
  "alphaCutoff": 0.5,
  "textures": {
    "baseColor": { "path": "../Textures/Hero.png", "uvSet": 0 },
    "normal": { "path": "../Textures/Hero_N.png", "uvSet": 0 }
  },
  "variants": {
    "red": {
      "baseColor": [1.0, 0.0, 0.0, 1.0],
      "textures": {
        "baseColor": { "path": "../Textures/Hero_Red.png", "variant": "low" }
      }
    }
  }
}
```

规则：

- `parent` 递归合并；父链必须无环；实例只存覆盖字段；importer 输出扁平化
  `MaterialAsset`，运行时无 parent 依赖。
- 纹理 `variant` 显式指定目标纹理变体；未指定时先找同名变体，再回退 default。
- 纹理路径必须解析到项目内源文件；缺失/越界/非法 sampler 产生 importer error。
- `variants` 只在 `.parcelmeta` 声明了同名变体时生效；多余变体产生 warning。
- 实现（2026-12-04）：importer 支持全字段、parent 深度/环检测、纹理路径归一化与
  `materialVariant` 选择；纹理 `variant` 在 P-01 前使用 default 并产生 warning。
- `.hbnmaterial` 不是 `.parcelmeta` 的替代；导入设置（target/压缩等）仍在 `.parcelmeta`。

### 5.4 MeshAsset v3 LOD 链

```cpp
struct MeshLod {
    std::vector<std::uint32_t> indices;      // 引用 base mesh.vertices
    std::vector<SubMesh> subMeshes;          // 与 indices 一致
    Bounds bounds;
};

class MeshAsset {
    // 原有 vertices/indices/skin_vertices/morph_targets/sub_meshes/bounds 不变
    std::vector<MeshLod> lods;               // LOD1..N；LOD0 使用主 indices
    std::vector<float> lodMaxDistances;      // 与 lods 对齐；单位世界单位
};
```

- LOD indices 引用**同一份 base vertices**；skin weights、morph deltas 不复制、不重映射。
- 导入时对每个 submesh 分别 `meshopt_simplify`，保持 submesh 的 material index 和 range。
- 只降低索引/三角形；第一版不压缩顶点内存。后续全属性 compaction 作为 `AIP-660` 优化项。
- Morph target 的 delta 仍按 base vertex 索引解释；LOD indices 只是子集。
- 物理/collision 使用 LOD0；LOD 不影响 `MeshCollision`。
- 导入设置：`generateLods`、`lodRatios`、`lodMaxDistances`、`lodMinTriangles`、
  `lodTargetError`；所有值进入 `settingsHash`。

### 5.5 MaterialPropertyBlock

```cpp
struct MaterialPropertyValue {
    std::string name;                 // "_BaseColor", "_EmissiveColor", ...
    std::array<float, 4> value{};     // 未用分量保持 0
    std::uint8_t components = 4;      // 1..4
};

struct MaterialPropertyBlock {
    std::vector<MaterialPropertyValue> properties;
};
```

首版支持：

| 名称 | 分量 | ECS 映射 | HDRP 映射 |
|---|---|---|---|
| `_BaseColor` | 4 | `HDRPMaterialPropertyBaseColor` | per-object baseColor override |
| `_EmissiveColor` | 3/4 | `HDRPMaterialPropertyEmissiveColor` | per-object emissive override |
| `_AlphaCutoff` | 1 | `HDRPMaterialPropertyAlphaCutoff` | alpha cutoff override |
| `_Metallic` | 1 | `HDRPMaterialPropertyMetallic` | metallic override |
| `_Smoothness` | 1 | `HDRPMaterialPropertySmoothness` | smoothness override |

- 未知名称：第一版记录一次 warning 并忽略；自定义 shader 属性后置。
- 值范围由写入 API 校验（颜色 0..1 或 HDR 允许 >1；alphaCutoff 0..1；metallic/smoothness 0..1）。
- 组件进场景/Prefab；无 override 时渲染路径与现状 0-diff。

### 5.6 导入规则与项目配置

`ProjectAssetsConfig` 增加：

```json
"assets": {
  "source": "Assets",
  "cooked": "cooked",
  "database": "import.db",
  "root": "build/windows/my_game/0.1.0",
  "packConfig": "pack.json",
  "importRules": "asset_import_rules.json",
  "variants": ["default", "low", "high"],
  "variantGroups": {
    "HeroOutfit": ["Assets/Materials/Hero_Body.hbnmaterial", "Assets/Textures/Hero.png"]
  }
}
```

- `importRules` 可省略；非空时是项目相对 JSON 路径，doctor 检查存在。
- `variants` 可省略，空表示仅隐式 `default`；名称匹配 `[A-Za-z0-9_.-]{1,64}` 且不可重复。
- `variantGroups` 可省略；group 名不可为空，成员为项目相对 source 路径，不可为空或重复，
  doctor 检查文件存在。

`asset_import_rules.json`：

```json
{
  "schema": 1,
  "defaults": {
    "texture": { "sRGB": true, "generateMips": true, "compression": "auto" }
  },
  "rules": [
    {
      "match": "Textures/**/*.png",
      "importer": "texture",
      "settings": { "compression": "bc7", "compressionQuality": "best" }
    },
    {
      "match": "UI/**/*",
      "importer": "texture",
      "settings": { "format": "rgba8", "compression": "none", "sRGB": true }
    }
  ]
}
```

优先级：`.parcelmeta` per-source override > 规则 > importer defaults。
所有匹配规则按 specificity 从低到高合并，字段级由更具体规则覆盖；specificity 相同时后声明者胜。
specificity 依次比较：literal 字符更多、wildcard 更少、`**` 更少、路径段更多。

- glob 支持 `*`（不跨 `/`）、`?`（单字符，不匹配 `/`）、`**`（跨 `/`）；
  source 路径为项目相对、正斜杠、区分大小写。
- `defaults` 按 importer 名匹配；规则 `importer` 可省略，非空时必须匹配。
- `applyImportRulesToMetaFile` 只 patch `.parcelmeta` 的 `settings`，保留未知顶层/设置字段，
  不重写 `settingsHash`（下次导入由 Parcel 重算）。
- UI 必须显示字段来源（default/rule/meta）；保留 `.parcelmeta` 中 UI 不认识的字段。

### 5.7 源码级依赖图

`hbn::asset_import` 提供后端无关的 source 图；source 路径为项目相对、正斜杠、区分大小写。
ImportDB 的 dependency GUID 通过 output GUID ownership 映射到 source；找不到 owner 的 GUID
进入 `unresolved`，不伪造 source 节点。

```cpp
struct SourceDependencies {
    std::string source;
    std::vector<std::string> outputs;      // 本 source 产出的 asset GUID
    std::vector<std::string> dependencies; // 本 source 引用的 asset GUID
};
struct UnresolvedDependency {
    std::string source;
    std::string guid;
};
struct DependencyGraph {
    std::vector<std::string> sources;
    std::map<std::string, std::vector<std::string>> dependencies;
    std::map<std::string, std::vector<std::string>> dependents;
    std::vector<UnresolvedDependency> unresolved;
    std::vector<std::vector<std::string>> cycles;
    std::string error;
};
DependencyGraph buildDependencyGraph(const std::vector<SourceDependencies>& sources);
DependencyGraph loadDependencyGraph(std::string_view importDbPath);
std::vector<std::string> directDependencies(const DependencyGraph&, std::string_view source);
std::vector<std::string> transitiveDependencies(const DependencyGraph&, std::string_view source);
std::vector<std::string> affectedSources(const DependencyGraph&, std::string_view source);
```

- `sources`、`dependencies`、`dependents` 均排序并去重；反向闭包用于 `Reimport + dependents`。
- 依赖/反向闭包不包含查询起点；环通过 visited 终止，不会无限递归。
- `cycles` 为 Tarjan 强连通分量（自环为单元素环），只用于检测/高亮，不枚举所有简单环。
- 同一 output GUID 指向不同 source、空 source/output/dependency GUID 返回 `error`。
- `loadDependencyGraph` 读取 Parcel ImportDB；stub 仅保留纯图构建/查询并对加载返回错误。

### 5.8 后台 import/pack job

`AssetJob` 将 `runImport` 或 Parcel `RunPack` 放到独立 worker；主线程只轮询进度并在完成后应用结果，
worker 不访问 entt/World/RenderScene。

```cpp
enum class JobKind { Import, Pack };
enum class JobState { Idle, Running, Succeeded, Failed, Cancelled };
struct JobProgress {
    JobKind kind;
    JobState state;
    std::string stage;       // queued/importing/packing/done/failed/cancelled
    std::uint32_t completed;
    std::uint32_t total;
    double fraction;
    std::uint64_t elapsedMs;
    std::string message;
    std::string error;
};
class AssetJob {
    bool start(std::string* error = nullptr);
    bool cancel() noexcept;
    void wait();
    JobProgress progress() const;
    ImportSummary importSummary() const;
    PackSummary packSummary() const;
};
```

- 同一项目同一时间只允许一个 job；`start` 原子创建 `<projectRoot>/.hbn_import.lock`，
  完成、失败、取消或析构时释放。锁已存在时 `start` 返回 false，不启动 worker。
  进程崩溃可能遗留锁文件，AIP-060 不自动清理（后续可加 PID/lease）。
- `start` 不等待导入/打包；`wait` 只供 CLI/测试或退出前 join，UI 不调用。
- `cancel` 是 best effort：Parcel 操作不可中断，只会在操作返回后标记 `Cancelled`；
  已写入的 cooked/meta/pack 文件不回滚。取消发生在 worker 启动前时不会执行导入/打包。
- import 失败（fatal 或任一 source import 失败）进入 `Failed`，同时保留 `ImportSummary`；
  pack 失败/报告 errors 同样进入 `Failed`，`PackSummary` 保留输出目录、计数和 diagnostics。
- 进度按稳定 stage 暴露；当前 Parcel 没有 per-source progress callback，所以 import 的
  `completed/total` 在完成时给出，UI 主要显示 stage/耗时，不应假设细粒度进度。
- `pack` capability 在 Parcel 可用时启用；stub 的 `start` 仍可启动 worker 但任务立即失败。

## 6. 运行时设计

### 6.1 AssetCatalogService

```cpp
namespace hbn::asset {

struct AssetVariantEntry {
    std::string name;
    AssetGuid guid{};
    std::string address;
};

struct AssetVariantSet {
    AssetGuid logical{};
    std::string source;
    std::vector<AssetVariantEntry> variants;
};

class AssetCatalogService {
public:
    bool load(AssetService& assets, std::string_view catalogPath, std::string* error = nullptr);
    bool reload(std::string* error = nullptr);

    const AssetVariantSet* find(AssetGuid logical) const noexcept;
    std::optional<AssetVariantEntry> resolve(AssetGuid logical, std::string_view variant) const;
    std::vector<std::string> variantNames(AssetGuid logical) const;
    std::span<const std::string> groupAssets(std::string_view group) const;
    std::optional<float> lodDistance(AssetGuid mesh, std::uint32_t lod) const;
};

}
```

- catalog 路径来自 `AssetConfig.catalogPath`，默认 `<root>/asset_catalog.json`。
- JSON 用 Parcel `ParseJson` 私有解析；公共头只暴露 POD。
- load 失败时变体功能禁用，普通资产加载不受影响。

### 6.2 AssetVariantService

```cpp
namespace hbn::asset {

enum class VariantLoadState : std::uint8_t { Idle, Loading, Ready, Failed };

struct VariantStatus {
    std::string variant;
    VariantLoadState state = VariantLoadState::Idle;
    std::string error;
};

class AssetVariantService {
public:
    bool initialize(AssetService& assets, RenderAssetRegistry& registry,
                    AssetCatalogService& catalog, std::string* error = nullptr);
    void update(double budgetMs = 0.0);

    bool setVariant(AssetGuid logical, std::string_view variant, std::string* error = nullptr);
    bool setGroupVariant(std::string_view group, std::string_view variant,
                         std::string* error = nullptr);
    std::string activeVariant(AssetGuid logical) const;
    VariantStatus status(AssetGuid logical) const;

    void releaseUnused();
    void shutdown();
};

}
```

切换状态机：

```text
Idle -> resolve physical -> load AssetService handle -> wait Ready
     -> register physical asset (mesh/material/image/sprite)
     -> set registry alias -> bump revision
     -> release old variant handles -> Idle
     失败：保留旧 alias，状态 Failed，记录 error，不破坏场景
```

- 同一 logical 的 active variant 只影响所有引用该 GUID 的实体。
- group 切换按成员顺序执行；成员缺变体时回退 default。
- `update` 在 BeginFrame 后调用，预算 2–4ms；不阻塞主线程。
- 实现（2026-12-04）：catalog schema/asset/group/lod 解析、`resolve` 缺失变体回退
  default、group 成员批量选择与状态记录已接入；AIP-340 已接入 AssetService
  异步 load、按 kind 注册、registry alias、旧 handle 释放与失败回退。
- `update(budgetMs)` 轮询 Loading handle；material/sprite 依赖纹理时复用
  `addMaterialAsync`/`addSpriteAsync`/registry update，未注册前保持 Loading。
- AIP-340 验证（2026-12-04，renderer lane）：真实 EditorSimulate texture/material/sprite 包
  default/low 切换、失败保留旧 alias、旧 handle 释放与 removeImage 清理，
  `hbn.asset.asset variant service loads releases and removes physical variants`
  1/1、74 assertions；material/image remove 1/1、21 assertions。
- C# API（2026-12-04，AIP-360）：HostApi v17 在尾部追加 `assetVariantSet`/
  `assetVariantSetGroup`/`assetVariantActive`/`assetVariantStatus`，保持旧字段偏移；
  managed `Assets` 提供 `SetVariant(string|Guid128, variant)`、`SetGroupVariant`、
  `ActiveVariant`、`TryGetVariantStatus`（Idle/Loading/Ready/Failed）。未注入
  `ScriptService::setAssetVariantCallbacks` 时返回 false/空状态，切换本身仍由
  `AssetVariantService` 异步完成；迁移时不解析物理地址，逻辑 GUID 用 32 位 hex。
  验证：`hbn.script.script host ABI contract is v17...` 1/1、11 assertions；
  `hbn.script.script asset variant api delegates selections and status` 1/1、36 assertions。
- AIP-370 验证（2026-12-04）：integration fixture 用 Parcel `RunPack` 生成真实 package
  （manifest + bundles），`AssetService` 以 Package 模式加载；catalog 写入 package root。
  `hbn.asset.variant_runtime` 覆盖 texture/material/sprite 的 default/low 切换与 alias
  （1/1、55 assertions）；`hbn.asset.variant_group` 覆盖 group 批量切换、缺变体回退
  default 和未知 group（1/1、41 assertions）；`hbn.asset.variant_leaks` 覆盖重复切换、
  pending `releaseUnused` 与 shutdown 句柄归零（1/1、41 assertions）。

### 6.3 RenderAssetRegistry alias 与移除

```cpp
class RenderAssetRegistry {
public:
    void setVariantResolver(std::function<AssetGuid(AssetGuid)> resolver);
    AssetGuid resolveGuid(AssetGuid logical) const noexcept;

    std::optional<std::uint32_t> meshIndex(AssetGuid logical, std::uint32_t lod = 0) const noexcept;
    std::optional<std::uint32_t> materialIndex(AssetGuid logical) const noexcept;
    std::optional<std::uint32_t> imageIndex(AssetGuid logical) const noexcept;
    const SpriteView* sprite(AssetGuid logical) const noexcept;

    bool removeMesh(AssetGuid physical, std::string* error = nullptr);
    bool removeMaterial(AssetGuid physical, std::string* error = nullptr);
    bool removeImage(AssetGuid physical, std::string* error = nullptr);
    bool removeSprite(AssetGuid physical, std::string* error = nullptr);
};
```

- alias 在 `RenderScene` 查找前解析；物理资产仍按 physical GUID 注册。
- 实现（2026-12-04）：`setVariantResolver`/`resolveGuid` 已接入 mesh/material/image/
  sprite/id/light 查询及 mesh object、submesh material 查找；无效 resolver 结果回退
  logical。
- `removeMesh`/`removeProceduralMesh`、`removeMaterial`、`removeImage`、`removeSprite`
  已实现：引用中的 material/image 返回失败；移除后压缩索引、保留剩余 stable id，
  并递增 `assetRevision`。`removeImage` 同步清理 textureMips/residency；实际 GPU
  资源在下一次 renderer asset update 释放。
- HBG/HDRP 的 `scene.meshIds/materialIds/imageIds` 与 `assetRevision` 统一维护；本
  轮只在 ecs-graphics/HBG lane 验证，HDRP 构建与 GPU 资源释放 smoke 未跑。
- 验证：renderer lane material/image 移除与索引压缩 1/1、21 assertions；未知 mesh/
  sprite 移除幂等成功。压缩/池化仍待后续数据驱动优化。

### 6.4 热重载

```text
source 保存
  -> watcher/debounce
  -> hbn_asset_import：import（仅变化 source 或全量增量）
  -> 生成/更新 asset_catalog
  -> 若 manifest 变化：AssetService::reloadManifest
  -> 若 GUID 集变化：重扫 EditorSimulate / 重建 catalog
  -> 主线程：load 新 handle -> registry.reloadTexture/Material/Sprite
  -> EditorPreviewAssets.syncReloadedAssets
  -> 释放旧 handle
```

- 编辑器使用 `AssetConfig.playMode = EditorSimulate`、`simulateRoot=<cooked>`、
  `simulateManifest=<packageRoot>/manifest.bytes`，已存在 GUID 的改动不需要 pack。
- `AssetService::reloadManifest()` 在 EditorSimulate 下先调用 Parcel
  `RescanSimulateAssets()` 重建 loose GUID 索引，再 `ReloadManifest()`；新增 GUID 可直接加载。
  内置 Package 模式只 reload manifest，行为不变。
- `RenderAssetRegistry::reloadTexture/Material/Sprite` 接收已 ready 的新 handle；成功时保持
  image/material index 与 stable id，texture 更新 `imageRevision`，所有类型递增 registry
  revision；失败在替换前返回，旧数据不变。调用方在 reload 后释放旧 handle。
- 新增/删除 GUID、address 变化、pack 设置变化时执行增量 pack 并 reload manifest。
- `EditorPreviewAssets` 已按 `physical guid`/stable id 覆盖已拷贝的 image/material；sprite 走
  `reloadSprite` 后由 `copySpritesTo` 更新。mesh 覆盖仍待后续扩展（`editor/main.cpp` 的 `copyTo`）。
- 失败保留旧资产并写 Console warning；watcher 进入退避，避免循环重试。

### 6.5 材质参数覆盖

- `MaterialPropertyBlock` 由 `SceneWriter`/`SceneLoader` 作为引擎 metadata 序列化，
  与 `AnimationLOD`/`VFX` 的 metadata version 模式一致。
- AIP-400 实现（2026-12-04）：scene metadata 版本增至 9，在 animator controller 段后追加
  material property block 段（entity + 有界属性名/分量/4 float）；`SceneData` 暴露
  `materialPropertyBlocks()`；`SceneWriter` 收集组件，`SceneLoader` 的普通/延迟实例化应用，
  `writeCell` 复制，Prefab create/encode/decode/instantiate/deferred/override 均保留。
  `hbn.scene.scene and prefab round-trip material property blocks` 1/1、61 assertions。
- AIP-410 实现（2026-12-04）：`SceneResolveSystem` 在 HBG/ECS 路径遍历 `MeshRenderer` +
  `MaterialPropertyBlock`，经 `CommandBuffer` 写入 `hbn::components::HDRPMaterialProperty*`；
  未知/非法属性 warning 一次，属性子集变化或组件移除时清理上次写入的 override，直接编写的
  HDRP 组件在无 block 时保持不变。`hbn.scene.scene resolve maps material property blocks to
  ecs overrides` 1/1、31 assertions；像素/golden 验收并入 AIP-440。
- AIP-420 ECS 接线（2026-12-04）：`EcsBridge` 持有 `MaterialPropertyRegistry`，每帧在
  `extractAll` 后调用 `setMaterialPropertySource`；`HDRPMaterialProperty*` 进入
  `instancePropertyMask` 并由 ecs-graphics batch builder 打包到实例属性块。
  `hbn.render.ECS bridge packs per-entity material property overrides` 1/1、14 assertions；
  `hbn_render_tests` 11/11、167 assertions。
- AIP-420 HDRP 实现（2026-12-04）：`RenderObject` 增加 `MaterialPropertyOverrides` 与
  `materialIndices`；`DrawList` 按对象选择 variant material，forward/prepass/shadow/
  motion-vector 共用；`SceneResolveSystem` HDRP 分支生成有界材质 variant 并应用五属性。
  `hbn.scene.hdrp_sync` 覆盖设置/清除 override，
  `hbn.render.hdrp_material_override_d3d11` 通过新 D3D11 golden，
  既有 `hbn.render.hdrp_smoke_d3d11` 0-diff。补丁记录 `patches/0012-material-property-overrides.md`。
- `SceneResolveSystem`/编辑器预览在解析实体材质后，把 override 写入：
  - ECS：`HDRPMaterialProperty*` 组件（优先复用已有 MaterialPropertyRegistry）。
  - HDRP：`RenderObject::materialOverrides`，由 forward/depth/shadow/motion-vector pass 消费。
- 无 override 时不增加 draw state/instance 数据，既有 golden 0-diff。
- C# API：`MaterialPropertyBlock.SetColor/SetFloat`；Host ABI 尾部追加，版本递增。

### 6.6 LOD 选择

- `RenderAssetRegistry` 注册 base mesh + 每个 LOD 的独立 scene mesh index，stable id 唯一。
- `SceneResolveSystem::update` 增加 `viewPosition`/`SceneResolveOptions`；按实体世界位置到相机
  距离选择 LOD，调用 `meshIndex(logical, lod)`。
- 编辑器预览使用 viewport 相机位置；PIE/game 使用主相机。
- 阴影/depth/motion-vector 使用同一 LOD 选择结果；物理/collision 使用 LOD0。
- 没有 LOD 的 mesh 保持 `lod=0`，路径与现状一致。

## 7. 编辑器与 CLI

### 7.1 编辑器项目模式

- `hobi_editor --project <hobi.project.json>`：
  - 读取 `ProjectConfig` 的 source/cooked/database/root/packConfig/importRules/variants/variantGroups。
  - 兼容现有 `--assets-root/--source-root/--packager`；显式参数优先。
  - 已初始化 Editor import 模型并显示 Import tab；watcher 已由 AIP-110 接入，
    catalog 生成已由 AIP-300 接入，`AssetCatalogService`/`AssetVariantService` 与
    运行时切换已由 AIP-320/330/340 接入；变体 UI 已由 AIP-350 接入。
- 没有 `--project` 时保持现有 manifest 浏览模式；导入/变体/材质源面板禁用并提示。

### 7.2 Import 面板

位置：Assets 旁边新增 Import tab/window。内容：

- 左侧 source 树：目录、扩展名、状态（未导入/最新/过期/失败/不支持）。
- 中间设置：按 importer 显示 typed controls；变体 tabs。
- 右侧：依赖图/反向依赖、warnings、last import report。
- 操作：`Reimport selected`、`Reimport + dependents`、`Sync package`、
  `Watch source root`、`Apply rules`、`Reveal in Explorer`。
- 状态栏：target、cooked root、package root、manifest dirty、job stage/耗时。

实现状态（2026-12-03）：source 列表/筛选、settings 来源、规则、依赖/反向依赖、last import、
reimport（含 dependents）、apply rules、sync、reveal 已接入；bool/number/string typed
controls 写回 `.parcelmeta` 并支持 Reset；Watch source root 由 AIP-110 watcher 驱动，
变更后同步 import 并 reload manifest；UI smoke 待补。

### 7.3 材质编辑器

- 新 window/panel，非 `main.cpp` 内联：
  `editor/material_editor_window.hpp/.cpp` + `hbn_editor::MaterialDocument`。
- 字段：name/type/alpha/doubleSided/renderQueue/baseColor/metallic/roughness/emissive/
  normalScale/occlusion/alphaCutoff/clearCoat/transmission/ior/iridescence/anisotropy/textures。
- 实例：parent 路径；继承字段由 material importer 扁平化。UI 尚未灰显继承字段，
  Revert/Apply 继承编辑待补。
- 变体：新增/删除变体及 override 编辑；复制默认、绑定纹理变体待补。
- 保存：原子写 `.hbnmaterial`，Undo/Redo 基于文档快照；import/hot reload 由 Import
  面板或外部流程触发。
- DCC 提取：
  - 读取 cooked `MaterialAsset` + `.parcelmeta`，生成 `.hbnmaterial`。
  - 建立场景/Prefab 材质引用索引；事务式全局替换旧 GUID → 新 GUID；失败整体回滚。
  - 嵌套 Prefab、Prefab 实例覆盖都要覆盖；替换后重导/热重载。
  - 实现（2026-12-04）：`extractMaterialSourceFromBytes/AssetService` 生成 source，
    纹理通过 resolver 映射；`replaceMaterialReferencesInProject` 先解码/改写全部
    `.hbnscene`/`.hbnprefab`，全部成功后才原子替换，失败回滚已写文件。

### 7.4 变体 UI

- 资产浏览器条目显示 `variantCount`；context menu `Variants...`。
- 变体编辑器：新增/删除/复制、设置每变体 import override、预览地址/GUID。
- group 编辑器：成员选择、顺序、缺变体回退提示。
- 运行时预览：工具栏选择 active variant/group；切换触发 `AssetVariantService`。
- 未保存的变体设置与 import job 状态分开显示，避免误以为已生效。
- 实现（2026-12-04）：新增 Variants tab；项目 variants/groups draft 支持新增/删除/复制、
  成员添加/删除/排序和 Save project（写回 `hobi.project.json`）；资产浏览器显示
  variantCount 并提供 `Variants...` 入口。catalog 加载 `<assetsRoot>/asset_catalog.json`，
  预览使用 `AssetVariantService::setVariant/setGroupVariant` 驱动同一 preview registry。
- 未接入：每变体 import override 编辑（依赖 P-02）与 catalog 保存；预览需先由 import/pack
  生成 catalog。验证：`hbn.editor.editor variant document.*` 2/2、31 assertions，`hobi_editor`
  编译通过；`hbn.editor.shell_smoke` 与 `hbn.editor.project` 通过。

### 7.5 LOD UI

- Import 面板按 mesh source 显示 LOD 列表：级别、三角形数、比例、maxDistance。
- 默认：LOD 1/2/3 比例 0.5/0.25/0.125，距离 25/50/100；用户可改。
- 修改后 reimport；编辑器预览用同一距离选择。
- 预览三角形数/内存估算；蒙皮/morph 标记为“共享顶点 LOD”。

### 7.6 CLI

`hobi_cli` 新增/扩展：

```text
asset import [--source-file ...] [--force] [--dry-run] [--json]
asset settings get/set --source <path> [--json]
asset deps --source <path> [--address <address>] [--json]
asset reimport [--source <path>] [--changed] [--with-dependents] [--json]
asset sync [--json]                 # import + pack + verify + catalog
asset pack/verify [--json]
asset variant list/set --asset <guid|source> --variant <name> [--json]
```

- 退出码/JSON 契约沿用 `docs/32`；`asset sync` 是 CI/AI 的唯一构建入口。
- CLI 与编辑器共用 `hbn_asset_import`，不允许两套规则/图逻辑。

## 8. 上游改动清单

### 8.1 Parcel

| 编号 | 改动 | 验收 |
|---|---|---|
| P-01 | `.parcelmeta` v2：`variants[]`、`logicalGuid`、默认字段兼容（完成 2026-12-04） | v1/v2 往返；旧资产可读 |
| P-02 | `ImportRequest.variant`、`MakeVariantSubAssetGuid`；importers 改造 | texture/FBX/glTF/sprite/material variant GUID 稳定 |
| P-03 | `RunImport` 显式源合并 ImportDB；variant 记录 | 单 source 导入不丢其他记录 |
| P-04 | `ImportDB` variant key + dependency output hash | 变体增量/依赖重导正确 |
| P-05 | `material` importer + `.hbnmaterial` schema | 纹理解析、parent、变体单测 |
| P-06 | pack variant 地址/bundle/report（完成 2026-12-04） | 地址唯一、report 含 logicalGuid/variant |
| P-07 | MeshAsset v3 `lods` + serializer + `simplifier.cpp` | 旧 mesh 可读；LOD round-trip |
| P-08 | `EditorSimulate` 重扫 API + `ReloadManifest` 行为（完成 2026-12-03） | 新增 GUID 可加载 |
| P-09 | Parcel 导入/打包/report 测试 | Parcel 自身测试通过 |

### 8.2 ecs-graphics / hdrp-bgfx

| 编号 | 改动 | 验收 |
|---|---|---|
| R-01 | ECS `MaterialPropertyBlock` 映射到现有 `HDRPMaterialProperty*` | per-entity 颜色/标量像素测试 |
| R-02 | HDRP `RenderObject` + shader/instance data override | D3D11 golden；无 override 0-diff |
| R-03 | HDRP depth/shadow/motion-vector pass 同步 override | 阴影/主视图一致 |
| R-04 | mesh LOD 选择后的 draw 路径 | 双后端 LOD 截图/物理不受影响 |
| R-05 | patch 文档与性能记录 | `patches/00xx-*.md`、基准 |

## 9. 任务清单

> 依赖关系：AIP-000/010/020/030/035/040/050/060 -> AIP-070 -> AIP-080 -> AIP-090 -> AIP-100..130 -> AIP-200..250 ->
> AIP-300..410 -> AIP-420..440 -> AIP-500..540 -> AIP-600..670。
> 每个任务完成必须补测试、文档与命令输出。

### 9.1 P0/P1A：契约、导入与热重载

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-000 | 本文、D050/D051、schema/任务冻结（完成 2026-12-03） | `docs/44-asset-pipeline.md`、`docs/01-decisions.md` | 文档审核通过；任务依赖无环 |
| AIP-010 | `hbn_asset_import` 模块骨架/CMake/stub（完成 2026-12-03） | `include/hbn/asset_import/*`、`src/asset_import/*`、`tests/unit/asset_import/*`、`cmake/VerifyAssetImportMatrix.cmake` | Parcel 缺失可编译；`hbn_min` 不受影响；`hbn.asset_import.*` 与矩阵契约通过 |
| AIP-020 | ProjectConfig 扩展 importRules/variants/variantGroups（完成 2026-12-03） | `include/hbn/editor/editor_project.hpp`、`src/editor/editor_project.cpp`、`tests/unit/editor/test_editor_project.cpp`、`docs/32` | 加载/保存/doctor 单测 |
| AIP-030 | source 扫描、`.parcelmeta` 读写、状态判断（完成 2026-12-03） | `asset_import.cpp`、`asset_import_meta.cpp`、`tests/unit/asset_import/test_asset_import_meta.cpp` | 未导入/最新/过期/失败/不支持单测 |
| AIP-035 | Parcel 显式源 ImportDB 合并/失败原子性（完成 2026-12-03） | `Parcel/cpp/src/import/pipeline.cpp`、`Parcel/cpp/tests/unit/test_import.cpp`、`Parcel/docs/04-import-pack.md` | 单 source 重导不丢其他记录；失败 DB 不变 |
| AIP-040 | import rules glob/优先级/应用（完成 2026-12-03） | `asset_import_rules.cpp`、`tests/unit/asset_import/test_asset_import_rules.cpp` | 规则覆盖/未知字段保留单测 |
| AIP-050 | 源码级依赖图/反向闭包/环检测（完成 2026-12-03） | `asset_dependency_graph.cpp`、`tests/unit/asset_import/test_asset_import_dependency_graph.cpp`、`asset_import.hpp` | 直接/传递/反向/环/缺失依赖单测 |
| AIP-060 | import/pack 后台 job、锁、进度（完成 2026-12-03） | `asset_import_job.cpp`、`tests/unit/asset_import/test_asset_import_job.cpp`、`asset_import.hpp` | 并发/失败/取消（best effort）/UI 不阻塞 |
| AIP-070 | CLI asset import/sync/pack/verify（完成 2026-12-03） | `tools/hobi_cli/commands_asset.cpp`、`main.cpp`、CMake | JSON/退出码测试 |
| AIP-080 | `AssetService` EditorSimulate + reloadManifest（完成 2026-12-03） | `include/hbn/asset/asset.hpp`、`src/asset/asset.cpp`、`Parcel/cpp/{include,src}/runtime/resource_package.*`、`tests/unit/asset/test_asset.cpp` | simulate/内置模式回归；新增 GUID 重扫 |
| AIP-090 | registry reloadTexture/reloadMaterial/reloadSprite（完成 2026-12-03） | `include/hbn/asset/render_assets.hpp`、`src/asset/render_assets.cpp`、`tests/unit/asset/test_asset.cpp` | index/id 稳定、revision 递增、泄漏 0 |
| AIP-100 | 编辑器 Import 面板/依赖图/规则 UI（项目模式/数据层/面板/typed controls 完成 2026-12-03；UI smoke 待） | `include/hbn/editor/editor_asset_import.hpp`、`src/editor/editor_asset_import.cpp`、`editor/asset_import_window.*`、`editor/main.cpp` | l10n/coverage；UI smoke |
| AIP-110 | watcher/debounce/hot reload coordinator（完成 2026-12-04；已加载资源覆盖由 AIP-120） | `include/hbn/asset/asset_reload.hpp`、`src/asset/asset_reload.cpp`、`tests/unit/asset/test_asset_reload.cpp`、`src/editor/editor_asset_import.cpp`、`editor/main.cpp` | watcher debounce/失败重试 2/2；import+manifest reload 接线 |
| AIP-120 | EditorPreviewAssets 覆盖同步（完成 2026-12-04） | `editor/main.cpp` `requestReloads`/`pollReloads`/`copyTo`、`src/editor/editor_asset_import.cpp` | 已拷贝 image/material 热更新；sprite 同步；main 编译通过 |
| AIP-130 | Phase 1 测试/文档/`-Mode asset`（完成 2026-12-04） | `tests/unit/asset_import/*`、`tools/run-tests.ps1`、`AGENTS.md` | `asset` 为 data 别名；AIP-110/120 测试通过；DryRun 验证 |

> AIP-010 验证（2026-12-03）：分别在有/无 Parcel 的独立 build 目录构建
> `hbn_asset_import_tests` 并通过
> `ctest -R "^(hbn\.asset_import\.|hbn\.contract\.(asset_import_matrix|modules)$)"`；
> 矩阵测试同时确认该模块未进入 `hbn_min`。
> AIP-020 验证（2026-12-03）：`hbn_editor_project_tests` 的 9 个项目配置用例通过
> （`ctest -R "^hbn\.editor\.editor project"`；加载/保存/非法 variants/groups/doctor）；
> 无 Parcel 配置下路径与降级用例通过。
> AIP-030 验证（2026-12-03）：`hbn.asset_import.*` 5/5 通过（源扫描
> 未导入/最新/过期/失败/不支持、meta 原始读写与未知字段保留、stub 降级）；
> 无 Parcel 构建同样 5/5 通过。当前 meta 读写仍为 Parcel v1；meta v2（P-01）仍待后续，
> AIP-200 只新增 `.hbnmaterial` importer。`Failed` 指 meta 不可读/损坏；上次导入失败
> 记录属于 AIP-060。
> AIP-035 验证（2026-12-03）：Parcel `parcel_tests "*import*"` 45/45 用例、
> 4024 断言通过（显式合并、失败保留旧记录/DB 字节不变、全量删除已删 source）；
> Hobi `hbn.asset_import.*` 5/5 通过，确认集成构建不受影响。
> AIP-040 验证（2026-12-03）：`hbn.asset_import.import rules*` 4/4 通过
> （defaults/rule/meta 优先级、重叠 glob、特定规则覆盖、未知顶层/设置字段保留、
> 非法配置与 stub 降级）；Hobi 全量 `hbn.asset_import.*` 12/12 通过。
> AIP-050 验证（2026-12-03）：`hbn.asset_import.dependency graph*` 5/5 通过
> （直接/传递/反向闭包、二节点环、自环、缺失 GUID、ImportDB 加载、非法数据库路径）；
> 有/无 Parcel 构建均通过；有 Parcel 时 `hbn.asset_import.*` 17/17（stub 的 ImportDB
> 加载用例按 capability 跳过，纯图用例仍运行）。
> AIP-060 验证（2026-12-03）：`hbn.asset_import.asset (import job|job|pack job)` 4/4 通过
> （后台 import、锁竞争/重试、import 失败、pack 成功）；有 Parcel 时全量
> `hbn.asset_import.*` 21/21；无 Parcel 构建通过，job 用例按 capability 跳过。
> `cancel` 为 best effort：Parcel 操作返回后才标记 Cancelled，不做 timing 断言。
> AIP-070 验证（2026-12-03）：`hbn.cli.asset_import` 独立临时项目通过两源导入/增量
> skip/`--source-file` 合并/`--dry-run`，`hbn.asset_import.asset import runs...` 覆盖
> 增量与显式源记录保留，`hbn.cli.smoke` 增加 CLI 导入与 schema 检查。
> ASSET-002 验证（2026-12-03）：`hbn.asset_import.asset pack writes and verifies...`、
> `asset pack and verify report missing inputs`、`asset sync imports packs...` 通过；
> `hbn.cli.asset_pack` 覆盖 pack/verify/sync、manifest/bundle/catalog、缺失配置与损坏
> bundle 的退出码；有 Parcel 时 `hbn.asset_import.*` 25/25。
> AIP-080 验证（2026-12-03）：`hbn.asset.asset service*` 5/5 通过（内置 Package
> 回归、EditorSimulate 加载、追加 loose `.prca` + manifest 后 `reloadManifest` 加载新
> GUID、Video/Scene 包路径回归）；Parcel `RescanSimulateAssets` 由 simulate 用例覆盖；
> 无 Parcel 构建 `hbn_asset` 通过。
> AIP-090 验证（2026-12-03）：`render asset registry reloads texture material and sprite`
> 通过（EditorSimulate 改贴图/材质/Sprite 后 reload，index/id 不变、texture `imageRevision`
> 与 registry revision 递增、失败回退、shutdown 泄漏 0）；无 Parcel stub `hbn_asset` 编译通过。
> AIP-100 验证（2026-12-03）：`hbn.editor.asset_import.*` 3/3 通过（必填路径、source 扫描/
> 规则 settings、sync 打包、typed setting set/reset 往返）；`check_l10n_coverage.py` 通过；
> Import 窗口对象和无渲染 CPU build 的 `editor/main.cpp` 编译通过。编辑器完整构建仍受
> 并行 VFX/physics warning 阻塞，故 UI smoke 尚未执行。
> AIP-110 验证（2026-12-04）：`hbn.asset.asset reload watcher debounces source changes`、
> `hbn.asset.asset reload coordinator retries failed batches` 2/2 通过；`-Mode editor` 的
> `hbn.editor.asset_import.*` 通过；Import 窗口与 `editor/main.cpp` 编译通过。
> AIP-120 验证（2026-12-04）：`assetsForSources` 在 sync 场景测试中返回有效 GUID/type；
> `EditorPreviewAssets` 的 reload 队列与 image/material copyTo 覆盖已接线，`editor/main.cpp`
> 编译通过。完整 editor/UI smoke 仍受并行 VFX/physics warning 阻塞。
> AIP-130 验证（2026-12-04）：`.\tools\run-tests.ps1 -Mode asset -DryRun` 正确映射到
> asset/scene target 与 `^hbn\.(asset|scene|asset_import)\.` 过滤；`asset` 为 `data` 别名。
> AIP-200 验证（2026-12-04）：Parcel `parcel_material_tests "material importer*"` 3/3、
> 67 assertions 通过（全字段/纹理 sampler、parent 合并、变体选择与环检测）；
> Hobi `hbn_asset_import_tests` 使用更新后的 Parcel 构建通过。
> AIP-210 验证（2026-12-04）：`hbn.editor.material.*` 2/2、74 assertions 通过
> （全字段、纹理/features/variants、Undo/Redo、文本与文件保存/重开一致、非法输入拒绝）。
> AIP-220 验证（2026-12-04）：`hbn_editor_material_ui_check` 编译通过；Material tab
> 已接线，支持字段/纹理槽/parent/变体编辑；完整 editor/UI smoke 仍受 `hbg_app`/渲染
> 构建阻塞。
> AIP-230 验证（2026-12-04）：Parcel material importer 对 parent 输出 material GUID
> 依赖（3/3、70 assertions）；Hobi `hbn.editor.asset_import.*` 4/4 通过，父材质变更后
> child 自动加入重导 batch；环检测仍由 importer 报错。
> AIP-240 验证（2026-12-04）：`hbn.editor.material_extract.*` 2/2 与
> `hbn.integration.material_extract_replace` 通过（Cooked MaterialAsset 字段/纹理提取、
> scene+prefab 全局 GUID 替换、无效文件时全量回滚）。
> AIP-250 验证（2026-12-04）：`hbn.editor.material.*` 3/3、88 assertions 通过；新增
> `.hbnmaterial` 文档保存→Parcel material importer 端到端用例；docs/22 更新实现状态/
> 已知限制。完整 editor UI smoke 仍待完整 editor 构建。
> AIP-300 验证（2026-12-04）：`hbn.asset_import.asset catalog*` 4/4、30 assertions 通过
> （schema-1、default/variant 分组、GUID/group/LOD 排序、重复 GUID 去重、原子写、重复
> 构建字节一致）；`asset pack writes...` 写出 `asset_catalog.json`，clean 重跑字节一致；
> `hbn_packager` scene fixture 验证 catalog 原样复制到 package assets。
> AIP-310 验证（2026-12-04）：Parcel `parcel_variant_tests` 2/2、30 assertions
> （`.parcelmeta` v1/v2、logicalGuid/variant round-trip；pack report logical/variant、
> `#v=low` 地址唯一）；`parcel_tests "*import*"` 48/48（4101 assertions）、
> `"*pack*"` 33/33（1692 assertions）通过；Hobi catalog variant 分组 4/4、30 assertions。
> AIP-320 验证（2026-12-04）：`hbn.asset.asset catalog*` 2/2、40 assertions 通过
> （catalog load/find/resolve/default fallback/variantNames/group/lod；未知资产
> Failed 状态）。真实 load/register/alias 由 AIP-330/340 的 1/1、74 assertions
> 覆盖。
> AIP-330 验证（2026-12-04）：`hbn.asset.render asset registry resolves logical variant
> aliases` 1/1、4 assertions 通过（CPU/stub）；renderer 构建额外覆盖 procedural material
> 的 logical alias 查询。alias 已接入 registry 全部 GUID 查询。
> AIP-340 验证（2026-12-04）：真实 EditorSimulate texture/material/sprite default/low 切换 1/1、
> 74 assertions，失败保留旧 alias；material/image remove 与索引压缩 1/1、21 assertions；
> 旧 AssetHandle 在切换/shutdown 释放。
> AIP-350 验证（2026-12-04）：`hbn.editor.editor variant document.*` 2/2、31
> assertions 通过（项目 variant/group draft、copy/move/remove、路径校验、applyTo）；
> `hobi_editor` 与 Variants tab 编译通过；`hbn.editor.shell_smoke`、`hbn.editor.project` 通过。

> P2 sidecar（2026-12-04）：`hbn_packager` 同时扫描 `.hbncloth` 与
> `.hbnfracture`。破坏 sidecar 校验 v1、sourceMesh/sourceHash、maxChunks、
> chunk mesh/material、CPU positions/normals/uvs/indices 和索引范围；有
> `asset_catalog.json` 时校验引用的 GUID 存在，缺 catalog 时只做语义校验并告警。
> 覆盖用例 `hbn.packager.secondary_assets`。

### 9.2 P1：材质源与实例

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-200 | `.hbnmaterial` schema + material importer（完成 2026-12-04） | `Parcel/cpp/src/import/material_importer.cpp`、`schemas/parcel.material.schema.json`、`standard_importers.cpp`、`tests/unit/test_material.cpp` | 全字段/纹理/父/变体 3/3；67 assertions |
| AIP-210 | 材质文档/编辑器模型（完成 2026-12-04） | `include/hbn/editor/editor_material.hpp`、`src/editor/editor_material.cpp`、`tests/unit/editor/test_editor_material.cpp` | 字段/纹理/features/variants/Undo/保存重开 2/2；74 assertions |
| AIP-220 | 材质编辑器 UI（实现 2026-12-04；smoke 待完整 editor） | `editor/material_editor_window.*` | 字段/纹理槽/parent/变体 UI；对象编译通过 |
| AIP-230 | parent/instance 合并与重导传播（完成 2026-12-04） | Parcel material importer + source graph；`test_editor_asset_import.cpp` | 父变更子实例重导 4/4；环报错 3/3、70 assertions |
| AIP-240 | DCC 材质提取 + 全局引用替换（完成 2026-12-04） | `editor_material_extract.cpp`、`test_editor_material_extract.cpp` | scene+prefab+嵌套扫描替换；失败回滚 2/2 |
| AIP-250 | Phase 2 测试/文档（完成 2026-12-04） | `tests/unit/editor/test_editor_material.cpp`、`docs/22` | 文档→importer 全流程 3/3、88 assertions |

### 9.3 P1：运行时变体

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-300 | asset_catalog 生成（完成 2026-12-04） | `asset_catalog.cpp`、`hbn_packager` | schema-1/排序/重启一致 4/4、30 assertions；pack 写出 catalog |
| AIP-310 | Parcel variant 地址/report（完成 2026-12-04） | Parcel `meta.cpp`、`pack.cpp`、`test_variant.cpp` | 地址唯一；report 含 logicalGuid/variant 2/2、30 assertions |
| AIP-320 | `AssetCatalogService`/`AssetVariantService`（完成 2026-12-04） | `include/hbn/asset/asset_variant.hpp`、`src/asset/asset_variant.cpp` | catalog/fallback 单测 2/2、40 assertions |
| AIP-330 | registry alias 解析（完成 2026-12-04） | `render_assets.cpp`、`scene/editor` 调用点 | logical GUID 切换 1/1、4 assertions |
| AIP-340 | on-demand load/release + remove API（完成 2026-12-04） | `asset_variant.cpp`、`render_assets.cpp` | 真实 texture/material/sprite 切换/失败回退 1/1、74；remove 1/1、21 |
| AIP-350 | 编辑器变体 UI/预览（完成 2026-12-04） | `editor_variant_window.*`、`editor_variant.*` | 项目 draft 编辑/保存、group、catalog 预览；2/2、31 |
| AIP-360 | C# 变体 API（完成 2026-12-04） | HostApi、`managed/Hobi.Scripting`、`tests/unit/script/test_script.cpp` | HostApi v17、Assets.SetVariant/group/status；1/1、36 assertions |
| AIP-370 | Phase 3 测试/文档（完成 2026-12-04） | `tests/unit/asset/test_asset_variants.cpp`、`tests/integration/asset_variant_runtime.cpp` | Parcel package 运行时 texture/material/sprite/group/回退/句柄 3/3；55/41/41 assertions |

### 9.4 P1：运行时材质参数覆盖

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-400 | `MaterialPropertyBlock` 组件/序列化（完成 2026-12-04） | `include/hbn/scene/components.hpp`、`scene_loader.hpp`、`scene_format.cpp`、`scene_writer.cpp`、`prefab.cpp` | scene metadata v9 + Prefab 往返（含 deferred）；1/1、61 assertions |
| AIP-410 | ECS 映射（完成 2026-12-04；像素验收在 AIP-440） | `include/hbn/components/render.hpp`、`scene_resolve.cpp`、`tests/unit/scene/test_material_property_resolve.cpp` | 五属性组件映射/更新/清理；1/1、31 assertions |
| AIP-420 | HDRP RenderObject/shader/pass（完成 2026-12-04；variant material 方案） | `hdrp-bgfx/src/render/scene/render_object.h`、`src/render/culling/draw_list.cpp`、`src/render/ecs_bridge.cpp`、`src/scene/scene_resolve.cpp` | ECS override 1/1、14 assertions；HDRP D3D11 golden；无 override 0-diff |
| AIP-430 | 编辑器 Inspector + C# API | `editor_inspector.*`、HostApi/managed | 编辑/保存/脚本设置 |
| AIP-440 | Phase 4 测试/性能/文档 | `tests/integration/material_override_render.cpp` | 双后端/批处理基准 |

### 9.5 P1：自动 LOD

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-500 | MeshAsset v3 LOD + simplifier | `Parcel/cpp/include/parcel/assets/mesh_asset.hpp`、serializers、`third_party/CMakeLists.txt` | v1/v2 可读；LOD round-trip |
| AIP-510 | FBX/glTF 自动 LOD 导入 | `fbx_importer.cpp`、`gltf_importer.cpp`、meta settings | 静态/蒙皮/morph 三角数/属性正确 |
| AIP-520 | 运行时 LOD 选择/registry | `asset.cpp`、`render_assets.cpp`、`scene_resolve.cpp` | 距离切换/阴影一致/物理 LOD0 |
| AIP-530 | 编辑器 LOD 配置 UI | `asset_import_window.*`、`editor_inspector.*` | 编辑距离/比例并 reimport |
| AIP-540 | Phase 5 测试/截图 | `tests/unit/asset/test_asset_lod.cpp`、render smoke | 双后端 LOD 通过 |

### 9.6 硬化

| ID | 交付 | 主要文件 | 验收 |
|---|---|---|---|
| AIP-600 | 迁移：meta v1→v2、旧场景/Prefab、旧材质 | Parcel/Hobi | 旧项目可加载；错误清晰 |
| AIP-610 | 性能：切换/override/LOD/导入耗时 | profile/bench | 达预算；无帧卡顿 |
| AIP-620 | 模块禁用矩阵/`hbn_min`/stub | CMake/tests | 全部通过 |
| AIP-630 | 文档/AGENTS/README 同步 | docs/06/13/16/17/18/22/32、AGENTS | 文档一致 |
| AIP-640 | Release 演练：打包运行时变体/材质/LOD | `tools/release.ps1` | 包内切换/截图通过 |
| AIP-650 | 按变体拆 bundle（后置优化） | Parcel pack | 切换只加载目标 bundle |
| AIP-660 | 全属性 LOD compaction（后置优化） | Parcel import | 顶点内存下降且 skin/morph 正确 |
| AIP-670 | 自定义 shader 参数覆盖（后置） | 渲染器/HostApi | 与内置属性一致的 golden |

### 9.7 进度看板

> 实施时逐项勾选；每项完成需附测试命令、结果和对应文档更新。

- [x] AIP-000 文档、D050/D051、任务冻结（2026-12-03）
- [x] AIP-010 `hbn_asset_import` 模块骨架/CMake/stub（2026-12-03；`hbn.asset_import.*`、`hbn.contract.asset_import_matrix`）
- [x] AIP-020 ProjectConfig 扩展 importRules/variants/variantGroups（2026-12-03；`hbn.editor.editor project*`）
- [x] AIP-030 source 扫描/meta/状态（2026-12-03；`hbn.asset_import.*`）
- [x] AIP-035 Parcel ImportDB 合并（2026-12-03；`parcel_tests "*import*"`）
- [x] AIP-040 import rules（2026-12-03；`hbn.asset_import.import rules*`）
- [x] AIP-050 源码依赖图（2026-12-03；`hbn.asset_import.dependency graph*`）
- [x] AIP-060 import/pack job（2026-12-03；`hbn.asset_import.asset (import job|job|pack job)`）
- [x] AIP-070 CLI `asset import/sync/pack/verify`（2026-12-03；`hbn.asset_import.*`、`hbn.cli.asset_import`、`hbn.cli.asset_pack`、`hbn.cli.smoke`）
- [x] AIP-080 `AssetService` EditorSimulate/reloadManifest（2026-12-03；`hbn.asset.asset service*`）
- [x] AIP-090 registry reload（2026-12-03；`hbn.asset.render asset registry reloads*`）
- [ ] AIP-100 编辑器 Import 面板/依赖图（项目模式、source/settings/依赖图、reimport/apply rules/sync/reveal、typed controls 完成；UI smoke 待）
- [x] AIP-110 watcher/hot reload coordinator（watcher/debounce/失败重试/import+manifest reload；已加载资源覆盖由 AIP-120）
- [x] AIP-120 EditorPreviewAssets 覆盖同步（image/material/sprite；mesh 后续）
- [x] AIP-130 Phase 1 测试/`-Mode asset`（data 别名；AIP-110/120 测试通过）
- [x] AIP-200 `.hbnmaterial` importer（全字段/parent/变体；meta v2 待 P-01）
- [x] AIP-210 材质文档/编辑器模型（全字段/variants/Undo/save-reopen）
- [x] AIP-220 材质编辑器 UI（对象编译；UI smoke 待完整 editor 构建）
- [x] AIP-230 parent/instance 合并与重导传播（parent GUID 依赖、child 自动重导、环报错）
- [x] AIP-240 DCC 提取/全局替换（Cooked MaterialAsset→.hbnmaterial、事务式 scene/prefab 替换）
- [x] AIP-250 Phase 2 测试/文档（文档→Parcel importer 全流程；UI smoke 仍待）
- [x] AIP-300 asset_catalog 生成（schema-1/default variants/稳定排序；pack 写出、packager 复制）
- [x] AIP-310 Parcel variant 地址/report（meta v2、logicalGuid/variant、唯一 `#v=` 地址）
- [x] AIP-320 `AssetCatalogService`/`AssetVariantService`（catalog/resolve/group/fallback；load/alias 由 AIP-330/340 接入）
- [x] AIP-330 registry alias（resolveGuid 接入全部 GUID 查询；真实切换由 AIP-340 接入）
- [x] AIP-340 on-demand load/release/remove（真实 EditorSimulate 切换；registry remove API）
- [x] AIP-350 编辑器变体 UI（项目变体/group draft、保存、catalog 运行时预览）
- [x] AIP-360 C# 变体 API（HostApi v17；managed Assets.SetVariant/SetGroupVariant/ActiveVariant/TryGetVariantStatus）
- [x] AIP-370 Phase 3 测试/文档（打包运行时 texture/material/sprite/group/fallback/leak；`hbn.asset.variant_*`）
- [x] AIP-400 `MaterialPropertyBlock` 组件/序列化（scene metadata v9；场景/Prefab/deferred）
- [x] AIP-410 ECS 映射（五属性写入/清理；像素验收并入 AIP-440）
- [x] AIP-420 HDRP override（ECS registry + HDRP variant material；D3D11 golden）
- [ ] AIP-430 编辑器/C# 材质覆盖
- [ ] AIP-440 Phase 4 测试/性能
- [ ] AIP-500 MeshAsset v3 LOD/simplifier
- [ ] AIP-510 自动 LOD 导入
- [ ] AIP-520 运行时 LOD 选择
- [ ] AIP-530 LOD 配置 UI
- [ ] AIP-540 Phase 5 测试/截图
- [ ] AIP-600 迁移
- [ ] AIP-610 性能
- [ ] AIP-620 模块矩阵/`hbn_min`
- [ ] AIP-630 文档/AGENTS
- [ ] AIP-640 Release 演练
- [ ] AIP-650 变体 bundle 拆分（后置）
- [ ] AIP-660 LOD compaction（后置）
- [ ] AIP-670 自定义 shader 属性（后置）

## 10. 测试矩阵与命令

| 层级 | 测试 |
|---|---|
| Parcel | meta v2、variant GUID、ImportDB 合并、material importer、pack variant、MeshAsset v3 |
| Hobi asset | source 状态、规则、依赖图、EditorSimulate、reload、variant、LOD、泄漏 |
| 编辑器 | Import/材质/变体/LOD UI、全局替换回滚、l10n coverage |
| 渲染 | ECS D3D11/Vulkan、HDRP D3D11 material override/LOD golden；无 feature 0-diff |
| 集成 | 改贴图热重载、DCC 提取+全局替换、运行时 group 切换、打包运行 |
| 契约 | Parcel 关闭 stub、`hbn_min`、模块关闭矩阵、ABI 版本 |

建议命令：

```powershell
.\tools\run-tests.ps1 -Mode asset       # 导入/打包/变体/LOD CPU 测试
.\tools\run-tests.ps1 -Mode editor      # 编辑器材质/导入/变体 UI
.\tools\run-tests.ps1 -Mode cli         # hobi_cli asset 命令
.\tools\run-tests.ps1 -Mode physics     # C# host ABI/变体 API 托管测试
.\tools\run-tests.ps1 -Mode render      # registry/renderer golden
.\tools\run-tests.ps1 -Mode full        # 跨模块/依赖/发布前
py -3 tools\check_l10n_coverage.py
py -3 tools\gen_csharp.py --check
```

## 11. 迁移与兼容

- `.parcelmeta` v1 继续读取；v2 只在有 `variants` 时写入。旧 source 首次导入生成 v1 兼容字段。
- 旧 GUID 不变：默认变体继续用现有 `MakeSubAssetGuid`；只有非默认变体新增 GUID。
- 旧场景/Prefab 的 MeshRenderer/Material GUID 继续指向默认变体。
- 材质源 `.hbnmaterial` 是新文件类型，不替换现有 DCC 材质；DCC 提取是显式操作。
- LOD 是 MeshAsset v3 可选字段；旧 MeshAsset 无 LOD 时行为不变。
- `MaterialPropertyBlock` 无数据时不进入渲染路径；旧场景 0-diff。
- `asset_catalog.json` 缺失时变体功能禁用，普通加载/编辑器不受影响。
- 任何 schema 变更必须提供 `docs/18` 迁移记录和测试。

## 12. 风险与砍线顺序

| 风险 | 影响 | 缓解 |
|---|---|---|
| HDRP per-object material override 改动大 | 批处理/阴影/深度不一致 | 先做内置 PBR 子集；instance data 方案；双后端 golden；性能基准 |
| variant 地址/GUID 冲突 | pack 失败或运行时错资产 | pack 阶段重复校验；catalog 单测；失败不发布 |
| on-demand 释放 GPU 资源 | 旧变体残留/崩溃 | 先共用 bundle；新增 remove API；泄漏/稳定性测试 |
| 蒙皮/morph LOD 简化 | 顶点属性错位 | index-only 共享基础顶点；物理/collision 用 LOD0 |
| 全局材质替换 | 改错场景/Prefab | 引用索引 + 事务 + 备份；失败回滚 |
| 编辑器 UI 体积 | main.cpp 继续膨胀 | 独立 window/controller；模型与 ImGui 分离 |
| Parcel 多改 | 上游漂移 | 只做 P-01..P-09；更新 deps lock；Parcel 测试 |
| 变体 bundle 共用 | 内存收益有限 | 文档说明；AIP-650 拆分 |

砍线顺序（从先砍到后砍）：

1. 自定义 shader 参数覆盖（AIP-670）。
2. LOD 全属性 compaction（AIP-660）。
3. 变体 bundle 拆分（AIP-650）。
4. 变体 group UI（保留 API）。
5. LOD 蒙皮/morph（保留静态 LOD；但用户已要求，尽量不砍）。
6. 材质实例 parent 继承（保留完整材质源）。
7. 变体 on-demand（退回预加载全部变体）。

## 13. 待确认项

1. 运行时材质覆盖首版是否只做内置 PBR 五属性；自定义 shader 属性按 AIP-670 后置。
2. 自动 LOD 首版接受“几何降低、顶点内存不变”；全属性 compaction 按 AIP-660 后置。
3. DCC 材质提取的全局替换范围是项目内全部 `.hbnscene` + `.hbnprefab`（含嵌套），
   失败整体回滚。
4. 变体 bundle 首版同源共用；按变体拆分作为 AIP-650 性能优化。
5. C# 变体/材质覆盖 API 是否在 P1 内交付；本文按“是”规划。

以上项如变更，先更新 `docs/01-decisions.md` 与本文任务依赖，再改代码。
