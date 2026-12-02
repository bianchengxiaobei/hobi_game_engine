namespace Hobi.Scripting;

public static class Assets
{
    public static bool Exists(string address)
    {
        return Bootstrap.AssetExists(address);
    }
}
