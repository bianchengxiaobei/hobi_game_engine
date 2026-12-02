using System;

namespace Hobi.Scripting;

public static class Time
{
    private static bool _hasFrame;

    public static float DeltaTime { get; private set; }
    public static float UnscaledDeltaTime { get; private set; }
    public static double Elapsed { get; private set; }
    public static ulong Frame { get; private set; }

    internal static void SetFrame(float deltaSeconds, ulong frame)
    {
        if (_hasFrame && frame == Frame)
        {
            return;
        }

        _hasFrame = true;
        Frame = frame;
        DeltaTime = MathF.Max(deltaSeconds, 0.0F);
        UnscaledDeltaTime = DeltaTime;
        Elapsed += DeltaTime;
    }
}
