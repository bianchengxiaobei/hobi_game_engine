using System.Numerics;
using Hobi.Scripting.Components;

namespace Hobi.Scripting.TestScripts;

public sealed class CounterScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        if (!State.ContainsKey("counter"))
        {
            State["counter"] = 0;
        }
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["counter"] = (int)State["counter"] + 1;
    }
}

public sealed class ThrowingScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        throw new InvalidOperationException("throwing script update");
    }
}

public sealed class TransformDriverScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        if (!Entity.TryGetTransform(out var position, out _, out _))
        {
            State["transform"] = 0;
            return;
        }

        State["transform"] = 1;
        State["alive"] = Entity.Exists() ? 1 : 0;
        var component = Entity.Get<LocalTransform>();
        State["component"] = Entity.Has<LocalTransform>() ? 1 : 0;
        component.Position = position + new Vector3(1.0F, 2.0F, 3.0F);
        component.Rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitY, MathF.PI * 0.5F);
        component.Scale = new Vector3(2.0F, 2.0F, 2.0F);
        State["transform_set"] =
            Entity.SetTransform(component.Position, component.Rotation, component.Scale) ? 1 : 0;
        State["component_set"] = Entity.Set(component) ? 1 : 0;
        var camera = Entity.Get<Camera>();
        State["camera"] = Entity.Has<Camera>() ? 1 : 0;
        camera.YFov = 2.0F;
        camera.Projection = CameraProjection.Orthographic;
        camera.ClearColor = new Vector4(0.25F, 0.5F, 0.75F, 1.0F);
        camera.CullingMask = 123;
        camera.Priority = 5;
        State["camera_set"] = Entity.Set(camera) ? 1 : 0;
        var layer = Entity.Get<Layer>();
        layer.Value = 7;
        State["layer_set"] = Entity.Set(layer) ? 1 : 0;
        var body2d = Entity.Get<RigidBody2D>();
        State["rigidbody2d"] = Entity.Has<RigidBody2D>() ? 1 : 0;
        State["rigidbody2d_mass"] = (int)MathF.Round(body2d.Mass * 10.0F);
        body2d.MotionType = MotionType.Kinematic;
        body2d.Mass = 4.5F;
        body2d.GravityScale = 0.5F;
        body2d.FixedRotation = 1;
        body2d.Enabled = 0;
        State["rigidbody2d_set"] = Entity.Set(body2d) ? 1 : 0;
        var collider2d = Entity.Get<Collider2D>();
        State["collider2d"] = Entity.Has<Collider2D>() ? 1 : 0;
        State["collider2d_points"] = collider2d.PointCount;
        State["collider2d_point1_x"] = (int)MathF.Round(collider2d.GetPoint(1).X * 100.0F);
        State["collider2d_one_way"] = collider2d.OneWay;
        collider2d.Shape = Collider2DShape.Box;
        collider2d.PointCount = 4;
        collider2d.SetPoint(0, new Vector2(-1.0F, -1.0F));
        collider2d.SetPoint(1, new Vector2(1.0F, -1.0F));
        collider2d.SetPoint(2, new Vector2(1.0F, 1.0F));
        collider2d.SetPoint(3, new Vector2(-1.0F, 1.0F));
        collider2d.Trigger = 1;
        collider2d.Enabled = 0;
        collider2d.Friction = 0.9F;
        collider2d.Restitution = 0.2F;
        collider2d.Layer = 3;
        collider2d.Mask = 0xff00U;
        collider2d.OneWay = 1;
        State["collider2d_set"] = Entity.Set(collider2d) ? 1 : 0;
        var joint2d = Entity.Get<Joint2D>();
        State["joint2d"] = Entity.Has<Joint2D>() ? 1 : 0;
        State["joint2d_kind"] = (int)joint2d.Kind;
        joint2d.Kind = Joint2DKind.Revolute;
        joint2d.EnableLimit = 1;
        joint2d.Enabled = 0;
        joint2d.MotorSpeed = 3.5F;
        State["joint2d_set"] = Entity.Set(joint2d) ? 1 : 0;
        var vehicle2d = Entity.Get<WheeledVehicle2D>();
        State["wheeledvehicle2d"] = Entity.Has<WheeledVehicle2D>() ? 1 : 0;
        State["wheeledvehicle2d_count"] = vehicle2d.WheelCount;
        State["wheeledvehicle2d_motor"] = (int)MathF.Round(vehicle2d.MotorSpeed * 100.0F);
        if (vehicle2d.WheelCount > 0)
        {
            var wheel0 = vehicle2d.GetWheel(0);
            State["wheeledvehicle2d_wheel"] = (long)wheel0.Wheel;
            State["wheeledvehicle2d_anchor_x"] = (int)MathF.Round(wheel0.AnchorA.X * 100.0F);
            State["wheeledvehicle2d_drive"] = wheel0.Drive;
        }
        vehicle2d.MotorSpeed = 3.25F;
        vehicle2d.Enabled = 0;
        vehicle2d.SetWheel(0, new WheeledVehicle2DWheel
        {
            Wheel = 201,
            AnchorA = new Vector2(-1.0F, -0.5F),
            AnchorB = new Vector2(0.0F, 0.0F),
            Axis = new Vector2(0.0F, 1.0F),
            Frequency = 3.0F,
            Damping = 0.4F,
            EnableLimit = 1,
            MinLimit = -0.25F,
            MaxLimit = 0.75F,
            EnableMotor = 1,
            MaxMotorTorque = 222.0F,
            Drive = 1,
        });
        vehicle2d.SetWheel(1, new WheeledVehicle2DWheel
        {
            Wheel = 202,
            AnchorA = new Vector2(1.0F, -0.5F),
            AnchorB = new Vector2(0.0F, 0.0F),
            Axis = new Vector2(0.0F, 1.0F),
            Frequency = 2.0F,
            Damping = 0.3F,
            EnableLimit = 0,
            EnableMotor = 1,
            MaxMotorTorque = 111.0F,
            Drive = 0,
        });
        vehicle2d.WheelCount = 2;
        State["wheeledvehicle2d_set"] = Entity.Set(vehicle2d) ? 1 : 0;
    }
}

