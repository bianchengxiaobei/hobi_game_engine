using System;
using System.Numerics;

namespace Hobi.Scripting;

public readonly struct RaycastHit2D
{
    internal RaycastHit2D(Entity entity, Vector2 point, Vector2 normal, float distance)
    {
        Entity = entity;
        Point = point;
        Normal = normal;
        Distance = distance;
    }

    public Entity Entity { get; }
    public Vector2 Point { get; }
    public Vector2 Normal { get; }
    public float Distance { get; }
}

public readonly struct Contact2D
{
    internal Contact2D(Entity first, Entity second, Vector2 point, Vector2 normal,
        float penetration, float normalImpulse, bool sensor)
    {
        First = first;
        Second = second;
        Point = point;
        Normal = normal;
        Penetration = penetration;
        NormalImpulse = normalImpulse;
        Sensor = sensor;
    }

    public Entity First { get; }
    public Entity Second { get; }
    public Vector2 Point { get; }
    public Vector2 Normal { get; }
    public float Penetration { get; }
    public float NormalImpulse { get; }
    public bool Sensor { get; }
}

public enum ContactPhase2D : uint
{
    Begin = 0,
    Stay,
    End
}

public readonly struct ContactEvent2D
{
    internal ContactEvent2D(Contact2D contact, ContactPhase2D phase)
    {
        Contact = contact;
        Phase = phase;
    }

    public Contact2D Contact { get; }
    public ContactPhase2D Phase { get; }
}

public enum Joint2DType : uint
{
    Distance = 0,
    Revolute,
    Prismatic,
    Weld,
    Wheel
}

public readonly struct Joint2DSettings
{
    public Joint2DSettings(Joint2DType type = Joint2DType.Distance, Vector2 anchorA = default,
        Vector2 anchorB = default, Vector2? axis = null, float length = 1.0F,
        bool enableLimit = false, float minLimit = 0.0F, float maxLimit = 0.0F,
        bool enableMotor = false, float motorSpeed = 0.0F, float maxMotorForce = 0.0F,
        float frequency = 0.0F, float damping = 0.0F, bool collideConnected = false)
    {
        Type = type;
        AnchorA = anchorA;
        AnchorB = anchorB;
        Axis = axis ?? new Vector2(1.0F, 0.0F);
        Length = length;
        EnableLimit = enableLimit;
        MinLimit = minLimit;
        MaxLimit = maxLimit;
        EnableMotor = enableMotor;
        MotorSpeed = motorSpeed;
        MaxMotorForce = maxMotorForce;
        Frequency = frequency;
        Damping = damping;
        CollideConnected = collideConnected;
    }

    public Joint2DType Type { get; }
    public Vector2 AnchorA { get; }
    public Vector2 AnchorB { get; }
    public Vector2 Axis { get; }
    public float Length { get; }
    public bool EnableLimit { get; }
    public float MinLimit { get; }
    public float MaxLimit { get; }
    public bool EnableMotor { get; }
    public float MotorSpeed { get; }
    public float MaxMotorForce { get; }
    public float Frequency { get; }
    public float Damping { get; }
    public bool CollideConnected { get; }
}

public readonly struct Vehicle2DWheelSettings
{
    public Vehicle2DWheelSettings(Entity wheel, Vector2 anchorA, Vector2 anchorB,
        Vector2? axis = null, float frequency = 4.0F, float damping = 0.7F,
        bool enableLimit = false, float minLimit = -1.0F, float maxLimit = 1.0F,
        bool enableMotor = true, float maxMotorTorque = 1000.0F, bool drive = true)
    {
        Wheel = wheel;
        AnchorA = anchorA;
        AnchorB = anchorB;
        Axis = axis ?? new Vector2(0.0F, 1.0F);
        Frequency = frequency;
        Damping = damping;
        EnableLimit = enableLimit;
        MinLimit = minLimit;
        MaxLimit = maxLimit;
        EnableMotor = enableMotor;
        MaxMotorTorque = maxMotorTorque;
        Drive = drive;
    }

    public Entity Wheel { get; }
    public Vector2 AnchorA { get; }
    public Vector2 AnchorB { get; }
    public Vector2 Axis { get; }
    public float Frequency { get; }
    public float Damping { get; }
    public bool EnableLimit { get; }
    public float MinLimit { get; }
    public float MaxLimit { get; }
    public bool EnableMotor { get; }
    public float MaxMotorTorque { get; }
    public bool Drive { get; }
}

