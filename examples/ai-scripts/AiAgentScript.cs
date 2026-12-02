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
