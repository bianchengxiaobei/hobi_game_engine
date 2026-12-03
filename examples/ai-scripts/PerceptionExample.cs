using System.Numerics;
using Hobi.Scripting;

namespace Game.AI;

public sealed class PerceptionExample : ScriptBehaviour
{
    public override void OnCreate()
    {
        BehaviorTree.SetBool(Entity, "canSeeTarget", false);
        BehaviorTree.SetFloat(Entity, "targetDistance", 0.0F);
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        if (!BehaviorTree.TryGetVec3(Entity, "target", out var target))
        {
            return;
        }

        var origin = Entity.Position + new Vector3(0.0F, 1.0F, 0.0F);
        var direction = target - origin;
        var distance = direction.Length();
        if (distance <= 0.001F)
        {
            BehaviorTree.SetBool(Entity, "canSeeTarget", true);
            BehaviorTree.SetFloat(Entity, "targetDistance", 0.0F);
            return;
        }

        direction /= distance;
        var visible = Physics.Raycast(origin, direction, out var hit, distance + 0.5F) &&
                      hit.Entity.Id != Entity.Id;
        BehaviorTree.SetBool(Entity, "canSeeTarget", visible);
        BehaviorTree.SetFloat(Entity, "targetDistance", visible ? hit.Distance : distance);
    }

    public override BehaviorTreeStatus OnBehaviorTreeNode(string nodeName)
    {
        return nodeName switch
        {
            "CanSeeTarget" => BehaviorTree.TryGetBool(Entity, "canSeeTarget", out var visible) &&
                                      visible
                ? BehaviorTreeStatus.Success
                : BehaviorTreeStatus.Failure,
            _ => BehaviorTreeStatus.Failure,
        };
    }
}
