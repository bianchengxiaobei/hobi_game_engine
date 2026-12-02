using System.Numerics;

namespace Hobi.Scripting;

public readonly struct RaycastHit
{
    internal RaycastHit(Entity entity, Vector3 point, Vector3 normal, float distance)
    {
        Entity = entity;
        Point = point;
        Normal = normal;
        Distance = distance;
    }

    public Entity Entity { get; }
    public Vector3 Point { get; }
    public Vector3 Normal { get; }
    public float Distance { get; }
}

public enum JointType : uint
{
    Fixed = 0,
    Hinge,
    Distance
}

public readonly struct JointSettings
{
    public JointSettings(JointType type = JointType.Fixed, Vector3 anchorA = default,
        Vector3 anchorB = default, Vector3? axis = null, float minDistance = -1.0F,
        float maxDistance = -1.0F, float minAngle = -3.14159265F,
        float maxAngle = 3.14159265F)
    {
        Type = type;
        AnchorA = anchorA;
        AnchorB = anchorB;
        Axis = axis ?? new Vector3(0.0F, 1.0F, 0.0F);
        MinDistance = minDistance;
        MaxDistance = maxDistance;
        MinAngle = minAngle;
        MaxAngle = maxAngle;
    }

    public JointType Type { get; }
    public Vector3 AnchorA { get; }
    public Vector3 AnchorB { get; }
    public Vector3 Axis { get; }
    public float MinDistance { get; }
    public float MaxDistance { get; }
    public float MinAngle { get; }
    public float MaxAngle { get; }
}

public readonly struct RagdollBoneSettings
{
    public RagdollBoneSettings(Entity entity, Entity parent = default, Vector3 anchor = default,
        float radius = 0.08F, float halfHeight = 0.2F, float mass = 5.0F)
    {
        Entity = entity;
        Parent = parent;
        Anchor = anchor;
        Radius = radius;
        HalfHeight = halfHeight;
        Mass = mass;
    }

    public Entity Entity { get; }
    public Entity Parent { get; }
    public Vector3 Anchor { get; }
    public float Radius { get; }
    public float HalfHeight { get; }
    public float Mass { get; }
}

public readonly struct VehicleWheelSettings
{
    public VehicleWheelSettings(Vector3 position, float radius = 0.3F, float width = 0.1F,
        float suspensionMinLength = 0.15F, float suspensionMaxLength = 0.5F,
        bool steerable = false, float maxSteerAngle = 35.0F, float brakeTorque = 1500.0F,
        float handbrakeTorque = 4000.0F, float suspensionFrequency = 1.5F,
        float suspensionDamping = 0.5F, float tireFriction = 1.0F)
    {
        Position = position;
        Radius = radius;
        Width = width;
        SuspensionMinLength = suspensionMinLength;
        SuspensionMaxLength = suspensionMaxLength;
        Steerable = steerable;
        MaxSteerAngle = maxSteerAngle;
        BrakeTorque = brakeTorque;
        HandbrakeTorque = handbrakeTorque;
        SuspensionFrequency = suspensionFrequency;
        SuspensionDamping = suspensionDamping;
        TireFriction = tireFriction;
    }

    public Vector3 Position { get; }
    public float Radius { get; }
    public float Width { get; }
    public float SuspensionMinLength { get; }
    public float SuspensionMaxLength { get; }
    public bool Steerable { get; }
    public float MaxSteerAngle { get; }
    public float BrakeTorque { get; }
    public float HandbrakeTorque { get; }
    public float SuspensionFrequency { get; }
    public float SuspensionDamping { get; }
    public float TireFriction { get; }
}

public readonly struct VehicleTorquePoint
{
    public VehicleTorquePoint(float rpm, float torqueRatio = 1.0F)
    {
        Rpm = rpm;
        TorqueRatio = torqueRatio;
    }

    public float Rpm { get; }
    public float TorqueRatio { get; }
}

public static class Physics
{
    private const uint AddForceOperation = 0;
    private const uint AddTorqueOperation = 1;
    private const uint AddImpulseOperation = 2;
    private const uint AddAngularImpulseOperation = 3;
    private const uint SetLinearVelocityOperation = 4;
    private const uint SetAngularVelocityOperation = 5;
    private const uint LinearVelocityRead = 0;
    private const uint AngularVelocityRead = 1;
    private const uint CreateJointOperation = 0;
    private const uint DestroyJointOperation = 1;
    private const uint HasJointOperation = 2;
    private const uint CreateVehicleOperation = 0;
    private const uint DestroyVehicleOperation = 1;
    private const uint HasVehicleOperation = 2;
    private const uint InputVehicleOperation = 3;

