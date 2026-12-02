namespace Hobi.Scripting;

public static class Scene
{
    public static bool Load(string path)
    {
        return Bootstrap.LoadScene(path);
    }
}