public sealed class SpriteDriverScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var sprite = Entity.Get<SpriteRenderer>();
        State["sprite"] = Entity.Has<SpriteRenderer>() ? 1 : 0;
        State["sprite_guid"] = sprite.Sprite.ToString();
        State["sprite_color_x"] = (int)MathF.Round(sprite.Color.X * 100.0F);
        State["sprite_flip_x"] = (int)sprite.FlipX;
        State["sprite_sorting_order"] = sprite.SortingOrder;
        State["sprite_layer_mask"] = (int)sprite.LightLayerMask;
        State["sprite_size_x"] = (int)MathF.Round(sprite.Size.X * 100.0F);
        State["sprite_draw_mode"] = (int)sprite.DrawMode;
        State["sprite_tile_mode"] = (int)sprite.TileMode;
        State["sprite_sort_point"] = (int)sprite.SortPoint;
        sprite.Sprite = Guid128.FromHex("00112233445566778899aabbccddeeff");
        sprite.Color = new Vector4(0.25F, 0.5F, 0.75F, 1.0F);
        sprite.FlipX = 1;
        sprite.FlipY = 1;
        sprite.AlphaClip = 1;
        sprite.AlphaCutoff = 0.25F;
        sprite.SortingLayer = 2;
        sprite.SortingOrder = -3;
        sprite.RendererPriority = 4;
        sprite.LightLayerMask = 1234;
        sprite.Size = new Vector2(3.5F, 2.0F);
        sprite.DrawMode = SpriteDrawMode.Sliced;
        sprite.TileMode = SpriteTileMode.Adaptive;
        sprite.SortPoint = SpriteSortPoint.Pivot;
        sprite.CastShadows = 1;
        sprite.ReceiveShadows = 1;
        State["sprite_set"] = Entity.Set(sprite) ? 1 : 0;
    }
}

