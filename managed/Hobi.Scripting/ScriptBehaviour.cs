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

    public string Name
    {
        get => Id == 0 ? string.Empty : Bootstrap.GetEntityName(Id);
        set
        {
            if (Id != 0)
            {
                _ = Bootstrap.SetEntityName(Id, value);
            }
        }
    }

    public Entity Parent => Id == 0 ? default : new Entity(Bootstrap.GetParent(Id));

    public bool SetParent(Entity parent, bool keepWorld = false)
    {
        return Id != 0 && Bootstrap.SetParent(Id, parent.Id, keepWorld);
    }

    public int GetChildren(Entity[] results)
    {
        return Id == 0 || results == null ? 0 : Bootstrap.GetChildren(Id, results);
    }

    public bool Exists()
    {
        return Id != 0 && Bootstrap.EntityAlive(Id);
    }

    public bool TryGetTransform(out Vector3 position, out Quaternion rotation, out Vector3 scale)
    {
        position = Vector3.Zero;
        rotation = Quaternion.Identity;
        scale = Vector3.One;
        return Id != 0 && Bootstrap.TryGetTransform(Id, out position, out rotation, out scale);
    }

    public bool SetTransform(Vector3 position, Quaternion rotation, Vector3 scale)
    {
        return Id != 0 && Bootstrap.SetTransform(Id, position, rotation, scale);
    }

    public T Get<T>() where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        if (Id == 0)
        {
            return default;
        }

        T value = default;
        _ = Bootstrap.TryGetComponent(Id, typeId, out value);
        return value;
    }

    public bool TryGet<T>(out T value) where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        value = default;
        return Id != 0 && Bootstrap.TryGetComponent(Id, typeId, out value);
    }

    public bool Set<T>(in T value) where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        return Id != 0 && Bootstrap.SetComponent(Id, typeId, value);
    }

    public bool Add<T>(in T value) where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        if (Id == 0)
        {
            return false;
        }
        if (ComponentRegistry.IsBridge<T>())
        {
            WarnUnsupportedStructural<T>();
            return false;
        }
        return Bootstrap.AddComponent(Id, typeId, value);
    }

    public bool Remove<T>() where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        if (Id == 0)
        {
            return false;
        }
        if (ComponentRegistry.IsBridge<T>())
        {
            WarnUnsupportedStructural<T>();
            return false;
        }
        return Bootstrap.RemoveComponent(Id, typeId);
    }

    public bool Has<T>() where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        return Id != 0 && Bootstrap.ComponentExists(Id, typeId);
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
        return Id != 0 && Bootstrap.DestroyEntity(Id);
    }

    private static void WarnUnsupportedStructural<T>() where T : unmanaged
    {
        Bootstrap.WarnOnce(
            $"component-structural:{typeof(T).FullName}",
            $"component {typeof(T).Name} cannot be added or removed from scripts; " +
            "use scene or prefab APIs");
    }
}

public static class Entities
{
    public static Entity Create(string? name = null)
    {
        return Create(name, default, Vector3.Zero, Quaternion.Identity, null);
    }

    public static Entity Create(string? name, Entity parent, Vector3 position,
        Quaternion rotation, Vector3? scale = null)
    {
        var id = Bootstrap.CreateEntity(name, parent.Id, position, rotation, scale ?? Vector3.One);
        return new Entity(id);
    }

    public static bool Destroy(Entity entity)
    {
        return entity.Destroy();
    }

    public static Entity Find(ulong persistentId)
    {
        return persistentId != 0 && Bootstrap.EntityAlive(persistentId)
            ? new Entity(persistentId)
            : default;
    }

    public static bool TryFindByName(string name, out Entity entity)
    {
        var id = Bootstrap.FindEntityByName(name);
        entity = new Entity(id);
        return id != 0;
    }

    public static int Count<T>() where T : unmanaged
    {
        return Bootstrap.ComponentCount(ComponentRegistry.IdOf<T>());
    }

    public static int FindAll<T>(Entity[] results) where T : unmanaged
    {
        var typeId = ComponentRegistry.IdOf<T>();
        if (results == null)
        {
            return 0;
        }
        return Bootstrap.QueryComponents(typeId, results);
    }
}

public static class Scripts
{
    public static bool Attach(Entity entity, string className)
    {
        return entity.IsValid && Bootstrap.AttachScript(entity.Id, className);
    }

    public static bool Detach(Entity entity)
    {
        return entity.IsValid && Bootstrap.DetachScript(entity.Id);
    }

    public static bool Has(Entity entity)
    {
        return entity.IsValid && Bootstrap.HasScript(entity.Id);
    }
}

public static class Prefab
{
    public static bool Exists(string address)
    {
        return Bootstrap.PrefabExists(address);
    }

    public static Entity Instantiate(string address)
    {
        return Instantiate(address, default, Vector3.Zero, Quaternion.Identity, Vector3.One);
    }

    public static Entity Instantiate(string address, Entity parent, Vector3 position,
        Quaternion rotation)
    {
        return Instantiate(address, parent, position, rotation, Vector3.One);
    }

    public static Entity Instantiate(string address, Entity parent, Vector3 position,
        Quaternion rotation, Vector3 scale)
    {
        return new Entity(Bootstrap.PrefabInstantiate(address, parent.Id, position, rotation,
            scale));
    }
}

public static class Debug
{
    public static void Log(string message)
    {
        Bootstrap.LogMessage(message);
    }

    public static void Line(Vector3 from, Vector3 to, Vector4 color, float duration = 0.0F,
        bool depthTest = true)
    {
        Bootstrap.DebugLine(from, to, color, depthTest, duration);
    }

    public static void Sphere(Vector3 center, float radius, Vector4 color, int segments = 16,
        float duration = 0.0F, bool depthTest = true)
    {
        Bootstrap.DebugSphere(center, radius, color, segments, duration, depthTest);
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

    public virtual void OnAnimationEvent(AnimationEvent animationEvent)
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