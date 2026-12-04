using Hobi.Scripting.Components;
using System.Numerics;

namespace Hobi.Scripting;

public readonly struct AnimatorLayerState
{
    internal AnimatorLayerState(Bootstrap.AnimatorLayerStateV1 value)
    {
        Valid = value.Valid != 0;
        ClipIndex = value.ClipIndex;
        Time = value.Time;
        Speed = value.Speed;
        Weight = value.Weight;
        TargetWeight = value.TargetWeight;
        Additive = value.Additive != 0;
    }

    public bool Valid { get; }
    public int ClipIndex { get; }
    public float Time { get; }
    public float Speed { get; }
    public float Weight { get; }
    public float TargetWeight { get; }
    public bool Additive { get; }
}

public enum AnimationEventKind : byte
{
    Marker = 0,
    End = 1,
}

public readonly struct AnimationEvent
{
    internal AnimationEvent(Entity entity, Guid128 clip, ulong nameHash, float normalizedTime,
        float time, AnimationEventKind kind)
    {
        Entity = entity;
        Clip = clip;
        NameHash = nameHash;
        NormalizedTime = normalizedTime;
        Time = time;
        Kind = kind;
    }

    public Entity Entity { get; }
    public Guid128 Clip { get; }
    public ulong NameHash { get; }
    public float NormalizedTime { get; }
    public float Time { get; }
    public AnimationEventKind Kind { get; }
}

public readonly struct AnimatorState
{
    internal AnimatorState(Bootstrap.AnimatorStateV1 value)
    {
        Valid = true;
        ClipIndex = value.ClipIndex;
        Time = value.Time;
        NormalizedTime = value.NormalizedTime;
        Speed = value.Speed;
        Playing = value.Playing != 0;
        ApplyRootMotion = value.ApplyRootMotion != 0;
        LayerCount = value.LayerCount;
        StateMachineState = value.StateMachineState;
        StateMachineEnabled = value.StateMachineEnabled != 0;
        BlendTreeEnabled = value.BlendTreeEnabled != 0;
        BlendTreeX = value.BlendTreeX;
        BlendTreeY = value.BlendTreeY;
        RootMotionTranslation = new Vector3(value.RootMotionTranslationX,
            value.RootMotionTranslationY, value.RootMotionTranslationZ);
        RootMotionRotation = new Quaternion(value.RootMotionRotationX,
            value.RootMotionRotationY, value.RootMotionRotationZ, value.RootMotionRotationW);
        RootMotionValid = value.RootMotionValid != 0;
        LastIKIssue = value.LastIKIssue;
    }

    public bool Valid { get; }
    public int ClipIndex { get; }
    public float Time { get; }
    public float NormalizedTime { get; }
    public float Speed { get; }
    public bool Playing { get; }
    public bool ApplyRootMotion { get; }
    public int LayerCount { get; }
    public int StateMachineState { get; }
    public bool StateMachineEnabled { get; }
    public bool BlendTreeEnabled { get; }
    public float BlendTreeX { get; }
    public float BlendTreeY { get; }
    public Vector3 RootMotionTranslation { get; }
    public Quaternion RootMotionRotation { get; }
    public bool RootMotionValid { get; }
    public int LastIKIssue { get; }
}

public enum AnimatorIKKind : uint
{
    Foot = 0,
    Hand = 1,
    LookAt = 2,
}

public enum AnimatorIKSide : uint
{
    Left = 0,
    Right = 1,
}

public enum AnimatorIKSpace : uint
{
    World = 0,
    Entity = 1,
}

public readonly struct AnimatorIKTarget
{
    public AnimatorIKTarget(Vector3 position, Quaternion rotation, Entity target = default,
        AnimatorIKSpace space = AnimatorIKSpace.Entity, float positionWeight = 1.0F,
        float rotationWeight = 0.0F)
    {
        Position = position;
        Rotation = rotation;
        Target = target;
        Space = space;
        PositionWeight = positionWeight;
        RotationWeight = rotationWeight;
    }

    public Vector3 Position { get; }
    public Quaternion Rotation { get; }
    public Entity Target { get; }
    public AnimatorIKSpace Space { get; }
    public float PositionWeight { get; }
    public float RotationWeight { get; }
}

