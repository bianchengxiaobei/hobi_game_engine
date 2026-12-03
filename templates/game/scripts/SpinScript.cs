using System.Numerics;
using Hobi.Scripting;

namespace Game.Scripts;

public sealed class SpinScript : ScriptBehaviour
{
    private float _angle;

    public override void OnUpdate(float deltaSeconds)
    {
        _angle += deltaSeconds;
        if (Entity.TryGetTransform(out var position, out _, out var scale))
        {
            _ = Entity.SetTransform(
                position,
                Quaternion.CreateFromAxisAngle(Vector3.UnitY, _angle),
                scale);
        }
    }
}
