using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Text;

namespace Hobi.Editor.UI.Bootstrap;

public static class Host
{
    private const string EditorUiTypeName = "Hobi.Editor.UI.EditorUi";
    private const string EditorUiBuildMethod = "BuildModel";

    private static readonly object Gate = new();
    private static UiLoadContext? _context;
    private static Func<string, string>? _build;

    private sealed class UiLoadContext : AssemblyLoadContext
    {
        public UiLoadContext()
            : base("Hobi.Editor.UI", isCollectible: true)
        {
        }

        protected override Assembly? Load(AssemblyName assemblyName) => null;
    }

    [UnmanagedCallersOnly]
    public static int Load(IntPtr assemblyPathUtf8, IntPtr errorUtf8, int errorCapacity)
    {
        lock (Gate)
        {
            UiLoadContext? nextContext = null;
            try
            {
                string? path = Marshal.PtrToStringUTF8(assemblyPathUtf8);
                if (string.IsNullOrWhiteSpace(path))
                {
                    WriteError("assembly path is empty", errorUtf8, errorCapacity);
                    return -1;
                }
                if (!File.Exists(path))
                {
                    WriteError($"assembly not found: {path}", errorUtf8, errorCapacity);
                    return -1;
                }

                byte[] bytes = File.ReadAllBytes(path);
                nextContext = new UiLoadContext();
                Assembly assembly;
                using (var stream = new MemoryStream(bytes, writable: false))
                {
                    assembly = nextContext.LoadFromStream(stream);
                }

                Type? type = assembly.GetType(EditorUiTypeName, throwOnError: true);
                MethodInfo? method = type?.GetMethod(
                    EditorUiBuildMethod,
                    BindingFlags.Public | BindingFlags.Static,
                    binder: null,
                    types: [typeof(string)],
                    modifiers: null);
                if (method is null || method.ReturnType != typeof(string))
                {
                    throw new MissingMethodException(
                        EditorUiTypeName,
                        EditorUiBuildMethod);
                }

                var nextBuild = (Func<string, string>)method.CreateDelegate(typeof(Func<string, string>));
                if (string.IsNullOrEmpty(nextBuild("{}")))
                {
                    throw new InvalidOperationException("BuildModel returned an empty model");
                }

                AssemblyLoadContext? previousContext = _context;
                _build = nextBuild;
                _context = nextContext;
                nextContext = null;

                if (previousContext is not null)
                {
                    previousContext.Unload();
                    CollectUnloaded();
                }
                return 0;
            }
            catch (Exception exception)
            {
                nextContext?.Unload();
                WriteError(
                    $"{exception.GetType().Name}: {exception.Message}",
                    errorUtf8,
                    errorCapacity);
                return -1;
            }
        }
    }

    [UnmanagedCallersOnly]
    public static int Build(IntPtr contextUtf8, IntPtr outputUtf8, int outputCapacity)
    {
        lock (Gate)
        {
            Func<string, string>? build = _build;
            if (build is null)
            {
                return -1;
            }

            try
            {
                string contextJson = contextUtf8 == IntPtr.Zero
                    ? "{}"
                    : Marshal.PtrToStringUTF8(contextUtf8) ?? "{}";
                string json = build(contextJson);
                byte[] bytes = Encoding.UTF8.GetBytes(json);
                if (outputUtf8 != IntPtr.Zero && outputCapacity > 0)
                {
                    Marshal.Copy(bytes, 0, outputUtf8, Math.Min(bytes.Length, outputCapacity));
                }
                return bytes.Length;
            }
            catch
            {
                return -1;
            }
        }
    }

    [UnmanagedCallersOnly]
    public static void Unload()
    {
        lock (Gate)
        {
            _build = null;
            AssemblyLoadContext? context = _context;
            _context = null;
            if (context is not null)
            {
                context.Unload();
                CollectUnloaded();
            }
        }
    }

    private static void CollectUnloaded()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
    }

    private static void WriteError(string message, IntPtr buffer, int capacity)
    {
        if (buffer == IntPtr.Zero || capacity <= 0)
        {
            return;
        }

        byte[] bytes = Encoding.UTF8.GetBytes(message);
        Marshal.Copy(bytes, 0, buffer, Math.Min(bytes.Length, Math.Max(0, capacity - 1)));
    }
}