public sealed class DestroySelfScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["layer_absent"] = Entity.Has<Layer>() ? 1 : 0;
        State["layer_set_absent"] = Entity.Set(new Layer { Value = 1 }) ? 1 : 0;
        State["destroy_requested"] = Entity.Destroy() ? 1 : 0;
    }
}
public sealed class PropertyEchoScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        if (State.TryGetValue("speed", out var speed))
        {
            State["speed_seen"] = 1;
            State["speed_scaled"] = (int)(Convert.ToSingle(speed) * 2.0F);
        }
        else
        {
            State["speed_seen"] = 0;
        }

        State["flag_ok"] = State.TryGetValue("flag", out var flag) && flag is true ? 1 : 0;
        State["count_ok"] = State.TryGetValue("count", out var count) && count is 4L ? 1 : 0;
        State["tag_ok"] = State.TryGetValue("tag", out var tag) && tag is "ok" ? 1 : 0;
        State["vec_ok"] = State.TryGetValue("vec", out var vec) &&
                          vec is Vector3 vector && vector == new Vector3(1.0F, 2.0F, 3.0F) ? 1 : 0;
        State["guid_ok"] = State.TryGetValue("asset", out var asset) &&
                           asset is string text && text.Length == 32 ? 1 : 0;
    }
}
public sealed class TimeEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["dt_ms"] = (int)MathF.Round(Time.DeltaTime * 1000.0F);
        State["elapsed_ms"] = (int)MathF.Round((float)(Time.Elapsed * 1000.0));
        State["frame"] = (long)Time.Frame;
    }
}
public sealed class InputEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["input_available"] = Input.Available ? 1 : 0;
        State["move_x"] = (int)MathF.Round(Input.Move.X * 100.0F);
        State["move_y"] = (int)MathF.Round(Input.Move.Y * 100.0F);
        State["jump"] = Input.JumpPressed ? 1 : 0;
        State["fire"] = Input.FireHeld ? 1 : 0;
        State["frame"] = (long)Input.Frame;
    }
}
public sealed class SceneLoadScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["scene_loaded"] = Scene.Load("levels/test.scene") ? 1 : 0;
    }
}
public sealed class AssetEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["asset_exists"] = Assets.Exists("materials/checker") ? 1 : 0;
    }
}
public sealed class AudioEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["audio_played"] = Audio.Play("footstep", true) ? 1 : 0;
    }
}
public sealed class UiEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["ui_text"] = Ui.SetText("status", "ready") ? 1 : 0;
        State["ui_visible"] = Ui.SetVisible("panel", false) ? 1 : 0;
    }
}
public sealed class TypedStateScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        State["vec2"] = new Vector2(1.0F, 2.0F);
        State["vec4"] = new Vector4(3.0F, 4.0F, 5.0F, 6.0F);
        State["entity"] = Entity;
    }
}
public sealed class StateTypeEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["vec2_type"] = State.TryGetValue("vec2", out var vec2) && vec2 is Vector2 ? 1 : 0;
        State["vec4_type"] = State.TryGetValue("vec4", out var vec4) && vec4 is Vector4 ? 1 : 0;
        State["entity_type"] =
            State.TryGetValue("entity", out var entity) && entity is Entity ? 1 : 0;
    }
}
public sealed class MetadataScript : ScriptBehaviour
{
    [ScriptField] public bool Enabled;
    [ScriptField] public int Speed;
    [ScriptField] public float Weight;
    [ScriptField] public string Label = string.Empty;
    [ScriptField] public Vector2 Uv;
    [ScriptField] public Vector3 Target;
    [ScriptField] public Vector4 Tint;
    [ScriptField] public Entity TargetEntity;
    public int Ignored;
}

