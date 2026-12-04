using System;

namespace Hobi.Scripting;

public readonly struct UiDocument : IEquatable<UiDocument>
{
    internal UiDocument(uint handle)
    {
        Handle = handle;
    }

    public uint Handle { get; }
    public bool IsValid => Handle != 0 && Bootstrap.UiDocumentValid(Handle);

    public bool IsVisible
    {
        get
        {
            return Bootstrap.UiDocumentVisible(Handle, out var visible) && visible;
        }
    }

    public bool SetVisible(bool visible) => Bootstrap.UiDocumentSetVisible(Handle, visible);
    public bool Exists(string elementId) => Bootstrap.UiElementExists(Handle, elementId);
    public bool SetText(string elementId, string text) =>
        Bootstrap.UiDocumentSetText(Handle, elementId, text);
    public string GetText(string elementId) => Bootstrap.UiGetText(Handle, elementId);
    public bool SetValue(string elementId, string value) =>
        Bootstrap.UiSetValue(Handle, elementId, value);
    public string GetValue(string elementId) => Bootstrap.UiGetValue(Handle, elementId);
    public bool SetStyle(string elementId, string property, string value) =>
        Bootstrap.UiSetStyle(Handle, elementId, property, value);

    public bool OnClick(string elementId, Action callback) =>
        Bootstrap.SubscribeUi(Handle, 0, elementId, callback);
    public bool OnClickDelegated(string containerId, Action<string> callback) =>
        Bootstrap.SubscribeUi(Handle, 1, containerId, callback);
    public bool OnValueChanged(string elementId, Action<string> callback) =>
        Bootstrap.SubscribeUi(Handle, 2, elementId, callback);

    public bool Equals(UiDocument other) => Handle == other.Handle;
    public override bool Equals(object? obj) => obj is UiDocument other && Equals(other);
    public override int GetHashCode() => Handle.GetHashCode();
    public static bool operator ==(UiDocument left, UiDocument right) => left.Equals(right);
    public static bool operator !=(UiDocument left, UiDocument right) => !left.Equals(right);
}

public static class Ui
{
    public static UiDocument LoadDocument(string path, bool show = true)
    {
        return Bootstrap.UiLoadDocument(path, show, out var document)
            ? new UiDocument(document)
            : default;
    }

    public static UiDocument LoadDocumentFromMemory(string rml, string source = "[memory]",
        bool show = true)
    {
        return Bootstrap.UiLoadDocumentFromMemory(rml, source, show, out var document)
            ? new UiDocument(document)
            : default;
    }

    public static void UnloadDocument(UiDocument document) =>
        Bootstrap.UiUnloadDocument(document.Handle);

    public static UiDocument FindDocument(string path)
    {
        return Bootstrap.UiFindDocument(path, out var document) ? new UiDocument(document) : default;
    }

    public static int DocumentCount => Bootstrap.UiDocumentCount();

    public static UiDocument GetDocument(int index)
    {
        return Bootstrap.UiDocumentAt(index, out var document) ? new UiDocument(document) : default;
    }

    public static bool BindData(string name, string value) => Bootstrap.UiBindData(name, value);
    public static bool SetData(string name, string value) => Bootstrap.UiSetData(name, value);
    public static string GetData(string name) => Bootstrap.UiGetData(name);
    public static bool RebindAll() => Bootstrap.RebindUiSubscriptions();

    public static bool SetText(string elementId, string text)
    {
        return Bootstrap.SetUiText(elementId, text);
    }

    public static bool SetVisible(string elementId, bool visible)
    {
        return Bootstrap.SetUiVisible(elementId, visible);
    }

    public static bool CapturesPointer => CaptureState(0);
    public static bool CapturesKeyboard => CaptureState(1);
    public static bool CapturesText => CaptureState(2);
    public static bool PointerOverUi => CaptureState(3);

    private static bool CaptureState(int query) =>
        Bootstrap.UiCaptureState(query, out var value) && value != 0;
}
