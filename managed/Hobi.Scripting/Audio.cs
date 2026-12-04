using System.Numerics;

namespace Hobi.Scripting;

public enum AudioBus : uint
{
    Master = 0,
    Music = 1,
    Sfx = 2,
    Voice = 3,
}

public static class Audio
{
    private const uint StopOperation = 0;
    private const uint SetVolumeOperation = 3;
    private const uint SetPitchOperation = 4;
    private const uint SetPositionOperation = 5;
    private const uint SetSpatialOperation = 6;

    public static bool Play(string clip, bool loop = false)
    {
        return Bootstrap.PlayAudio(clip, loop);
    }

    public static uint Play(string clip, bool loop, bool spatial, float volume = 1.0F,
        Vector3? position = null)
    {
        return Bootstrap.PlayAudioEx(clip, loop, spatial, volume, position ?? Vector3.Zero);
    }

    public static void Stop(uint voice, float fadeSeconds = 0.0F) =>
        Bootstrap.AudioVoiceOp(voice, StopOperation, fadeSeconds, 0, 0);

    public static void SetVolume(uint voice, float volume) =>
        Bootstrap.AudioVoiceOp(voice, SetVolumeOperation, volume, 0, 0);

    public static void SetPitch(uint voice, float pitch) =>
        Bootstrap.AudioVoiceOp(voice, SetPitchOperation, pitch, 0, 0);

    public static void SetPosition(uint voice, Vector3 position) =>
        Bootstrap.AudioVoiceOp(voice, SetPositionOperation, position.X, position.Y, position.Z);

    public static void SetSpatial(uint voice, bool spatial) =>
        Bootstrap.AudioVoiceOp(voice, SetSpatialOperation, spatial ? 1 : 0, 0, 0);

    public static bool SetBusGain(AudioBus bus, float gain) =>
        Bootstrap.AudioBusGain((uint)bus, gain);

    public static bool SetListener(Vector3 position, Quaternion rotation) =>
        Bootstrap.AudioListener(position, rotation);
}
