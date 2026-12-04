using System;
using System.Numerics;

namespace Hobi.Scripting;

public enum KeyCode : ushort
{
    Unknown = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Escape, Tab, CapsLock, LeftShift, RightShift, LeftCtrl, RightCtrl, LeftAlt, RightAlt,
    LeftSuper, RightSuper, Space, Enter, Backspace, Delete, Insert, Home, End, PageUp, PageDown,
    ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Minus, Equal, LeftBracket, RightBracket,
    Backslash, Semicolon, Apostrophe, Comma, Period, Slash, Grave,
    Numpad0, Numpad1, Numpad2, Numpad3, Numpad4, Numpad5, Numpad6, Numpad7, Numpad8, Numpad9,
    NumpadAdd, NumpadSubtract, NumpadMultiply, NumpadDivide, NumpadDecimal, NumpadEnter,
    PrintScreen, ScrollLock, Pause, NumLock, Count
}

public enum MouseButton : byte
{
    Left,
    Right,
    Middle,
    X1,
    X2
}

public enum GamepadAxis : byte
{
    LeftX,
    LeftY,
    RightX,
    RightY,
    LeftTrigger,
    RightTrigger
}

public enum GamepadButton : byte
{
    South,
    East,
    West,
    North,
    LeftBumper,
    RightBumper,
    Back,
    Start,
    LeftStick,
    RightStick,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight
}

public readonly struct InputActionState
{
    internal InputActionState(bool available, bool pressed, bool held, bool released, float value,
        Vector2 axis)
    {
        Available = available;
        Pressed = pressed;
        Held = held;
        Released = released;
        Value = value;
        Axis = axis;
    }

    public bool Available { get; }
    public bool Pressed { get; }
    public bool Held { get; }
    public bool Released { get; }
    public float Value { get; }
    public Vector2 Axis { get; }
}

public static unsafe class Input
{
    public static bool Available { get; private set; }
    public static Vector2 Move { get; private set; }
    public static bool JumpPressed { get; private set; }
    public static bool JumpHeld { get; private set; }
    public static bool JumpReleased { get; private set; }
    public static bool FirePressed { get; private set; }
    public static bool FireHeld { get; private set; }
    public static bool FireReleased { get; private set; }
    public static ulong Frame { get; private set; }

    public static Vector2 MousePosition
    {
        get
        {
            QueryMouse(out _, out var position, out _, out _);
            return position;
        }
    }

    public static Vector2 MouseDelta
    {
        get
        {
            QueryMouse(out _, out _, out var delta, out _);
            return delta;
        }
    }

    public static float MouseWheel
    {
        get
        {
            QueryMouse(out _, out _, out _, out var wheel);
            return wheel;
        }
    }

    public static bool UiCapturesPointer => QueryCapture(out var pointer, out _, out _, out _, out _) && pointer;
    public static bool UiCapturesKeyboard => QueryCapture(out _, out var keyboard, out _, out _, out _) && keyboard;
    public static bool UiCapturesText => QueryCapture(out _, out _, out var text, out _, out _) && text;
    public static bool PointerOverUi => QueryCapture(out _, out _, out _, out _, out var pointerOver) && pointerOver;
    public static bool Focused => QueryCapture(out _, out _, out _, out var focused, out _) && focused;

    public static bool TryGetAction(string action, out InputActionState state)
    {
        return QueryAction(action, out state);
    }

    public static float GetAxis(string action) => QueryAction(action, out var state) ? state.Value : 0.0F;

    public static Vector2 GetAxis2D(string action) =>
        QueryAction(action, out var state) ? state.Axis : Vector2.Zero;

    public static bool GetButton(string action) => QueryAction(action, out var state) && state.Held;
    public static bool GetButtonDown(string action) => QueryAction(action, out var state) && state.Pressed;
    public static bool GetButtonUp(string action) => QueryAction(action, out var state) && state.Released;

    public static bool GetMouseButton(MouseButton button)
    {
        return QueryButton(2, (uint)button, out _, out var held, out _, out _) && held;
    }

    public static bool GetMouseButtonDown(MouseButton button)
    {
        return QueryButton(2, (uint)button, out _, out _, out var pressed, out _) && pressed;
    }