public static class Physics2D
{
    private const uint AddForceOperation = 0;
    private const uint AddImpulseOperation = 1;
    private const uint SetLinearVelocityOperation = 2;
    private const uint AddTorqueOperation = 3;
    private const uint AddAngularImpulseOperation = 4;
    private const uint SetAngularVelocityOperation = 5;
    private const uint SetContinuousCollisionOperation = 6;
    private const uint GetContinuousCollisionOperation = 7;
    private const uint SetGravityOperation = 8;
    private const uint CreateJointOperation = 0;
    private const uint DestroyJointOperation = 1;
    private const uint HasJointOperation = 2;
    private const uint SetJointMotorOperation = 3;
    private const uint SetJointLimitsOperation = 4;
    private const uint CreateVehicleOperation = 0;
    private const uint SetVehicleMotorOperation = 1;
    private const uint HasVehicleOperation = 2;
    private const uint DestroyVehicleOperation = 3;

    public static bool Raycast(Vector2 origin, Vector2 direction, out RaycastHit2D hit,
        float maxDistance = 1000.0F, uint layerMask = 0xFFFFFFFFu, Entity ignore = default)
    {
        hit = default;
        if (!Bootstrap.Physics2DRaycast(origin, direction, maxDistance, layerMask, ignore.Id,
                out var target, out var point, out var normal, out var distance))
        {
            return false;
        }

        hit = new RaycastHit2D(new Entity(target), point, normal, distance);
        return true;
    }

    public static int OverlapCircle(Vector2 center, float radius, Entity[] results,
        uint layerMask = 0xFFFFFFFFu, Entity ignore = default)
    {
        if (results == null || results.Length == 0 || !(radius > 0.0F))
        {
            return 0;
        }

        var ids = new ulong[results.Length];
        var count = Bootstrap.Physics2DOverlap(center, radius, layerMask, ignore.Id, ids);
        for (var index = 0; index < count; ++index)
        {
            results[index] = new Entity(ids[index]);
        }

        return count;
    }

    public static int RaycastAll(Vector2 origin, Vector2 direction, RaycastHit2D[] results,
        float maxDistance = 1000.0F, uint layerMask = 0xFFFFFFFFu, Entity ignore = default)
    {
        if (results == null || results.Length == 0)
        {
            return 0;
        }

        var count = 0;
        var currentIgnore = ignore;
        while (count < results.Length)
        {
            if (!Bootstrap.Physics2DRaycast(origin, direction, maxDistance, layerMask,
                    currentIgnore.Id, out var target, out var point, out var normal,
                    out var distance))
            {
                break;
            }

            if (currentIgnore.IsValid && target == currentIgnore.Id)
            {
                break;
            }

            var entity = new Entity(target);
            results[count++] = new RaycastHit2D(entity, point, normal, distance);
            currentIgnore = entity;
        }

        return count;
    }