public sealed class PhysicsEchoScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var found = Physics.Raycast(new Vector3(1.0F, 2.0F, 3.0F), new Vector3(0.0F, -1.0F, 0.0F),
            out var hit, 10.0F, 4U, Entity);
        State["physics_ray"] = found ? 1 : 0;
        State["physics_target"] = found ? (long)hit.Entity.Id : -1L;
        State["physics_point_y"] = found ? (int)MathF.Round(hit.Point.Y * 100.0F) : -1;
        State["physics_normal_y"] = found ? (int)MathF.Round(hit.Normal.Y * 100.0F) : -1;
        State["physics_distance"] = found ? (int)MathF.Round(hit.Distance * 100.0F) : -1;
        State["physics_force"] = Physics.AddForce(Entity, new Vector3(1.0F, 2.0F, 3.0F)) ? 1 : 0;
        State["physics_force_point"] =
            Physics.AddForceAtPosition(Entity, new Vector3(4.0F, 5.0F, 6.0F),
                new Vector3(7.0F, 8.0F, 9.0F)) ? 1 : 0;
        State["physics_impulse"] = Physics.AddImpulse(Entity, new Vector3(10.0F, 0.0F, 0.0F)) ? 1 : 0;
        State["physics_impulse_point"] =
            Physics.AddImpulseAtPosition(Entity, new Vector3(11.0F, 0.0F, 0.0F),
                new Vector3(0.0F, 1.0F, 0.0F)) ? 1 : 0;
        State["physics_torque"] = Physics.AddTorque(Entity, new Vector3(0.0F, 11.0F, 0.0F)) ? 1 : 0;
        State["physics_angular_impulse"] =
            Physics.AddAngularImpulse(Entity, new Vector3(0.0F, 12.0F, 0.0F)) ? 1 : 0;
        State["physics_set_linear"] =
            Physics.SetLinearVelocity(Entity, new Vector3(13.0F, 0.0F, 0.0F)) ? 1 : 0;
        State["physics_set_angular"] =
            Physics.SetAngularVelocity(Entity, new Vector3(0.0F, 14.0F, 0.0F)) ? 1 : 0;
        State["physics_linear"] = Physics.TryGetLinearVelocity(Entity, out var linear)
            ? (int)MathF.Round(linear.X * 100.0F) : -1;
        State["physics_angular"] = Physics.TryGetAngularVelocity(Entity, out var angular)
            ? (int)MathF.Round(angular.Y * 100.0F) : -1;
        var joint = new Entity(90);
        var jointSettings = new JointSettings(JointType.Hinge, new Vector3(1.0F, 2.0F, 3.0F),
            new Vector3(4.0F, 5.0F, 6.0F), new Vector3(0.0F, 1.0F, 0.0F), 0.5F, 2.0F, -0.25F,
            0.75F);
        State["joint_created"] =
            Physics.CreateJoint(joint, Entity, new Entity(91), jointSettings) ? 1 : 0;
        State["joint_has"] = Physics.HasJoint(joint) ? 1 : 0;
        State["joint_destroyed"] = Physics.DestroyJoint(joint) ? 1 : 0;
        var ragdollBones = new[]
        {
            new RagdollBoneSettings(new Entity(80), new Entity(81), new Vector3(1.0F, 2.0F, 3.0F),
                0.1F, 0.3F, 2.0F),
            new RagdollBoneSettings(new Entity(82), new Entity(80), new Vector3(4.0F, 5.0F, 6.0F),
                0.2F, 0.4F, 3.0F)
        };
        State["ragdoll_created"] = Physics.CreateRagdoll(ragdollBones) ? 1 : 0;
        State["ragdoll_destroyed"] = Physics.DestroyRagdoll(ragdollBones) ? 1 : 0;
        var vehicle = new Entity(110);
        var vehicleWheels = new[]
        {
            new VehicleWheelSettings(new Vector3(-0.8F, 0.0F, 1.0F), 0.3F, 0.2F, 0.15F, 0.45F,
                true, 28.0F, 1200.0F, 3000.0F, 2.2F, 0.7F, 1.4F),
            new VehicleWheelSettings(new Vector3(0.8F, 0.0F, 1.0F), 0.35F, 0.25F, 0.2F, 0.5F)
        };
        State["vehicle_created"] =
            Physics.CreateVehicle(vehicle, Entity, vehicleWheels, engineIdleRPM: 900.0F,
                engineMaxRPM: 7200.0F,
                engineTorqueCurve:
                [
                    new VehicleTorquePoint(900.0F, 0.6F),
                    new VehicleTorquePoint(4200.0F, 1.0F),
                    new VehicleTorquePoint(7200.0F, 0.5F)
                ], differentialTorqueSplit: 0.45F,
                antiRollBarStiffness: 1800.0F) ? 1 : 0;
        State["vehicle_has"] = Physics.HasVehicle(vehicle) ? 1 : 0;
        State["vehicle_input"] =
            Physics.SetVehicleInput(vehicle, 0.5F, 0.25F, 0.1F, true) ? 1 : 0;
        State["vehicle_destroyed"] = Physics.DestroyVehicle(vehicle) ? 1 : 0;

        State["character_created"] = Character.Create(Entity, new Vector3(1.0F, 2.0F, 3.0F),
            new CharacterSettings(0.5F, 2.0F, 80.0F, 120.0F, 45.0F, 4U, true)) ? 1 : 0;
        State["character_moved"] = Character.Move(Entity, new Vector3(4.0F, 0.0F, 5.0F),
            0.25F, out var moved) ? 1 : 0;
        State["character_position_x"] = (int)MathF.Round(moved.Position.X * 100.0F);
        State["character_grounded"] = moved.Grounded ? 1 : 0;
        State["character_state"] = Character.TryGetState(Entity, out var characterState) ? 1 : 0;
        State["character_state_x"] = (int)MathF.Round(characterState.Position.X * 100.0F);
        State["character_teleported"] =
            Character.Teleport(Entity, new Vector3(6.0F, 7.0F, 8.0F), Quaternion.Identity) ? 1 : 0;
        State["character_destroyed"] = Character.Destroy(Entity) ? 1 : 0;
    }
}

