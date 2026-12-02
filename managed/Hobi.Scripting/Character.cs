using System.Numerics;

namespace Hobi.Scripting;

public readonly struct CharacterSettings
{
    public CharacterSettings(float radius = 0.4F, float height = 1.8F, float mass = 70.0F,
        float maxStrength = 100.0F, float maxSlopeAngle = 50.0F, uint mask = 0xFFFFFFFFu,
        bool useGravity = true)
    {
        Radius = radius;
        Height = height;
        Mass = mass;
        MaxStrength = maxStrength;
        MaxSlopeAngle = maxSlopeAngle;
        Mask = mask;
        UseGravity = useGravity;
    }

    public float Radius { get; }
    public float Height { get; }
    public float Mass { get; }
    public float MaxStrength { get; }
    public float MaxSlopeAngle { get; }
    public uint Mask { get; }
    public bool UseGravity { get; }
}

public readonly struct CharacterState
{
    internal CharacterState(Vector3 position, Quaternion rotation, Vector3 velocity,
        Vector3 groundNormal, Vector3 groundVelocity, bool grounded, bool steepGround)
    {
        Position = position;
        Rotation = rotation;
        Velocity = velocity;
        GroundNormal = groundNormal;
        GroundVelocity = groundVelocity;
        Grounded = grounded;
        SteepGround = steepGround;
    }

    public Vector3 Position { get; }
    public Quaternion Rotation { get; }
    public Vector3 Velocity { get; }
    public Vector3 GroundNormal { get; }
    public Vector3 GroundVelocity { get; }
    public bool Grounded { get; }
    public bool SteepGround { get; }
}

public static class Character
{
    private const uint CreateOperation = 0;
    private const uint MoveOperation = 1;
    private const uint TeleportOperation = 2;
    private const uint DestroyOperation = 3;
    private const uint StateOperation = 4;

    public static bool Create(Entity entity, Vector3 position)
    {
        return Create(entity, position, new CharacterSettings());
    }

    public static bool Create(Entity entity, Vector3 position, CharacterSettings settings)
    {
        return Bootstrap.CharacterCall(entity.Id, CreateOperation, position, Quaternion.Identity,
            0.0F, settings, out _);
    }

    public static bool Move(Entity entity, Vector3 desiredVelocity, float deltaSeconds,
        out CharacterState state)
    {
        return Bootstrap.CharacterCall(entity.Id, MoveOperation, desiredVelocity,
            Quaternion.Identity, deltaSeconds, new CharacterSettings(), out state);
    }

    public static bool Teleport(Entity entity, Vector3 position, Quaternion rotation)
    {
        return Bootstrap.CharacterCall(entity.Id, TeleportOperation, position, rotation, 0.0F,
            new CharacterSettings(), out _);
    }

    public static bool Destroy(Entity entity)
    {
        return Bootstrap.CharacterCall(entity.Id, DestroyOperation, Vector3.Zero,
            Quaternion.Identity, 0.0F, new CharacterSettings(), out _);
    }

    public static bool TryGetState(Entity entity, out CharacterState state)
    {
        return Bootstrap.CharacterCall(entity.Id, StateOperation, Vector3.Zero,
            Quaternion.Identity, 0.0F, new CharacterSettings(), out state);
    }
}
