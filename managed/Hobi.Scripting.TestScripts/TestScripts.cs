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
        State["rigidbody2d_continuous"] = body2d.Continuous;
        body2d.MotionType = MotionType.Kinematic;
        body2d.Mass = 4.5F;
        body2d.GravityScale = 0.5F;
        body2d.FixedRotation = 1;
        body2d.Enabled = 0;
        body2d.Continuous = 0;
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

public sealed class PlanarDriverScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var light = Entity.Get<PlanarLight>();
        var lightFound = Entity.TryGet<PlanarLight>(out var lightTry);
        State["planar_light"] =
            Entity.Has<PlanarLight>() && lightFound && lightTry.ShapePointCount > 0 ? 1 : 0;
        State["planar_light_shape"] = (int)light.Shape;
        State["planar_light_color_x"] = (int)MathF.Round(light.Color.X * 100.0F);
        State["planar_light_intensity"] = (int)MathF.Round(light.Intensity * 100.0F);
        State["planar_light_path_count"] = light.ShapePointCount;
        State["planar_light_path1_x"] = (int)MathF.Round(light.GetShapePathPoint(1).X * 100.0F);
        State["planar_light_layer_count"] = light.TargetSortingLayerCount;
        State["planar_light_layer0"] = light.GetTargetSortingLayer(0);
        State["planar_light_cookie"] = light.Cookie.ToString();
        State["planar_light_normal"] = (int)light.UseNormalMap;
        State["planar_light_shadows"] = (int)light.ShadowsEnabled;
        State["planar_light_volumetric"] = (int)light.VolumetricShadows;
        State["planar_light_mask"] = (int)light.LightLayerMask;
        State["planar_light_enabled"] = (int)light.Enabled;

        light.Shape = PlanarLightShape.Sprite;
        light.Color = new Vector4(0.25F, 0.5F, 0.75F, 1.0F);
        light.Intensity = 2.5F;
        light.FalloffIntensity = 0.25F;
        light.FalloffDistance = 0.75F;
        light.PointInnerRadius = 0.5F;
        light.PointOuterRadius = 3.0F;
        light.PointInnerAngle = 15.0F;
        light.PointOuterAngle = 120.0F;
        light.ShapePointCount = 3;
        light.SetShapePathPoint(0, new Vector2(-1.0F, -1.0F));
        light.SetShapePathPoint(1, new Vector2(2.0F, -1.0F));
        light.SetShapePathPoint(2, new Vector2(2.0F, 3.0F));
        light.Cookie = Guid128.FromHex("ffeeddccbbaa99887766554433221100");
        light.BlendStyle = 2;
        light.LightOrder = -4;
        light.OverlapOperation = PlanarLightOverlapOperation.AlphaBlend;
        light.UseNormalMap = 1;
        light.NormalMapDistance = 4.5F;
        light.ShadowsEnabled = 0;
        light.ShadowIntensity = 0.5F;
        light.ShadowSoftness = 0.25F;
        light.ShadowSoftnessFalloff = 0.75F;
        light.VolumetricEnabled = 1;
        light.VolumeIntensity = 2.0F;
        light.VolumetricShadows = 1;
        light.ShadowVolumeIntensity = 0.5F;
        light.TargetSortingLayerCount = 2;
        light.SetTargetSortingLayer(0, 9);
        light.SetTargetSortingLayer(1, 11);
        light.LightLayerMask = 0x1234;
        light.Enabled = 0;
        State["planar_light_set"] = Entity.Set(light) ? 1 : 0;

        var caster = Entity.Get<PlanarShadowCaster>();
        State["planar_caster"] = Entity.Has<PlanarShadowCaster>() ? 1 : 0;
        State["planar_caster_path_count"] = caster.ShapePointCount;
        State["planar_caster_layer0"] = caster.GetTargetSortingLayer(0);
        caster.Sprite = Guid128.FromHex("00112233445566778899aabbccddeeff");
        caster.ShapePointCount = 2;
        caster.SetShapePathPoint(0, new Vector2(0.0F, 0.0F));
        caster.SetShapePathPoint(1, new Vector2(1.0F, 2.0F));
        caster.AlphaCutoff = 0.2F;
        caster.CastsShadows = 0;
        caster.SelfShadows = 1;
        caster.TargetSortingLayerCount = 1;
        caster.SetTargetSortingLayer(0, 5);
        caster.LightLayerMask = 0x00ff;
        caster.Enabled = 1;
        State["planar_caster_set"] = Entity.Set(caster) ? 1 : 0;

        var settings = Entity.Get<PlanarLightSettings>();
        State["planar_settings"] = Entity.Has<PlanarLightSettings>() ? 1 : 0;
        State["planar_settings_style0_blend"] = (int)settings.Style0BlendMode;
        settings.Style0Enabled = 0;
        settings.Style0BlendMode = PlanarLightBlendMode.Multiply;
        settings.Style0MaskChannel = PlanarLightMaskChannel.G;
        settings.Style2Enabled = 0;
        settings.Style2BlendMode = PlanarLightBlendMode.Subtractive;
        settings.Style2MaskChannel = PlanarLightMaskChannel.OneMinusA;
        State["planar_settings_set"] = Entity.Set(settings) ? 1 : 0;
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
public sealed class TimeControlScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        Time.TimeScale = 2.0F;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["dt_ms"] = (int)MathF.Round(Time.DeltaTime * 1000.0F);
        State["unscaled_ms"] = (int)MathF.Round(Time.UnscaledDeltaTime * 1000.0F);
        State["elapsed_ms"] = (int)MathF.Round((float)(Time.Elapsed * 1000.0));
        State["frame"] = (long)Time.Frame;
        State["scale_x100"] = (int)MathF.Round(Time.TimeScale * 100.0F);
        State["paused"] = Time.Paused ? 1 : 0;
        if (Time.Frame == 2)
        {
            Time.Paused = true;
        }
        else if (Time.Frame == 4)
        {
            Time.Paused = false;
            Time.TimeScale = 0.5F;
        }
        else if (Time.Frame == 5)
        {
            Time.TimeScale = 200.0F;
        }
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
public sealed class InputProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var hasMove = Input.TryGetAction("Move", out var move);
        State["action_found"] = hasMove ? 1 : 0;
        State["action_available"] = move.Available ? 1 : 0;
        State["action_pressed"] = move.Pressed ? 1 : 0;
        State["action_held"] = move.Held ? 1 : 0;
        State["action_released"] = move.Released ? 1 : 0;
        State["action_value_x100"] = (int)MathF.Round(move.Value * 100.0F);
        State["action_axis_x100"] = (int)MathF.Round(move.Axis.X * 100.0F);
        State["action_axis_y100"] = (int)MathF.Round(move.Axis.Y * 100.0F);
        State["unknown_action"] = Input.TryGetAction("Missing", out _) ? 1 : 0;
        State["axis_x100"] = (int)MathF.Round(Input.GetAxis("Move") * 100.0F);
        State["axis2d_x100"] = (int)MathF.Round(Input.GetAxis2D("Move").X * 100.0F);
        State["button"] = Input.GetButton("Move") ? 1 : 0;
        State["button_down"] = Input.GetButtonDown("Move") ? 1 : 0;
        State["button_up"] = Input.GetButtonUp("Move") ? 1 : 0;
        State["mouse_x"] = (int)MathF.Round(Input.MousePosition.X);
        State["mouse_y"] = (int)MathF.Round(Input.MousePosition.Y);
        State["mouse_dx"] = (int)MathF.Round(Input.MouseDelta.X);
        State["mouse_dy"] = (int)MathF.Round(Input.MouseDelta.Y);
        State["mouse_wheel_x100"] = (int)MathF.Round(Input.MouseWheel * 100.0F);
        State["mouse_left"] = Input.GetMouseButton(MouseButton.Left) ? 1 : 0;
        State["mouse_left_down"] = Input.GetMouseButtonDown(MouseButton.Left) ? 1 : 0;
        State["key_space"] = Input.GetKey(KeyCode.Space) ? 1 : 0;
        State["key_space_down"] = Input.GetKeyDown(KeyCode.Space) ? 1 : 0;
        State["pad_axis_x100"] = (int)MathF.Round(Input.GetGamepadAxis(GamepadAxis.LeftX) * 100.0F);
        State["pad_south"] = Input.GetGamepadButton(GamepadButton.South) ? 1 : 0;
        State["pad_south_down"] = Input.GetGamepadButtonDown(GamepadButton.South) ? 1 : 0;
        State["ui_pointer"] = Input.UiCapturesPointer ? 1 : 0;
        State["ui_keyboard"] = Input.UiCapturesKeyboard ? 1 : 0;
        State["ui_text"] = Input.UiCapturesText ? 1 : 0;
        State["focused"] = Input.Focused ? 1 : 0;
        State["pointer_over"] = Input.PointerOverUi ? 1 : 0;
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
public sealed class SceneControlScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["current_path"] = Scene.CurrentPath == "levels/next.hbnscene" ? 1 : 0;
        State["loaded"] = Scene.IsLoaded ? 1 : 0;
        State["loading"] = Scene.IsLoading ? 1 : 0;
        State["last_error_empty"] = string.IsNullOrEmpty(Scene.LastError) ? 1 : 0;
        State["load"] = Scene.Load("levels/next.hbnscene") ? 1 : 0;
        State["reload"] = Scene.Reload() ? 1 : 0;
        State["unload"] = Scene.Unload() ? 1 : 0;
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
public sealed class AssetVariantProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        const string guid = "00112233445566778899aabbccddeeff";
        State["variant_set"] = Assets.SetVariant(guid, "low") ? 1 : 0;
        State["variant_group"] = Assets.SetGroupVariant("quality", "high") ? 1 : 0;
        State["variant_active"] = Assets.ActiveVariant(guid) == "low" ? 1 : 0;
        State["variant_status"] = Assets.TryGetVariantStatus(guid, out var status) ? 1 : 0;
        State["variant_state"] = (int)status.State;
        State["variant_status_variant"] = status.Variant == "low" ? 1 : 0;
        State["variant_status_error"] = status.Error == "ready" ? 1 : 0;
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
public sealed class UiRebindProbeScript : ScriptBehaviour
{
    private int _clicks;
    private bool _rebound;