public sealed class Physics2DProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var found = Physics2D.Raycast(new Vector2(1.0F, 2.0F), new Vector2(0.0F, -1.0F),
            out var hit, 10.0F, 4U, Entity);
        State["physics2d_ray"] = found ? 1 : 0;
        State["physics2d_target"] = found ? (long)hit.Entity.Id : -1L;
        State["physics2d_point_x"] = found ? (int)MathF.Round(hit.Point.X * 100.0F) : -1;
        State["physics2d_point_y"] = found ? (int)MathF.Round(hit.Point.Y * 100.0F) : -1;
        State["physics2d_normal_y"] = found ? (int)MathF.Round(hit.Normal.Y * 100.0F) : -1;
        State["physics2d_distance"] = found ? (int)MathF.Round(hit.Distance * 100.0F) : -1;
        State["physics2d_force"] = Physics2D.AddForce(Entity, new Vector2(1.0F, 2.0F)) ? 1 : 0;
        State["physics2d_impulse"] =
            Physics2D.AddImpulse(Entity, new Vector2(3.0F, 4.0F)) ? 1 : 0;
        State["physics2d_set_linear"] =
            Physics2D.SetLinearVelocity(Entity, new Vector2(5.0F, 6.0F)) ? 1 : 0;
        var hasLinear = Physics2D.TryGetLinearVelocity(Entity, out var linear);
        State["physics2d_linear_x"] = hasLinear ? (int)MathF.Round(linear.X * 100.0F) : -1;
        State["physics2d_linear_y"] = hasLinear ? (int)MathF.Round(linear.Y * 100.0F) : -1;
        State["physics2d_layer_set"] = Physics2D.SetLayerCollision(0, 1, false) ? 1 : 0;
        State["physics2d_layer_off"] = Physics2D.GetLayerCollision(0, 1) ? 1 : 0;
        State["physics2d_layer_invalid"] = Physics2D.SetLayerCollision(32, 0, true) ? 1 : 0;
        State["physics2d_layer_set_on"] = Physics2D.SetLayerCollision(0, 1, true) ? 1 : 0;
        State["physics2d_layer_on"] = Physics2D.GetLayerCollision(0, 1) ? 1 : 0;
        var vehicle = new Entity(93);
        var vehicleWheels = new[]
        {
            new Vehicle2DWheelSettings(new Entity(94), new Vector2(1.0F, 0.5F), Vector2.Zero,
                new Vector2(0.0F, 1.0F), 4.0F, 0.7F, false, -1.0F, 1.0F, true, 100.0F, true)
        };
        State["physics2d_vehicle_created"] =
            Physics2D.CreateVehicle(vehicle, Entity, vehicleWheels, 2.0F) ? 1 : 0;
        State["physics2d_vehicle_has"] = Physics2D.HasVehicle(vehicle) ? 1 : 0;
        State["physics2d_vehicle_motor"] =
            Physics2D.SetVehicleMotor(vehicle, 3.0F, 150.0F) ? 1 : 0;
        State["physics2d_vehicle_destroyed"] = Physics2D.DestroyVehicle(vehicle) ? 1 : 0;

        var joint = new Entity(90);
        var jointSettings = new Joint2DSettings(Joint2DType.Revolute, new Vector2(1.0F, 2.0F),
            new Vector2(3.0F, 4.0F), new Vector2(0.0F, 1.0F), 2.5F, true, -0.5F, 0.75F,
            true, 3.5F, 150.0F, 2.0F, 0.25F, true);
        State["physics2d_joint_created"] =
            Physics2D.CreateJoint(joint, Entity, new Entity(91), jointSettings) ? 1 : 0;
        State["physics2d_joint_has"] = Physics2D.HasJoint(joint) ? 1 : 0;
        State["physics2d_joint_destroyed"] = Physics2D.DestroyJoint(joint) ? 1 : 0;
        var wheelJoint = new Entity(92);
        var wheelSettings = new Joint2DSettings(Joint2DType.Wheel, Vector2.Zero, Vector2.Zero,
            new Vector2(0.0F, 1.0F), 0.0F, false, 0.0F, 0.0F, true, 2.0F, 100.0F, 1.5F,
            0.5F, false);
        State["physics2d_joint_wheel_created"] =
            Physics2D.CreateJoint(wheelJoint, Entity, new Entity(91), wheelSettings) ? 1 : 0;
        State["physics2d_joint_wheel_destroyed"] =
            Physics2D.DestroyJoint(wheelJoint) ? 1 : 0;

        State["physics2d_contact_count"] = Physics2D.ContactCount;
        var hasContact = Physics2D.TryGetContact(0, out var contact);
        State["physics2d_contact"] = hasContact ? 1 : 0;
        State["physics2d_contact_first"] = hasContact ? (long)contact.First.Id : -1L;
        State["physics2d_contact_second"] = hasContact ? (long)contact.Second.Id : -1L;
        State["physics2d_contact_point_x"] = hasContact
            ? (int)MathF.Round(contact.Point.X * 100.0F) : -1;
        State["physics2d_contact_normal_y"] = hasContact
            ? (int)MathF.Round(contact.Normal.Y * 100.0F) : -1;
        State["physics2d_contact_penetration"] = hasContact
            ? (int)MathF.Round(contact.Penetration * 1000.0F) : -1;
        State["physics2d_contact_impulse"] = hasContact
            ? (int)MathF.Round(contact.NormalImpulse * 1000.0F) : -1;
        State["physics2d_contact_sensor"] = hasContact && contact.Sensor ? 1 : 0;
        State["physics2d_event_count"] = Physics2D.ContactEventCount;
        var hasEvent = Physics2D.TryGetContactEvent(0, out var contactEvent);
        State["physics2d_event"] = hasEvent ? 1 : 0;
        State["physics2d_event_phase"] = hasEvent ? (int)contactEvent.Phase : -1;
        State["physics2d_event_first"] = hasEvent ? (long)contactEvent.Contact.First.Id : -1L;
        State["physics2d_event_impulse"] = hasEvent
            ? (int)MathF.Round(contactEvent.Contact.NormalImpulse * 1000.0F) : -1;
        var characterSettings = new Character2DSettings(0.5F, 1.2F, 45.0F, 1U, false);
        var hasCharacter = Character2D.Move(Entity, new Vector2(1.0F, 2.0F), 0.5F,
            characterSettings, out var characterState);
        State["physics2d_character"] = hasCharacter ? 1 : 0;
        State["physics2d_character_x"] = hasCharacter
            ? (int)MathF.Round(characterState.Position.X * 100.0F) : -1;
        State["physics2d_character_y"] = hasCharacter
            ? (int)MathF.Round(characterState.Position.Y * 100.0F) : -1;
        State["physics2d_character_velocity_y"] = hasCharacter
            ? (int)MathF.Round(characterState.Velocity.Y * 100.0F) : -1;
        State["physics2d_character_ground_velocity_x"] = hasCharacter
            ? (int)MathF.Round(characterState.GroundVelocity.X * 100.0F) : -1;
        State["physics2d_character_grounded"] = hasCharacter && characterState.Grounded ? 1 : 0;
        State["physics2d_character_steep"] = hasCharacter && characterState.SteepGround ? 1 : 0;
        State["physics2d_character_teleport"] =
            Character2D.Teleport(Entity, new Vector2(-1.0F, 2.0F)) ? 1 : 0;
    }

    public override void OnTriggerEnter2D(Contact2D contact)
    {
        State["physics2d_trigger_enter"] = contact.Sensor ? 1 : 0;
    }

    public override void OnTriggerStay2D(Contact2D contact)
    {
        State["physics2d_trigger_stay"] = contact.Sensor ? 1 : 0;
    }

    public override void OnTriggerExit2D(Contact2D contact)
    {
        State["physics2d_trigger_exit"] = contact.Sensor ? 1 : 0;
    }

    public override void OnCollisionEnter2D(Contact2D contact)
    {
        State["physics2d_collision_enter"] = contact.Sensor ? 0 : 1;
    }

    public override void OnCollisionStay2D(Contact2D contact)
    {
        State["physics2d_collision_stay"] = contact.Sensor ? 0 : 1;
    }

    public override void OnCollisionExit2D(Contact2D contact)
    {
        State["physics2d_collision_exit"] = contact.Sensor ? 0 : 1;
    }
}