public static class Animator
{
    public static ulong HashName(string name)
    {
        const ulong offset = 14695981039346656037UL;
        const ulong prime = 1099511628211UL;
        var hash = offset;
        foreach (var value in System.Text.Encoding.UTF8.GetBytes(name ?? string.Empty))
        {
            hash ^= value;
            hash *= prime;
        }
        return hash;
    }

    private const uint SetFloatOperation = 0;
    private const uint SetBoolOperation = 1;
    private const uint SetTriggerOperation = 2;
    private const uint ResetTriggerOperation = 3;
    private const uint GetFloatOperation = 4;
    private const uint GetBoolOperation = 5;

    private const uint PlayIndexOperation = 0;
    private const uint CrossFadeIndexOperation = 1;
    private const uint StopOperation = 2;
    private const uint PauseOperation = 3;
    private const uint ResumeOperation = 4;
    private const uint SetTimeOperation = 5;
    private const uint SetSpeedOperation = 6;
    private const uint SetApplyRootMotionOperation = 7;
    private const uint SetPlayingOperation = 8;
    private const uint SetLayerWeightOperation = 9;
    private const uint SetLayerTargetWeightOperation = 10;
    private const uint SetLayerSpeedOperation = 11;
    private const uint SetLayerClipOperation = 12;
    private const uint SetLayerTimeOperation = 13;
    private const uint PlayAddressOperation = 14;
    private const uint SetStateMachineStateOperation = 15;
    private const uint SetStateMachineEnabledOperation = 16;
    private const uint SetBlendTreeParameterXOperation = 17;
    private const uint SetBlendTreeParameterYOperation = 18;
    private const uint SetBlendTreeEnabledOperation = 19;

    private const uint MorphCountOperation = 0;
    private const uint MorphGetOperation = 1;
    private const uint MorphSetOperation = 2;

    public static bool Has(Entity entity) => TryGetState(entity, out _);
    public static bool Has(ulong entity) => TryGetState(entity, out _);

    public static bool TryGetState(Entity entity, out AnimatorState state) =>
        TryGetState(entity.Id, out state);

    public static bool TryGetState(ulong entity, out AnimatorState state)
    {
        if (Bootstrap.TryGetAnimatorState(entity, out var value))
        {
            state = new AnimatorState(value);
            return true;
        }
        state = default;
        return false;
    }

    public static int GetClipCount(Entity entity) => Bootstrap.AnimatorClipCount(entity.Id);
    public static int GetClipCount(ulong entity) => Bootstrap.AnimatorClipCount(entity);

    public static bool TryGetClip(Entity entity, int index, out Guid128 clip) =>
        Bootstrap.TryGetAnimatorClip(entity.Id, index, out clip);
    public static bool TryGetClip(ulong entity, int index, out Guid128 clip) =>
        Bootstrap.TryGetAnimatorClip(entity, index, out clip);

    public static bool TryGetClipIndex(Entity entity, Guid128 clip, out int index) =>
        TryGetClipIndex(entity.Id, clip, out index);

    public static bool TryGetClipIndex(ulong entity, Guid128 clip, out int index)
    {
        var count = Bootstrap.AnimatorClipCount(entity);
        for (var candidate = 0; candidate < count; ++candidate)
        {
            if (Bootstrap.TryGetAnimatorClip(entity, candidate, out var value) &&
                value.Equals(clip))
            {
                index = candidate;
                return true;
            }
        }
        index = -1;
        return false;
    }

    public static bool TryGetClipDuration(Entity entity, int index, out float seconds) =>
        Bootstrap.TryGetAnimatorClipDuration(entity.Id, index, out seconds);
    public static bool TryGetClipDuration(ulong entity, int index, out float seconds) =>
        Bootstrap.TryGetAnimatorClipDuration(entity, index, out seconds);

