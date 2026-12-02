using System.Collections.Generic;
using System.Numerics;
using Hobi.Scripting.Components;

namespace Hobi.Scripting;

public readonly struct Entity
{
    public Entity(ulong id)
    {
        Id = id;
    }

    public ulong Id { get; }

    public bool IsValid => Id != 0;

    public bool Exists()
    {
        return Bootstrap.EntityAlive(Id);
    }

    public bool TryGetTransform(out Vector3 position, out Quaternion rotation, out Vector3 scale)
    {
        return Bootstrap.TryGetTransform(Id, out position, out rotation, out scale);
    }

    public bool SetTransform(Vector3 position, Quaternion rotation, Vector3 scale)
    {
        return Bootstrap.SetTransform(Id, position, rotation, scale);
    }

    public T Get<T>() where T : unmanaged
    {
        _ = Bootstrap.TryGetComponent(Id, ComponentRegistry.IdOf<T>(), out T value);
        return value;
    }

    public bool TryGet<T>(out T value) where T : unmanaged
    {
        return Bootstrap.TryGetComponent(Id, ComponentRegistry.IdOf<T>(), out value);
    }

    public bool Set<T>(in T value) where T : unmanaged
    {
        return Bootstrap.SetComponent(Id, ComponentRegistry.IdOf<T>(), value);
    }

    public bool Has<T>() where T : unmanaged
    {
        return Bootstrap.ComponentExists(Id, ComponentRegistry.IdOf<T>());
    }

    public Vector3 Position
    {
        get => TryGetTransform(out var position, out _, out _) ? position : Vector3.Zero;
        set
        {
            if (TryGetTransform(out _, out var rotation, out var scale))
            {
                _ = SetTransform(value, rotation, scale);
            }
        }
    }

    public Quaternion Rotation
    {
        get => TryGetTransform(out _, out var rotation, out _) ? rotation : Quaternion.Identity;
        set
        {
            if (TryGetTransform(out var position, out _, out var scale))
            {
                _ = SetTransform(position, value, scale);
            }
        }
    }

    public Vector3 Scale
    {
        get => TryGetTransform(out _, out _, out var scale) ? scale : Vector3.One;
        set
        {
            if (TryGetTransform(out var position, out var rotation, out _))
            {
                _ = SetTransform(position, rotation, value);
            }
        }
    }

    public bool Destroy()
    {
        return Bootstrap.DestroyEntity(Id);
    }
}

public static class Debug
{
    public static void Log(string message)
    {
        Bootstrap.LogMessage(message);
    }
}

public abstract class ScriptBehaviour
{
    private readonly Dictionary<string, object> _state = new();

    public Entity Entity { get; internal set; }

    public IDictionary<string, object> State => _state;

    public virtual void OnCreate()
    {
    }

    public virtual void OnUpdate(float deltaSeconds)
    {
    }

    public virtual void OnLateUpdate(float deltaSeconds)
    {
    }

    public virtual void OnCollisionEnter2D(Contact2D contact)
    {
    }

    public virtual void OnCollisionStay2D(Contact2D contact)
    {
    }

    public virtual void OnCollisionExit2D(Contact2D contact)
    {
    }

    public virtual void OnTriggerEnter2D(Contact2D contact)
    {
    }

    public virtual void OnTriggerStay2D(Contact2D contact)
    {
    }

    public virtual void OnTriggerExit2D(Contact2D contact)
    {
    }

    public virtual BehaviorTreeStatus OnBehaviorTreeNode(string nodeName)
    {
        return BehaviorTreeStatus.Failure;
    }

    public virtual void OnDestroy()
    {
    }

    internal Dictionary<string, object> SnapshotState()
    {
        return new Dictionary<string, object>(_state);
    }

    internal void RestoreState(IReadOnlyDictionary<string, object> state)
    {
        _state.Clear();
        foreach (var entry in state)
        {
            _state[entry.Key] = entry.Value;
        }
    }
}
[AttributeUsage(AttributeTargets.Field)]
public sealed class ScriptFieldAttribute : Attribute
{
}

[AttributeUsage(AttributeTargets.Field)]
public sealed class ScriptStateAttribute : Attribute
{
}