    public override void OnCreate()
    {
        var document = Ui.FindDocument("first.rml");
        State["sub"] = document.OnClick("apply", () => _clicks++) ? 1 : 0;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        if (!_rebound)
        {
            State["rebind"] = Ui.RebindAll() ? 1 : 0;
            _rebound = true;
        }
        State["clicks"] = _clicks;
    }
}

public sealed class UiEventProbeScript : ScriptBehaviour
{
    private int _clicks;
    private int _delegatedClicks;
    private int _valueChanges;
    private string _lastValue = string.Empty;

    public override void OnCreate()
    {
        var document = Ui.FindDocument("first.rml");
        State["click_sub"] = document.OnClick("apply", () => _clicks++) ? 1 : 0;
        State["delegated_sub"] = document.OnClickDelegated("container",
            _ => _delegatedClicks++) ? 1 : 0;
        State["change_sub"] = document.OnValueChanged("field", value =>
        {
            _valueChanges++;
            _lastValue = value;
        }) ? 1 : 0;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["clicks"] = _clicks;
        State["delegated_clicks"] = _delegatedClicks;
        State["value_changes"] = _valueChanges;
        State["value_ok"] = _lastValue == "42" ? 1 : 0;
    }
}

public sealed class AnimationEventProbeScript : ScriptBehaviour
{
    public override void OnAnimationEvent(AnimationEvent animationEvent)
    {
        var count = State.TryGetValue("event_count", out var value) ? (int)value : 0;
        State["event_count"] = count + 1;
        State["event_kind"] = (int)animationEvent.Kind;
        State["event_hash_ok"] =
            animationEvent.NameHash == Animator.HashName("Footstep") ? 1 : 0;
        State["event_entity_ok"] = animationEvent.Entity.Id == Entity.Id ? 1 : 0;
        State["event_normalized"] =
            (int)MathF.Round(animationEvent.NormalizedTime * 100.0F);
        State["event_time"] = (int)MathF.Round(animationEvent.Time * 100.0F);
    }
}

