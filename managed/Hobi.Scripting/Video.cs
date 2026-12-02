using System;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;

namespace Hobi.Scripting;

public enum VideoRenderMode : uint
{
    Fullscreen = 0,
    Surface = 1,
}

public enum VideoAspectMode : uint
{
    Fit = 0,
    Cover = 1,
    Stretch = 2,
}

public sealed class VideoStatus
{
    public double Time = 0.0;
    public double Duration = 0.0;
    public bool Playing = false;
    public bool Paused = false;
    public bool Ended = false;
}

public sealed class VideoPlayerSettings
{
    public string AssetPath = string.Empty;
    public string SubtitlePath = string.Empty;
    public bool PlayOnAwake = true;
    public bool Paused = false;
    public bool Loop = false;
    public bool Muted = false;
    public bool MuteEmbeddedAudio = false;
    public float Volume = 1.0F;
    public float PlaybackSpeed = 1.0F;
    public VideoRenderMode RenderMode = VideoRenderMode.Surface;
    public VideoAspectMode AspectMode = VideoAspectMode.Fit;
    public Vector2 SurfaceSize = new(1.0F, 0.5625F);
    public bool DoubleSided = false;
    public bool ReceiveScenePostProcess = true;
    public bool SubtitlesEnabled = true;
    public int SortingLayer = 0;
    public int SortingOrder = 0;
    public int RendererPriority = 0;
}

[StructLayout(LayoutKind.Sequential, Pack = 4)]
public unsafe struct HbnVideoPlayerV1
{
    public uint StructSize;
    public uint Version;
    public fixed byte AssetPath[260];
    public fixed byte SubtitlePath[260];
    public uint RenderMode;
    public uint AspectMode;
    public float SurfaceWidth;
    public float SurfaceHeight;
    public float Volume;
    public float PlaybackSpeed;
    public int SortingLayer;
    public int SortingOrder;
    public int RendererPriority;
    public byte PlayOnAwake;
    public byte Paused;
    public byte Loop;
    public byte Muted;
    public byte MuteEmbeddedAudio;
    public byte DoubleSided;
    public byte ReceiveScenePostProcess;
    public byte SubtitlesEnabled;
}

public static unsafe class Video
{
    private const uint OperationPlay = 0;
    private const uint OperationPause = 1;
    private const uint OperationStop = 2;
    private const uint OperationRestart = 3;
    private const uint OperationSeek = 4;

    public static bool Has(Entity entity)
    {
        HbnVideoPlayerV1 data = default;
        return Bootstrap.TryGetVideo(entity.Id, &data);
    }

    public static bool TryGetStatus(Entity entity, out VideoStatus status)
    {
        status = new VideoStatus();
        if (!Bootstrap.TryGetVideoStatus(entity.Id, out double time, out double duration,
                out uint state))
        {
            return false;
        }
        status.Time = time;
        status.Duration = duration;
        status.Playing = (state & 1U) != 0;
        status.Paused = (state & 2U) != 0;
        status.Ended = (state & 4U) != 0;
        return true;
    }

    public static double Time(Entity entity)
    {
        return TryGetStatus(entity, out VideoStatus status) ? status.Time : 0.0;
    }

    public static double Duration(Entity entity)
    {
        return TryGetStatus(entity, out VideoStatus status) ? status.Duration : 0.0;
    }

