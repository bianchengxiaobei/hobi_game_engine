# 35 AI 脚本：Nav、黑板与自定义行为树节点

本文是 `docs/25` 的脚本侧快速开始。示例代码在 `examples/ai-scripts/`；
API 的实现状态见 `docs/25` §5.6。

## 1. 最小行为树

`.hbnbt` 是 XML；节点名大小写敏感：

```xml
<root BTCPP_format="4">
  <BehaviorTree ID="Patrol">
    <Sequence>
      <ScriptAction script="CanSeeTarget"/>
      <NavMoveTo target="target" speed="3.5"/>
      <Wait seconds="0.5"/>
    </Sequence>
  </BehaviorTree>
</root>
```

`ScriptAction` 的 `script` 会调用实体脚本的 `OnBehaviorTreeNode`；没有脚本实例
或返回失败时节点失败。`target` 是黑板键，使用 `Vec3`。

## 2. C# 脚本

```csharp
using System.Numerics;
using Hobi.Scripting;

namespace Game.AI;

public sealed class AiAgentScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        BehaviorTree.SetVec3(Entity, "target", new Vector3(5.0F, 0.0F, 5.0F));
        BehaviorTree.SetFloat(Entity, "health", 100.0F);
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        if (BehaviorTree.TryGetFloat(Entity, "health", out var health) && health <= 0.0F)
        {
            Nav.Stop(Entity);
        }
    }

    public override BehaviorTreeStatus OnBehaviorTreeNode(string nodeName)
    {
        return nodeName switch
        {
            "CanSeeTarget" => BehaviorTree.TryGetVec3(Entity, "target", out _)
                ? BehaviorTreeStatus.Success
                : BehaviorTreeStatus.Failure,
            _ => BehaviorTreeStatus.Failure,
        };
    }
}
```

`Nav`：

- `SetDestination(entity, position)` / `Stop(entity)` / `TryGetDestination`
- `SamplePosition(position, maxDistance, out sampled)`
- `IsPathPending(entity)`
- `Warp(entity, position)`；无导航服务时只改 `LocalTransform`

`BehaviorTree`：

- `Set/Get` `Bool`/`Int`/`Float`/`String`/`Vec3`
- `Restart` / `Halt` / `SetEnabled` / `IsEnabled` / `GetStatus`
- 黑板写入运行中的树；没有树实例时写组件黑板

## 3. 工程与打包

`examples/ai-scripts/AiAgentScript.csproj` 引用
`managed/Hobi.Scripting/Hobi.Scripting.csproj`。构建脚本 DLL 后，在场景实体上挂
`BehaviorTreeAgent`，把 `.hbnbt` 资产 GUID 写入组件；C# 侧不需要手写资产 GUID。

```powershell
dotnet build examples/ai-scripts/AiAgentScript.csproj -c Release
py -3 tools/gen_csharp.py --check
```

编辑器中用 `--assets-root` 打开含 `.hbnnav`/`.hbnbt` 的资产。`hbn_session` /
`hobi_new_game --scene-runtime` 已把 `NavMeshService`/`NavAgentSystem` 与
`BehaviorTreeService` 桥接到 `ScriptService`；编辑器 PIE 也使用同一套 host 回调。
打包时 `hbn_packager` 会校验 `.hbnnav` header/size 与 `.hbnbt` XML/JSON 后原样复制。

## 3.1 应用层感知示例

`examples/ai-scripts/PerceptionExample.cs` 用 `Physics.Raycast` 做视线遮挡，把
`canSeeTarget`/`targetDistance` 写入黑板，并由 `ScriptAction script="CanSeeTarget"`
读取。引擎不新增 Perception 组件；应用可替换为 FOV、听觉或游戏自定义查询。

```csharp
var origin = Entity.Position + new Vector3(0.0F, 1.0F, 0.0F);
var visible = Physics.Raycast(origin, direction, out var hit, distance + 0.5F);
BehaviorTree.SetBool(Entity, "canSeeTarget", visible);
```

## 4. 约束

- 自定义 C# 节点不注册新的 C++ 节点类型；只通过 `ScriptAction` 调用脚本。
- 黑板值类型固定为 Bool/Int/Float/String/Vec3；`BehaviorTreeAgent` 不生成
  定长 C# 组件（黑板变长）。
- 脚本与 AI 都在主线程；异常会返回失败并记录到脚本错误，不使引擎崩溃。
- 运行测试：`.\tools\run-tests.ps1 -Mode ai`；打包验收：
  `ctest -R hbn.packager.ai_assets`。