public sealed class AnimatorProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["has"] = Animator.Has(Entity) ? 1 : 0;
        State["count"] = Animator.GetClipCount(Entity);
        State["play"] = Animator.Play(Entity, 1, 0.25F) ? 1 : 0;
        State["clip"] = Animator.TryGetState(Entity, out var state) ? state.ClipIndex : -1;
        State["playing"] = state.Playing ? 1 : 0;
        State["layers"] = state.LayerCount;
        State["time"] = Animator.SetTime(Entity, 0.5F) ? 1 : 0;
        State["speed"] = Animator.SetSpeed(Entity, 2.0F) ? 1 : 0;
        State["root"] = Animator.SetApplyRootMotion(Entity, true) ? 1 : 0;
        State["pause"] = Animator.Pause(Entity) ? 1 : 0;
        State["resume"] = Animator.Resume(Entity) ? 1 : 0;
        State["layer_speed"] = Animator.SetLayerSpeed(Entity, 1, 3.0F) ? 1 : 0;
        State["layer_weight"] = Animator.SetLayerWeight(Entity, 1, 0.5F) ? 1 : 0;
        State["layer_clip"] = Animator.SetLayerClip(Entity, 1, 0) ? 1 : 0;
        State["layer_read"] = Animator.TryGetLayer(Entity, 1, out var layerState) ? 1 : 0;
        State["layer_read_speed"] = (int)MathF.Round(layerState.Speed * 100.0F);
        State["layer_read_weight"] = (int)MathF.Round(layerState.Weight * 100.0F);
        State["layer_read_clip"] = layerState.ClipIndex;
        State["clip0"] = Animator.TryGetClip(Entity, 0, out var clip) ? 1 : 0;
        State["clip_index"] = Animator.TryGetClipIndex(Entity, clip, out var index) ? index : -1;
        State["stop"] = Animator.Stop(Entity) ? 1 : 0;
    }
}

