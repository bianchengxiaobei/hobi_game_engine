using System;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text;

namespace Hobi.Scripting;

public sealed class VfxEmitterSettings
{
    public string EffectName = string.Empty;
    public string AssetPath = string.Empty;
    public float EmissionRate = 32.0F;
    public float Lifetime = 1.0F;
    public float StartSpeed = 1.0F;
    public Vector3 Gravity = new(0.0F, -9.81F, 0.0F);
    public float Size = 0.1F;
    public float Duration = 1.0F;
    public Vector4 ColorStart = Vector4.One;
    public Vector4 ColorEnd = Vector4.One;
    public float SizeStart = 1.0F;
    public float SizeEnd = 1.0F;
    public float AlphaStart = 1.0F;
    public float AlphaEnd = 1.0F;
    public float EmissionStart = 1.0F;
    public float EmissionEnd = 1.0F;
    public uint MaxParticles = 256;
    public uint Seed = 0;
    public int SortingLayer = 0;
    public int SortingOrder = 0;
    public int RendererPriority = 0;
    public float PlayRate = 1.0F;
    public bool Looping = true;
    public bool Playing = true;
    public bool PlayOnAwake = true;
    public bool SoftParticles = true;
    public float SoftDistance = 0.1F;
    public bool Unlit = true;
    public bool GpuUseEffectDesc = false;
}

[StructLayout(LayoutKind.Sequential, Pack = 4)]
public unsafe struct HbnVfxEmitterV1
{
    public uint StructSize;
    public uint Version;
    public fixed byte EffectName[64];
    public fixed byte AssetPath[260];
    public float EmissionRate;
    public float Lifetime;
    public float StartSpeed;
    public fixed float Gravity[3];
    public float Size;
    public float Duration;
    public fixed float ColorStart[4];
    public fixed float ColorEnd[4];
    public float SizeStart;
    public float SizeEnd;
    public float AlphaStart;
    public float AlphaEnd;
    public float EmissionStart;
    public float EmissionEnd;
    public uint MaxParticles;
    public uint Seed;
    public int SortingLayer;
    public int SortingOrder;
    public int RendererPriority;
    public float PlayRate;
    public byte Looping;
    public byte Playing;
    public byte PlayOnAwake;
    public byte SoftParticles;
    public byte Unlit;
    public byte GpuUseEffectDesc;
    public float SoftDistance;
}

public static unsafe class Vfx
{
    public static bool Has(Entity entity)
    {
        HbnVfxEmitterV1 data = default;
        return Bootstrap.TryGetVfx(entity.Id, &data);
    }

    public static bool TryGet(Entity entity, out VfxEmitterSettings settings)
    {
        settings = new VfxEmitterSettings();
        HbnVfxEmitterV1 data = default;
        if (!Bootstrap.TryGetVfx(entity.Id, &data))
        {
            return false;
        }

        settings.EffectName = ReadString(data.EffectName, 64);
        settings.AssetPath = ReadString(data.AssetPath, 260);
        settings.EmissionRate = data.EmissionRate;
        settings.Lifetime = data.Lifetime;
        settings.StartSpeed = data.StartSpeed;
        settings.Gravity = new Vector3(data.Gravity[0], data.Gravity[1], data.Gravity[2]);
        settings.Size = data.Size;
        settings.Duration = data.Duration;
        settings.ColorStart = new Vector4(data.ColorStart[0], data.ColorStart[1],
            data.ColorStart[2], data.ColorStart[3]);
        settings.ColorEnd = new Vector4(data.ColorEnd[0], data.ColorEnd[1], data.ColorEnd[2],
            data.ColorEnd[3]);
        settings.SizeStart = data.SizeStart;
        settings.SizeEnd = data.SizeEnd;
        settings.AlphaStart = data.AlphaStart;
        settings.AlphaEnd = data.AlphaEnd;
        settings.EmissionStart = data.EmissionStart;
        settings.EmissionEnd = data.EmissionEnd;
        settings.MaxParticles = data.MaxParticles;
        settings.Seed = data.Seed;
        settings.SortingLayer = data.SortingLayer;
        settings.SortingOrder = data.SortingOrder;
        settings.RendererPriority = data.RendererPriority;
        settings.PlayRate = data.PlayRate;
        settings.Looping = data.Looping != 0;
        settings.Playing = data.Playing != 0;
        settings.PlayOnAwake = data.PlayOnAwake != 0;
        settings.SoftParticles = data.SoftParticles != 0;
        settings.SoftDistance = data.SoftDistance;
        settings.Unlit = data.Unlit != 0;
        settings.GpuUseEffectDesc = data.GpuUseEffectDesc != 0;
        return true;
    }

