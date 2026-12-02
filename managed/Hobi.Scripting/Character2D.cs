using System.Numerics;

namespace Hobi.Scripting;

public readonly struct Character2DSettings
{
    public Character2DSettings(float radius = 0.4F, float height = 1.8F,
        float maxSlopeAngle = 50.0F, uint mask = 0xFFFFFFFFu, bool useGravity = true)
    {
        Radius = radius;
        Height = height;
        MaxSlopeAngle = maxSlopeAngle;
        Mask = mask;
        UseGravity = useGravity;
    }

    public float Radius { get; }
    public float Height { get; }
    public float MaxSlopeAngle { get; }
    public uint Mask { get; }
    public bool UseGravity { get; }
}

public readonly struct Character2DState
{
    internal Character2DState(Vector2 position, Vector2 velocity, Vector2 groundNormal,
        Vector2 groundVelocity, bool grounded, bool steepGround)
    {
        Position = position;
        Velocity = velocity;
        GroundNormal = groundNormal;
        GroundVelocity = groundVelocity;
        Grounded = grounded;
        SteepGround = steepGround;
    }

    public Vector2 Position { get; }
    public Vector2 Velocity { get; }
    public Vector2 GroundNormal { get; }
    public Vector2 GroundVelocity { get; }
    public bool Grounded { get; }
    public bool SteepGround { get; }
}

public static class Character2D
{
    private const uint MoveOperation = 0;
    private const uint TeleportOperation = 1;

    public static bool Move(Entity entity, Vector2 desiredVelocity, float deltaSeconds,
        out Character2DState state)
    {
        return Move(entity, desiredVelocity, deltaSeconds, new Character2DSettings(), out state);
    }

    public static bool Move(Entity entity, Vector2 desiredVelocity, float deltaSeconds,
        Character2DSettings settings, out Character2DState state)
    {
        state = default;
        if (!entity.IsValid)
        {
            return false;
        }

        return Bootstrap.Physics2DCharacterCall(entity.Id, MoveOperation, desiredVelocity,
            deltaSeconds, settings, out state);
    }

    public static bool Teleport(Entity entity, Vector2 position)
    {
        return entity.IsValid &&
               Bootstrap.Physics2DCharacterCall(entity.Id, TeleportOperation, position, 0.0F,
                   new Character2DSettings(), out _);
    }
}
