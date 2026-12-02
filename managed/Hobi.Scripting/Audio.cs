namespace Hobi.Scripting;

public static class Audio
{
    public static bool Play(string clip, bool loop = false)
    {
        return Bootstrap.PlayAudio(clip, loop);
    }
}