public sealed class UiDocumentProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        var document = Ui.FindDocument("first.rml");
        State["valid"] = document.IsValid ? 1 : 0;
        State["count"] = Ui.DocumentCount;
        State["at0"] = Ui.GetDocument(0).Handle == document.Handle ? 1 : 0;
        State["exists"] = document.Exists("status") ? 1 : 0;
        State["text_ok"] = document.GetText("status") == "first" ? 1 : 0;
        State["set_text"] = document.SetText("status", "document") ? 1 : 0;
        State["visible"] = document.IsVisible ? 1 : 0;
        State["set_visible"] = document.SetVisible(false) ? 1 : 0;
        State["value_ok"] = document.SetValue("field", "42") &&
                             document.GetValue("field") == "42" ? 1 : 0;
        State["style"] = document.SetStyle("status", "width", "300px") ? 1 : 0;
        var created = Ui.LoadDocumentFromMemory(
            "<rml><head/><body><div id=\"created\">created</div></body></rml>",
            "script.rml", true);
        State["loaded"] = created.IsValid ? 1 : 0;
        State["loaded_exists"] = created.Exists("created") ? 1 : 0;
        Ui.UnloadDocument(created);
        State["unloaded"] = created.IsValid ? 0 : 1;
        State["captures_pointer"] = Ui.CapturesPointer ? 1 : 0;
        State["pointer_over_ui"] = Ui.PointerOverUi ? 1 : 0;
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
        var allHits = new RaycastHit2D[4];
        var allCount = Physics2D.RaycastAll(new Vector2(1.0F, 2.0F), new Vector2(0.0F, -1.0F),
            allHits, 10.0F, 4U, Entity);
        State["physics2d_ray_all"] = allCount;
        State["physics2d_ray_all_first"] = allCount > 0 ? (long)allHits[0].Entity.Id : -1L;
        State["physics2d_ray_all_second"] = allCount > 1 ? (long)allHits[1].Entity.Id : -1L;
        var overlaps = new Entity[4];
        var overlapCount = Physics2D.OverlapCircle(new Vector2(1.0F, 2.0F), 2.5F, overlaps,
            4U, Entity);
        State["physics2d_overlap"] = overlapCount;
        State["physics2d_overlap_first"] = overlapCount > 0 ? (long)overlaps[0].Id : -1L;
        State["physics2d_overlap_second"] = overlapCount > 1 ? (long)overlaps[1].Id : -1L;
        State["physics2d_force"] = Physics2D.AddForce(Entity, new Vector2(1.0F, 2.0F)) ? 1 : 0;
        State["physics2d_impulse"] =
            Physics2D.AddImpulse(Entity, new Vector2(3.0F, 4.0F)) ? 1 : 0;
        State["physics2d_force_at"] = Physics2D.AddForceAtPosition(Entity,
            new Vector2(10.0F, 20.0F), new Vector2(0.5F, 1.5F)) ? 1 : 0;
        State["physics2d_impulse_at"] = Physics2D.AddImpulseAtPosition(Entity,
            new Vector2(30.0F, 40.0F), new Vector2(2.5F, 3.5F)) ? 1 : 0;
        State["physics2d_set_linear"] =
            Physics2D.SetLinearVelocity(Entity, new Vector2(5.0F, 6.0F)) ? 1 : 0;
        var hasLinear = Physics2D.TryGetLinearVelocity(Entity, out var linear);
        State["physics2d_linear_x"] = hasLinear ? (int)MathF.Round(linear.X * 100.0F) : -1;
        State["physics2d_linear_y"] = hasLinear ? (int)MathF.Round(linear.Y * 100.0F) : -1;
        State["physics2d_torque"] = Physics2D.AddTorque(Entity, 7.5F) ? 1 : 0;
        State["physics2d_angular_impulse"] =
            Physics2D.AddAngularImpulse(Entity, 8.5F) ? 1 : 0;
        State["physics2d_set_angular"] =
            Physics2D.SetAngularVelocity(Entity, 9.5F) ? 1 : 0;
        var hasAngular = Physics2D.TryGetAngularVelocity(Entity, out var angular);
        State["physics2d_angular"] =
            hasAngular ? (int)MathF.Round(angular * 100.0F) : -1;
        State["physics2d_continuous_set_off"] =
            Physics2D.SetContinuousCollision(false) ? 1 : 0;
        State["physics2d_continuous_off"] = Physics2D.ContinuousCollision ? 1 : 0;
        State["physics2d_continuous_set_on"] =
            Physics2D.SetContinuousCollision(true) ? 1 : 0;
        State["physics2d_continuous_on"] = Physics2D.ContinuousCollision ? 1 : 0;
        State["physics2d_gravity_set"] =
            Physics2D.SetGravity(new Vector2(0.0F, -5.0F)) ? 1 : 0;
        State["physics2d_gravity_restore"] =
            Physics2D.SetGravity(new Vector2(0.0F, -9.81F)) ? 1 : 0;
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
        State["physics2d_joint_motor"] =
            Physics2D.SetJointMotor(joint, true, 4.5F, 250.0F) ? 1 : 0;
        State["physics2d_joint_limits"] =
            Physics2D.SetJointLimits(joint, true, -1.25F, 2.5F) ? 1 : 0;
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