    public static bool Play(Entity entity, int clipIndex, float fadeDuration = 0.0F) =>
        Bootstrap.AnimatorOp(entity.Id, PlayIndexOperation, clipIndex, fadeDuration, null);
    public static bool Play(ulong entity, int clipIndex, float fadeDuration = 0.0F) =>
        Bootstrap.AnimatorOp(entity, PlayIndexOperation, clipIndex, fadeDuration, null);

    public static bool Play(Entity entity, Guid128 clip, float fadeDuration = 0.0F) =>
        Play(entity.Id, clip, fadeDuration);
    public static bool Play(ulong entity, Guid128 clip, float fadeDuration = 0.0F) =>
        TryGetClipIndex(entity, clip, out var index) && Play(entity, index, fadeDuration);

    public static bool Play(Entity entity, string clipAddress, float fadeDuration = 0.0F) =>
        Bootstrap.AnimatorOp(entity.Id, PlayAddressOperation, 0.0F, fadeDuration, clipAddress);
    public static bool Play(ulong entity, string clipAddress, float fadeDuration = 0.0F) =>
        Bootstrap.AnimatorOp(entity, PlayAddressOperation, 0.0F, fadeDuration, clipAddress);

    public static bool CrossFade(Entity entity, int clipIndex, float fadeDuration) =>
        Bootstrap.AnimatorOp(entity.Id, CrossFadeIndexOperation, clipIndex, fadeDuration, null);
    public static bool CrossFade(ulong entity, int clipIndex, float fadeDuration) =>
        Bootstrap.AnimatorOp(entity, CrossFadeIndexOperation, clipIndex, fadeDuration, null);

    public static bool Stop(Entity entity) => Bootstrap.AnimatorOp(entity.Id, StopOperation, 0, 0, null);
    public static bool Stop(ulong entity) => Bootstrap.AnimatorOp(entity, StopOperation, 0, 0, null);
    public static bool Pause(Entity entity) => Bootstrap.AnimatorOp(entity.Id, PauseOperation, 0, 0, null);
    public static bool Pause(ulong entity) => Bootstrap.AnimatorOp(entity, PauseOperation, 0, 0, null);
    public static bool Resume(Entity entity) => Bootstrap.AnimatorOp(entity.Id, ResumeOperation, 0, 0, null);
    public static bool Resume(ulong entity) => Bootstrap.AnimatorOp(entity, ResumeOperation, 0, 0, null);
    public static bool SetTime(Entity entity, float seconds) =>
        Bootstrap.AnimatorOp(entity.Id, SetTimeOperation, seconds, 0, null);
    public static bool SetTime(ulong entity, float seconds) =>
        Bootstrap.AnimatorOp(entity, SetTimeOperation, seconds, 0, null);
    public static bool SetSpeed(Entity entity, float speed) =>
        Bootstrap.AnimatorOp(entity.Id, SetSpeedOperation, speed, 0, null);
    public static bool SetSpeed(ulong entity, float speed) =>
        Bootstrap.AnimatorOp(entity, SetSpeedOperation, speed, 0, null);
    public static bool SetPlaying(Entity entity, bool playing) =>
        Bootstrap.AnimatorOp(entity.Id, SetPlayingOperation, playing ? 1 : 0, 0, null);
    public static bool SetPlaying(ulong entity, bool playing) =>
        Bootstrap.AnimatorOp(entity, SetPlayingOperation, playing ? 1 : 0, 0, null);
    public static bool SetApplyRootMotion(Entity entity, bool apply) =>
        Bootstrap.AnimatorOp(entity.Id, SetApplyRootMotionOperation, apply ? 1 : 0, 0, null);
    public static bool SetApplyRootMotion(ulong entity, bool apply) =>
        Bootstrap.AnimatorOp(entity, SetApplyRootMotionOperation, apply ? 1 : 0, 0, null);

    public static int GetLayerCount(Entity entity) => GetLayerCount(entity.Id);
    public static int GetLayerCount(ulong entity) =>
        Bootstrap.TryGetAnimatorState(entity, out var state) ? state.LayerCount : 0;