    public static bool TryGet(Entity entity, out VideoPlayerSettings settings)
    {
        settings = new VideoPlayerSettings();
        HbnVideoPlayerV1 data = default;
        if (!Bootstrap.TryGetVideo(entity.Id, &data))
        {
            return false;
        }

        settings.AssetPath = ReadString(data.AssetPath, 260);
        settings.SubtitlePath = ReadString(data.SubtitlePath, 260);
        settings.RenderMode = (VideoRenderMode)data.RenderMode;
        settings.AspectMode = (VideoAspectMode)data.AspectMode;
        settings.SurfaceSize = new Vector2(data.SurfaceWidth, data.SurfaceHeight);
        settings.Volume = data.Volume;
        settings.PlaybackSpeed = data.PlaybackSpeed;
        settings.SortingLayer = data.SortingLayer;
        settings.SortingOrder = data.SortingOrder;
        settings.RendererPriority = data.RendererPriority;
        settings.PlayOnAwake = data.PlayOnAwake != 0;
        settings.Paused = data.Paused != 0;
        settings.Loop = data.Loop != 0;
        settings.Muted = data.Muted != 0;
        settings.MuteEmbeddedAudio = data.MuteEmbeddedAudio != 0;
        settings.DoubleSided = data.DoubleSided != 0;
        settings.ReceiveScenePostProcess = data.ReceiveScenePostProcess != 0;
        settings.SubtitlesEnabled = data.SubtitlesEnabled != 0;
        return true;
    }

    public static bool Add(Entity entity)
    {
        return Bootstrap.AddVideo(entity.Id);
    }

    public static bool Remove(Entity entity)
    {
        return Bootstrap.RemoveVideo(entity.Id);
    }

    public static bool Set(Entity entity, VideoPlayerSettings settings)
    {
        if (settings == null)
        {
            return false;
        }
        HbnVideoPlayerV1 data = default;
        data.StructSize = (uint)sizeof(HbnVideoPlayerV1);
        data.Version = 1;
        WriteString(data.AssetPath, 260, settings.AssetPath);
        WriteString(data.SubtitlePath, 260, settings.SubtitlePath);
        data.RenderMode = (uint)settings.RenderMode;
        data.AspectMode = (uint)settings.AspectMode;
        data.SurfaceWidth = settings.SurfaceSize.X;
        data.SurfaceHeight = settings.SurfaceSize.Y;
        data.Volume = settings.Volume;
        data.PlaybackSpeed = settings.PlaybackSpeed;
        data.SortingLayer = settings.SortingLayer;
        data.SortingOrder = settings.SortingOrder;
        data.RendererPriority = settings.RendererPriority;
        data.PlayOnAwake = settings.PlayOnAwake ? (byte)1 : (byte)0;
        data.Paused = settings.Paused ? (byte)1 : (byte)0;
        data.Loop = settings.Loop ? (byte)1 : (byte)0;
        data.Muted = settings.Muted ? (byte)1 : (byte)0;
        data.MuteEmbeddedAudio = settings.MuteEmbeddedAudio ? (byte)1 : (byte)0;
        data.DoubleSided = settings.DoubleSided ? (byte)1 : (byte)0;
        data.ReceiveScenePostProcess = settings.ReceiveScenePostProcess ? (byte)1 : (byte)0;
        data.SubtitlesEnabled = settings.SubtitlesEnabled ? (byte)1 : (byte)0;
        return Bootstrap.SetVideo(entity.Id, &data);
    }

    public static bool Play(Entity entity)
    {
        return Bootstrap.VideoOp(entity.Id, OperationPlay);
    }

    public static bool Pause(Entity entity)
    {
        return Bootstrap.VideoOp(entity.Id, OperationPause);
    }

    public static bool Stop(Entity entity)
    {
        return Bootstrap.VideoOp(entity.Id, OperationStop);
    }

    public static bool Restart(Entity entity)
    {
        return Bootstrap.VideoOp(entity.Id, OperationRestart);
    }

    public static bool Seek(Entity entity, float seconds)
    {
        return Bootstrap.VideoOp(entity.Id, OperationSeek, seconds);
    }

    private static string ReadString(byte* source, int capacity)
    {
        int length = 0;
        while (length < capacity && source[length] != 0)
        {
            ++length;
        }
        return Encoding.UTF8.GetString(source, length);
    }

    private static void WriteString(byte* destination, int capacity, string value)
    {
        value ??= string.Empty;
        byte[] bytes = Encoding.UTF8.GetBytes(value);
        int length = Math.Min(bytes.Length, capacity - 1);
        Marshal.Copy(bytes, 0, (IntPtr)destination, length);
        destination[length] = 0;
    }
}