    public static bool Set(Entity entity, VfxEmitterSettings settings)
    {
        if (settings == null)
        {
            return false;
        }

        HbnVfxEmitterV1 data = default;
        data.StructSize = (uint)sizeof(HbnVfxEmitterV1);
        data.Version = 2;
        WriteString(data.EffectName, 64, settings.EffectName);
        WriteString(data.AssetPath, 260, settings.AssetPath);
        data.EmissionRate = settings.EmissionRate;
        data.Lifetime = settings.Lifetime;
        data.StartSpeed = settings.StartSpeed;
        data.Gravity[0] = settings.Gravity.X;
        data.Gravity[1] = settings.Gravity.Y;
        data.Gravity[2] = settings.Gravity.Z;
        data.Size = settings.Size;
        data.Duration = settings.Duration;
        data.ColorStart[0] = settings.ColorStart.X;
        data.ColorStart[1] = settings.ColorStart.Y;
        data.ColorStart[2] = settings.ColorStart.Z;
        data.ColorStart[3] = settings.ColorStart.W;
        data.ColorEnd[0] = settings.ColorEnd.X;
        data.ColorEnd[1] = settings.ColorEnd.Y;
        data.ColorEnd[2] = settings.ColorEnd.Z;
        data.ColorEnd[3] = settings.ColorEnd.W;
        data.SizeStart = settings.SizeStart;
        data.SizeEnd = settings.SizeEnd;
        data.AlphaStart = settings.AlphaStart;
        data.AlphaEnd = settings.AlphaEnd;
        data.EmissionStart = settings.EmissionStart;
        data.EmissionEnd = settings.EmissionEnd;
        data.MaxParticles = settings.MaxParticles;
        data.Seed = settings.Seed;
        data.SortingLayer = settings.SortingLayer;
        data.SortingOrder = settings.SortingOrder;
        data.RendererPriority = settings.RendererPriority;
        data.PlayRate = settings.PlayRate;
        data.Looping = settings.Looping ? (byte)1 : (byte)0;
        data.Playing = settings.Playing ? (byte)1 : (byte)0;
        data.PlayOnAwake = settings.PlayOnAwake ? (byte)1 : (byte)0;
        data.SoftParticles = settings.SoftParticles ? (byte)1 : (byte)0;
        data.SoftDistance = settings.SoftDistance;
        data.Unlit = settings.Unlit ? (byte)1 : (byte)0;
        data.GpuUseEffectDesc = settings.GpuUseEffectDesc ? (byte)1 : (byte)0;
        return Bootstrap.SetVfx(entity.Id, &data);
    }

    public static bool Add(Entity entity)
    {
        return Bootstrap.AddVfx(entity.Id);
    }

    public static bool Remove(Entity entity)
    {
        return Bootstrap.RemoveVfx(entity.Id);
    }

    public static bool Play(Entity entity)
    {
        return Bootstrap.VfxOp(entity.Id, 0);
    }

    public static bool Pause(Entity entity)
    {
        return Bootstrap.VfxOp(entity.Id, 1);
    }

    public static bool Restart(Entity entity)
    {
        return Bootstrap.VfxOp(entity.Id, 2);
    }

    public static bool Step(Entity entity)
    {
        return Bootstrap.VfxOp(entity.Id, 3);
    }

    public static bool SetPlayRate(Entity entity, float playRate)
    {
        return Bootstrap.VfxOp(entity.Id, 4, playRate);
    }

    private static void WriteString(byte* destination, int capacity, string value)
    {
        value ??= string.Empty;
        var bytes = Encoding.UTF8.GetBytes(value);
        var length = Math.Min(bytes.Length, capacity - 1);
        for (var index = 0; index < length; ++index)
        {
            destination[index] = bytes[index];
        }
        destination[length] = 0;
    }

    private static string ReadString(byte* source, int capacity)
    {
        var length = 0;
        while (length < capacity && source[length] != 0)
        {
            ++length;
        }
        return Encoding.UTF8.GetString(source, length);
    }
}