    public static bool AddForce(Entity entity, Vector2 force)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, AddForceOperation, force);
    }

    public static bool AddImpulse(Entity entity, Vector2 impulse)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, AddImpulseOperation, impulse);
    }

    public static bool AddForceAtPosition(Entity entity, Vector2 force, Vector2 position)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, AddForceOperation, force,
            true, position);
    }

    public static bool AddImpulseAtPosition(Entity entity, Vector2 impulse, Vector2 position)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, AddImpulseOperation, impulse,
            true, position);
    }

    public static bool SetLinearVelocity(Entity entity, Vector2 velocity)
    {
        return entity.IsValid &&
               Bootstrap.Physics2DApply(entity.Id, SetLinearVelocityOperation, velocity);
    }

    public static bool TryGetLinearVelocity(Entity entity, out Vector2 velocity)
    {
        return Bootstrap.TryGetPhysics2DVelocity(entity.Id, out velocity);
    }

    public static bool AddTorque(Entity entity, float torque)
    {
        return entity.IsValid &&
               Bootstrap.Physics2DApply(entity.Id, AddTorqueOperation, new Vector2(torque, 0.0F));
    }

    public static bool AddAngularImpulse(Entity entity, float impulse)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, AddAngularImpulseOperation,
            new Vector2(impulse, 0.0F));
    }

    public static bool SetAngularVelocity(Entity entity, float velocity)
    {
        return entity.IsValid && Bootstrap.Physics2DApply(entity.Id, SetAngularVelocityOperation,
            new Vector2(velocity, 0.0F));
    }

    public static bool TryGetAngularVelocity(Entity entity, out float velocity)
    {
        return Bootstrap.TryGetPhysics2DAngularVelocity(entity.Id, out velocity);
    }

    public static bool SetContinuousCollision(bool enabled)
    {
        return Bootstrap.Physics2DApply(0, SetContinuousCollisionOperation,
            new Vector2(enabled ? 1.0F : 0.0F, 0.0F));
    }

    public static bool ContinuousCollision =>
        Bootstrap.Physics2DApply(0, GetContinuousCollisionOperation, Vector2.Zero);

    public static bool SetGravity(Vector2 gravity)
    {
        return Bootstrap.Physics2DApply(0, SetGravityOperation, gravity);
    }

    public static bool SetLayerCollision(int layerA, int layerB, bool enabled)
    {
        if (layerA < 0 || layerA >= 32 || layerB < 0 || layerB >= 32)
        {
            return false;
        }
        return Bootstrap.Physics2DLayerCollisionCall((uint)layerA, (uint)layerB, enabled);
    }

    public static bool GetLayerCollision(int layerA, int layerB)
    {
        if (layerA < 0 || layerA >= 32 || layerB < 0 || layerB >= 32)
        {
            return false;
        }
        return Bootstrap.Physics2DLayerCollisionQuery((uint)layerA, (uint)layerB);
    }

    public static bool CreateVehicle(Entity vehicle, Entity chassis,
        Vehicle2DWheelSettings[] wheels, float motorSpeed = 0.0F)
    {
        if (!vehicle.IsValid || !chassis.IsValid || wheels.Length == 0 || wheels.Length > 64)
        {
            return false;
        }
        return Bootstrap.Physics2DVehicleCall(vehicle.Id, chassis.Id, wheels, motorSpeed,
            wheels[0].MaxMotorTorque, CreateVehicleOperation);
    }

    public static bool SetVehicleMotor(Entity vehicle, float motorSpeed, float maxMotorTorque)
    {
        if (!vehicle.IsValid || maxMotorTorque < 0.0F)
        {
            return false;
        }
        return Bootstrap.Physics2DVehicleCall(vehicle.Id, 0, Array.Empty<Vehicle2DWheelSettings>(),
            motorSpeed, maxMotorTorque, SetVehicleMotorOperation);
    }

    public static bool HasVehicle(Entity vehicle)
    {
        return vehicle.IsValid &&
               Bootstrap.Physics2DVehicleCall(vehicle.Id, 0, Array.Empty<Vehicle2DWheelSettings>(),
                   0.0F, 0.0F, HasVehicleOperation);
    }

    public static bool DestroyVehicle(Entity vehicle)
    {
        return vehicle.IsValid &&
               Bootstrap.Physics2DVehicleCall(vehicle.Id, 0, Array.Empty<Vehicle2DWheelSettings>(),
                   0.0F, 0.0F, DestroyVehicleOperation);
    }

    public static bool CreateJoint(Entity joint, Entity first, Entity second)
    {
        return CreateJoint(joint, first, second, new Joint2DSettings());
    }

    public static bool CreateJoint(Entity joint, Entity first, Entity second,
        Joint2DSettings settings)
    {
        if (!joint.IsValid || !first.IsValid || !second.IsValid)
        {
            return false;
        }

        return Bootstrap.Physics2DJointCall(joint.Id, first.Id, second.Id, CreateJointOperation,
            settings);
    }

    public static bool DestroyJoint(Entity joint)
    {
        return joint.IsValid &&
               Bootstrap.Physics2DJointCall(joint.Id, 0, 0, DestroyJointOperation,
                   new Joint2DSettings());
    }

    public static bool HasJoint(Entity joint)
    {
        return joint.IsValid &&
               Bootstrap.Physics2DJointCall(joint.Id, 0, 0, HasJointOperation,
                   new Joint2DSettings());
    }

    public static bool SetJointMotor(Entity joint, bool enable, float motorSpeed,
        float maxMotorForce)
    {
        return joint.IsValid &&
               Bootstrap.Physics2DJointCall(joint.Id, 0, 0, SetJointMotorOperation,
                   new Joint2DSettings(enableMotor: enable, motorSpeed: motorSpeed,
                       maxMotorForce: maxMotorForce));
    }

    public static bool SetJointLimits(Entity joint, bool enable, float minLimit, float maxLimit)
    {
        return joint.IsValid &&
               Bootstrap.Physics2DJointCall(joint.Id, 0, 0, SetJointLimitsOperation,
                   new Joint2DSettings(enableLimit: enable, minLimit: minLimit,
                       maxLimit: maxLimit));
    }

    public static int ContactCount => Bootstrap.Physics2DContactCount();

    public static int ContactEventCount => Bootstrap.Physics2DContactEventCount();

    public static bool TryGetContactEvent(int index, out ContactEvent2D contactEvent)
    {
        contactEvent = default;
        if (!Bootstrap.TryGetPhysics2DContactEvent(index, out var first, out var second,
                out var point, out var normal, out var penetration, out var normalImpulse,
                out var sensor, out var phase))
        {
            return false;
        }

        var contact = new Contact2D(new Entity(first), new Entity(second), point, normal,
            penetration, normalImpulse, sensor);
        contactEvent = new ContactEvent2D(contact, (ContactPhase2D)phase);
        return true;
    }

    public static bool TryGetContact(int index, out Contact2D contact)
    {
        contact = default;
        if (!Bootstrap.TryGetPhysics2DContact(index, out var first, out var second, out var point,
                out var normal, out var penetration, out var normalImpulse, out var sensor))
        {
            return false;
        }

        contact = new Contact2D(new Entity(first), new Entity(second), point, normal, penetration,
            normalImpulse, sensor);
        return true;
    }
}