public sealed class VfxDriverScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        State["vfx_added"] = Vfx.Add(Entity) ? 1 : 0;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["vfx_has"] = Vfx.Has(Entity) ? 1 : 0;
        var settings = new VfxEmitterSettings
        {
            EffectName = "managed",
            AssetPath = "managed.vfxb",
            EmissionRate = 18.0F,
            Lifetime = 2.0F,
            StartSpeed = 3.0F,
            Gravity = new Vector3(0.0F, -2.0F, 0.0F),
            Size = 0.25F,
            Duration = 4.0F,
            ColorStart = new Vector4(1.0F, 0.5F, 0.0F, 1.0F),
            ColorEnd = new Vector4(0.0F, 0.25F, 1.0F, 0.0F),
            SizeStart = 0.5F,
            SizeEnd = 2.0F,
            AlphaStart = 1.0F,
            AlphaEnd = 0.0F,
            EmissionStart = 0.1F,
            EmissionEnd = 1.0F,
            MaxParticles = 64,
            Seed = 5,
            SortingLayer = 2,
            SortingOrder = -3,
            RendererPriority = 4,
            Looping = false,
            Playing = false,
            PlayOnAwake = false,
            PlayRate = 0.5F,
            SoftParticles = false,
            SoftDistance = 0.35F,
            GpuUseEffectDesc = true
        };
        State["vfx_set"] = Vfx.Set(Entity, settings) ? 1 : 0;
        if (Vfx.TryGet(Entity, out var read))
        {
            State["vfx_name"] = read.EffectName == "managed" ? 1 : 0;
            State["vfx_size_end"] = (int)MathF.Round(read.SizeEnd * 100.0F);
            State["vfx_soft_distance"] = (int)MathF.Round(read.SoftDistance * 100.0F);
            State["vfx_sorting_order"] = read.SortingOrder;
        }
        State["vfx_play"] = Vfx.Play(Entity) ? 1 : 0;
        State["vfx_pause"] = Vfx.Pause(Entity) ? 1 : 0;
        State["vfx_restart"] = Vfx.Restart(Entity) ? 1 : 0;
        State["vfx_step"] = Vfx.Step(Entity) ? 1 : 0;
        State["vfx_rate"] = Vfx.SetPlayRate(Entity, 0.75F) ? 1 : 0;
    }
}

