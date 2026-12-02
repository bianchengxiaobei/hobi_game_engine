namespace Hobi.Scripting;

public static class Ui
{
    public static bool SetText(string elementId, string text)
    {
        return Bootstrap.SetUiText(elementId, text);
    }

    public static bool SetVisible(string elementId, bool visible)
    {
        return Bootstrap.SetUiVisible(elementId, visible);
    }
}
