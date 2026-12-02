using System.Numerics;
using Hobi.Scripting.Components;

namespace Hobi.Scripting;

public static class Nav
{
    public static bool SetDestination(Entity entity, Vector3 destination)
    {
        if (!entity.TryGet<NavAgent>(out var agent))
        {
            return false;
        }
        agent.Destination = destination;
        agent.DestinationSet = 1;
        return entity.Set(agent);
    }

    public static bool Stop(Entity entity)
    {
        if (!entity.TryGet<NavAgent>(out var agent))
        {
            return false;
        }
        agent.DestinationSet = 0;
        return entity.Set(agent);
    }

    public static bool SamplePosition(Vector3 position, float maxDistance, out Vector3 sampled)
    {
        return Bootstrap.NavSamplePosition(position, maxDistance, out sampled);
    }

    public static bool IsPathPending(Entity entity)
    {
        return Bootstrap.NavPathPending(entity.Id);
    }

    public static bool Warp(Entity entity, Vector3 position)
    {
        return Bootstrap.NavWarp(entity.Id, position);
    }

    public static bool TryGetDestination(Entity entity, out Vector3 destination)
    {
        if (entity.TryGet<NavAgent>(out var agent) && agent.DestinationSet != 0)
        {
            destination = agent.Destination;
            return true;
        }
        destination = Vector3.Zero;
        return false;
    }
}
