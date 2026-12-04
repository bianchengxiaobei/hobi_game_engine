using Hobi.Scripting.Components;

using System.Globalization;
using System.Numerics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;

namespace Hobi.Scripting;

public static unsafe class Bootstrap
{
    private const int MaxConsecutiveFailures = 5;
    private const uint ScriptHostAbiVersion = 20;

    private static Dictionary<int, InstanceRecord> _instances = new();
    private static Dictionary<int, UiSubscriptionRecord> _uiSubscriptions = new();
    private static Dictionary<string, Type> _types = new(StringComparer.Ordinal);
    private static string[] _typeNames = [];
    private static FieldRecord[][] _typeFields = [];
    private static AssemblyLoadContext? _context;
    private static HostApiV1 _api;
    private static int _nextHandle = 1;
    private static int _nextUiSubscription = 1;
    private static int _activeInstance;
    private static int _exceptionCount;
    private static string _lastError = string.Empty;
    private static readonly HashSet<string> _warned = new(StringComparer.Ordinal);
    private static bool _initialized;

    [StructLayout(LayoutKind.Sequential)]
    private unsafe struct HbnBlackboardValueV1
    {
        public uint Type;
        public int BoolValue;
        public long IntValue;
        public float FloatValue;
        public fixed float Vec3Value[3];
        public byte* String;
        public int StringLength;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct AnimatorLayerStateV1
    {
        public int ClipIndex;
        public float Time;
        public float Speed;
        public float Weight;
        public float TargetWeight;
        public byte Additive;
        public byte Valid;
        public byte Reserved0;
        public byte Reserved1;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct AnimatorStateV1
    {
        public int ClipIndex;
        public float Time;
        public float NormalizedTime;
        public float Speed;
        public byte Playing;
        public byte ApplyRootMotion;
        public int LayerCount;
        public int StateMachineState;
        public byte StateMachineEnabled;
        public byte BlendTreeEnabled;
        public byte Reserved0;
        public byte Reserved1;
        public float BlendTreeX;
        public float BlendTreeY;
        public float RootMotionTranslationX;
        public float RootMotionTranslationY;
        public float RootMotionTranslationZ;
        public float RootMotionRotationX;
        public float RootMotionRotationY;
        public float RootMotionRotationZ;
        public float RootMotionRotationW;
        public byte RootMotionValid;
        public byte LastIKIssue;
        public byte Reserved2;
        public byte Reserved3;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct AnimatorIKV1
    {
        public uint Kind;
        public uint Side;
        public uint Space;
        public ulong Target;
        public float PositionX;
        public float PositionY;
        public float PositionZ;
        public float RotationX;
        public float RotationY;
        public float RotationZ;
        public float RotationW;
        public float PositionWeight;
        public float RotationWeight;
        public float Weight;
        public byte Enabled;
        public byte Reserved0;
        public byte Reserved1;
        public byte Reserved2;
    }

    [StructLayout(LayoutKind.Sequential)]
    private unsafe struct HostApiV1
    {
        public uint Size;
        public delegate* unmanaged[Cdecl]<int, byte*, void*, void> Log;
        public void* User;
        public delegate* unmanaged[Cdecl]<ulong, float*, float*, float*, int> GetTransform;
        public delegate* unmanaged[Cdecl]<ulong, float*, float*, float*, int> SetTransform;
        public delegate* unmanaged[Cdecl]<ulong, int> EntityAlive;
        public delegate* unmanaged[Cdecl]<ulong, int> DestroyEntity;
        public delegate* unmanaged[Cdecl]<ulong, int> PropertyCount;
        public delegate* unmanaged[Cdecl]<ulong, int, byte*, int, int> PropertyName;
        public delegate* unmanaged[Cdecl]<ulong, int, int> PropertyType;
        public delegate* unmanaged[Cdecl]<ulong, int, int> PropertyBool;
        public delegate* unmanaged[Cdecl]<ulong, int, long> PropertyInt;
        public delegate* unmanaged[Cdecl]<ulong, int, float> PropertyFloat;
        public delegate* unmanaged[Cdecl]<ulong, int, byte*, int, int> PropertyString;
        public delegate* unmanaged[Cdecl]<ulong, int, float*, int> PropertyVec4;
        public delegate* unmanaged[Cdecl]<ulong, void> StateBegin;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, long, void> StateSetInt;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, double, void> StateSetFloat;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, int, void> StateSetBool;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, byte*, int, void> StateSetString;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, float, float, float, void> StateSetVec3;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, float, float, void> StateSetVec2;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, float, float, float, float, void> StateSetVec4;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, ulong, void> StateSetEntity;
        public delegate* unmanaged[Cdecl]<ulong, void> StateEnd;
        public delegate* unmanaged[Cdecl]<ulong, uint, int> ComponentHas;
        public delegate* unmanaged[Cdecl]<ulong, uint, byte*, int, int> ComponentGet;
        public delegate* unmanaged[Cdecl]<ulong, uint, byte*, int, int> ComponentSet;
        public delegate* unmanaged[Cdecl]<int*, float*, float*, int*, int*, int*, int*, int*, int*, ulong*, void> GetInput;
        public delegate* unmanaged[Cdecl]<byte*, int, int> LoadScene;
        public delegate* unmanaged[Cdecl]<byte*, int, int> AssetExists;
        public delegate* unmanaged[Cdecl]<byte*, int, int, int> AudioPlay;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> UiSetText;
        public delegate* unmanaged[Cdecl]<byte*, int, int, int> UiSetVisible;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float, float, float, uint,
            ulong, float*, float*, float*, ulong*, int> PhysicsRaycast;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, float, int, float, float,
            float, int> PhysicsApply;
        public delegate* unmanaged[Cdecl]<ulong, uint, float*, int> PhysicsVelocity;
        public delegate* unmanaged[Cdecl]<ulong, ulong, ulong, uint, uint, float, float, float,
            float, float, float, float, float, float, float, float, float, float, int> Joint;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, float, float, float, float,
            float, float, float, float, float, float, float, uint, int, float*, float*, float*,
            float*, float*, int*, int*, int> Character;
        public delegate* unmanaged[Cdecl]<byte*, int, uint, uint, int, int, int> Ragdoll;
        public delegate* unmanaged[Cdecl]<ulong, ulong, byte*, int, uint, float, float, float,
            int, float, float, float, float, float, float, float, float, byte*, int, float,
            float, float, float, int> Vehicle;
        public delegate* unmanaged[Cdecl]<ulong, HbnVfxEmitterV1*, int, int> VfxGet;
        public delegate* unmanaged[Cdecl]<ulong, HbnVfxEmitterV1*, int, int> VfxSet;
        public delegate* unmanaged[Cdecl]<ulong, int> VfxAdd;
        public delegate* unmanaged[Cdecl]<ulong, int> VfxRemove;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, int> VfxOp;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, HbnBlackboardValueV1*, int> BehaviorTreeSet;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, HbnBlackboardValueV1*, byte*, int, int>
            BehaviorTreeGet;
        public delegate* unmanaged[Cdecl]<ulong, uint, int, int> BehaviorTreeControl;
        public delegate* unmanaged[Cdecl]<ulong, int> BehaviorTreeEnabled;
        public delegate* unmanaged[Cdecl]<ulong, int> BehaviorTreeStatus;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float*, int> NavSamplePosition;
        public delegate* unmanaged[Cdecl]<ulong, int> NavPathPending;
        public delegate* unmanaged[Cdecl]<ulong, float, float, float, int> NavWarp;
        public uint AbiVersion;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float, uint, ulong, float*,
            float*, float*, ulong*, int> Physics2DRaycast;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, int> Physics2DApply;
        public delegate* unmanaged[Cdecl]<ulong, float*, int> Physics2DVelocity;
        public delegate* unmanaged[Cdecl]<ulong, ulong, ulong, uint, uint, float, float, float,
            float, float, float, float, int, float, float, int, float, float, float, float, int,
            int> Physics2DJoint;
        public delegate* unmanaged[Cdecl]<int> Physics2DContactCount;
        public delegate* unmanaged[Cdecl]<int, ulong*, ulong*, float*, float*, float*, int*, int>
            Physics2DContact;
        public delegate* unmanaged[Cdecl]<int> Physics2DContactEventCount;
        public delegate* unmanaged[Cdecl]<int, ulong*, ulong*, float*, float*, float*, int*, int*,
            int> Physics2DContactEvent;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, float, float, float, float,
            uint, int, float*, float*, float*, float*, int*, int*, int> Physics2DCharacter;
        public delegate* unmanaged[Cdecl]<ulong, HbnVideoPlayerV1*, int, int> VideoGet;
        public delegate* unmanaged[Cdecl]<ulong, HbnVideoPlayerV1*, int, int> VideoSet;
        public delegate* unmanaged[Cdecl]<ulong, int> VideoAdd;
        public delegate* unmanaged[Cdecl]<ulong, int> VideoRemove;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, int> VideoOp;
        public delegate* unmanaged[Cdecl]<ulong, double*, double*, uint*, int> VideoStatus;
        public delegate* unmanaged[Cdecl]<int, ulong*, ulong*, float*, float*, float*, float*,
            int*, int> Physics2DContactV2;
        public delegate* unmanaged[Cdecl]<int, ulong*, ulong*, float*, float*, float*, float*, int*,
            int*, int> Physics2DContactEventV2;
        public delegate* unmanaged[Cdecl]<uint, uint, int, int> Physics2DLayerCollision;
        public delegate* unmanaged[Cdecl]<uint, uint, int> Physics2DLayerCollisionQuery;
        public delegate* unmanaged[Cdecl]<ulong, ulong, Vehicle2DWheelV1*, int, uint, float, float,
            int> Physics2DVehicle;
        public delegate* unmanaged[Cdecl]<byte*, int, ulong, float*, float*, float*, ulong*, int>
            CreateEntity;
        public delegate* unmanaged[Cdecl]<ulong, uint, byte*, int, int> AddComponent;
        public delegate* unmanaged[Cdecl]<ulong, uint, int> RemoveComponent;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, int> GetEntityName;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, int> SetEntityName;
        public delegate* unmanaged[Cdecl]<byte*, int, ulong*, int> FindEntityByName;
        public delegate* unmanaged[Cdecl]<uint, int> ComponentCount;
        public delegate* unmanaged[Cdecl]<uint, ulong*, int, int> QueryComponent;
        public delegate* unmanaged[Cdecl]<ulong, ulong*, int> GetParent;
        public delegate* unmanaged[Cdecl]<ulong, ulong, int, int> SetParent;
        public delegate* unmanaged[Cdecl]<ulong, ulong*, int, int> GetChildren;
        public delegate* unmanaged[Cdecl]<ulong, byte*, int, int> AttachScript;
        public delegate* unmanaged[Cdecl]<ulong, int> DetachScript;
        public delegate* unmanaged[Cdecl]<byte*, int, int> PrefabExists;
        public delegate* unmanaged[Cdecl]<byte*, int, ulong, float*, float*, float*, ulong*, int>
            PrefabInstantiate;
        public delegate* unmanaged[Cdecl]<ulong, int> HasScript;
        public delegate* unmanaged[Cdecl]<ulong, float*, int> Physics2DAngularVelocity;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, int, float, float, int>
            Physics2DApplyV2;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float, float, float, float,
            float, float, int, float, int> DebugLine;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float, float, float, float,
            int, int, float, int> DebugSphere;
        public delegate* unmanaged[Cdecl]<float, float, float, uint, ulong, ulong*, int, int>
            Physics2DOverlap;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, uint, int*, float*, int> InputQuery;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, int> SceneRequest;
        public delegate* unmanaged[Cdecl]<int*, int*, byte*, int, byte*, int, int> SceneStatus;
        public delegate* unmanaged[Cdecl]<ulong, uint, byte*, int, float, float*, int>
            AnimatorParameter;
        public delegate* unmanaged[Cdecl]<ulong, int, AnimatorLayerStateV1*, int>
            AnimatorLayerState;
        public delegate* unmanaged[Cdecl]<byte*, int, int, uint*, int> UiLoadDocument;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int, uint*, int>
            UiLoadDocumentFromMemory;
        public delegate* unmanaged[Cdecl]<uint, void> UiUnloadDocument;
        public delegate* unmanaged[Cdecl]<byte*, int, uint*, int> UiFindDocument;
        public delegate* unmanaged[Cdecl]<int> UiDocumentCount;
        public delegate* unmanaged[Cdecl]<int, uint*, int> UiDocumentAt;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, int> UiElementExists;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, int> UiGetText;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, int> UiSetValue;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, int> UiGetValue;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, byte*, int, int>
            UiSetStyle;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> UiBindData;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> UiSetData;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> UiGetData;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, int, int, int> UiSubscribe;
        public delegate* unmanaged[Cdecl]<uint, int, int> UiUnsubscribe;
        public delegate* unmanaged[Cdecl]<int, int*, int> UiCaptureState;
        public delegate* unmanaged[Cdecl]<uint, int> UiDocumentValid;
        public delegate* unmanaged[Cdecl]<uint, int*, int> UiDocumentVisible;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, int> UiDocumentSetText;
        public delegate* unmanaged[Cdecl]<uint, int, int> UiDocumentSetVisible;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> AssetVariantSet;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> AssetVariantSetGroup;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int> AssetVariantActive;
        public delegate* unmanaged[Cdecl]<byte*, int, byte*, int, int*, byte*, int, int>
            AssetVariantStatus;
        public delegate* unmanaged[Cdecl]<ulong, AnimatorStateV1*, int> AnimatorGetState;
        public delegate* unmanaged[Cdecl]<ulong, uint, float, float, ulong, byte*, int, int>
            AnimatorOp;
        public delegate* unmanaged[Cdecl]<ulong, int> AnimatorClipCount;
        public delegate* unmanaged[Cdecl]<ulong, int, byte*, int> AnimatorGetClip;
        public delegate* unmanaged[Cdecl]<ulong, int, float*, int> AnimatorClipDuration;
        public delegate* unmanaged[Cdecl]<ulong, uint, int, float, float*, int> AnimatorMorph;
        public delegate* unmanaged[Cdecl]<ulong, AnimatorIKV1*, int> AnimatorIK;
        public delegate* unmanaged[Cdecl]<byte*, int, int, int, float, float, float, float, uint>
            AudioPlayEx;
        public delegate* unmanaged[Cdecl]<uint, uint, float, float, float, int> AudioVoiceOp;
        public delegate* unmanaged[Cdecl]<uint, float, int> AudioBusGain;
        public delegate* unmanaged[Cdecl]<float, float, float, float, float, float, float, int>
            AudioListener;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int*, int> AssetOp;
        public delegate* unmanaged[Cdecl]<uint, byte*, int, byte*, int, int> L10nOp;
        public delegate* unmanaged[Cdecl]<byte*, int, int> SceneSave;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    internal struct Vehicle2DWheelV1
    {
        public ulong Wheel;
        public float AnchorAX;
        public float AnchorAY;
        public float AnchorBX;
        public float AnchorBY;
        public float AxisX;
        public float AxisY;
        public float Frequency;
        public float Damping;
        public float MinLimit;
        public float MaxLimit;
        public float MaxMotorTorque;
        public byte EnableLimit;
        public byte EnableMotor;
        public byte Drive;
    }

    private sealed class FieldRecord
    {
        public FieldRecord(string name, int type)
        {
            Name = name;
            Type = type;
        }

        public string Name { get; }
        public int Type { get; }
    }
    private sealed class InstanceRecord
    {
        public InstanceRecord(int handle, string typeName, ulong entity, ScriptBehaviour behaviour)
        {
            Handle = handle;
            TypeName = typeName;
            Entity = entity;
            Behaviour = behaviour;
        }

        public int Handle { get; }
        public string TypeName { get; }
        public ulong Entity { get; }
        public ScriptBehaviour Behaviour { get; }
        public int ConsecutiveFailures { get; set; }
        public bool Disabled { get; set; }
    }

    private sealed class UiSubscriptionRecord
    {
        public int Id { get; init; }
        public int Owner { get; init; }
        public uint Document { get; init; }
        public int Kind { get; init; }
        public string ElementId { get; init; } = string.Empty;
        public Delegate Callback { get; init; } = null!;
    }

    private sealed class Snapshot
    {
        public int Handle { get; init; }
        public ulong Entity { get; init; }
        public string TypeName { get; init; } = string.Empty;
        public Dictionary<string, object> State { get; init; } = new();
    }

    private sealed class ScriptLoadContext : AssemblyLoadContext
    {
        public ScriptLoadContext()
            : base(isCollectible: true)
        {
        }

        protected override Assembly? Load(AssemblyName assemblyName)
        {
            if (assemblyName.Name == typeof(ScriptBehaviour).Assembly.GetName().Name)
            {
                return typeof(ScriptBehaviour).Assembly;
            }

            return null;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int Initialize(IntPtr apiPointer)
    {
        if (apiPointer == IntPtr.Zero)
        {
            return -1;
        }

        var api = (HostApiV1*)apiPointer;
        if (api->Size != (uint)sizeof(HostApiV1))
        {
            return -2;
        }
        if (api->AbiVersion != ScriptHostAbiVersion)
        {
            return -3;
        }

        _api = *api;
        _warned.Clear();
        _initialized = true;
        return 0;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static uint GetAbiVersion() => ScriptHostAbiVersion;

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static unsafe int RunBehaviorTreeNode(ulong entity, byte* name, int length)
    {
        if (name == null || length <= 0)
        {
            return (int)BehaviorTreeStatus.Failure;
        }
        var nodeName = Encoding.UTF8.GetString(name, length);
        foreach (var record in _instances.Values)
        {
            if (record.Entity != entity)
            {
                continue;
            }
            try
            {
                return (int)record.Behaviour.OnBehaviorTreeNode(nodeName);
            }
            catch (Exception exception)
            {
                _ = SetError($"behavior tree node '{nodeName}' failed: {exception.Message}");
                return (int)BehaviorTreeStatus.Failure;
            }
        }
        return (int)BehaviorTreeStatus.Failure;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int LoadProject(byte* data, int length)
    {
        if (!_initialized)
        {
            return SetError("script bootstrap is not initialized");
        }
        if (data == null || length <= 0)
        {
            return SetError("script assembly is empty");
        }

        var bytes = new byte[length];
        Marshal.Copy((IntPtr)data, bytes, 0, length);
        Time.Reset();
        return LoadAssembly(bytes, preserve: false);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int ReloadProject(byte* data, int length)
    {
        if (!_initialized)
        {
            return SetError("script bootstrap is not initialized");
        }
        if (data == null || length <= 0)
        {
            return SetError("script assembly is empty");
        }

        var bytes = new byte[length];
        Marshal.Copy((IntPtr)data, bytes, 0, length);
        return LoadAssembly(bytes, preserve: true);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int CreateInstance(byte* typeName, int length, ulong entity)
    {
        if (!_initialized || typeName == null || length <= 0)
        {
            return -1;
        }

        var name = Encoding.UTF8.GetString(typeName, length);
        if (!TryResolveType(name, out var type))
        {
            SetError($"script type not found: {name}");
            return -1;
        }

        var handle = _nextHandle++;
        InstanceRecord? record = null;
        var previousInstance = _activeInstance;
        try
        {
            var behaviour = (ScriptBehaviour)Activator.CreateInstance(type)!;
            behaviour.Entity = new Entity(entity);
            SeedProperties(behaviour, entity);
            record = new InstanceRecord(handle, name, entity, behaviour);
            _instances.Add(handle, record);
            _activeInstance = handle;
            behaviour.OnCreate();
            return handle;
        }
        catch (Exception exception)
        {
            if (record != null)
            {
                _instances.Remove(handle);
                ReleaseUiSubscriptions(record);
            }
            SetError($"script create failed: {name}: {exception}");
            return -1;
        }
        finally
        {
            _activeInstance = previousInstance;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void DestroyInstance(int handle)
    {
        DestroyRecord(handle);
    }

    internal static int QueryInput(uint operation, string? name, uint index, int* flags, float* values)
    {
        if (_api.InputQuery == null)
        {
            return 0;
        }

        var bytes = name == null ? null : Encoding.UTF8.GetBytes(name);
        fixed (byte* pointer = bytes)
        {
            return _api.InputQuery(operation, pointer, bytes?.Length ?? 0, index, flags, values);
        }
    }

    public static void RefreshInput()
    {
        if (_api.GetInput == null)
        {
            Input.Apply(false, Vector2.Zero, false, false, false, false, false, false, 0);
            return;
        }

        int available;
        float moveX;
        float moveY;
        int jumpPressed;
        int jumpHeld;
        int jumpReleased;
        int firePressed;
        int fireHeld;
        int fireReleased;
        ulong frame;
        _api.GetInput(&available, &moveX, &moveY, &jumpPressed, &jumpHeld, &jumpReleased,
            &firePressed, &fireHeld, &fireReleased, &frame);
        Input.Apply(available != 0, new Vector2(moveX, moveY), jumpPressed != 0, jumpHeld != 0,
            jumpReleased != 0, firePressed != 0, fireHeld != 0, fireReleased != 0, frame);
    }
    public static bool LoadScene(string path)
    {
        if (_api.LoadScene == null || string.IsNullOrEmpty(path))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(path);
        fixed (byte* pointer = bytes)
        {
            return _api.LoadScene(pointer, bytes.Length) != 0;
        }
    }

    internal static int RequestScene(uint operation, string? path)
    {
        if (_api.SceneRequest == null)
        {
            return 0;
        }

        var bytes = string.IsNullOrEmpty(path) ? null : Encoding.UTF8.GetBytes(path);
        fixed (byte* pointer = bytes)
        {
            return _api.SceneRequest(operation, pointer, bytes?.Length ?? 0);
        }
    }

    internal static bool TryGetSceneStatus(out bool loaded, out bool loading, out string currentPath,
        out string lastError)
    {
        loaded = false;
        loading = false;
        currentPath = string.Empty;
        lastError = string.Empty;
        if (_api.SceneStatus == null)
        {
            return false;
        }

        const int capacity = 512;
        int loadedRaw;
        int loadingRaw;
        byte* pathBuffer = stackalloc byte[capacity];
        byte* errorBuffer = stackalloc byte[capacity];
        if (_api.SceneStatus(&loadedRaw, &loadingRaw, pathBuffer, capacity, errorBuffer, capacity) == 0)
        {
            return false;
        }
        loaded = loadedRaw != 0;
        loading = loadingRaw != 0;
        currentPath = ReadUtf8(pathBuffer, capacity);
        lastError = ReadUtf8(errorBuffer, capacity);
        return true;
    }

    internal static bool AnimatorParameter(ulong entity, uint operation, string? name, float value,
        out float result)
    {
        result = 0.0F;
        if (_api.AnimatorParameter == null || entity == 0 || string.IsNullOrEmpty(name))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(name);
        fixed (byte* pointer = bytes)
        fixed (float* resultPointer = &result)
        {
            return _api.AnimatorParameter(entity, operation, pointer, bytes.Length, value,
                resultPointer) != 0;
        }
    }

    internal static bool TryGetAnimatorLayerState(ulong entity, int layer,
        out AnimatorLayerStateV1 state)
    {
        state = default;
        if (_api.AnimatorLayerState == null || entity == 0 || layer < 0)
        {
            return false;
        }

        AnimatorLayerStateV1 value;
        if (_api.AnimatorLayerState(entity, layer, &value) == 0 || value.Valid == 0)
        {
            return false;
        }
        state = value;
        return true;
    }

    internal static bool TryGetAnimatorState(ulong entity, out AnimatorStateV1 state)
    {
        state = default;
        if (_api.AnimatorGetState == null || entity == 0)
        {
            return false;
        }
        AnimatorStateV1 value;
        if (_api.AnimatorGetState(entity, &value) == 0)
        {
            return false;
        }
        state = value;
        return true;
    }

    internal static unsafe bool AnimatorOp(ulong entity, uint operation, float a, float b,
        string? text)
    {
        if (_api.AnimatorOp == null || entity == 0)
        {
            return false;
        }
        var bytes = string.IsNullOrEmpty(text) ? null : Encoding.UTF8.GetBytes(text);
        fixed (byte* pointer = bytes)
        {
            return _api.AnimatorOp(entity, operation, a, b, 0, pointer, bytes?.Length ?? 0) != 0;
        }
    }

    internal static int AnimatorClipCount(ulong entity) =>
        _api.AnimatorClipCount != null && entity != 0 ? _api.AnimatorClipCount(entity) : 0;

    internal static unsafe bool TryGetAnimatorClip(ulong entity, int index, out Guid128 clip)
    {
        clip = default;
        if (_api.AnimatorGetClip == null || entity == 0 || index < 0)
        {
            return false;
        }
        byte* buffer = stackalloc byte[16];
        if (_api.AnimatorGetClip(entity, index, buffer) == 0)
        {
            return false;
        }
        clip = new Guid128
        {
            A = BitConverter.ToUInt32(new ReadOnlySpan<byte>(buffer, 4)),
            B = BitConverter.ToUInt32(new ReadOnlySpan<byte>(buffer + 4, 4)),
            C = BitConverter.ToUInt32(new ReadOnlySpan<byte>(buffer + 8, 4)),
            D = BitConverter.ToUInt32(new ReadOnlySpan<byte>(buffer + 12, 4)),
        };
        return true;
    }

    internal static unsafe bool TryGetAnimatorClipDuration(ulong entity, int index,
        out float seconds)
    {
        seconds = 0.0F;
        if (_api.AnimatorClipDuration == null || entity == 0 || index < 0)
        {
            return false;
        }
        float value;
        if (_api.AnimatorClipDuration(entity, index, &value) == 0)
        {
            return false;
        }
        seconds = value;
        return true;
    }

    internal static unsafe bool AnimatorMorph(ulong entity, uint operation, int index, float value,
        out float result)
    {
        result = 0.0F;
        if (_api.AnimatorMorph == null || entity == 0)
        {
            return false;
        }
        float output;
        if (_api.AnimatorMorph(entity, operation, index, value, &output) == 0)
        {
            return false;
        }
        result = output;
        return true;
    }

    internal static bool AnimatorIK(ulong entity, AnimatorIKV1 target)
    {
        return _api.AnimatorIK != null && entity != 0 && _api.AnimatorIK(entity, &target) != 0;
    }

    private static string ReadUtf8(byte* buffer, int capacity)
    {
        var length = 0;
        while (length < capacity && buffer[length] != 0)
        {
            ++length;
        }
        return Encoding.UTF8.GetString(new ReadOnlySpan<byte>(buffer, length));
    }
    public static bool AssetExists(string address)
    {
        if (_api.AssetExists == null || string.IsNullOrEmpty(address))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(address);
        fixed (byte* pointer = bytes)
        {
            return _api.AssetExists(pointer, bytes.Length) != 0;
        }
    }

    public static unsafe bool SetAssetVariant(string logicalGuid, string variant)
    {
        if (_api.AssetVariantSet == null || string.IsNullOrEmpty(logicalGuid))
        {
            return false;
        }
        var guidBytes = Encoding.UTF8.GetBytes(logicalGuid);
        var variantBytes = Encoding.UTF8.GetBytes(variant ?? string.Empty);
        fixed (byte* guidPointer = guidBytes)
        fixed (byte* variantPointer = variantBytes)
        {
            return _api.AssetVariantSet(guidPointer, guidBytes.Length, variantPointer,
                variantBytes.Length) != 0;
        }
    }

    public static unsafe bool SetAssetVariantGroup(string group, string variant)
    {
        if (_api.AssetVariantSetGroup == null || string.IsNullOrEmpty(group))
        {
            return false;
        }
        var groupBytes = Encoding.UTF8.GetBytes(group);
        var variantBytes = Encoding.UTF8.GetBytes(variant ?? string.Empty);
        fixed (byte* groupPointer = groupBytes)
        fixed (byte* variantPointer = variantBytes)
        {
            return _api.AssetVariantSetGroup(groupPointer, groupBytes.Length, variantPointer,
                variantBytes.Length) != 0;
        }
    }

    public static unsafe string AssetVariantActive(string logicalGuid)
    {
        if (_api.AssetVariantActive == null || string.IsNullOrEmpty(logicalGuid))
        {
            return string.Empty;
        }
        var guidBytes = Encoding.UTF8.GetBytes(logicalGuid);
        fixed (byte* guidPointer = guidBytes)
        {
            var length = _api.AssetVariantActive(guidPointer, guidBytes.Length, null, 0);
            if (length <= 0)
            {
                return string.Empty;
            }
            var buffer = new byte[length];
            fixed (byte* bufferPointer = buffer)
            {
                _api.AssetVariantActive(guidPointer, guidBytes.Length, bufferPointer, length);
            }
            return Encoding.UTF8.GetString(buffer);
        }
    }

    public static unsafe bool TryGetAssetVariantStatus(string logicalGuid, out int state,
        out string variant, out string error)
    {
        state = 0;
        variant = string.Empty;
        error = string.Empty;
        if (_api.AssetVariantStatus == null || string.IsNullOrEmpty(logicalGuid))
        {
            return false;
        }
        var guidBytes = Encoding.UTF8.GetBytes(logicalGuid);
        fixed (byte* guidPointer = guidBytes)
        {
            const int variantCapacity = 128;
            const int errorCapacity = 512;
            var variantBuffer = stackalloc byte[variantCapacity];
            var errorBuffer = stackalloc byte[errorCapacity];
            int rawState;
            if (_api.AssetVariantStatus(guidPointer, guidBytes.Length, variantBuffer,
                    variantCapacity, &rawState, errorBuffer, errorCapacity) == 0)
            {
                return false;
            }
            state = rawState;
            variant = ReadUtf8(variantBuffer, variantCapacity);
            error = ReadUtf8(errorBuffer, errorCapacity);
            return true;
        }
    }

    public static bool PlayAudio(string clip, bool loop)
    {
        if (_api.AudioPlay == null || string.IsNullOrEmpty(clip))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(clip);
        fixed (byte* pointer = bytes)
        {
            return _api.AudioPlay(pointer, bytes.Length, loop ? 1 : 0) != 0;
        }
    }

    public static unsafe uint PlayAudioEx(string clip, bool loop, bool spatial, float volume,
        Vector3 position)
    {
        if (_api.AudioPlayEx == null || string.IsNullOrEmpty(clip))
        {
            return 0;
        }
        var bytes = Encoding.UTF8.GetBytes(clip);
        fixed (byte* pointer = bytes)
        {
            return _api.AudioPlayEx(pointer, bytes.Length, loop ? 1 : 0, spatial ? 1 : 0, volume,
                position.X, position.Y, position.Z);
        }
    }

    public static bool AudioVoiceOp(uint voice, uint operation, float a, float b, float c) =>
        _api.AudioVoiceOp != null && _api.AudioVoiceOp(voice, operation, a, b, c) != 0;

    public static bool AudioBusGain(uint bus, float gain) =>
        _api.AudioBusGain != null && _api.AudioBusGain(bus, gain) != 0;

    public static bool AudioListener(Vector3 position, Quaternion rotation) =>
        _api.AudioListener != null && _api.AudioListener(position.X, position.Y, position.Z,
            rotation.X, rotation.Y, rotation.Z, rotation.W) != 0;

    public static unsafe bool AssetOp(uint operation, string address, out Guid128 guid,
        out int state)
    {
        guid = default;
        state = 0;
        if (_api.AssetOp == null || string.IsNullOrEmpty(address))
        {
            return false;
        }
        var bytes = Encoding.UTF8.GetBytes(address);
        byte* guidBuffer = stackalloc byte[16];
        int assetState;
        fixed (byte* pointer = bytes)
        {
            if (_api.AssetOp(operation, pointer, bytes.Length, guidBuffer, &assetState) == 0)
            {
                return false;
            }
        }
        guid = new Guid128
        {
            A = BitConverter.ToUInt32(new ReadOnlySpan<byte>(guidBuffer, 4)),
            B = BitConverter.ToUInt32(new ReadOnlySpan<byte>(guidBuffer + 4, 4)),
            C = BitConverter.ToUInt32(new ReadOnlySpan<byte>(guidBuffer + 8, 4)),
            D = BitConverter.ToUInt32(new ReadOnlySpan<byte>(guidBuffer + 12, 4)),
        };
        state = assetState;
        return true;
    }

    public static unsafe string L10nOp(uint operation, string input)
    {
        if (_api.L10nOp == null)
        {
            return string.Empty;
        }
        var bytes = Encoding.UTF8.GetBytes(input ?? string.Empty);
        fixed (byte* pointer = bytes)
        {
            var length = _api.L10nOp(operation, pointer, bytes.Length, null, 0);
            if (length <= 0)
            {
                return string.Empty;
            }
            var buffer = new byte[length + 1];
            fixed (byte* bufferPointer = buffer)
            {
                _api.L10nOp(operation, pointer, bytes.Length, bufferPointer, buffer.Length);
            }
            return Encoding.UTF8.GetString(buffer, 0, length);
        }
    }

    public static unsafe bool SaveScene(string? path)
    {
        if (_api.SceneSave == null)
        {
            return false;
        }
        var bytes = Encoding.UTF8.GetBytes(path ?? string.Empty);
        fixed (byte* pointer = bytes)
        {
            return _api.SceneSave(pointer, bytes.Length) != 0;
        }
    }
    public static bool SetUiText(string elementId, string text)
    {
        if (_api.UiSetText == null || string.IsNullOrEmpty(elementId))
        {
            return false;
        }

        var elementBytes = Encoding.UTF8.GetBytes(elementId);
        var textBytes = Encoding.UTF8.GetBytes(text ?? string.Empty);
        fixed (byte* element = elementBytes)
        fixed (byte* value = textBytes)
        {
            return _api.UiSetText(element, elementBytes.Length, value, textBytes.Length) != 0;
        }
    }

    public static bool SetUiVisible(string elementId, bool visible)
    {
        if (_api.UiSetVisible == null || string.IsNullOrEmpty(elementId))
        {
            return false;
        }

        var elementBytes = Encoding.UTF8.GetBytes(elementId);
        fixed (byte* element = elementBytes)
        {
            return _api.UiSetVisible(element, elementBytes.Length, visible ? 1 : 0) != 0;
        }
    }

    public static unsafe bool UiLoadDocument(string path, bool show, out uint document)
    {
        document = 0;
        if (_api.UiLoadDocument == null || string.IsNullOrEmpty(path))
        {
            return false;
        }
        var pathBytes = Encoding.UTF8.GetBytes(path);
        uint handle = 0;
        fixed (byte* pathPointer = pathBytes)
        {
            if (_api.UiLoadDocument(pathPointer, pathBytes.Length, show ? 1 : 0, &handle) == 0)
            {
                return false;
            }
        }
        document = handle;
        return true;
    }

    public static unsafe bool UiLoadDocumentFromMemory(string rml, string source, bool show,
        out uint document)
    {
        document = 0;
        if (_api.UiLoadDocumentFromMemory == null || string.IsNullOrEmpty(rml))
        {
            return false;
        }
        var rmlBytes = Encoding.UTF8.GetBytes(rml);
        var sourceBytes = Encoding.UTF8.GetBytes(source ?? string.Empty);
        uint handle = 0;
        fixed (byte* rmlPointer = rmlBytes)
        fixed (byte* sourcePointer = sourceBytes)
        {
            if (_api.UiLoadDocumentFromMemory(rmlPointer, rmlBytes.Length, sourcePointer,
                    sourceBytes.Length, show ? 1 : 0, &handle) == 0)
            {
                return false;
            }
        }
        document = handle;
        return true;
    }

    public static void UiUnloadDocument(uint document)
    {
        DropUiSubscriptions(document);
        if (_api.UiUnloadDocument != null)
        {
            _api.UiUnloadDocument(document);
        }
    }

    public static unsafe bool UiFindDocument(string path, out uint document)
    {
        document = 0;
        if (_api.UiFindDocument == null || string.IsNullOrEmpty(path))
        {
            return false;
        }
        var pathBytes = Encoding.UTF8.GetBytes(path);
        uint handle = 0;
        fixed (byte* pathPointer = pathBytes)
        {
            if (_api.UiFindDocument(pathPointer, pathBytes.Length, &handle) == 0)
            {
                return false;
            }
        }
        document = handle;
        return true;
    }

    public static int UiDocumentCount() => _api.UiDocumentCount != null ? _api.UiDocumentCount() : 0;

    public static unsafe bool UiDocumentAt(int index, out uint document)
    {
        document = 0;
        if (_api.UiDocumentAt == null || index < 0)
        {
            return false;
        }
        uint handle = 0;
        if (_api.UiDocumentAt(index, &handle) == 0)
        {
            return false;
        }
        document = handle;
        return true;
    }

    public static unsafe bool UiElementExists(uint document, string elementId)
    {
        if (_api.UiElementExists == null || string.IsNullOrEmpty(elementId))
        {
            return false;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        fixed (byte* idPointer = idBytes)
        {
            return _api.UiElementExists(document, idPointer, idBytes.Length) != 0;
        }
    }

    public static unsafe string UiGetText(uint document, string elementId)
    {
        if (_api.UiGetText == null || string.IsNullOrEmpty(elementId))
        {
            return string.Empty;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        fixed (byte* idPointer = idBytes)
        {
            var length = _api.UiGetText(document, idPointer, idBytes.Length, null, 0);
            if (length <= 0)
            {
                return string.Empty;
            }
            var buffer = new byte[length];
            fixed (byte* bufferPointer = buffer)
            {
                _api.UiGetText(document, idPointer, idBytes.Length, bufferPointer, length);
            }
            return Encoding.UTF8.GetString(buffer);
        }
    }

    public static unsafe bool UiSetValue(uint document, string elementId, string value)
    {
        if (_api.UiSetValue == null || string.IsNullOrEmpty(elementId))
        {
            return false;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        var valueBytes = Encoding.UTF8.GetBytes(value ?? string.Empty);
        fixed (byte* idPointer = idBytes)
        fixed (byte* valuePointer = valueBytes)
        {
            return _api.UiSetValue(document, idPointer, idBytes.Length, valuePointer,
                valueBytes.Length) != 0;
        }
    }

    public static unsafe string UiGetValue(uint document, string elementId)
    {
        if (_api.UiGetValue == null || string.IsNullOrEmpty(elementId))
        {
            return string.Empty;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        fixed (byte* idPointer = idBytes)
        {
            var length = _api.UiGetValue(document, idPointer, idBytes.Length, null, 0);
            if (length <= 0)
            {
                return string.Empty;
            }
            var buffer = new byte[length];
            fixed (byte* bufferPointer = buffer)
            {
                _api.UiGetValue(document, idPointer, idBytes.Length, bufferPointer, length);
            }
            return Encoding.UTF8.GetString(buffer);
        }
    }

    public static unsafe bool UiSetStyle(uint document, string elementId, string property,
        string value)
    {
        if (_api.UiSetStyle == null || string.IsNullOrEmpty(elementId) ||
            string.IsNullOrEmpty(property))
        {
            return false;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        var propertyBytes = Encoding.UTF8.GetBytes(property);
        var valueBytes = Encoding.UTF8.GetBytes(value ?? string.Empty);
        fixed (byte* idPointer = idBytes)
        fixed (byte* propertyPointer = propertyBytes)
        fixed (byte* valuePointer = valueBytes)
        {
            return _api.UiSetStyle(document, idPointer, idBytes.Length, propertyPointer,
                propertyBytes.Length, valuePointer, valueBytes.Length) != 0;
        }
    }

    public static unsafe bool UiBindData(string name, string value)
    {
        if (_api.UiBindData == null || string.IsNullOrEmpty(name))
        {
            return false;
        }
        var nameBytes = Encoding.UTF8.GetBytes(name);
        var valueBytes = Encoding.UTF8.GetBytes(value ?? string.Empty);
        fixed (byte* namePointer = nameBytes)
        fixed (byte* valuePointer = valueBytes)
        {
            return _api.UiBindData(namePointer, nameBytes.Length, valuePointer,
                valueBytes.Length) != 0;
        }
    }

    public static unsafe bool UiSetData(string name, string value)
    {
        if (_api.UiSetData == null || string.IsNullOrEmpty(name))
        {
            return false;
        }
        var nameBytes = Encoding.UTF8.GetBytes(name);
        var valueBytes = Encoding.UTF8.GetBytes(value ?? string.Empty);
        fixed (byte* namePointer = nameBytes)
        fixed (byte* valuePointer = valueBytes)
        {
            return _api.UiSetData(namePointer, nameBytes.Length, valuePointer,
                valueBytes.Length) != 0;
        }
    }

    public static unsafe string UiGetData(string name)
    {
        if (_api.UiGetData == null || string.IsNullOrEmpty(name))
        {
            return string.Empty;
        }
        var nameBytes = Encoding.UTF8.GetBytes(name);
        fixed (byte* namePointer = nameBytes)
        {
            var length = _api.UiGetData(namePointer, nameBytes.Length, null, 0);
            if (length <= 0)
            {
                return string.Empty;
            }
            var buffer = new byte[length];
            fixed (byte* bufferPointer = buffer)
            {
                _api.UiGetData(namePointer, nameBytes.Length, bufferPointer, length);
            }
            return Encoding.UTF8.GetString(buffer);
        }
    }

    public static unsafe bool UiCaptureState(int query, out int value)
    {
        value = 0;
        if (_api.UiCaptureState == null)
        {
            return false;
        }
        int current = 0;
        if (_api.UiCaptureState(query, &current) == 0)
        {
            return false;
        }
        value = current;
        return true;
    }

    public static bool UiDocumentValid(uint document) =>
        _api.UiDocumentValid != null && _api.UiDocumentValid(document) != 0;

    public static unsafe bool UiDocumentVisible(uint document, out bool visible)
    {
        visible = false;
        if (_api.UiDocumentVisible == null)
        {
            return false;
        }
        int current = 0;
        if (_api.UiDocumentVisible(document, &current) == 0)
        {
            return false;
        }
        visible = current != 0;
        return true;
    }

    public static unsafe bool UiDocumentSetText(uint document, string elementId, string text)
    {
        if (_api.UiDocumentSetText == null || string.IsNullOrEmpty(elementId))
        {
            return false;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        var textBytes = Encoding.UTF8.GetBytes(text ?? string.Empty);
        fixed (byte* idPointer = idBytes)
        fixed (byte* textPointer = textBytes)
        {
            return _api.UiDocumentSetText(document, idPointer, idBytes.Length, textPointer,
                textBytes.Length) != 0;
        }
    }

    public static bool UiDocumentSetVisible(uint document, bool visible) =>
        _api.UiDocumentSetVisible != null &&
        _api.UiDocumentSetVisible(document, visible ? 1 : 0) != 0;

    internal static unsafe bool SubscribeUi(uint document, int kind, string elementId,
        Delegate callback)
    {
        if (_api.UiSubscribe == null || string.IsNullOrEmpty(elementId) || callback == null)
        {
            return false;
        }
        var idBytes = Encoding.UTF8.GetBytes(elementId);
        var subscriptionId = _nextUiSubscription++;
        fixed (byte* idPointer = idBytes)
        {
            if (_api.UiSubscribe(document, idPointer, idBytes.Length, kind, subscriptionId) == 0)
            {
                return false;
            }
        }
        var record = new UiSubscriptionRecord
        {
            Id = subscriptionId,
            Owner = _activeInstance,
            Document = document,
            Kind = kind,
            ElementId = elementId,
            Callback = callback,
        };
        _uiSubscriptions.Add(subscriptionId, record);
        return true;
    }

    internal static bool UnsubscribeUi(int subscriptionId)
    {
        if (!_uiSubscriptions.Remove(subscriptionId, out var record))
        {
            return false;
        }
        if (_api.UiUnsubscribe != null)
        {
            _api.UiUnsubscribe(record.Document, subscriptionId);
        }
        return true;
    }

    private static void DropUiSubscriptions(uint document)
    {
        foreach (var subscriptionId in _uiSubscriptions.Values
                     .Where(value => value.Document == document)
                     .Select(value => value.Id)
                     .ToArray())
        {
            UnsubscribeUi(subscriptionId);
        }
    }

    private static void ReleaseUiSubscriptions(InstanceRecord record)
    {
        foreach (var subscriptionId in _uiSubscriptions.Values
                     .Where(value => value.Owner == record.Handle)
                     .Select(value => value.Id)
                     .ToArray())
        {
            UnsubscribeUi(subscriptionId);
        }
    }

    internal static bool RebindUiSubscriptions()
    {
        if (_api.UiSubscribe == null)
        {
            return false;
        }
        var success = true;
        foreach (var record in _uiSubscriptions.Values.ToArray())
        {
            var idBytes = Encoding.UTF8.GetBytes(record.ElementId);
            fixed (byte* idPointer = idBytes)
            {
                if (_api.UiSubscribe(record.Document, idPointer, idBytes.Length, record.Kind,
                        record.Id) == 0)
                {
                    success = false;
                }
            }
        }
        return success;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void DispatchAnimationEvent(ulong entity, byte* clip, ulong nameHash,
        float normalizedTime, float time, byte kind)
    {
        if (clip == null)
        {
            return;
        }
        var guid = new Guid128
        {
            A = BitConverter.ToUInt32(new ReadOnlySpan<byte>(clip, 4)),
            B = BitConverter.ToUInt32(new ReadOnlySpan<byte>(clip + 4, 4)),
            C = BitConverter.ToUInt32(new ReadOnlySpan<byte>(clip + 8, 4)),
            D = BitConverter.ToUInt32(new ReadOnlySpan<byte>(clip + 12, 4)),
        };
        var animationEvent = new AnimationEvent(new Entity(entity), guid, nameHash, normalizedTime,
            time, (AnimationEventKind)kind);
        foreach (var record in _instances.Values.ToArray())
        {
            if (record.Disabled || record.Entity != entity)
            {
                continue;
            }
            try
            {
                record.Behaviour.OnAnimationEvent(animationEvent);
            }
            catch (Exception exception)
            {
                RecordException(exception);
            }
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void DispatchUiEvent(int subscriptionId, byte* elementId, int elementLength,
        byte* value, int valueLength)
    {
        if (!_uiSubscriptions.TryGetValue(subscriptionId, out var record))
        {
            return;
        }
        var element = elementId != null && elementLength > 0
            ? Encoding.UTF8.GetString(elementId, elementLength)
            : string.Empty;
        var text = value != null && valueLength > 0
            ? Encoding.UTF8.GetString(value, valueLength)
            : string.Empty;
        try
        {
            switch (record.Kind)
            {
                case 0 when record.Callback is Action click:
                    click();
                    break;
                case 1 when record.Callback is Action<string> delegated:
                    delegated(element);
                    break;
                case 2 when record.Callback is Action<string> changed:
                    changed(text);
                    break;
            }
        }
        catch (Exception exception)
        {
            RecordException(exception);
        }
    }

    internal static unsafe bool TryGetVfx(ulong entity, HbnVfxEmitterV1* data)
    {
        return _api.VfxGet != null && data != null && _api.VfxGet(entity, data, sizeof(HbnVfxEmitterV1)) != 0;
    }

    internal static unsafe bool SetVfx(ulong entity, HbnVfxEmitterV1* data)
    {
        return _api.VfxSet != null && data != null && _api.VfxSet(entity, data, sizeof(HbnVfxEmitterV1)) != 0;
    }

    internal static bool AddVfx(ulong entity)
    {
        return _api.VfxAdd != null && _api.VfxAdd(entity) != 0;
    }

    internal static bool RemoveVfx(ulong entity)
    {
        return _api.VfxRemove != null && _api.VfxRemove(entity) != 0;
    }

    internal static bool VfxOp(ulong entity, uint operation, float value = 0.0F)
    {
        return _api.VfxOp != null && _api.VfxOp(entity, operation, value) != 0;
    }

    internal static unsafe bool TryGetVideo(ulong entity, HbnVideoPlayerV1* data)
    {
        return _api.VideoGet != null && data != null &&
               _api.VideoGet(entity, data, sizeof(HbnVideoPlayerV1)) != 0;
    }

    internal static unsafe bool SetVideo(ulong entity, HbnVideoPlayerV1* data)
    {
        return _api.VideoSet != null && data != null &&
               _api.VideoSet(entity, data, sizeof(HbnVideoPlayerV1)) != 0;
    }

    internal static bool AddVideo(ulong entity)
    {
        return _api.VideoAdd != null && _api.VideoAdd(entity) != 0;
    }

    internal static bool RemoveVideo(ulong entity)
    {
        return _api.VideoRemove != null && _api.VideoRemove(entity) != 0;
    }

    internal static bool VideoOp(ulong entity, uint operation, float value = 0.0F)
    {
        return _api.VideoOp != null && _api.VideoOp(entity, operation, value) != 0;
    }

    internal static unsafe bool TryGetVideoStatus(ulong entity, out double time, out double duration,
        out uint state)
    {
        double localTime = 0.0;
        double localDuration = 0.0;
        uint localState = 0;
        bool available;
        available = _api.VideoStatus != null &&
                    _api.VideoStatus(entity, &localTime, &localDuration, &localState) != 0;
        time = localTime;
        duration = localDuration;
        state = localState;
        return available;
    }

    internal static unsafe bool BehaviorTreeSetRaw(ulong entity, string key, uint type,
        int boolValue, long intValue, float floatValue, Vector3 vec3, string? text)
    {
        if (_api.BehaviorTreeSet == null || string.IsNullOrEmpty(key))
        {
            return false;
        }
        var keyBytes = Encoding.UTF8.GetBytes(key);
        var textBytes = text == null ? Array.Empty<byte>() : Encoding.UTF8.GetBytes(text);
        fixed (byte* keyPointer = keyBytes)
        fixed (byte* textPointer = textBytes)
        {
            var value = new HbnBlackboardValueV1
            {
                Type = type,
                BoolValue = boolValue,
                IntValue = intValue,
                FloatValue = floatValue,
                String = textPointer,
                StringLength = textBytes.Length
            };
            value.Vec3Value[0] = vec3.X;
            value.Vec3Value[1] = vec3.Y;
            value.Vec3Value[2] = vec3.Z;
            return _api.BehaviorTreeSet(entity, keyPointer, keyBytes.Length, &value) != 0;
        }
    }

    internal static unsafe bool BehaviorTreeGetRaw(ulong entity, string key, out uint type,
        out int boolValue, out long intValue, out float floatValue, out Vector3 vec3,
        out string text)
    {
        type = 0;
        boolValue = 0;
        intValue = 0;
        floatValue = 0.0F;
        vec3 = Vector3.Zero;
        text = string.Empty;
        if (_api.BehaviorTreeGet == null || string.IsNullOrEmpty(key))
        {
            return false;
        }
        var keyBytes = Encoding.UTF8.GetBytes(key);
        var value = new HbnBlackboardValueV1();
        byte* buffer = stackalloc byte[1024];
        fixed (byte* keyPointer = keyBytes)
        {
            if (_api.BehaviorTreeGet(entity, keyPointer, keyBytes.Length, &value, buffer, 1024) == 0)
            {
                return false;
            }
        }
        type = value.Type;
        boolValue = value.BoolValue;
        intValue = value.IntValue;
        floatValue = value.FloatValue;
        vec3 = new Vector3(value.Vec3Value[0], value.Vec3Value[1], value.Vec3Value[2]);
        if (value.Type == 3 && value.StringLength > 0)
        {
            text = Encoding.UTF8.GetString(buffer, value.StringLength);
        }
        return true;
    }

    internal static bool BehaviorTreeControlRaw(ulong entity, uint operation, int value)
    {
        return _api.BehaviorTreeControl != null &&
               _api.BehaviorTreeControl(entity, operation, value) != 0;
    }

    internal static bool BehaviorTreeEnabledRaw(ulong entity)
    {
        return _api.BehaviorTreeEnabled != null && _api.BehaviorTreeEnabled(entity) != 0;
    }

    internal static int BehaviorTreeStatusRaw(ulong entity)
    {
        return _api.BehaviorTreeStatus != null ? _api.BehaviorTreeStatus(entity) : 0;
    }

    internal static unsafe bool NavSamplePosition(Vector3 position, float maxDistance,
        out Vector3 sampled)
    {
        sampled = Vector3.Zero;
        if (_api.NavSamplePosition == null)
        {
            return false;
        }
        var output = stackalloc float[3];
        if (_api.NavSamplePosition(position.X, position.Y, position.Z, maxDistance, output) == 0)
        {
            return false;
        }
        sampled = new Vector3(output[0], output[1], output[2]);
        return true;
    }

    internal static bool NavPathPending(ulong entity)
    {
        return _api.NavPathPending != null && _api.NavPathPending(entity) != 0;
    }

    internal static bool NavWarp(ulong entity, Vector3 position)
    {
        return _api.NavWarp != null &&
               _api.NavWarp(entity, position.X, position.Y, position.Z) != 0;
    }

    public static bool ComponentExists(ulong entity, uint typeId)
    {
        return _api.ComponentHas != null && _api.ComponentHas(entity, typeId) != 0;
    }

    public static bool TryGetComponent<T>(ulong entity, uint typeId, out T value)
        where T : unmanaged
    {
        value = default;
        if (_api.ComponentGet == null)
        {
            return false;
        }

        T copy = default;
        var found = _api.ComponentGet(entity, typeId, (byte*)&copy, sizeof(T)) != 0;
        value = copy;
        return found;
    }

    public static bool SetComponent<T>(ulong entity, uint typeId, in T value)
        where T : unmanaged
    {
        if (_api.ComponentSet == null)
        {
            return false;
        }

        var copy = value;
        return _api.ComponentSet(entity, typeId, (byte*)&copy, sizeof(T)) != 0;
    }

    public static bool AddComponent<T>(ulong entity, uint typeId, in T value)
        where T : unmanaged
    {
        if (_api.AddComponent == null)
        {
            return false;
        }

        var copy = value;
        return _api.AddComponent(entity, typeId, (byte*)&copy, sizeof(T)) != 0;
    }

    public static bool RemoveComponent(ulong entity, uint typeId)
    {
        return _api.RemoveComponent != null && _api.RemoveComponent(entity, typeId) != 0;
    }

    internal static int ComponentCount(uint typeId)
    {
        return _api.ComponentCount != null ? _api.ComponentCount(typeId) : 0;
    }

    internal static unsafe string GetEntityName(ulong entity)
    {
        if (_api.GetEntityName == null)
        {
            return string.Empty;
        }

        var length = _api.GetEntityName(entity, null, 0);
        if (length <= 0)
        {
            return string.Empty;
        }

        var bytes = new byte[length];
        fixed (byte* pointer = bytes)
        {
            _api.GetEntityName(entity, pointer, length);
        }
        return Encoding.UTF8.GetString(bytes);
    }

    internal static unsafe bool SetEntityName(ulong entity, string name)
    {
        if (_api.SetEntityName == null)
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(name ?? string.Empty);
        fixed (byte* pointer = bytes)
        {
            return _api.SetEntityName(entity, pointer, bytes.Length) != 0;
        }
    }

    internal static ulong GetParent(ulong entity)
    {
        if (_api.GetParent == null)
        {
            return 0;
        }

        ulong parent = 0;
        return _api.GetParent(entity, &parent) != 0 ? parent : 0;
    }

    internal static bool SetParent(ulong child, ulong parent, bool keepWorld)
    {
        return _api.SetParent != null &&
               _api.SetParent(child, parent, keepWorld ? 1 : 0) != 0;
    }

    internal static unsafe int GetChildren(ulong entity, Entity[] results)
    {
        if (_api.GetChildren == null || results == null)
        {
            return 0;
        }

        if (results.Length == 0)
        {
            return _api.GetChildren(entity, null, 0);
        }

        var ids = new ulong[results.Length];
        fixed (ulong* pointer = ids)
        {
            var total = _api.GetChildren(entity, pointer, ids.Length);
            var count = Math.Min(total, ids.Length);
            for (var index = 0; index < count; ++index)
            {
                results[index] = new Entity(ids[index]);
            }
            return total;
        }
    }

    internal static unsafe bool AttachScript(ulong entity, string className)
    {
        if (_api.AttachScript == null || string.IsNullOrEmpty(className))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(className);
        fixed (byte* pointer = bytes)
        {
            return _api.AttachScript(entity, pointer, bytes.Length) != 0;
        }
    }

    internal static bool DetachScript(ulong entity)
    {
        return _api.DetachScript != null && _api.DetachScript(entity) != 0;
    }

    internal static bool HasScript(ulong entity)
    {
        return _api.HasScript != null && _api.HasScript(entity) != 0;
    }

    internal static unsafe bool PrefabExists(string address)
    {
        if (_api.PrefabExists == null || string.IsNullOrEmpty(address))
        {
            return false;
        }

        var bytes = Encoding.UTF8.GetBytes(address);
        fixed (byte* pointer = bytes)
        {
            return _api.PrefabExists(pointer, bytes.Length) != 0;
        }
    }

    internal static unsafe ulong PrefabInstantiate(string address, ulong parent,
        Vector3 position, Quaternion rotation, Vector3 scale)
    {
        if (_api.PrefabInstantiate == null || string.IsNullOrEmpty(address))
        {
            return 0;
        }

        var addressBytes = Encoding.UTF8.GetBytes(address);
        var positionValues = new[] { position.X, position.Y, position.Z };
        var rotationValues = new[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        var scaleValues = new[] { scale.X, scale.Y, scale.Z };
        fixed (byte* addressPointer = addressBytes)
        fixed (float* positionPointer = positionValues)
        fixed (float* rotationPointer = rotationValues)
        fixed (float* scalePointer = scaleValues)
        {
            ulong root = 0;
            return _api.PrefabInstantiate(addressPointer, addressBytes.Length, parent,
                positionPointer, rotationPointer, scalePointer, &root) != 0
                ? root
                : 0;
        }
    }

    internal static unsafe int QueryComponents(uint typeId, Entity[] results)
    {
        if (_api.QueryComponent == null || results == null)
        {
            return 0;
        }

        if (results.Length == 0)
        {
            return _api.QueryComponent(typeId, null, 0);
        }

        var ids = new ulong[results.Length];
        fixed (ulong* pointer = ids)
        {
            var total = _api.QueryComponent(typeId, pointer, ids.Length);
            var count = Math.Min(total, ids.Length);
            for (var index = 0; index < count; ++index)
            {
                results[index] = new Entity(ids[index]);
            }
            return total;
        }
    }

    private static string PropertyName(ulong entity, int index)
    {
        if (_api.PropertyName == null)
        {
            return string.Empty;
        }

        var length = _api.PropertyName(entity, index, null, 0);
        if (length <= 0)
        {
            return string.Empty;
        }

        var bytes = new byte[length];
        fixed (byte* buffer = bytes)
        {
            _api.PropertyName(entity, index, buffer, length);
        }
        return Encoding.UTF8.GetString(bytes);
    }

    private static string PropertyString(ulong entity, int index)
    {
        if (_api.PropertyString == null)
        {
            return string.Empty;
        }

        var length = _api.PropertyString(entity, index, null, 0);
        if (length <= 0)
        {
            return string.Empty;
        }

        var bytes = new byte[length];
        fixed (byte* buffer = bytes)
        {
            _api.PropertyString(entity, index, buffer, length);
        }
        return Encoding.UTF8.GetString(bytes);
    }

    private static unsafe void CaptureState(InstanceRecord record)
    {
        if (_api.StateBegin == null || _api.StateEnd == null)
        {
            return;
        }

        _api.StateBegin(record.Entity);
        foreach (var entry in record.Behaviour.State)
        {
            var keyBytes = Encoding.UTF8.GetBytes(entry.Key);
            fixed (byte* key = keyBytes)
            {
                switch (entry.Value)
                {
                    case bool boolean:
                        if (_api.StateSetBool != null)
                        {
                            _api.StateSetBool(record.Entity, key, keyBytes.Length, boolean ? 1 : 0);
                        }
                        break;
                    case int integer:
                        if (_api.StateSetInt != null)
                        {
                            _api.StateSetInt(record.Entity, key, keyBytes.Length, integer);
                        }
                        break;
                    case long longInteger:
                        if (_api.StateSetInt != null)
                        {
                            _api.StateSetInt(record.Entity, key, keyBytes.Length, longInteger);
                        }
                        break;
                    case float single:
                        if (_api.StateSetFloat != null)
                        {
                            _api.StateSetFloat(record.Entity, key, keyBytes.Length, single);
                        }
                        break;
                    case double number:
                        if (_api.StateSetFloat != null)
                        {
                            _api.StateSetFloat(record.Entity, key, keyBytes.Length, number);
                        }
                        break;
                    case string text:
                        var valueBytes = Encoding.UTF8.GetBytes(text);
                        fixed (byte* value = valueBytes)
                        {
                            if (_api.StateSetString != null)
                            {
                                _api.StateSetString(record.Entity, key, keyBytes.Length, value,
                                    valueBytes.Length);
                            }
                        }
                        break;
                    case Vector2 vector2:
                        if (_api.StateSetVec2 != null)
                        {
                            _api.StateSetVec2(record.Entity, key, keyBytes.Length, vector2.X,
                                vector2.Y);
                        }
                        break;
                    case Vector3 vector:
                        if (_api.StateSetVec3 != null)
                        {
                            _api.StateSetVec3(record.Entity, key, keyBytes.Length, vector.X, vector.Y,
                                vector.Z);
                        }
                        break;
                    case Vector4 vector4:
                        if (_api.StateSetVec4 != null)
                        {
                            _api.StateSetVec4(record.Entity, key, keyBytes.Length, vector4.X,
                                vector4.Y, vector4.Z, vector4.W);
                        }
                        break;
                    case Entity entityReference:
                        if (_api.StateSetEntity != null)
                        {
                            _api.StateSetEntity(record.Entity, key, keyBytes.Length,
                                entityReference.Id);
                        }
                        break;
                }
            }
        }
        _api.StateEnd(record.Entity);
    }

    private static void SeedProperties(ScriptBehaviour behaviour, ulong entity)
    {
        if (_api.PropertyCount == null || _api.PropertyType == null)
        {
            return;
        }

        var count = _api.PropertyCount(entity);
        var vectorValues = stackalloc float[4];
        for (var index = 0; index < count; index++)
        {
            var name = PropertyName(entity, index);
            if (string.IsNullOrEmpty(name))
            {
                continue;
            }

            var type = _api.PropertyType(entity, index);
            switch (type)
            {
                case 0:
                    behaviour.State[name] = _api.PropertyBool != null &&
                                            _api.PropertyBool(entity, index) != 0;
                    break;
                case 1:
                    behaviour.State[name] = _api.PropertyInt != null
                        ? _api.PropertyInt(entity, index)
                        : 0L;
                    break;
                case 2:
                    behaviour.State[name] = _api.PropertyFloat != null
                        ? _api.PropertyFloat(entity, index)
                        : 0.0F;
                    break;
                case 3:
                case 7:
                    behaviour.State[name] = PropertyString(entity, index);
                    break;
                case 4:
                case 5:
                case 6:
                    if (_api.PropertyVec4 == null)
                    {
                        break;
                    }
                    if (_api.PropertyVec4(entity, index, vectorValues) != 0)
                    {
                        behaviour.State[name] = type switch
                        {
                            4 => new Vector2(vectorValues[0], vectorValues[1]),
                            5 => new Vector3(vectorValues[0], vectorValues[1], vectorValues[2]),
                            _ => new Vector4(vectorValues[0], vectorValues[1], vectorValues[2],
                                vectorValues[3]),
                        };
                    }
                    break;
            }
        }
    }

    private static void DestroyRecord(int handle)
    {
        if (!_instances.Remove(handle, out var record))
        {
            return;
        }

        var previousInstance = _activeInstance;
        _activeInstance = handle;
        try
        {
            record.Behaviour.OnDestroy();
        }
        catch (Exception exception)
        {
            RecordException(exception);
        }
        finally
        {
            _activeInstance = previousInstance;
            ReleaseUiSubscriptions(record);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int Update(float deltaSeconds, ulong frame, int late)
    {
        RefreshInput();
        Time.SetFrame(deltaSeconds, frame);
        if (late == 0)
        {
            DispatchPhysics2DContactEvents();
        }

        var failures = 0;
        foreach (var record in _instances.Values)
        {
            if (!UpdateRecord(record, deltaSeconds, late))
            {
                failures++;
            }
        }

        return failures;
    }

    private static void DispatchPhysics2DContactEvents()
    {
        var count = Physics2DContactEventCount();
        for (var index = 0; index < count; ++index)
        {
            if (!TryGetPhysics2DContactEvent(index, out var first, out var second, out var point,
                    out var normal, out var penetration, out var normalImpulse, out var sensor,
                    out var phase))
            {
                continue;
            }

            var contact = new Contact2D(new Entity(first), new Entity(second), point, normal,
                penetration, normalImpulse, sensor);
            var eventPhase = (ContactPhase2D)phase;
            foreach (var record in _instances.Values)
            {
                if (record.Disabled || (contact.First.Id != record.Entity &&
                                        contact.Second.Id != record.Entity))
                {
                    continue;
                }

                InvokePhysics2DContact(record, contact, eventPhase);
            }
        }
    }

    private static void InvokePhysics2DContact(InstanceRecord record, Contact2D contact,
        ContactPhase2D phase)
    {
        try
        {
            if (contact.Sensor)
            {
                switch (phase)
                {
                    case ContactPhase2D.Begin:
                        record.Behaviour.OnTriggerEnter2D(contact);
                        break;
                    case ContactPhase2D.Stay:
                        record.Behaviour.OnTriggerStay2D(contact);
                        break;
                    case ContactPhase2D.End:
                        record.Behaviour.OnTriggerExit2D(contact);
                        break;
                }
            }
            else
            {
                switch (phase)
                {
                    case ContactPhase2D.Begin:
                        record.Behaviour.OnCollisionEnter2D(contact);
                        break;
                    case ContactPhase2D.Stay:
                        record.Behaviour.OnCollisionStay2D(contact);
                        break;
                    case ContactPhase2D.End:
                        record.Behaviour.OnCollisionExit2D(contact);
                        break;
                }
            }

            record.ConsecutiveFailures = 0;
        }
        catch (Exception exception)
        {
            record.ConsecutiveFailures++;
            RecordException(exception);
            if (record.ConsecutiveFailures >= MaxConsecutiveFailures)
            {
                record.Disabled = true;
                Log(2, $"script disabled after repeated exceptions: {record.TypeName}");
            }
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int UpdateOne(int handle, float deltaSeconds, ulong frame, int late)
    {
        RefreshInput();
        Time.SetFrame(deltaSeconds, frame);
        if (!_instances.TryGetValue(handle, out var record))
        {
            return -1;
        }

        var updated = UpdateRecord(record, deltaSeconds, late);
        CaptureState(record);
        return updated ? 0 : 1;
    }

    private static bool UpdateRecord(InstanceRecord record, float deltaSeconds, int late)
    {
        if (record.Disabled)
        {
            return true;
        }

        var previousInstance = _activeInstance;
        _activeInstance = record.Handle;
        try
        {
            if (late != 0)
            {
                record.Behaviour.OnLateUpdate(deltaSeconds);
            }
            else
            {
                record.Behaviour.OnUpdate(deltaSeconds);
            }

            record.ConsecutiveFailures = 0;
            return true;
        }
        catch (Exception exception)
        {
            record.ConsecutiveFailures++;
            RecordException(exception);
            if (record.ConsecutiveFailures >= MaxConsecutiveFailures)
            {
                record.Disabled = true;
                Log(2, $"script disabled after repeated exceptions: {record.TypeName}");
            }

            return false;
        }
        finally
        {
            _activeInstance = previousInstance;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetStateInt(int handle, byte* name, int length)
    {
        if (name == null || length <= 0 || !_instances.TryGetValue(handle, out var record))
        {
            return 0;
        }

        var key = Encoding.UTF8.GetString(name, length);
        if (!record.Behaviour.State.TryGetValue(key, out var value) || value is not IConvertible)
        {
            return 0;
        }

        try
        {
            return Convert.ToInt32(value, CultureInfo.InvariantCulture);
        }
        catch (Exception)
        {
            return 0;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void SetStateInt(int handle, byte* name, int length, int value)
    {
        if (name == null || length <= 0 || !_instances.TryGetValue(handle, out var record))
        {
            return;
        }

        var key = Encoding.UTF8.GetString(name, length);
        record.Behaviour.State[key] = value;
    }

    private static bool TryStateRecord(int handle, byte* name, int length,
        out InstanceRecord record, out string key)
    {
        record = null!;
        key = string.Empty;
        if (name == null || length <= 0 || !_instances.TryGetValue(handle, out var found))
        {
            return false;
        }
        record = found;
        key = Encoding.UTF8.GetString(name, length);
        return true;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateInt(int handle, byte* name, int length, long value)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            if (value >= int.MinValue && value <= int.MaxValue)
            {
                record.Behaviour.State[key] = (int)value;
            }
            else
            {
                record.Behaviour.State[key] = value;
            }
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateFloat(int handle, byte* name, int length, double value)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = (float)value;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateBool(int handle, byte* name, int length, int value)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = value != 0;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateString(int handle, byte* name, int length, byte* value,
        int valueLength)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = value != null && valueLength > 0
                ? Encoding.UTF8.GetString(value, valueLength)
                : string.Empty;
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateVec3(int handle, byte* name, int length, float x, float y,
        float z)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = new Vector3(x, y, z);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateVec2(int handle, byte* name, int length, float x, float y)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = new Vector2(x, y);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateVec4(int handle, byte* name, int length, float x, float y,
        float z, float w)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = new Vector4(x, y, z, w);
        }
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static void RestoreStateEntity(int handle, byte* name, int length, ulong value)
    {
        if (TryStateRecord(handle, name, length, out var record, out var key))
        {
            record.Behaviour.State[key] = new Entity(value);
        }
    }
    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetTypeCount()
    {
        return _typeNames.Length;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetTypeName(int index, byte* buffer, int capacity)
    {
        if (index < 0 || index >= _typeNames.Length)
        {
            return -1;
        }

        return CopyUtf8(_typeNames[index], buffer, capacity);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetTypeFieldCount(int typeIndex)
    {
        if (typeIndex < 0 || typeIndex >= _typeFields.Length)
        {
            return 0;
        }
        return _typeFields[typeIndex].Length;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetTypeFieldName(int typeIndex, int fieldIndex, byte* buffer, int capacity)
    {
        if (typeIndex < 0 || typeIndex >= _typeFields.Length ||
            fieldIndex < 0 || fieldIndex >= _typeFields[typeIndex].Length)
        {
            return -1;
        }
        return CopyUtf8(_typeFields[typeIndex][fieldIndex].Name, buffer, capacity);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetTypeFieldType(int typeIndex, int fieldIndex)
    {
        if (typeIndex < 0 || typeIndex >= _typeFields.Length ||
            fieldIndex < 0 || fieldIndex >= _typeFields[typeIndex].Length)
        {
            return -1;
        }
        return _typeFields[typeIndex][fieldIndex].Type;
    }
    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetInstanceCount()
    {
        return _instances.Count;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetDisabledCount()
    {
        var count = 0;
        foreach (var record in _instances.Values)
        {
            if (record.Disabled)
            {
                count++;
            }
        }

        return count;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetExceptionCount()
    {
        return _exceptionCount;
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int GetLastError(byte* buffer, int capacity)
    {
        return CopyUtf8(_lastError, buffer, capacity);
    }

    [UnmanagedCallersOnly(CallConvs = [typeof(CallConvCdecl)])]
    public static int Shutdown()
    {
        foreach (var handle in _instances.Keys.ToArray())
        {
            DestroyRecord(handle);
        }

        _instances = new Dictionary<int, InstanceRecord>();
        _uiSubscriptions.Clear();
        _activeInstance = 0;
        _nextUiSubscription = 1;
        _types = new Dictionary<string, Type>(StringComparer.Ordinal);
        _typeNames = [];
        if (_context != null)
        {
            _context.Unload();
            _context = null;
            GC.Collect();
            GC.WaitForPendingFinalizers();
        }

        _initialized = false;
        _lastError = string.Empty;
        return 0;
    }

    private static int LoadAssembly(byte[] bytes, bool preserve)
    {
        ScriptLoadContext? newContext = null;
        try
        {
            newContext = new ScriptLoadContext();
            Assembly assembly;
            using (var stream = new MemoryStream(bytes, writable: false))
            {
                assembly = newContext.LoadFromStream(stream);
            }

            var types = DiscoverTypes(assembly);
            if (types.Count == 0)
            {
                throw new InvalidOperationException("assembly contains no ScriptBehaviour types");
            }

            var typeNames = types.Keys.OrderBy(name => name, StringComparer.Ordinal).ToArray();
            var typeFields = new FieldRecord[typeNames.Length][];
            for (var index = 0; index < typeNames.Length; index++)
            {
                typeFields[index] = DiscoverFields(types[typeNames[index]]);
            }
            var nextInstances = new Dictionary<int, InstanceRecord>();
            if (preserve)
            {
                foreach (var snapshot in SnapshotInstances())
                {
                    if (!types.TryGetValue(snapshot.TypeName, out var type))
                    {
                        continue;
                    }

                    var previousInstance = _activeInstance;
                    _activeInstance = snapshot.Handle;
                    try
                    {
                        var behaviour = (ScriptBehaviour)Activator.CreateInstance(type)!;
                        behaviour.Entity = new Entity(snapshot.Entity);
                        behaviour.RestoreState(snapshot.State);
                        behaviour.OnCreate();
                        nextInstances[snapshot.Handle] =
                            new InstanceRecord(snapshot.Handle, snapshot.TypeName, snapshot.Entity, behaviour);
                    }
                    catch (Exception exception)
                    {
                        RecordException(exception);
                    }
                    finally
                    {
                        _activeInstance = previousInstance;
                    }
                }
            }

            var previousContext = _context;
            var previousInstances = _instances;
            _context = newContext;
            _types = types;
            _typeNames = typeNames;
            _typeFields = typeFields;
            _instances = nextInstances;
            _nextHandle = Math.Max(_nextHandle, nextInstances.Count == 0 ? 1 : nextInstances.Keys.Max() + 1);

            if (previousContext != null)
            {
                previousInstances.Clear();
                previousContext.Unload();
                previousContext = null;
                GC.Collect();
                GC.WaitForPendingFinalizers();
            }

            _lastError = string.Empty;
            return typeNames.Length;
        }
        catch (Exception exception)
        {
            newContext?.Unload();
            return SetError($"script assembly load failed: {exception.GetType().Name}: {exception.Message}");
        }
    }

    private static bool TryResolveType(string name, out Type type)
    {
        if (_types.TryGetValue(name, out var resolved))
        {
            type = resolved;
            return true;
        }

        Type? match = null;
        foreach (var entry in _types)
        {
            if (entry.Value.Name != name && !entry.Key.EndsWith("." + name, StringComparison.Ordinal))
            {
                continue;
            }
            if (match != null)
            {
                type = match;
                return false;
            }
            match = entry.Value;
        }

        if (match == null)
        {
            type = null!;
            return false;
        }

        type = match;
        return true;
    }

    private static Dictionary<string, Type> DiscoverTypes(Assembly assembly)
    {
        var types = new Dictionary<string, Type>(StringComparer.Ordinal);
        foreach (var type in assembly.GetTypes())
        {
            if (type.IsAbstract || !typeof(ScriptBehaviour).IsAssignableFrom(type))
            {
                continue;
            }
            if (type.GetConstructor(Type.EmptyTypes) == null)
            {
                continue;
            }

            var name = type.FullName ?? type.Name;
            types[name] = type;
        }

        return types;
    }

    private static FieldRecord[] DiscoverFields(Type type)
    {
        var fields = new List<FieldRecord>();
        foreach (var field in type.GetFields(BindingFlags.Public | BindingFlags.Instance |
                                            BindingFlags.DeclaredOnly))
        {
            if (field.GetCustomAttribute<ScriptFieldAttribute>() == null &&
                field.GetCustomAttribute<ScriptStateAttribute>() == null)
            {
                continue;
            }

            var fieldType = field.FieldType;
            var typeId = fieldType == typeof(bool) ? 0
                : fieldType == typeof(int) || fieldType == typeof(long) ? 1
                : fieldType == typeof(float) || fieldType == typeof(double) ? 2
                : fieldType == typeof(string) ? 3
                : fieldType == typeof(Vector2) ? 4
                : fieldType == typeof(Vector3) ? 5
                : fieldType == typeof(Vector4) ? 6
                : fieldType == typeof(Entity) ? 7
                : -1;
            if (typeId < 0)
            {
                continue;
            }

            fields.Add(new FieldRecord(field.Name, typeId));
        }

        fields.Sort((left, right) => string.CompareOrdinal(left.Name, right.Name));
        return fields.ToArray();
    }
    private static Snapshot[] SnapshotInstances()
    {
        var snapshots = new List<Snapshot>(_instances.Count);
        foreach (var record in _instances.Values)
        {
            snapshots.Add(new Snapshot
            {
                Handle = record.Handle,
                Entity = record.Entity,
                TypeName = record.TypeName,
                State = record.Behaviour.SnapshotState(),
            });
        }

        return snapshots.ToArray();
    }

    private static void RecordException(Exception exception)
    {
        _exceptionCount++;
        SetError(exception.ToString());
    }

    private static int SetError(string message)
    {
        _lastError = message;
        Log(1, message);
        return -1;
    }

    internal static unsafe bool TryGetTransform(ulong entity, out Vector3 position,
        out Quaternion rotation, out Vector3 scale)
    {
        position = Vector3.Zero;
        rotation = Quaternion.Identity;
        scale = Vector3.One;
        if (_api.GetTransform == null)
        {
            return false;
        }

        var p = stackalloc float[3];
        var r = stackalloc float[4];
        var s = stackalloc float[3];
        if (_api.GetTransform(entity, p, r, s) == 0)
        {
            return false;
        }

        position = new Vector3(p[0], p[1], p[2]);
        rotation = new Quaternion(r[0], r[1], r[2], r[3]);
        scale = new Vector3(s[0], s[1], s[2]);
        return true;
    }

    internal static unsafe bool SetTransform(ulong entity, Vector3 position, Quaternion rotation,
        Vector3 scale)
    {
        if (_api.SetTransform == null)
        {
            return false;
        }

        var p = stackalloc float[3];
        var r = stackalloc float[4];
        var s = stackalloc float[3];
        p[0] = position.X;
        p[1] = position.Y;
        p[2] = position.Z;
        r[0] = rotation.X;
        r[1] = rotation.Y;
        r[2] = rotation.Z;
        r[3] = rotation.W;
        s[0] = scale.X;
        s[1] = scale.Y;
        s[2] = scale.Z;
        return _api.SetTransform(entity, p, r, s) != 0;
    }

    internal static unsafe bool PhysicsRaycast(Vector3 origin, Vector3 direction, float maxDistance,
        uint layerMask, ulong ignore, out ulong target, out Vector3 point, out Vector3 normal,
        out float distance)
    {
        target = 0;
        point = Vector3.Zero;
        normal = Vector3.Zero;
        distance = 0.0F;
        if (_api.PhysicsRaycast == null)
        {
            return false;
        }

        var hitPoint = stackalloc float[3];
        var hitNormal = stackalloc float[3];
        ulong hitTarget = 0;
        float hitDistance = 0.0F;
        if (_api.PhysicsRaycast(origin.X, origin.Y, origin.Z, direction.X, direction.Y,
                direction.Z, maxDistance, layerMask, ignore, hitPoint, hitNormal, &hitDistance,
                &hitTarget) == 0)
        {
            return false;
        }

        target = hitTarget;
        point = new Vector3(hitPoint[0], hitPoint[1], hitPoint[2]);
        normal = new Vector3(hitNormal[0], hitNormal[1], hitNormal[2]);
        distance = hitDistance;
        return true;
    }

    internal static bool PhysicsApply(ulong entity, uint operation, Vector3 value, bool hasPoint,
        Vector3 point)
    {
        if (_api.PhysicsApply == null)
        {
            return false;
        }

        return _api.PhysicsApply(entity, operation, value.X, value.Y, value.Z, hasPoint ? 1 : 0,
            point.X, point.Y, point.Z) != 0;
    }

    internal static unsafe bool TryGetPhysicsVelocity(ulong entity, uint operation,
        out Vector3 velocity)
    {
        velocity = Vector3.Zero;
        if (_api.PhysicsVelocity == null)
        {
            return false;
        }

        var values = stackalloc float[3];
        if (_api.PhysicsVelocity(entity, operation, values) == 0)
        {
            return false;
        }

        velocity = new Vector3(values[0], values[1], values[2]);
        return true;
    }

    internal static unsafe bool Physics2DRaycast(Vector2 origin, Vector2 direction,
        float maxDistance, uint layerMask, ulong ignore, out ulong target, out Vector2 point,
        out Vector2 normal, out float distance)
    {
        target = 0;
        point = Vector2.Zero;
        normal = Vector2.Zero;
        distance = 0.0F;
        if (_api.Physics2DRaycast == null)
        {
            return false;
        }

        var hitPoint = stackalloc float[2];
        var hitNormal = stackalloc float[2];
        ulong hitTarget = 0;
        float hitDistance = 0.0F;
        if (_api.Physics2DRaycast(origin.X, origin.Y, direction.X, direction.Y, maxDistance,
                layerMask, ignore, hitPoint, hitNormal, &hitDistance, &hitTarget) == 0)
        {
            return false;
        }

        target = hitTarget;
        point = new Vector2(hitPoint[0], hitPoint[1]);
        normal = new Vector2(hitNormal[0], hitNormal[1]);
        distance = hitDistance;
        return true;
    }

    internal static bool Physics2DApply(ulong entity, uint operation, Vector2 value)
    {
        if (_api.Physics2DApply == null)
        {
            return false;
        }

        return _api.Physics2DApply(entity, operation, value.X, value.Y) != 0;
    }

    internal static unsafe bool TryGetPhysics2DVelocity(ulong entity, out Vector2 velocity)
    {
        velocity = Vector2.Zero;
        if (_api.Physics2DVelocity == null)
        {
            return false;
        }

        var values = stackalloc float[2];
        if (_api.Physics2DVelocity(entity, values) == 0)
        {
            return false;
        }

        velocity = new Vector2(values[0], values[1]);
        return true;
    }

    internal static bool Physics2DApply(ulong entity, uint operation, Vector2 value,
        bool hasPoint, Vector2 point)
    {
        if (_api.Physics2DApplyV2 == null)
        {
            return false;
        }

        return _api.Physics2DApplyV2(entity, operation, value.X, value.Y, hasPoint ? 1 : 0,
            point.X, point.Y) != 0;
    }

    internal static unsafe bool TryGetPhysics2DAngularVelocity(ulong entity, out float velocity)
    {
        velocity = 0.0F;
        if (_api.Physics2DAngularVelocity == null)
        {
            return false;
        }

        float value = 0.0F;
        if (_api.Physics2DAngularVelocity(entity, &value) == 0)
        {
            return false;
        }

        velocity = value;
        return true;
    }

    internal static unsafe bool Physics2DJointCall(ulong joint, ulong first, ulong second,
        uint operation, Joint2DSettings settings)
    {
        if (_api.Physics2DJoint == null)
        {
            return false;
        }

        return _api.Physics2DJoint(joint, first, second, operation, (uint)settings.Type,
            settings.AnchorA.X, settings.AnchorA.Y, settings.AnchorB.X, settings.AnchorB.Y,
            settings.Axis.X, settings.Axis.Y, settings.Length, settings.EnableLimit ? 1 : 0,
            settings.MinLimit, settings.MaxLimit, settings.EnableMotor ? 1 : 0,
            settings.MotorSpeed, settings.MaxMotorForce, settings.Frequency, settings.Damping,
            settings.CollideConnected ? 1 : 0) != 0;
    }

    internal static bool Physics2DLayerCollisionCall(uint layerA, uint layerB, bool enabled)
    {
        return _api.Physics2DLayerCollision != null &&
               _api.Physics2DLayerCollision(layerA, layerB, enabled ? 1 : 0) != 0;
    }

    internal static bool Physics2DLayerCollisionQuery(uint layerA, uint layerB)
    {
        return _api.Physics2DLayerCollisionQuery != null &&
               _api.Physics2DLayerCollisionQuery(layerA, layerB) != 0;
    }

    internal static unsafe bool Physics2DVehicleCall(ulong vehicle, ulong chassis,
        Vehicle2DWheelSettings[] wheels, float motorSpeed, float maxMotorTorque, uint operation)
    {
        if (_api.Physics2DVehicle == null || wheels.Length > 64)
        {
            return false;
        }

        var nativeWheels = new Vehicle2DWheelV1[wheels.Length];
        for (var index = 0; index < wheels.Length; ++index)
        {
            var wheel = wheels[index];
            nativeWheels[index] = new Vehicle2DWheelV1
            {
                Wheel = wheel.Wheel.Id,
                AnchorAX = wheel.AnchorA.X,
                AnchorAY = wheel.AnchorA.Y,
                AnchorBX = wheel.AnchorB.X,
                AnchorBY = wheel.AnchorB.Y,
                AxisX = wheel.Axis.X,
                AxisY = wheel.Axis.Y,
                Frequency = wheel.Frequency,
                Damping = wheel.Damping,
                MinLimit = wheel.MinLimit,
                MaxLimit = wheel.MaxLimit,
                MaxMotorTorque = wheel.MaxMotorTorque,
                EnableLimit = wheel.EnableLimit ? (byte)1 : (byte)0,
                EnableMotor = wheel.EnableMotor ? (byte)1 : (byte)0,
                Drive = wheel.Drive ? (byte)1 : (byte)0
            };
        }

        fixed (Vehicle2DWheelV1* data = nativeWheels)
        {
            return _api.Physics2DVehicle(vehicle, chassis, data, wheels.Length, operation,
                motorSpeed, maxMotorTorque) != 0;
        }
    }

    internal static int Physics2DContactCount()
    {
        return _api.Physics2DContactCount != null ? _api.Physics2DContactCount() : 0;
    }

    internal static unsafe bool TryGetPhysics2DContact(int index, out ulong first, out ulong second,
        out Vector2 point, out Vector2 normal, out float penetration, out float normalImpulse,
        out bool sensor)
    {
        first = 0;
        second = 0;
        point = Vector2.Zero;
        normal = Vector2.Zero;
        penetration = 0.0F;
        normalImpulse = 0.0F;
        sensor = false;
        if (_api.Physics2DContact == null)
        {
            return false;
        }

        var hitPoint = stackalloc float[2];
        var hitNormal = stackalloc float[2];
        float hitPenetration = 0.0F;
        float hitNormalImpulse = 0.0F;
        int hitSensor;
        ulong hitFirst;
        ulong hitSecond;
        if (_api.Physics2DContactV2 != null)
        {
            if (_api.Physics2DContactV2(index, &hitFirst, &hitSecond, hitPoint, hitNormal,
                    &hitPenetration, &hitNormalImpulse, &hitSensor) == 0)
            {
                return false;
            }
        }
        else
        {
            if (_api.Physics2DContact == null ||
                _api.Physics2DContact(index, &hitFirst, &hitSecond, hitPoint, hitNormal,
                    &hitPenetration, &hitSensor) == 0)
            {
                return false;
            }
        }

        first = hitFirst;
        second = hitSecond;
        point = new Vector2(hitPoint[0], hitPoint[1]);
        normal = new Vector2(hitNormal[0], hitNormal[1]);
        penetration = hitPenetration;
        normalImpulse = hitNormalImpulse;
        sensor = hitSensor != 0;
        return true;
    }

    internal static int Physics2DContactEventCount()
    {
        return _api.Physics2DContactEventCount != null ? _api.Physics2DContactEventCount() : 0;
    }

    internal static unsafe bool TryGetPhysics2DContactEvent(int index, out ulong first,
        out ulong second, out Vector2 point, out Vector2 normal, out float penetration,
        out float normalImpulse, out bool sensor, out uint phase)
    {
        first = 0;
        second = 0;
        point = Vector2.Zero;
        normal = Vector2.Zero;
        penetration = 0.0F;
        normalImpulse = 0.0F;
        sensor = false;
        phase = 0;
        if (_api.Physics2DContactEvent == null)
        {
            return false;
        }

        var hitPoint = stackalloc float[2];
        var hitNormal = stackalloc float[2];
        float hitPenetration = 0.0F;
        float hitNormalImpulse = 0.0F;
        int hitSensor;
        int hitPhase;
        ulong hitFirst;
        ulong hitSecond;
        if (_api.Physics2DContactEventV2 != null)
        {
            if (_api.Physics2DContactEventV2(index, &hitFirst, &hitSecond, hitPoint, hitNormal,
                    &hitPenetration, &hitNormalImpulse, &hitSensor, &hitPhase) == 0)
            {
                return false;
            }
        }
        else
        {
            if (_api.Physics2DContactEvent == null ||
                _api.Physics2DContactEvent(index, &hitFirst, &hitSecond, hitPoint, hitNormal,
                    &hitPenetration, &hitSensor, &hitPhase) == 0)
            {
                return false;
            }
        }

        first = hitFirst;
        second = hitSecond;
        point = new Vector2(hitPoint[0], hitPoint[1]);
        normal = new Vector2(hitNormal[0], hitNormal[1]);
        penetration = hitPenetration;
        normalImpulse = hitNormalImpulse;
        sensor = hitSensor != 0;
        phase = (uint)hitPhase;
        return true;
    }

    internal static unsafe bool Physics2DCharacterCall(ulong entity, uint operation,
        Vector2 value, float deltaSeconds, Character2DSettings settings,
        out Character2DState state)
    {
        state = default;
        if (_api.Physics2DCharacter == null)
        {
            return false;
        }

        var position = stackalloc float[2];
        var velocity = stackalloc float[2];
        var groundNormal = stackalloc float[2];
        var groundVelocity = stackalloc float[2];
        int grounded;
        int steepGround;
        if (_api.Physics2DCharacter(entity, operation, value.X, value.Y, deltaSeconds,
                settings.Radius, settings.Height, settings.MaxSlopeAngle, settings.Mask,
                settings.UseGravity ? 1 : 0, position, velocity, groundNormal, groundVelocity,
                &grounded, &steepGround) == 0)
        {
            return false;
        }

        state = new Character2DState(new Vector2(position[0], position[1]),
            new Vector2(velocity[0], velocity[1]), new Vector2(groundNormal[0], groundNormal[1]),
            new Vector2(groundVelocity[0], groundVelocity[1]), grounded != 0, steepGround != 0);
        return true;
    }

    internal static unsafe bool JointCall(ulong joint, ulong first, ulong second, uint operation,
        JointSettings settings)
    {
        if (_api.Joint == null)
        {
            return false;
        }

        return _api.Joint(joint, first, second, operation, (uint)settings.Type,
            settings.AnchorA.X, settings.AnchorA.Y, settings.AnchorA.Z,
            settings.AnchorB.X, settings.AnchorB.Y, settings.AnchorB.Z,
            settings.Axis.X, settings.Axis.Y, settings.Axis.Z,
            settings.MinDistance, settings.MaxDistance, settings.MinAngle, settings.MaxAngle) != 0;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    private struct NativeRagdollBone
    {
        public ulong Entity;
        public ulong Parent;
        public Vector3 Anchor;
        public float Radius;
        public float HalfHeight;
        public float Mass;
    }

    internal static unsafe bool RagdollCall(RagdollBoneSettings[] bones, uint layer, uint mask,
        bool useGravity, bool destroy)
    {
        if (_api.Ragdoll == null || bones == null || bones.Length == 0)
        {
            return false;
        }

        var native = new NativeRagdollBone[bones.Length];
        for (var index = 0; index < bones.Length; ++index)
        {
            var bone = bones[index];
            native[index] = new NativeRagdollBone
            {
                Entity = bone.Entity.Id,
                Parent = bone.Parent.Id,
                Anchor = bone.Anchor,
                Radius = bone.Radius,
                HalfHeight = bone.HalfHeight,
                Mass = bone.Mass
            };
        }
        fixed (NativeRagdollBone* data = native)
        {
            return _api.Ragdoll((byte*)data, native.Length, layer, mask, useGravity ? 1 : 0,
                destroy ? 1 : 0) != 0;
        }
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    private struct NativeVehicleWheel
    {
        public Vector3 Position;
        public float Radius;
        public float Width;
        public float SuspensionMinLength;
        public float SuspensionMaxLength;
        public uint Steerable;
        public float MaxSteerAngle;
        public float BrakeTorque;
        public float HandbrakeTorque;
        public float SuspensionFrequency;
        public float SuspensionDamping;
        public float TireFriction;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    private struct NativeVehicleTorquePoint
    {
        public float Rpm;
        public float TorqueRatio;
    }

    internal static unsafe bool VehicleCall(ulong vehicle, ulong chassis,
        VehicleWheelSettings[]? wheels, uint operation, Vector3 up, Vector3 forward,
        float maxPitchRollAngle, float maxEngineTorque, float engineIdleRPM, float engineMaxRPM,
        VehicleTorquePoint[]? engineTorqueCurve, float differentialTorqueSplit,
        float antiRollBarStiffness, float forwardInput, float rightInput, float brakeInput,
        bool handbrake)
    {
        if (_api.Vehicle == null)
        {
            return false;
        }

        var torque = new NativeVehicleTorquePoint[engineTorqueCurve?.Length ?? 0];
        for (var index = 0; index < torque.Length; ++index)
        {
            var point = engineTorqueCurve![index];
            torque[index] = new NativeVehicleTorquePoint
            {
                Rpm = point.Rpm,
                TorqueRatio = point.TorqueRatio
            };
        }

        if (wheels == null || wheels.Length == 0)
        {
            fixed (NativeVehicleTorquePoint* torqueData = torque)
            {
                return _api.Vehicle(vehicle, chassis, null, 0, operation, forwardInput, rightInput,
                    brakeInput, handbrake ? 1 : 0, up.X, up.Y, up.Z, forward.X, forward.Y,
                    forward.Z, maxPitchRollAngle, maxEngineTorque, (byte*)torqueData, torque.Length,
                    engineIdleRPM, engineMaxRPM, differentialTorqueSplit,
                    antiRollBarStiffness) != 0;
            }
        }

        var native = new NativeVehicleWheel[wheels.Length];
        for (var index = 0; index < wheels.Length; ++index)
        {
            var wheel = wheels[index];
            native[index] = new NativeVehicleWheel
            {
                Position = wheel.Position,
                Radius = wheel.Radius,
                Width = wheel.Width,
                SuspensionMinLength = wheel.SuspensionMinLength,
                SuspensionMaxLength = wheel.SuspensionMaxLength,
                Steerable = wheel.Steerable ? 1u : 0u,
                MaxSteerAngle = wheel.MaxSteerAngle,
                BrakeTorque = wheel.BrakeTorque,
                HandbrakeTorque = wheel.HandbrakeTorque,
                SuspensionFrequency = wheel.SuspensionFrequency,
                SuspensionDamping = wheel.SuspensionDamping,
                TireFriction = wheel.TireFriction
            };
        }
        fixed (NativeVehicleWheel* data = native)
        fixed (NativeVehicleTorquePoint* torqueData = torque)
        {
            return _api.Vehicle(vehicle, chassis, (byte*)data, native.Length, operation,
                forwardInput, rightInput, brakeInput, handbrake ? 1 : 0, up.X, up.Y, up.Z,
                forward.X, forward.Y, forward.Z, maxPitchRollAngle, maxEngineTorque,
                (byte*)torqueData, torque.Length, engineIdleRPM, engineMaxRPM,
                differentialTorqueSplit, antiRollBarStiffness) != 0;
        }
    }

    internal static unsafe bool CharacterCall(ulong entity, uint operation, Vector3 value,
        Quaternion rotation, float deltaSeconds, CharacterSettings settings,
        out CharacterState state)
    {
        state = default;
        if (_api.Character == null)
        {
            return false;
        }

        var position = stackalloc float[3];
        var outputRotation = stackalloc float[4];
        var velocity = stackalloc float[3];
        var groundNormal = stackalloc float[3];
        var groundVelocity = stackalloc float[3];
        int grounded;
        int steepGround;
        if (_api.Character(entity, operation, value.X, value.Y, value.Z, rotation.X, rotation.Y,
                rotation.Z, rotation.W, deltaSeconds, settings.Radius, settings.Height,
                settings.Mass, settings.MaxStrength, settings.MaxSlopeAngle, settings.Mask,
                settings.UseGravity ? 1 : 0, position, outputRotation, velocity, groundNormal,
                groundVelocity, &grounded, &steepGround) == 0)
        {
            return false;
        }

        state = new CharacterState(new Vector3(position[0], position[1], position[2]),
            new Quaternion(outputRotation[0], outputRotation[1], outputRotation[2],
                outputRotation[3]), new Vector3(velocity[0], velocity[1], velocity[2]),
            new Vector3(groundNormal[0], groundNormal[1], groundNormal[2]),
            new Vector3(groundVelocity[0], groundVelocity[1], groundVelocity[2]), grounded != 0,
            steepGround != 0);
        return true;
    }
    internal static bool EntityAlive(ulong entity)
    {
        return _api.EntityAlive != null && _api.EntityAlive(entity) != 0;
    }

    internal static unsafe ulong CreateEntity(string? name, ulong parent, Vector3 position,
        Quaternion rotation, Vector3 scale)
    {
        if (_api.CreateEntity == null)
        {
            return 0;
        }

        var nameBytes = name == null ? null : Encoding.UTF8.GetBytes(name);
        var positionValues = new[] { position.X, position.Y, position.Z };
        var rotationValues = new[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        var scaleValues = new[] { scale.X, scale.Y, scale.Z };
        fixed (byte* namePointer = nameBytes)
        fixed (float* positionPointer = positionValues)
        fixed (float* rotationPointer = rotationValues)
        fixed (float* scalePointer = scaleValues)
        {
            ulong entity = 0;
            return _api.CreateEntity(namePointer, nameBytes?.Length ?? 0, parent, positionPointer,
                rotationPointer, scalePointer, &entity) != 0
                ? entity
                : 0;
        }
    }

    internal static bool DestroyEntity(ulong entity)
    {
        return _api.DestroyEntity != null && _api.DestroyEntity(entity) != 0;
    }

    internal static unsafe ulong FindEntityByName(string name)
    {
        if (_api.FindEntityByName == null || name == null)
        {
            return 0;
        }

        var bytes = Encoding.UTF8.GetBytes(name);
        fixed (byte* pointer = bytes)
        {
            ulong entity = 0;
            return _api.FindEntityByName(pointer, bytes.Length, &entity) != 0 ? entity : 0;
        }
    }

    internal static void LogMessage(string message)
    {
        Log(0, message);
    }

    internal static bool DebugLine(Vector3 from, Vector3 to, Vector4 color, bool depthTest,
        float duration)
    {
        if (_api.DebugLine == null)
        {
            return false;
        }

        return _api.DebugLine(from.X, from.Y, from.Z, to.X, to.Y, to.Z, color.X, color.Y, color.Z,
            color.W, depthTest ? 1 : 0, duration) != 0;
    }

    internal static unsafe int Physics2DOverlap(Vector2 center, float radius, uint layerMask,
        ulong ignore, ulong[] results)
    {
        if (_api.Physics2DOverlap == null || results == null || results.Length == 0)
        {
            return 0;
        }

        fixed (ulong* pointer = results)
        {
            return _api.Physics2DOverlap(center.X, center.Y, radius, layerMask, ignore, pointer,
                results.Length);
        }
    }

    internal static bool DebugSphere(Vector3 center, float radius, Vector4 color, int segments,
        float duration, bool depthTest)
    {
        if (_api.DebugSphere == null)
        {
            return false;
        }

        return _api.DebugSphere(center.X, center.Y, center.Z, radius, color.X, color.Y, color.Z,
            color.W, depthTest ? 1 : 0, segments, duration) != 0;
    }

    internal static void WarnOnce(string key, string message)
    {
        if (_warned.Add(key))
        {
            Log(1, message);
        }
    }

    private static void Log(int level, string message)
    {
        if (_api.Log == null)
        {
            return;
        }

        var bytes = Encoding.UTF8.GetBytes(message + "\0");
        fixed (byte* pointer = bytes)
        {
            _api.Log(level, pointer, _api.User);
        }
    }

    private static int CopyUtf8(string value, byte* buffer, int capacity)
    {
        var bytes = Encoding.UTF8.GetBytes(value);
        if (buffer == null || capacity <= 0)
        {
            return bytes.Length;
        }

        var count = Math.Min(capacity, bytes.Length);
        Marshal.Copy(bytes, 0, (IntPtr)buffer, count);
        return count;
    }
}