    public static bool TryGetLayer(Entity entity, int layer, out AnimatorLayerState state) =>
        TryGetLayer(entity.Id, layer, out state);
    public static bool TryGetLayer(ulong entity, int layer, out AnimatorLayerState state)
    {
        if (Bootstrap.TryGetAnimatorLayerState(entity, layer, out var value))
        {
            return SetLayerState(value, out state);
        }
        return FailLayer(out state);
    }

    public static bool SetLayerWeight(Entity entity, int layer, float weight) =>
        Bootstrap.AnimatorOp(entity.Id, SetLayerWeightOperation, layer, weight, null);
    public static bool SetLayerWeight(ulong entity, int layer, float weight) =>
        Bootstrap.AnimatorOp(entity, SetLayerWeightOperation, layer, weight, null);
    public static bool SetLayerTargetWeight(Entity entity, int layer, float weight) =>
        Bootstrap.AnimatorOp(entity.Id, SetLayerTargetWeightOperation, layer, weight, null);
    public static bool SetLayerTargetWeight(ulong entity, int layer, float weight) =>
        Bootstrap.AnimatorOp(entity, SetLayerTargetWeightOperation, layer, weight, null);
    public static bool SetLayerSpeed(Entity entity, int layer, float speed) =>
        Bootstrap.AnimatorOp(entity.Id, SetLayerSpeedOperation, layer, speed, null);
    public static bool SetLayerSpeed(ulong entity, int layer, float speed) =>
        Bootstrap.AnimatorOp(entity, SetLayerSpeedOperation, layer, speed, null);
    public static bool SetLayerClip(Entity entity, int layer, int clipIndex) =>
        Bootstrap.AnimatorOp(entity.Id, SetLayerClipOperation, layer, clipIndex, null);
    public static bool SetLayerClip(ulong entity, int layer, int clipIndex) =>
        Bootstrap.AnimatorOp(entity, SetLayerClipOperation, layer, clipIndex, null);
    public static bool SetLayerTime(Entity entity, int layer, float seconds) =>
        Bootstrap.AnimatorOp(entity.Id, SetLayerTimeOperation, layer, seconds, null);
    public static bool SetLayerTime(ulong entity, int layer, float seconds) =>
        Bootstrap.AnimatorOp(entity, SetLayerTimeOperation, layer, seconds, null);

    private static bool SetLayerState(Bootstrap.AnimatorLayerStateV1 value,
        out AnimatorLayerState state)
    {
        state = new AnimatorLayerState(value);
        return state.Valid;
    }

    private static bool FailLayer(out AnimatorLayerState state)
    {
        state = default;
        return false;
    }

    public static bool TryGetState(Entity entity, int layer, out AnimatorLayerState state)
    {
        if (Bootstrap.TryGetAnimatorLayerState(entity.Id, layer, out var value))
        {
            state = new AnimatorLayerState(value);
            return true;
        }
        state = default;
        return false;
    }

    public static bool TryGetState(ulong entity, int layer, out AnimatorLayerState state)
    {
        if (Bootstrap.TryGetAnimatorLayerState(entity, layer, out var value))
        {
            state = new AnimatorLayerState(value);
            return true;
        }
        state = default;
        return false;
    }

    public static bool SetFloat(Entity entity, string name, float value)
    {
        return Bootstrap.AnimatorParameter(entity.Id, SetFloatOperation, name, value, out _);
    }

    public static bool SetFloat(ulong entity, string name, float value)
    {
        return Bootstrap.AnimatorParameter(entity, SetFloatOperation, name, value, out _);
    }

    public static bool SetBool(Entity entity, string name, bool value)
    {
        return Bootstrap.AnimatorParameter(entity.Id, SetBoolOperation, name, value ? 1.0F : 0.0F,
            out _);
    }

    public static bool SetBool(ulong entity, string name, bool value)
    {
        return Bootstrap.AnimatorParameter(entity, SetBoolOperation, name, value ? 1.0F : 0.0F,
            out _);
    }

    public static bool SetTrigger(Entity entity, string name)
    {
        return Bootstrap.AnimatorParameter(entity.Id, SetTriggerOperation, name, 0.0F, out _);
    }