    public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit hit,
        float maxDistance = 1000.0F, uint layerMask = 0xFFFFFFFFu, Entity ignore = default)
    {
        hit = default;
        if (!Bootstrap.PhysicsRaycast(origin, direction, maxDistance, layerMask, ignore.Id,
                out var target, out var point, out var normal, out var distance))
        {
            return false;
        }

        hit = new RaycastHit(new Entity(target), point, normal, distance);
        return true;
    }

    public static bool AddForce(Entity entity, Vector3 force)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddForceOperation, force, false, Vector3.Zero);
    }

    public static bool AddForceAtPosition(Entity entity, Vector3 force, Vector3 position)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddForceOperation, force, true, position);
    }

    public static bool AddTorque(Entity entity, Vector3 torque)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddTorqueOperation, torque, false, Vector3.Zero);
    }

    public static bool AddImpulse(Entity entity, Vector3 impulse)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddImpulseOperation, impulse, false, Vector3.Zero);
    }

    public static bool AddImpulseAtPosition(Entity entity, Vector3 impulse, Vector3 position)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddImpulseOperation, impulse, true, position);
    }

    public static bool AddAngularImpulse(Entity entity, Vector3 impulse)
    {
        return Bootstrap.PhysicsApply(entity.Id, AddAngularImpulseOperation, impulse, false,
            Vector3.Zero);
    }

    public static bool SetLinearVelocity(Entity entity, Vector3 velocity)
    {
        return Bootstrap.PhysicsApply(entity.Id, SetLinearVelocityOperation, velocity, false,
            Vector3.Zero);
    }

    public static bool SetAngularVelocity(Entity entity, Vector3 velocity)
    {
        return Bootstrap.PhysicsApply(entity.Id, SetAngularVelocityOperation, velocity, false,
            Vector3.Zero);
    }

    public static bool TryGetLinearVelocity(Entity entity, out Vector3 velocity)
    {
        return Bootstrap.TryGetPhysicsVelocity(entity.Id, LinearVelocityRead, out velocity);
    }

    public static bool TryGetAngularVelocity(Entity entity, out Vector3 velocity)
    {
        return Bootstrap.TryGetPhysicsVelocity(entity.Id, AngularVelocityRead, out velocity);
    }

    public static bool CreateJoint(Entity joint, Entity first, Entity second)
    {
        return CreateJoint(joint, first, second, new JointSettings());
    }

    public static bool CreateJoint(Entity joint, Entity first, Entity second,
        JointSettings settings)
    {
        if (!joint.IsValid || !first.IsValid || !second.IsValid)
        {
            return false;
        }

        return Bootstrap.JointCall(joint.Id, first.Id, second.Id, CreateJointOperation, settings);
    }

    public static bool DestroyJoint(Entity joint)
    {
        return joint.IsValid &&
               Bootstrap.JointCall(joint.Id, 0, 0, DestroyJointOperation, new JointSettings());
    }

    public static bool HasJoint(Entity joint)
    {
        return joint.IsValid &&
               Bootstrap.JointCall(joint.Id, 0, 0, HasJointOperation, new JointSettings());
    }

    public static bool CreateRagdoll(RagdollBoneSettings[] bones, uint layer = 0,
        uint mask = 0xFFFFFFFFu, bool useGravity = true)
    {
        return Bootstrap.RagdollCall(bones, layer, mask, useGravity, false);
    }

    public static bool DestroyRagdoll(RagdollBoneSettings[] bones)
    {
        return Bootstrap.RagdollCall(bones, 0, 0xFFFFFFFFu, true, true);
    }

    public static bool CreateVehicle(Entity vehicle, Entity chassis,
        VehicleWheelSettings[] wheels, Vector3? up = null, Vector3? forward = null,
        float maxPitchRollAngle = 0.7F, float maxEngineTorque = 500.0F,
        float engineIdleRPM = 1000.0F, float engineMaxRPM = 6000.0F,
        VehicleTorquePoint[]? engineTorqueCurve = null, float differentialTorqueSplit = 0.5F,
        float antiRollBarStiffness = 0.0F)
    {
        if (!vehicle.IsValid || !chassis.IsValid || wheels == null || wheels.Length == 0)
        {
            return false;
        }

        return Bootstrap.VehicleCall(vehicle.Id, chassis.Id, wheels, CreateVehicleOperation,
            up ?? Vector3.UnitY, forward ?? Vector3.UnitZ, maxPitchRollAngle, maxEngineTorque,
            engineIdleRPM, engineMaxRPM, engineTorqueCurve, differentialTorqueSplit,
            antiRollBarStiffness, 0.0F, 0.0F, 0.0F, false);
    }

    public static bool DestroyVehicle(Entity vehicle)
    {
        return vehicle.IsValid &&
               Bootstrap.VehicleCall(vehicle.Id, 0, null, DestroyVehicleOperation, Vector3.UnitY,
                   Vector3.UnitZ, 0.7F, 0.0F, 1000.0F, 6000.0F, null, 0.5F, 0.0F, 0.0F, 0.0F,
                   0.0F, false);
    }

    public static bool HasVehicle(Entity vehicle)
    {
        return vehicle.IsValid &&
               Bootstrap.VehicleCall(vehicle.Id, 0, null, HasVehicleOperation, Vector3.UnitY,
                   Vector3.UnitZ, 0.7F, 0.0F, 1000.0F, 6000.0F, null, 0.5F, 0.0F, 0.0F, 0.0F,
                   0.0F, false);
    }

    public static bool SetVehicleInput(Entity vehicle, float forward, float right, float brake,
        bool handbrake = false)
    {
        return vehicle.IsValid &&
               Bootstrap.VehicleCall(vehicle.Id, 0, null, InputVehicleOperation, Vector3.UnitY,
                   Vector3.UnitZ, 0.7F, 0.0F, 1000.0F, 6000.0F, null, 0.5F, 0.0F, forward,
                   right, brake, handbrake);
    }
}
