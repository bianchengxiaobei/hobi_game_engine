using System;

namespace Hobi.Scripting;

public static class Time
{
    private static bool _hasFrame;
    private static float _timeScale = 1.0F;
    private static bool _paused;

    public static float DeltaTime { get; private set; }
    public static float UnscaledDeltaTime { get; private set; }
    public static double Elapsed { get; private set; }
    public static ulong Frame { get; private set; }
    public static bool Paused
    {
        get => _paused;
        set => _paused = value;
    }

    public static float TimeScale
    {
        get => _timeScale;
        set
        {
            if (float.IsNaN(value) || float.IsInfinity(value) || value < 0.0F || value > 100.0F)
            {
                Bootstrap.WarnOnce("time.scale", "TimeScale must be finite and in [0, 100]; clamped");
                value = float.IsNaN(value) ? 1.0F : Math.Clamp(value, 0.0F, 100.0F);
            }

            _timeScale = value;
        }
    }

    internal static void Reset()
    {
        _hasFrame = false;
        _timeScale = 1.0F;
        _paused = false;
        DeltaTime = 0.0F;
        UnscaledDeltaTime = 0.0F;
        Elapsed = 0.0;
        Frame = 0;
    }

    internal static void SetFrame(float deltaSeconds, ulong frame)
    {
        if (_hasFrame && frame == Frame)
        {
            return;
        }

        _hasFrame = true;
        Frame = frame;
        UnscaledDeltaTime = MathF.Max(deltaSeconds, 0.0F);
        DeltaTime = _paused ? 0.0F : UnscaledDeltaTime * _timeScale;
        Elapsed += UnscaledDeltaTime;
    }
}