    public static bool SetTrigger(ulong entity, string name)
    {
        return Bootstrap.AnimatorParameter(entity, SetTriggerOperation, name, 0.0F, out _);
    }

    public static bool ResetTrigger(Entity entity, string name)
    {
        return Bootstrap.AnimatorParameter(entity.Id, ResetTriggerOperation, name, 0.0F, out _);
    }

    public static bool ResetTrigger(ulong entity, string name)
    {
        return Bootstrap.AnimatorParameter(entity, ResetTriggerOperation, name, 0.0F, out _);
    }

    public static bool TryGetFloat(Entity entity, string name, out float value)
    {
        return Bootstrap.AnimatorParameter(entity.Id, GetFloatOperation, name, 0.0F, out value);
    }

    public static bool TryGetFloat(ulong entity, string name, out float value)
    {
        return Bootstrap.AnimatorParameter(entity, GetFloatOperation, name, 0.0F, out value);
    }

    public static bool TryGetBool(Entity entity, string name, out bool value)
    {
        var result = Bootstrap.AnimatorParameter(entity.Id, GetBoolOperation, name, 0.0F,
            out var raw);
        value = raw != 0.0F;
        return result;
    }

    public static bool TryGetBool(ulong entity, string name, out bool value)
    {
        var result = Bootstrap.AnimatorParameter(entity, GetBoolOperation, name, 0.0F, out var raw);
        value = raw != 0.0F;
        return result;
    }

    public static float GetFloat(Entity entity, string name, float defaultValue = 0.0F)
    {
        return TryGetFloat(entity, name, out var value) ? value : defaultValue;
    }

    public static float GetFloat(ulong entity, string name, float defaultValue = 0.0F)
    {
        return TryGetFloat(entity, name, out var value) ? value : defaultValue;
    }

    public static bool GetBool(Entity entity, string name, bool defaultValue = false)
    {
        return TryGetBool(entity, name, out var value) ? value : defaultValue;
    }

    public static bool GetBool(ulong entity, string name, bool defaultValue = false)
    {
        return TryGetBool(entity, name, out var value) ? value : defaultValue;
    }

    public static int MorphCount(Entity entity) => MorphCount(entity.Id);
    public static int MorphCount(ulong entity) =>
        Bootstrap.AnimatorMorph(entity, MorphCountOperation, 0, 0.0F, out var count)
            ? (int)count
            : 0;

    public static bool TryGetMorphWeight(Entity entity, int index, out float weight) =>
        Bootstrap.AnimatorMorph(entity.Id, MorphGetOperation, index, 0.0F, out weight);
    public static bool TryGetMorphWeight(ulong entity, int index, out float weight) =>
        Bootstrap.AnimatorMorph(entity, MorphGetOperation, index, 0.0F, out weight);

    public static bool SetMorphWeight(Entity entity, int index, float weight) =>
        Bootstrap.AnimatorMorph(entity.Id, MorphSetOperation, index, weight, out _);
    public static bool SetMorphWeight(ulong entity, int index, float weight) =>
        Bootstrap.AnimatorMorph(entity, MorphSetOperation, index, weight, out _);