public struct UnregisteredProbeComponent
{
    public int Value;
}

public sealed class EntityCreateProbeScript : ScriptBehaviour
{
    public override void OnCreate()
    {
        var invalid = default(Entity);
        State["invalid_exists"] = invalid.Exists() ? 1 : 0;
        State["invalid_name"] = string.IsNullOrEmpty(invalid.Name) ? 1 : 0;
        invalid.Name = "Ignored";
        State["invalid_name_write"] = string.IsNullOrEmpty(invalid.Name) ? 1 : 0;
        State["invalid_parent"] = invalid.Parent.IsValid ? 1 : 0;
        State["invalid_parent_set"] = invalid.SetParent(default) ? 1 : 0;
        State["invalid_children"] = invalid.GetChildren(Array.Empty<Entity>());
        State["invalid_transform_get"] =
            invalid.TryGetTransform(out _, out _, out _) ? 1 : 0;
        State["invalid_transform_set"] =
            invalid.SetTransform(Vector3.Zero, Quaternion.Identity, Vector3.One) ? 1 : 0;
        State["invalid_get"] = invalid.Get<Layer>().Value == 0 ? 1 : 0;
        State["invalid_try_get"] = invalid.TryGet<Layer>(out _) ? 1 : 0;
        State["invalid_set"] = invalid.Set(new Layer { Value = 1 }) ? 1 : 0;
        State["invalid_add"] = invalid.Add(new Layer { Value = 1 }) ? 1 : 0;
        State["invalid_remove"] = invalid.Remove<Layer>() ? 1 : 0;
        State["invalid_has"] = invalid.Has<Layer>() ? 1 : 0;
        State["invalid_destroy"] = invalid.Destroy() ? 1 : 0;
        State["invalid_script_attach"] =
            Scripts.Attach(invalid, "CounterScript") ? 1 : 0;
        State["invalid_script_detach"] = Scripts.Detach(invalid) ? 1 : 0;
        State["invalid_script_has"] = Scripts.Has(invalid) ? 1 : 0;
        State["invalid_find"] = Entities.Find(0).IsValid ? 1 : 0;
        State["invalid_find_unknown"] = Entities.Find(ulong.MaxValue).IsValid ? 1 : 0;

        var created = Entities.Create("Created", default, new Vector3(1.0F, 2.0F, 3.0F),
            Quaternion.Identity, new Vector3(2.0F, 3.0F, 4.0F));
        State["created_id"] = (long)created.Id;
        State["created_valid"] = created.IsValid ? 1 : 0;
        State["created_exists"] = created.Exists() ? 1 : 0;
        State["created_find_before"] = Entities.Find(created.Id).IsValid ? 1 : 0;

        try
        {
            _ = Entities.Count<UnregisteredProbeComponent>();
            State["registry_unknown_count"] = 0;
        }
        catch (NotSupportedException)
        {
            State["registry_unknown_count"] = 1;
        }

        try
        {
            _ = created.Has<UnregisteredProbeComponent>();
            State["registry_unknown_has"] = 0;
        }
        catch (NotSupportedException)
        {
            State["registry_unknown_has"] = 1;
        }

        var addTarget = Entities.Create("AddTarget", default, Vector3.Zero, Quaternion.Identity);
        State["add_result"] = addTarget.Add(new Layer { Value = 7 }) ? 1 : 0;
        State["add_exists"] = addTarget.Exists() ? 1 : 0;
        State["bridge_add"] = addTarget.Add(new Collider2D()) ? 1 : 0;

        var removeTarget = Entities.Create("RemoveTarget", default, Vector3.Zero,
            Quaternion.Identity);
        State["remove_result"] = removeTarget.Remove<LocalTransform>() ? 1 : 0;
        State["bridge_remove"] = removeTarget.Remove<Collider2D>() ? 1 : 0;
    }

