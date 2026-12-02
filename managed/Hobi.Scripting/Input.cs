using System.Numerics;

namespace Hobi.Scripting;

public static class Input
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
}