public sealed class VideoDriverScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        State["video_added"] = Video.Add(Entity) ? 1 : 0;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["video_has"] = Video.Has(Entity) ? 1 : 0;
        var settings = new VideoPlayerSettings
        {
            AssetPath = "video/managed.webm",
            SubtitlePath = "video/managed.vtt",
            PlayOnAwake = false,
            Paused = true,
            Loop = true,
            Muted = true,
            MuteEmbeddedAudio = true,
            Volume = 0.5F,
            PlaybackSpeed = 1.25F,
            RenderMode = VideoRenderMode.Fullscreen,
            AspectMode = VideoAspectMode.Cover,
            SurfaceSize = new Vector2(16.0F, 9.0F),
            DoubleSided = true,
            ReceiveScenePostProcess = false,
            SubtitlesEnabled = false,
            SortingLayer = 2,
            SortingOrder = -3,
            RendererPriority = 4
        };
        State["video_set"] = Video.Set(Entity, settings) ? 1 : 0;
        if (Video.TryGet(Entity, out var read))
        {
            State["video_path"] = read.AssetPath == "video/managed.webm" ? 1 : 0;
            State["video_subtitle"] = read.SubtitlePath == "video/managed.vtt" ? 1 : 0;
            State["video_speed"] = (int)MathF.Round(read.PlaybackSpeed * 100.0F);
            State["video_sorting_order"] = read.SortingOrder;
        }
        State["video_time"] = (int)MathF.Round((float)Video.Time(Entity) * 10.0F);
        State["video_duration"] = (int)MathF.Round((float)Video.Duration(Entity) * 10.0F);
        State["video_status"] =
            Video.TryGetStatus(Entity, out var status) && status.Playing && !status.Paused ? 1 : 0;
        State["video_play"] = Video.Play(Entity) ? 1 : 0;
        State["video_pause"] = Video.Pause(Entity) ? 1 : 0;
        State["video_seek"] = Video.Seek(Entity, 2.5F) ? 1 : 0;
        State["video_restart"] = Video.Restart(Entity) ? 1 : 0;
        int phase = State.ContainsKey("video_phase") ? (int)State["video_phase"] : 0;
        State["video_phase"] = phase + 1;
        if (phase >= 2)
        {
            State["video_remove"] = Video.Remove(Entity) ? 1 : 0;
        }
    }
}

public sealed class BehaviorTreeProbeScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        State["bt_set"] = BehaviorTree.SetString(Entity, "probe", "ok") ? 1 : 0;
        State["bt_get"] =
            BehaviorTree.TryGetString(Entity, "probe", out var text) && text == "ok" ? 1 : 0;
        State["bt_status"] = (int)BehaviorTree.GetStatus(Entity);
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["bt_enabled"] = BehaviorTree.IsEnabled(Entity) ? 1 : 0;
        State["bt_disable"] = BehaviorTree.SetEnabled(Entity, false) ? 1 : 0;
        State["bt_enabled_after"] = BehaviorTree.IsEnabled(Entity) ? 1 : 0;
    }
}

public sealed class NavProbeScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        var sampled = Vector3.Zero;
        var found = Nav.SamplePosition(new Vector3(1.0F, 2.0F, 3.0F), 5.0F, out sampled);
        State["nav_sample"] = found ? 1 : 0;
        State["nav_sample_x"] = (int)MathF.Round(sampled.X * 100.0F);
        State["nav_pending"] = Nav.IsPathPending(Entity) ? 1 : 0;
        State["nav_warp"] = Nav.Warp(Entity, new Vector3(4.0F, 5.0F, 6.0F)) ? 1 : 0;
    }
}

public sealed class CustomNodeScript : ScriptBehaviour
{
    public override BehaviorTreeStatus OnBehaviorTreeNode(string nodeName)
    {
        State["bt_node"] = nodeName;
        return nodeName == "CustomNode" ? BehaviorTreeStatus.Success : BehaviorTreeStatus.Failure;
    }
}