    public static bool SetStateMachineState(Entity entity, int state) =>
        Bootstrap.AnimatorOp(entity.Id, SetStateMachineStateOperation, state, 0, null);
    public static bool SetStateMachineState(ulong entity, int state) =>
        Bootstrap.AnimatorOp(entity, SetStateMachineStateOperation, state, 0, null);
    public static bool SetStateMachineEnabled(Entity entity, bool enabled) =>
        Bootstrap.AnimatorOp(entity.Id, SetStateMachineEnabledOperation, enabled ? 1 : 0, 0, null);
    public static bool SetStateMachineEnabled(ulong entity, bool enabled) =>
        Bootstrap.AnimatorOp(entity, SetStateMachineEnabledOperation, enabled ? 1 : 0, 0, null);
    public static bool SetBlendTreeX(Entity entity, float value) =>
        Bootstrap.AnimatorOp(entity.Id, SetBlendTreeParameterXOperation, value, 0, null);
    public static bool SetBlendTreeX(ulong entity, float value) =>
        Bootstrap.AnimatorOp(entity, SetBlendTreeParameterXOperation, value, 0, null);
    public static bool SetBlendTreeY(Entity entity, float value) =>
        Bootstrap.AnimatorOp(entity.Id, SetBlendTreeParameterYOperation, value, 0, null);
    public static bool SetBlendTreeY(ulong entity, float value) =>
        Bootstrap.AnimatorOp(entity, SetBlendTreeParameterYOperation, value, 0, null);
    public static bool SetBlendTreeEnabled(Entity entity, bool enabled) =>
        Bootstrap.AnimatorOp(entity.Id, SetBlendTreeEnabledOperation, enabled ? 1 : 0, 0, null);
    public static bool SetBlendTreeEnabled(ulong entity, bool enabled) =>
        Bootstrap.AnimatorOp(entity, SetBlendTreeEnabledOperation, enabled ? 1 : 0, 0, null);

    public static bool SetIKTarget(Entity entity, AnimatorIKKind kind, AnimatorIKSide side,
        AnimatorIKTarget target, float weight = 1.0F, bool enabled = true) =>
        SetIKTarget(entity.Id, kind, side, target, weight, enabled);
    public static bool SetIKTarget(ulong entity, AnimatorIKKind kind, AnimatorIKSide side,
        AnimatorIKTarget target, float weight = 1.0F, bool enabled = true)
    {
        var value = new Bootstrap.AnimatorIKV1
        {
            Kind = (uint)kind,
            Side = (uint)side,
            Space = (uint)target.Space,
            Target = target.Target.Id,
            PositionX = target.Position.X,
            PositionY = target.Position.Y,
            PositionZ = target.Position.Z,
            RotationX = target.Rotation.X,
            RotationY = target.Rotation.Y,
            RotationZ = target.Rotation.Z,
            RotationW = target.Rotation.W,
            PositionWeight = target.PositionWeight,
            RotationWeight = target.RotationWeight,
            Weight = weight,
            Enabled = enabled ? (byte)1 : (byte)0,
        };
        return Bootstrap.AnimatorIK(entity, value);
    }

    public static bool SetFootIK(Entity entity, AnimatorIKTarget left, AnimatorIKTarget right,
        float weight = 1.0F, bool enabled = true) =>
        SetFootIK(entity.Id, left, right, weight, enabled);
    public static bool SetFootIK(ulong entity, AnimatorIKTarget left, AnimatorIKTarget right,
        float weight = 1.0F, bool enabled = true)
    {
        if (!SetIKTarget(entity, AnimatorIKKind.Foot, AnimatorIKSide.Left, left, weight, enabled))
        {
            return false;
        }
        return SetIKTarget(entity, AnimatorIKKind.Foot, AnimatorIKSide.Right, right, weight,
            enabled);
    }

    public static bool SetHandIK(Entity entity, AnimatorIKTarget left, AnimatorIKTarget right,
        float weight = 1.0F, bool enabled = true) =>
        SetHandIK(entity.Id, left, right, weight, enabled);
    public static bool SetHandIK(ulong entity, AnimatorIKTarget left, AnimatorIKTarget right,
        float weight = 1.0F, bool enabled = true)
    {
        if (!SetIKTarget(entity, AnimatorIKKind.Hand, AnimatorIKSide.Left, left, weight, enabled))
        {
            return false;
        }
        return SetIKTarget(entity, AnimatorIKKind.Hand, AnimatorIKSide.Right, right, weight,
            enabled);
    }

    public static bool SetLookAtIK(Entity entity, AnimatorIKTarget target, float weight = 1.0F,
        bool enabled = true) => SetLookAtIK(entity.Id, target, weight, enabled);
    public static bool SetLookAtIK(ulong entity, AnimatorIKTarget target, float weight = 1.0F,
        bool enabled = true) =>
        SetIKTarget(entity, AnimatorIKKind.LookAt, AnimatorIKSide.Left, target, weight, enabled);

}
