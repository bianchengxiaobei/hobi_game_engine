using System.Numerics;
using Hobi.Scripting;

namespace HelloCube;

public sealed class SpinScript : ScriptBehaviour
{
    [ScriptField] public float Speed = 1.2F;

    public override void OnUpdate(float deltaSeconds)
    {
        var angle = State.TryGetValue("angle", out var value) ? Convert.ToSingle(value) : 0.0F;
        angle += Speed * deltaSeconds;
        State["angle"] = angle;

        var rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitY, angle);
        _ = Entity.SetTransform(Vector3.Zero, rotation, Vector3.One);
    }
}