    public static bool GetMouseButtonUp(MouseButton button)
    {
        return QueryButton(2, (uint)button, out _, out _, out _, out var released) && released;
    }

    public static bool GetKey(KeyCode key)
    {
        return QueryButton(3, (uint)key, out _, out var held, out _, out _) && held;
    }

    public static bool GetKeyDown(KeyCode key)
    {
        return QueryButton(3, (uint)key, out _, out _, out var pressed, out _) && pressed;
    }

    public static bool GetKeyUp(KeyCode key)
    {
        return QueryButton(3, (uint)key, out _, out _, out _, out var released) && released;
    }

    public static float GetGamepadAxis(GamepadAxis axis)
    {
        int* flags = stackalloc int[5];
        float* values = stackalloc float[8];
        if (Bootstrap.QueryInput(4, null, (uint)axis, flags, values) == 0 || flags[0] == 0)
        {
            return 0.0F;
        }
        return values[0];
    }

    public static bool GetGamepadButton(GamepadButton button)
    {
        return QueryButton(5, (uint)button, out _, out var held, out _, out _) && held;
    }

    public static bool GetGamepadButtonDown(GamepadButton button)
    {
        return QueryButton(5, (uint)button, out _, out _, out var pressed, out _) && pressed;
    }

    public static bool GetGamepadButtonUp(GamepadButton button)
    {
        return QueryButton(5, (uint)button, out _, out _, out _, out var released) && released;
    }

    internal static void Apply(bool available, Vector2 move, bool jumpPressed, bool jumpHeld,
        bool jumpReleased, bool firePressed, bool fireHeld, bool fireReleased, ulong frame)
    {
        Available = available;
        Move = move;
        JumpPressed = jumpPressed;
        JumpHeld = jumpHeld;
        JumpReleased = jumpReleased;
        FirePressed = firePressed;
        FireHeld = fireHeld;
        FireReleased = fireReleased;
        Frame = frame;
    }

    private static bool QueryAction(string action, out InputActionState state)
    {
        state = default;
        if (string.IsNullOrEmpty(action))
        {
            return false;
        }

        int* flags = stackalloc int[5];
        float* values = stackalloc float[8];
        if (Bootstrap.QueryInput(0, action, 0, flags, values) == 0)
        {
            return false;
        }
        state = new InputActionState(flags[0] != 0, flags[2] != 0, flags[1] != 0, flags[3] != 0,
            values[0], new Vector2(values[1], values[2]));
        return true;
    }

    private static bool QueryButton(uint operation, uint index, out bool available, out bool held,
        out bool pressed, out bool released)
    {
        int* flags = stackalloc int[5];
        float* values = stackalloc float[8];
        available = false;
        held = false;
        pressed = false;
        released = false;
        if (Bootstrap.QueryInput(operation, null, index, flags, values) == 0)
        {
            return false;
        }
        available = flags[0] != 0;
        held = flags[1] != 0;
        pressed = flags[2] != 0;
        released = flags[3] != 0;
        return true;
    }

    private static void QueryMouse(out bool available, out Vector2 position, out Vector2 delta,
        out float wheel)
    {
        int* flags = stackalloc int[5];
        float* values = stackalloc float[8];
        available = false;
        position = Vector2.Zero;
        delta = Vector2.Zero;
        wheel = 0.0F;
        if (Bootstrap.QueryInput(1, null, 0, flags, values) == 0)
        {
            return;
        }
        available = flags[0] != 0;
        position = new Vector2(values[0], values[1]);
        delta = new Vector2(values[2], values[3]);
        wheel = values[4];
    }

    private static bool QueryCapture(out bool pointer, out bool keyboard, out bool text,
        out bool focused, out bool pointerOverUi)
    {
        int* flags = stackalloc int[5];
        float* values = stackalloc float[8];
        pointer = false;
        keyboard = false;
        text = false;
        focused = false;
        pointerOverUi = false;
        if (Bootstrap.QueryInput(6, null, 0, flags, values) == 0)
        {
            return false;
        }
        pointer = flags[0] != 0;
        keyboard = flags[1] != 0;
        text = flags[2] != 0;
        focused = flags[3] != 0;
        pointerOverUi = flags[4] != 0;
        return true;
    }
}
