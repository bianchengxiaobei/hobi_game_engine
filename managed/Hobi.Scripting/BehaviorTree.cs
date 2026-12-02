using System.Numerics;

namespace Hobi.Scripting;

public enum BlackboardValueType : uint { Bool = 0, Int, Float, String, Vec3 }

public enum BehaviorTreeStatus { Idle = 0, Running, Success, Failure, FailedToLoad }

public static class BehaviorTree {
    public static bool SetBool(Entity entity, string key, bool value) {
        return Bootstrap.BehaviorTreeSetRaw(entity.Id, key, (uint)BlackboardValueType.Bool,
                                            value ? 1 : 0, 0, 0.0F, Vector3.Zero, null);
    }

    public static bool SetInt(Entity entity, string key, long value) {
        return Bootstrap.BehaviorTreeSetRaw(entity.Id, key, (uint)BlackboardValueType.Int, 0, value,
                                            0.0F, Vector3.Zero, null);
    }

    public static bool SetFloat(Entity entity, string key, float value) {
        return Bootstrap.BehaviorTreeSetRaw(entity.Id, key, (uint)BlackboardValueType.Float, 0, 0,
                                            value, Vector3.Zero, null);
    }

    public static bool SetString(Entity entity, string key, string value) {
        return Bootstrap.BehaviorTreeSetRaw(entity.Id, key, (uint)BlackboardValueType.String, 0, 0,
                                            0.0F, Vector3.Zero, value);
    }

    public static bool SetVec3(Entity entity, string key, Vector3 value) {
        return Bootstrap.BehaviorTreeSetRaw(entity.Id, key, (uint)BlackboardValueType.Vec3, 0, 0,
                                            0.0F, value, null);
    }

    public static bool TryGetBool(Entity entity, string key, out bool value) {
        if (TryRead(entity, key, out var type, out var boolValue, out _, out _, out _) &&
            type == BlackboardValueType.Bool) {
            value = boolValue != 0;
            return true;
        }
        value = false;
        return false;
    }

    public static bool TryGetInt(Entity entity, string key, out long value) {
        if (TryRead(entity, key, out var type, out _, out var intValue, out _, out _) &&
            type == BlackboardValueType.Int) {
            value = intValue;
            return true;
        }
        value = 0;
        return false;
    }

    public static bool TryGetFloat(Entity entity, string key, out float value) {
        if (TryRead(entity, key, out var type, out _, out _, out var floatValue, out _) &&
            type == BlackboardValueType.Float) {
            value = floatValue;
            return true;
        }
        value = 0.0F;
        return false;
    }

    public static bool TryGetString(Entity entity, string key, out string value) {
        if (TryRead(entity, key, out var type, out _, out _, out _, out var text) &&
            type == BlackboardValueType.String) {
            value = text;
            return true;
        }
        value = string.Empty;
        return false;
    }

    public static bool TryGetVec3(Entity entity, string key, out Vector3 value) {
        if (TryRead(entity, key, out var type, out _, out _, out _, out _, out var vec3) &&
            type == BlackboardValueType.Vec3) {
            value = vec3;
            return true;
        }
        value = Vector3.Zero;
        return false;
    }

    public static bool Restart(Entity entity) {
        return Bootstrap.BehaviorTreeControlRaw(entity.Id, 0, 0);
    }

    public static bool Halt(Entity entity) {
        return Bootstrap.BehaviorTreeControlRaw(entity.Id, 1, 0);
    }

    public static bool SetEnabled(Entity entity, bool enabled) {
        return Bootstrap.BehaviorTreeControlRaw(entity.Id, 2, enabled ? 1 : 0);
    }

    public static bool IsEnabled(Entity entity) {
        return Bootstrap.BehaviorTreeEnabledRaw(entity.Id);
    }

    public static BehaviorTreeStatus GetStatus(Entity entity) {
        return (BehaviorTreeStatus)Bootstrap.BehaviorTreeStatusRaw(entity.Id);
    }

    private static bool TryRead(Entity entity, string key, out BlackboardValueType type,
                                out int boolValue, out long intValue, out float floatValue,
                                out string text) {
        if (Bootstrap.BehaviorTreeGetRaw(entity.Id, key, out var rawType, out boolValue,
                                         out intValue, out floatValue, out _, out text)) {
            type = (BlackboardValueType)rawType;
            return true;
        }
        type = BlackboardValueType.Bool;
        boolValue = 0;
        intValue = 0;
        floatValue = 0.0F;
        text = string.Empty;
        return false;
    }

    private static bool TryRead(Entity entity, string key, out BlackboardValueType type,
                                out int boolValue, out long intValue, out float floatValue,
                                out string text, out Vector3 vec3) {
        if (Bootstrap.BehaviorTreeGetRaw(entity.Id, key, out var rawType, out boolValue,
                                         out intValue, out floatValue, out vec3, out text)) {
            type = (BlackboardValueType)rawType;
            return true;
        }
        type = BlackboardValueType.Bool;
        boolValue = 0;
        intValue = 0;
        floatValue = 0.0F;
        text = string.Empty;
        vec3 = Vector3.Zero;
        return false;
    }
}
