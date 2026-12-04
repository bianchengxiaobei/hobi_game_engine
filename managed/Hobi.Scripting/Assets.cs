using Hobi.Scripting.Components;

namespace Hobi.Scripting;

public enum AssetVariantState
{
    Idle = 0,
    Loading,
    Ready,
    Failed,
}

public readonly struct AssetVariantStatus
{
    public AssetVariantStatus(string variant, AssetVariantState state, string? error = null)
    {
        Variant = variant;
        State = state;
        Error = error ?? string.Empty;
    }

    public string Variant { get; }

    public AssetVariantState State { get; }

    public string Error { get; }
}

public enum AssetLoadState
{
    Invalid = 0,
    Loading,
    Ready,
    Failed,
}

public static class Assets
{
    private const uint PreloadOperation = 0;
    private const uint ResolveOperation = 1;
    private const uint StateOperation = 2;

    public static bool Exists(string address)
    {
        return Bootstrap.AssetExists(address);
    }

    public static bool Preload(string address) =>
        Bootstrap.AssetOp(PreloadOperation, address, out _, out _);

    public static bool TryGetGuid(string address, out Guid128 guid) =>
        Bootstrap.AssetOp(ResolveOperation, address, out guid, out _);

    public static AssetLoadState GetState(string address)
    {
        return Bootstrap.AssetOp(StateOperation, address, out _, out var state)
            ? (AssetLoadState)state
            : AssetLoadState.Invalid;
    }

    public static bool SetVariant(string logicalGuid, string variant)
    {
        return Bootstrap.SetAssetVariant(logicalGuid, variant);
    }

    public static bool SetVariant(Guid128 logicalGuid, string variant)
    {
        return SetVariant(logicalGuid.ToString(), variant);
    }

    public static bool SetGroupVariant(string group, string variant)
    {
        return Bootstrap.SetAssetVariantGroup(group, variant);
    }

    public static string ActiveVariant(string logicalGuid)
    {
        return Bootstrap.AssetVariantActive(logicalGuid);
    }

    public static bool TryGetVariantStatus(string logicalGuid, out AssetVariantStatus status)
    {
        if (!Bootstrap.TryGetAssetVariantStatus(logicalGuid, out var state, out var variant,
                out var error))
        {
            status = default;
            return false;
        }
        status = new AssetVariantStatus(variant, (AssetVariantState)state, error);
        return true;
    }
}