public sealed class EntityCreateProbeScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        var created = Entities.Create("Created", default, new Vector3(1.0F, 2.0F, 3.0F),
            Quaternion.Identity, new Vector3(2.0F, 3.0F, 4.0F));
        State["created_id"] = (long)created.Id;
        State["created_valid"] = created.IsValid ? 1 : 0;
        State["created_exists"] = created.Exists() ? 1 : 0;

        var addTarget = Entities.Create("AddTarget", default, Vector3.Zero, Quaternion.Identity);
        State["add_result"] = addTarget.Add(new Layer { Value = 7 }) ? 1 : 0;
        State["add_exists"] = addTarget.Exists() ? 1 : 0;
        State["bridge_add"] = addTarget.Add(new Collider2D()) ? 1 : 0;

        var removeTarget = Entities.Create("RemoveTarget", default, Vector3.Zero,
            Quaternion.Identity);
        State["remove_result"] = removeTarget.Remove<LocalTransform>() ? 1 : 0;
        State["bridge_remove"] = removeTarget.Remove<Collider2D>() ? 1 : 0;
    }
}

public sealed class EntityQueryProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        if (State.ContainsKey("query_done"))
        {
            return;
        }

        var transforms = new Entity[1];
        State["query_transform_count"] = Entities.Count<LocalTransform>();
        State["query_transform_total"] = Entities.FindAll<LocalTransform>(transforms);
        State["query_transform_first"] = (int)transforms[0].Id;
        State["query_transform_valid"] = transforms[0].Exists() ? 1 : 0;
        State["query_transform_zero_total"] =
            Entities.FindAll<LocalTransform>(Array.Empty<Entity>());

        var layers = new Entity[1];
        State["query_layer_count"] = Entities.Count<Layer>();
        State["query_layer_total"] = Entities.FindAll<Layer>(layers);
        State["query_layer_valid"] = layers[0].Exists() ? 1 : 0;

        var colliders = new Entity[1];
        State["query_collider_count"] = Entities.Count<Collider2D>();
        State["query_collider_total"] = Entities.FindAll<Collider2D>(colliders);
        State["query_collider_valid"] = colliders[0].Exists() ? 1 : 0;

        State["query_name_found"] =
            Entities.TryFindByName("QueryAlpha", out var alpha) && alpha.Exists() ? 1 : 0;
        State["query_name_missing"] =
            Entities.TryFindByName("QueryMissing", out _) ? 1 : 0;
        State["query_done"] = 1;
    }
}

public sealed class EntityHierarchyProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        if (!State.ContainsKey("hierarchy_phase"))
        {
            var foundAlpha = Entities.TryFindByName("ParentA", out var alpha);
            var foundChildA = Entities.TryFindByName("ChildA", out var childA);
            var foundChildB = Entities.TryFindByName("ChildB", out var childB);
            State["hierarchy_find_mask"] =
                (foundAlpha ? 1 : 0) | (foundChildA ? 2 : 0) | (foundChildB ? 4 : 0);
            if (!foundAlpha || !foundChildA || !foundChildB)
            {
                State["hierarchy_failed"] = 1;
                State["hierarchy_phase"] = 1;
                return;
            }

            State["alpha_id"] = (long)alpha.Id;
            State["child_a_id"] = (long)childA.Id;
            State["child_b_id"] = (long)childB.Id;
            State["parent_root"] = alpha.Parent.IsValid ? 1 : 0;
            State["parent_set_a"] = childA.SetParent(alpha, true) ? 1 : 0;
            State["parent_set_b"] = childB.SetParent(alpha, false) ? 1 : 0;
            State["parent_self"] = alpha.SetParent(alpha) ? 1 : 0;
            State["name_read"] = alpha.Name == "ParentA" ? 1 : 0;
            alpha.Name = "RenamedA";
            State["name_write"] = alpha.Name == "RenamedA" ? 1 : 0;
            State["hierarchy_phase"] = 1;
            return;
        }

        if (State.ContainsKey("hierarchy_done"))
        {
            return;
        }

        var alphaAfter = new Entity((ulong)(long)State["alpha_id"]);
        var childAAfter = new Entity((ulong)(long)State["child_a_id"]);
        State["parent_of_a"] = childAAfter.Parent.Id == alphaAfter.Id ? 1 : 0;
        var childBAfter = new Entity((ulong)(long)State["child_b_id"]);
        State["parent_of_b"] = childBAfter.Parent.Id == alphaAfter.Id ? 1 : 0;

        var children = new Entity[1];
        State["children_total"] = alphaAfter.GetChildren(children);
        State["children_valid"] = children[0].Exists() ? 1 : 0;
        State["parent_cycle"] = alphaAfter.SetParent(childAAfter) ? 1 : 0;
        State["parent_root_after"] = alphaAfter.Parent.IsValid ? 1 : 0;
        State["hierarchy_done"] = 1;
    }
}