    public override void OnUpdate(float deltaSeconds)
    {
        if (State.ContainsKey("created_find_after"))
        {
            return;
        }

        var created = new Entity((ulong)(long)State["created_id"]);
        var found = Entities.Find(created.Id);
        State["created_find_after"] = found.IsValid && found.Id == created.Id ? 1 : 0;
        State["created_find_after_name"] = found.Name == "Created" ? 1 : 0;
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

public sealed class ScriptsProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        var phase = State.TryGetValue("scripts_phase", out var raw) ? Convert.ToInt32(raw) : 0;
        if (phase == 0)
        {
            if (!Entities.TryFindByName("ScriptTarget", out var target))
            {
                State["scripts_failed"] = 1;
                State["scripts_phase"] = 1;
                return;
            }

            State["scripts_target"] = (long)target.Id;
            State["scripts_attach"] =
                Scripts.Attach(target, "Hobi.Scripting.TestScripts.CounterScript") ? 1 : 0;
            State["scripts_has_before"] = Scripts.Has(target) ? 1 : 0;
            State["scripts_phase"] = 1;
            return;
        }

        var targetEntity = new Entity((ulong)(long)State["scripts_target"]);
        if (phase == 1)
        {
            State["scripts_has_after_attach"] = Scripts.Has(targetEntity) ? 1 : 0;
            State["scripts_has_before_detach"] = Scripts.Has(targetEntity) ? 1 : 0;
            State["scripts_detach"] = Scripts.Detach(targetEntity) ? 1 : 0;
            State["scripts_phase"] = 2;
            return;
        }

        State["scripts_has_after_detach"] = Scripts.Has(targetEntity) ? 1 : 0;
        State["scripts_done"] = 1;
        State["scripts_phase"] = 3;
    }
}

public sealed class PrefabProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        if (!State.ContainsKey("prefab_phase"))
        {
            State["prefab_exists"] = Prefab.Exists("test/prefab") ? 1 : 0;
            State["prefab_missing"] = Prefab.Exists("missing/prefab") ? 1 : 0;
            var root = Prefab.Instantiate("test/prefab", default, new Vector3(4.0F, 5.0F, 6.0F),
                Quaternion.Identity, new Vector3(2.0F, 3.0F, 4.0F));
            State["prefab_id"] = (long)root.Id;
            State["prefab_valid"] = root.IsValid ? 1 : 0;
            State["prefab_exists_before"] = root.Exists() ? 1 : 0;
            var missing = Prefab.Instantiate("missing/prefab", default, Vector3.Zero,
                Quaternion.Identity);
            State["prefab_missing_instantiate"] = missing.IsValid ? 1 : 0;
            State["prefab_phase"] = 1;
            return;
        }

        if (State.ContainsKey("prefab_done"))
        {
            return;
        }

        var rootAfter = new Entity((ulong)(long)State["prefab_id"]);
        State["prefab_root_exists"] = rootAfter.Exists() ? 1 : 0;
        State["prefab_root_name"] = rootAfter.Name == "PrefabRoot" ? 1 : 0;
        var children = new Entity[2];
        State["prefab_children"] = rootAfter.GetChildren(children);
        State["prefab_child_exists"] = children[0].Exists() ? 1 : 0;
        State["prefab_child_parent"] =
            children[0].IsValid && children[0].Parent.Id == rootAfter.Id ? 1 : 0;
        State["prefab_child_name"] = children[0].Name == "PrefabChild" ? 1 : 0;
        State["prefab_done"] = 1;
    }
}

public sealed class DebugDrawProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        Debug.Line(new Vector3(1.0F, 2.0F, 3.0F), new Vector3(4.0F, 5.0F, 6.0F),
            new Vector4(0.1F, 0.2F, 0.3F, 0.4F), 1.5F, false);
        Debug.Sphere(new Vector3(-1.0F, -2.0F, -3.0F), 2.5F,
            new Vector4(0.5F, 0.6F, 0.7F, 0.8F), 12, 2.5F, false);
        State["debug_draw_done"] = 1;
    }
}
public sealed class AnimatorP42ProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["morph_count"] = Animator.MorphCount(Entity);
        State["morph_get"] = Animator.TryGetMorphWeight(Entity, 0, out var morph) ? 1 : 0;
        State["morph_value"] = (int)MathF.Round(morph * 100.0F);
        State["morph_set"] = Animator.SetMorphWeight(Entity, 1, 0.75F) ? 1 : 0;
        State["state_set"] = Animator.SetStateMachineState(Entity, 1) ? 1 : 0;
        State["state_disabled"] = Animator.SetStateMachineEnabled(Entity, false) ? 1 : 0;
        State["blend_x"] = Animator.SetBlendTreeX(Entity, 3.5F) ? 1 : 0;
        State["blend_y"] = Animator.SetBlendTreeY(Entity, 4.5F) ? 1 : 0;
        State["blend_disabled"] = Animator.SetBlendTreeEnabled(Entity, false) ? 1 : 0;
        var left = new AnimatorIKTarget(new Vector3(1.0F, 2.0F, 3.0F), Quaternion.Identity);
        var right = new AnimatorIKTarget(new Vector3(4.0F, 5.0F, 6.0F), Quaternion.Identity);
        State["ik_foot"] = Animator.SetFootIK(Entity, left, right, 0.75F) ? 1 : 0;
        State["ik_look"] = Animator.SetLookAtIK(Entity, left, 0.5F) ? 1 : 0;
        if (Animator.TryGetState(Entity, out var animator))
        {
            State["root_valid"] = animator.RootMotionValid ? 1 : 0;
            State["root_x"] = (int)MathF.Round(animator.RootMotionTranslation.X * 100.0F);
            State["ik_issue"] = animator.LastIKIssue;
        }
    }
}

public sealed class ServiceProbeScript : ScriptBehaviour
{
    public override void OnUpdate(float deltaSeconds)
    {
        _ = deltaSeconds;
        State["asset_guid"] = Assets.TryGetGuid("assets/demo.prefab", out var guid) &&
                              guid.ToString() == "00000000000000000000000000000001"
            ? 1
            : 0;
        State["asset_preload"] = Assets.Preload("assets/demo.prefab") ? 1 : 0;
        State["asset_state"] = (int)Assets.GetState("assets/demo.prefab");
        var voice = Audio.Play("assets/demo.wav", false, false, 0.5F);
        State["audio_voice"] = voice != 0 ? 1 : 0;
        Audio.SetVolume(voice, 0.25F);
        Audio.SetBusGain(AudioBus.Sfx, 0.5F);
        State["locale"] = L10n.Locale;
        State["translated"] = L10n.Translate("hello");
        State["set_locale"] = L10n.SetLocale("zh-Hans") ? 1 : 0;
        State["scene_save"] = Scene.Save();
    }
}
